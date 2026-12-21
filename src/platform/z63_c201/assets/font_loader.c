#include "zh_font_loader.h"

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t round_up_64(uint32_t n)
{
    return (n + 63u) & ~63u;
}

static void zero_bytes(void *dst, uint32_t len)
{
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0; i < len; i++) {
        p[i] = 0u;
    }
}

static int validate_ops_basic(const struct z63_font_ops *ops)
{
    if (!ops || !ops->ptrs_slot || !ops->sizes_slot ||
        !ops->stock_ptrs_va || !ops->stock_sizes_va || !ops->cache) {
        return 0;
    }
    return 1;
}

static void do_barrier(const struct z63_font_ops *ops)
{
    if (ops->mem_barrier) {
        ops->mem_barrier();
    }
}

static const struct z63_font_block_hdr *as_custom_hdr(uint64_t ptrs_va,
                                                     uint64_t stock_ptrs_va)
{
    if (!ptrs_va || ptrs_va == stock_ptrs_va || (ptrs_va & 63ULL) != 0ULL) {
        return NULL;
    }
    const struct z63_font_block_hdr *hdr =
        (const struct z63_font_block_hdr *)(uintptr_t)ptrs_va;
    if (hdr->magic != Z63_FONT_BLOCK_MAGIC || hdr->hif_size < Z63_FONT_HIF_MIN_BYTES ||
        hdr->hif_size > Z63_FONT_HIF_MAX_BYTES) {
        return NULL;
    }
    if (hdr->stock_ptrs_va != stock_ptrs_va) {
        return NULL;
    }
    uint64_t expected_hif = (uint64_t)(uintptr_t)(hdr + 1);
    if (hdr->ram_ptrs[Z63_FONT_FID_ZH_CN] != expected_hif ||
        hdr->ram_sizes[Z63_FONT_FID_ZH_CN] != hdr->hif_size) {
        return NULL;
    }
    return hdr;
}

static uint32_t read_cache_count(const struct z63_font_ops *ops)
{
    uint32_t cnt = ops->cache->count;
    return cnt > Z63_FONT_CACHE_MAX ? Z63_FONT_CACHE_MAX : cnt;
}

static const struct z63_font_block_hdr *find_cached_custom_hdr(
    const struct z63_font_ops *ops)
{
    const uint64_t *stock_ptrs =
        (const uint64_t *)(uintptr_t)ops->stock_ptrs_va;
    uint64_t stock_fid2 = stock_ptrs[Z63_FONT_FID_ZH_CN];
    uint32_t cnt = read_cache_count(ops);

    for (uint32_t i = 0; i < cnt; i++) {
        uint64_t handle = ops->cache->entries[i].handle;
        uint32_t fid = ops->cache->entries[i].fid;
        uint64_t fptr = ops->cache->entries[i].font_ptr;
        uint32_t fsize = ops->cache->entries[i].font_size;

        if (fid != Z63_FONT_FID_ZH_CN || handle == 0ULL || fptr == 0ULL ||
            fptr == stock_fid2 || fsize < Z63_FONT_HIF_MIN_BYTES ||
            fsize > Z63_FONT_HIF_MAX_BYTES) {
            continue;
        }
        if ((fptr & 63ULL) != 0ULL) {
            continue;
        }
        const struct z63_font_block_hdr *cand =
            (const struct z63_font_block_hdr *)(uintptr_t)fptr - 1;
        if (cand->magic != Z63_FONT_BLOCK_MAGIC ||
            cand->hif_size != fsize ||
            cand->ram_ptrs[Z63_FONT_FID_ZH_CN] != fptr ||
            cand->ram_sizes[Z63_FONT_FID_ZH_CN] != fsize ||
            cand->stock_ptrs_va != ops->stock_ptrs_va ||
            cand->stock_sizes_va != ops->stock_sizes_va) {
            continue;
        }
        if (z63_font_validate_hif((const uint8_t *)(uintptr_t)fptr, fsize) == Z63_FONT_OK) {
            return cand;
        }
    }
    return NULL;
}

static int cache_holds_font_ptr(const struct z63_font_ops *ops, uint64_t hif_ptr)
{
    uint32_t cnt = read_cache_count(ops);
    for (uint32_t i = 0; i < cnt; i++) {
        if (ops->cache->entries[i].fid == Z63_FONT_FID_ZH_CN &&
            ops->cache->entries[i].handle != 0ULL &&
            ops->cache->entries[i].font_ptr == hif_ptr) {
            return 1;
        }
    }
    return 0;
}

int z63_font_validate_hif(const uint8_t *buf, uint32_t size)
{
    if (!buf || size < Z63_FONT_HIF_MIN_BYTES || size > Z63_FONT_HIF_MAX_BYTES) {
        return Z63_FONT_ERR_FORMAT;
    }
    if (buf[0] != (uint8_t)'h' || buf[1] != (uint8_t)'i' ||
        buf[2] != (uint8_t)'f' || buf[3] != 1u) {
        return Z63_FONT_ERR_FORMAT;
    }

    uint16_t flags = rd_le16(buf + 6);
    uint32_t hdr_sz = (flags & 2u) ? 64u : 52u;
    if (size < hdr_sz) {
        return Z63_FONT_ERR_FORMAT;
    }

    uint32_t cmap_off = rd_le32(buf + 0x28u);
    uint32_t loca_off = rd_le32(buf + 0x2Cu);
    uint32_t glyf_off = rd_le32(buf + 0x30u);
    if (cmap_off < hdr_sz || cmap_off >= loca_off ||
        loca_off >= glyf_off || glyf_off >= size) {
        return Z63_FONT_ERR_FORMAT;
    }

    uint32_t cmap_span = loca_off - cmap_off;
    if ((flags & 4u) == 0u) {
        if (cmap_span < 2u) {
            return Z63_FONT_ERR_FORMAT;
        }
        uint16_t num_ranges = rd_le16(buf + cmap_off);
        if (num_ranges < 2u || 2u + (uint64_t)num_ranges * 6u > (uint64_t)cmap_span) {
            return Z63_FONT_ERR_FORMAT;
        }
    } else {
        if (cmap_span < 2u || buf[cmap_off] == 0u) {
            return Z63_FONT_ERR_FORMAT;
        }
    }

    uint32_t loca_span = glyf_off - loca_off;
    if (loca_span < 2u) {
        return Z63_FONT_ERR_FORMAT;
    }
    uint16_t num_chunks = rd_le16(buf + loca_off);
    if (num_chunks == 0u) {
        return Z63_FONT_ERR_FORMAT;
    }
    if (loca_span < 10u) {
        return Z63_FONT_ERR_FORMAT;
    }
    uint16_t chunk0_cnt = rd_le16(buf + loca_off + 8u);
    if (10u + (uint64_t)chunk0_cnt * 2u > (uint64_t)loca_span) {
        return Z63_FONT_ERR_FORMAT;
    }
    return Z63_FONT_OK;
}

int z63_font_is_active(const struct z63_font_ops *ops)
{
    if (!validate_ops_basic(ops)) {
        return 0;
    }
    return as_custom_hdr(*ops->ptrs_slot, ops->stock_ptrs_va) != NULL ? 1 : 0;
}

int z63_font_glyph_present(const struct z63_font_ops *ops, uint32_t cp)
{
    if (!ops || !validate_ops_basic(ops)) {
        return 1;
    }
    const struct z63_font_block_hdr *hdr = as_custom_hdr(*ops->ptrs_slot, ops->stock_ptrs_va);
    if (!hdr) {
        return 1;
    }
    const uint8_t *buf = (const uint8_t *)(hdr + 1);
    uint32_t size = hdr->hif_size;
    if (z63_font_validate_hif(buf, size) != Z63_FONT_OK) {
        return 1;
    }
    uint16_t flags = rd_le16(buf + 6);
    uint32_t cmap = rd_le32(buf + 0x28u) + ((flags & 6u) ? 0x10u : 0u);
    uint32_t loca = rd_le32(buf + 0x2Cu);
    if (cmap + 2u > loca) {
        return 1;
    }
    uint16_t ranges = rd_le16(buf + cmap);
    if ((uint64_t)2u + (uint64_t)ranges * 6u > (uint64_t)(loca - cmap)) {
        return 1;
    }
    for (uint16_t i = 0; i < ranges; ++i) {
        const uint8_t *at = buf + cmap + 2u + (uint32_t)i * 6u;
        uint32_t first = rd_le16(at);
        uint32_t span = rd_le16(at + 4u);
        if (cp >= first && cp < first + span) {
            return 1;
        }
    }
    return 0;
}

int z63_font_query(const struct z63_font_ops *ops, struct z63_font_status_info *out)
{
    if (!validate_ops_basic(ops) || !out) {
        return Z63_FONT_ERR_INVALID_ARG;
    }
    out->active = z63_font_is_active(ops);
    out->cache_count = read_cache_count(ops);
    out->has_cached_custom = find_cached_custom_hdr(ops) != NULL ? 1 : 0;

    uint64_t cur_ptrs_va = *ops->ptrs_slot;
    uint64_t cur_sizes_va = *ops->sizes_slot;
    if (cur_ptrs_va && cur_sizes_va) {
        const uint64_t *ptrs = (const uint64_t *)(uintptr_t)cur_ptrs_va;
        const uint32_t *sizes = (const uint32_t *)(uintptr_t)cur_sizes_va;
        out->active_fid2_ptr = ptrs[Z63_FONT_FID_ZH_CN];
        out->active_fid2_size = sizes[Z63_FONT_FID_ZH_CN];
    } else {
        out->active_fid2_ptr = 0ULL;
        out->active_fid2_size = 0u;
    }
    return Z63_FONT_OK;
}

static void publish_font_tables(const struct z63_font_ops *ops,
                                uint64_t sizes_va, uint64_t ptrs_va)
{
    do_barrier(ops);
    *ops->sizes_slot = sizes_va;
    do_barrier(ops);
    *ops->ptrs_slot = ptrs_va;
    do_barrier(ops);
}

int z63_font_enable(const struct z63_font_ops *ops, const char *path)
{
    if (!validate_ops_basic(ops) || !ops->fs_open || !ops->fs_seek_end ||
        !ops->fs_seek_set || !ops->fs_read || !ops->fs_close ||
        !ops->alloc_persist || !ops->free_persist) {
        return Z63_FONT_ERR_INVALID_ARG;
    }
    if (!path || path[0] == '\0') {
        path = Z63_FONT_DEFAULT_PATH;
    }

    if (z63_font_is_active(ops)) {
        return Z63_FONT_OK_ALREADY_ACTIVE;
    }

    /* Fast path: reuse an already-loaded, firmware-cached custom HIF block. */
    const struct z63_font_block_hdr *cached = find_cached_custom_hdr(ops);
    if (cached != NULL) {
        publish_font_tables(ops,
                            (uint64_t)(uintptr_t)cached->ram_sizes,
                            (uint64_t)(uintptr_t)cached->ram_ptrs);
        return Z63_FONT_OK_REUSED_CACHE;
    }

    /* Guard against Nikon's 24-entry cache table overwrite bug at 0x402f6b54. */
    if (read_cache_count(ops) >= Z63_FONT_CACHE_SAFE_LIMIT) {
        return Z63_FONT_ERR_CACHE_FULL;
    }

    int fd = ops->fs_open(ops->ctx, path);
    if (fd < 0) {
        return Z63_FONT_ERR_OPEN;
    }

    int64_t fsz_signed = ops->fs_seek_end(ops->ctx, fd);
    if (fsz_signed < (int64_t)Z63_FONT_HIF_MIN_BYTES ||
        fsz_signed > (int64_t)Z63_FONT_HIF_MAX_BYTES) {
        ops->fs_close(ops->ctx, fd);
        return Z63_FONT_ERR_SIZE;
    }
    uint32_t file_size = (uint32_t)fsz_signed;
    if (ops->fs_seek_set(ops->ctx, fd, 0u) < 0) {
        ops->fs_close(ops->ctx, fd);
        return Z63_FONT_ERR_READ;
    }

    uint32_t padded_hif = round_up_64(file_size);
    uint32_t payload_bytes = (uint32_t)sizeof(struct z63_font_block_hdr) + padded_hif;
    void *raw = ops->alloc_persist(ops->ctx, payload_bytes + 64u);
    if (!raw) {
        ops->fs_close(ops->ctx, fd);
        return Z63_FONT_ERR_ALLOC;
    }

    uintptr_t aligned_addr = ((uintptr_t)raw + 63u) & ~(uintptr_t)63u;
    struct z63_font_block_hdr *blk = (struct z63_font_block_hdr *)aligned_addr;
    uint8_t *hif_buf = (uint8_t *)(blk + 1);
    zero_bytes(blk, (uint32_t)sizeof(*blk));
    blk->raw_alloc = raw;

    /* Optional DMA bounce buffer: fs_read lands here, never in the persistent block. */
    void *dma_raw = NULL;
    uint8_t *dma_buf = NULL;
    if (ops->alloc_dma_tmp && ops->free_dma_tmp) {
        dma_raw = ops->alloc_dma_tmp(ops->ctx, Z63_FONT_READ_CHUNK + 64u);
        if (!dma_raw) {
            ops->fs_close(ops->ctx, fd);
            ops->free_persist(ops->ctx, raw);
            return Z63_FONT_ERR_ALLOC;
        }
        dma_buf = (uint8_t *)(((uintptr_t)dma_raw + 63u) & ~(uintptr_t)63u);
    }

    /* Chunked DMA-safe read: invalidate once per disjoint chunk before & after loop. */
    uint32_t done_total = 0u;
    while (done_total < file_size) {
        uint32_t chunk = file_size - done_total;
        if (chunk > Z63_FONT_READ_CHUNK) {
            chunk = Z63_FONT_READ_CHUNK;
        }
        uint32_t inv_len = round_up_64(chunk);
        uint8_t *dst = dma_buf ? dma_buf : hif_buf + done_total;
        if (ops->dcache_inv_pre) {
            ops->dcache_inv_pre(dst, inv_len);
        }
        uint32_t chunk_got = 0u;
        while (chunk_got < chunk) {
            int n = ops->fs_read(ops->ctx, fd, dst + chunk_got, chunk - chunk_got);
            if (n <= 0 || (uint32_t)n > chunk - chunk_got) {
                ops->fs_close(ops->ctx, fd);
                if (dma_raw) {
                    ops->free_dma_tmp(ops->ctx, dma_raw);
                }
                ops->free_persist(ops->ctx, raw);
                return Z63_FONT_ERR_READ;
            }
            chunk_got += (uint32_t)n;
        }
        if (ops->dcache_inv_post) {
            ops->dcache_inv_post(dst, inv_len);
        }
        if (dma_buf) {
            for (uint32_t k = 0u; k < chunk; k++) {
                hif_buf[done_total + k] = dma_buf[k];
            }
        }
        done_total += chunk;
    }
    ops->fs_close(ops->ctx, fd);
    if (dma_raw) {
        ops->free_dma_tmp(ops->ctx, dma_raw);
    }

    if (padded_hif > file_size) {
        zero_bytes(hif_buf + file_size, padded_hif - file_size);
    }

    if (z63_font_validate_hif(hif_buf, file_size) != Z63_FONT_OK) {
        ops->free_persist(ops->ctx, raw);
        return Z63_FONT_ERR_FORMAT;
    }

    uint64_t cur_ptrs_va = *ops->ptrs_slot;
    uint64_t cur_sizes_va = *ops->sizes_slot;
    const uint64_t *src_ptrs = (const uint64_t *)(uintptr_t)(
        cur_ptrs_va ? cur_ptrs_va : ops->stock_ptrs_va);
    const uint32_t *src_sizes = (const uint32_t *)(uintptr_t)(
        cur_sizes_va ? cur_sizes_va : ops->stock_sizes_va);

    for (uint32_t i = 0; i < Z63_FONT_TABLE_ENTRIES; i++) {
        blk->ram_ptrs[i] = src_ptrs[i];
        blk->ram_sizes[i] = src_sizes[i];
    }
    blk->ram_ptrs[Z63_FONT_FID_ZH_CN] = (uint64_t)(uintptr_t)hif_buf;
    blk->ram_sizes[Z63_FONT_FID_ZH_CN] = file_size;
    blk->magic = Z63_FONT_BLOCK_MAGIC;
    blk->hif_size = file_size;
    blk->stock_ptrs_va = ops->stock_ptrs_va;
    blk->stock_sizes_va = ops->stock_sizes_va;

    if (ops->dcache_clean) {
        ops->dcache_clean(blk, payload_bytes);
    }

    publish_font_tables(ops,
                        (uint64_t)(uintptr_t)blk->ram_sizes,
                        (uint64_t)(uintptr_t)blk->ram_ptrs);
    return Z63_FONT_OK;
}

int z63_font_restore_stock(const struct z63_font_ops *ops)
{
    if (!validate_ops_basic(ops)) {
        return Z63_FONT_ERR_INVALID_ARG;
    }

    uint64_t cur_ptrs_va = *ops->ptrs_slot;
    if (!cur_ptrs_va || cur_ptrs_va == ops->stock_ptrs_va) {
        return Z63_FONT_ERR_NOT_ACTIVE;
    }

    const struct z63_font_block_hdr *hdr =
        as_custom_hdr(cur_ptrs_va, ops->stock_ptrs_va);
    if (!hdr) {
        return Z63_FONT_ERR_CORRUPT;
    }

    uint64_t hif_ptr = hdr->ram_ptrs[Z63_FONT_FID_ZH_CN];
    void *raw_alloc = hdr->raw_alloc;

    publish_font_tables(ops, ops->stock_sizes_va, ops->stock_ptrs_va);

    if (raw_alloc && ops->free_persist && !cache_holds_font_ptr(ops, hif_ptr)) {
        ops->free_persist(ops->ctx, raw_alloc);
    }
    return Z63_FONT_OK;
}
