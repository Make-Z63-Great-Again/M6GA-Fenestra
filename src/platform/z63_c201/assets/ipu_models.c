#include "ipu_models.h"
#include "z63_fw_addrs.h"

static const uint32_t k_crc32_nibble[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

static const z63_ipu_spec_t k_ipu_specs[Z63_IPU_SLOT_COUNT] = {
    {
        Z63_IPU_SLOT_PEOPLE,
        700u,
        Z63_VA_PCNNP_700,
        0xF0u,
        0x13D9ECu,
        0xC571F75Au,
        0x6C6F51CDu,
        0u,
        0u,
        0u
    },
    {
        Z63_IPU_SLOT_ANIMAL,
        740u,
        Z63_VA_PCNNP_740,
        0xB0u,
        0x11C944u,
        0x2ECEB8FCu,
        0xEE2F6617u,
        0u,
        0u,
        0u
    },
    {
        Z63_IPU_SLOT_BIRD,
        744u,
        Z63_VA_PCNNP_744,
        0xB0u,
        0x178E2Eu,
        0xD6A044D5u,
        0x4BAEC45Au,
        0x1EDAC0E6u,
        0xEBFCC41Eu,
        0xB141D808u
    },
    {
        Z63_IPU_SLOT_VEHICLE,
        750u,
        Z63_VA_PCNNP_750,
        0xB0u,
        0x113E7Eu,
        0xBA00C504u,
        0x0EAAFA29u,
        0u,
        0u,
        0u
    },
    {
        Z63_IPU_SLOT_AIRPLANE,
        754u,
        Z63_VA_PCNNP_754,
        0xB0u,
        0x1781C6u,
        0xA00B1350u,
        0xDC47CABDu,
        0u,
        0u,
        0u
    }
};

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int bytes_equal(const uint8_t *a, const uint8_t *b, uint32_t len)
{
    for (uint32_t i = 0u; i < len; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static int pcnnp_hdr_matches(const uint8_t buf[Z63_IPU_PCNNP_MIN_BYTES],
                             const z63_ipu_spec_t *spec)
{
    if (buf[0] != 'P' || buf[1] != 'C' || buf[2] != 'N' ||
        buf[3] != 'N' || buf[4] != 'P' || buf[5] != 0u ||
        buf[6] != 0u  || buf[7] != 0u) {
        return 0;
    }
    if (rd_le32(buf + 0x18u) != spec->hoff)
        return 0;
    if (rd_le32(buf + 0x20u) != spec->plen)
        return 0;
    return 1;
}

static int va_range_ok(uint64_t base, uint64_t size, uint64_t lo, uint64_t hi)
{
    if (lo >= hi || base < lo || base > hi)
        return 0;
    if (size > hi - base)
        return 0;
    return 1;
}

static int lock_ipu(const z63_ipu_ops_t *ops)
{
    if (!ops->mtx_trylock)
        return 1;
    for (uint32_t i = 0u; i < Z63_IPU_LOCK_RETRIES; i++) {
        if (ops->mtx_trylock(ops->ctx))
            return 1;
        if (ops->sleep_ms)
            ops->sleep_ms(ops->ctx, Z63_IPU_LOCK_WAIT_MS);
    }
    return 0;
}

static void unlock_ipu(const z63_ipu_ops_t *ops, int locked)
{
    if (locked && ops->mtx_trylock && ops->mtx_unlock)
        ops->mtx_unlock(ops->ctx);
}

static void clean_payload_dcache(const z63_ipu_ops_t *ops,
                                 uint64_t dst_va, uint32_t len)
{
    if (!ops->dcache_clean || len == 0u)
        return;
    uint64_t start = dst_va & ~63ULL;
    uint64_t end = (dst_va + (uint64_t)len + 63ULL) & ~63ULL;
    if (end > start)
        ops->dcache_clean(ops->ctx, start, (uint32_t)(end - start));
}

static void *acquire_dma_buf(const z63_ipu_ops_t *ops,
                             uint8_t *stack_buf,
                             uint32_t stack_bytes,
                             void **out_raw,
                             uint32_t *out_cap)
{
    uintptr_t aligned;
    *out_raw = 0;
    if (ops->alloc_tmp && ops->free_tmp) {
        void *raw = ops->alloc_tmp(ops->ctx, Z63_IPU_DMA_BUF_BYTES + 64u);
        if (raw) {
            aligned = ((uintptr_t)raw + 63u) & ~(uintptr_t)63u;
            *out_raw = raw;
            *out_cap = Z63_IPU_DMA_BUF_BYTES;
            return (void *)aligned;
        }
    }
    aligned = ((uintptr_t)stack_buf + 63u) & ~(uintptr_t)63u;
    *out_cap = stack_bytes - 64u;
    return (void *)aligned;
}

static void release_dma_buf(const z63_ipu_ops_t *ops, void *raw)
{
    if (raw && ops->free_tmp)
        ops->free_tmp(ops->ctx, raw);
}

static int read_hdr_aligned(const z63_ipu_ops_t *ops, int fd,
                            uint8_t *dma_buf, uint8_t *hdr)
{
    uint32_t got = 0u;
    while (got < Z63_IPU_Z8M1_HDR_BYTES) {
        uint32_t need = Z63_IPU_Z8M1_HDR_BYTES - got;
        int n = ops->fs_read(ops->ctx, fd, dma_buf, need);
        if (n <= 0 || (uint32_t)n > need)
            return -1;
        for (uint32_t i = 0u; i < (uint32_t)n; i++)
            hdr[got + i] = dma_buf[i];
        got += (uint32_t)n;
    }
    return 0;
}

static void copy_rom_to_slot(const z63_ipu_ops_t *ops,
                             uint64_t stock_payload_va,
                             uint64_t dst_payload_va,
                             uint32_t plen,
                             uint8_t *buf,
                             uint32_t buf_cap)
{
    uint32_t done = 0u;
    while (done < plen) {
        uint32_t chunk = plen - done;
        if (chunk > buf_cap)
            chunk = buf_cap;
        ops->read_bytes(ops->ctx, stock_payload_va + done, buf, chunk);
        ops->write_bytes(ops->ctx, dst_payload_va + done, buf, chunk);
        done += chunk;
    }
    clean_payload_dcache(ops, dst_payload_va, plen);
}

uint32_t z63_ipu_crc32_update(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    uint32_t c;
    if (!buf || len == 0u)
        return crc;
    c = crc ^ 0xFFFFFFFFu;
    for (uint32_t i = 0u; i < len; i++) {
        c ^= (uint32_t)buf[i];
        c = (c >> 4) ^ k_crc32_nibble[c & 0x0Fu];
        c = (c >> 4) ^ k_crc32_nibble[c & 0x0Fu];
    }
    return c ^ 0xFFFFFFFFu;
}

const z63_ipu_spec_t *z63_ipu_get_spec(z63_ipu_slot_t slot)
{
    if ((int)slot < 0 || (int)slot >= (int)Z63_IPU_SLOT_COUNT)
        return 0;
    return &k_ipu_specs[(int)slot];
}

int z63_ipu_variant_valid(z63_ipu_slot_t slot, z63_ipu_variant_t variant)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    if (!spec)
        return 0;
    if (slot == Z63_IPU_SLOT_BIRD) {
        return variant == Z63_IPU_VARIANT_STOCK ||
               variant == Z63_IPU_VARIANT_BIRD_V2 ||
               variant == Z63_IPU_VARIANT_BIRD_V3 ||
               variant == Z63_IPU_VARIANT_BIRD_V3_CAL ||
               variant == Z63_IPU_VARIANT_BIRD_V4;
    }
    return variant == Z63_IPU_VARIANT_STOCK ||
           variant == Z63_IPU_VARIANT_OPT;
}

int z63_ipu_variant_meta(z63_ipu_slot_t slot, z63_ipu_variant_t variant,
                         uint32_t *out_version, uint32_t *out_payload_crc)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    uint32_t version = 0u;
    uint32_t crc = 0u;

    if (!spec || !z63_ipu_variant_valid(slot, variant) ||
        variant == Z63_IPU_VARIANT_STOCK)
        return Z63_IPU_ERR_INVALID;

    if (slot == Z63_IPU_SLOT_BIRD) {
        switch (variant) {
        case Z63_IPU_VARIANT_BIRD_V2:
            version = 2u;
            crc = spec->opt_crc32;
            break;
        case Z63_IPU_VARIANT_BIRD_V3:
            version = 3u;
            crc = spec->alt_crc32;
            break;
        case Z63_IPU_VARIANT_BIRD_V3_CAL:
            version = 3u;
            crc = spec->v3_cal_crc32;
            break;
        case Z63_IPU_VARIANT_BIRD_V4:
            version = 4u;
            crc = spec->v4_crc32;
            break;
        default:
            return Z63_IPU_ERR_INVALID;
        }
    } else {
        version = spec->model_id;
        crc = spec->opt_crc32;
    }

    if (!crc)
        return Z63_IPU_ERR_INVALID;
    if (out_version)
        *out_version = version;
    if (out_payload_crc)
        *out_payload_crc = crc;
    return Z63_IPU_OK;
}

const char *z63_ipu_variant_filename(z63_ipu_slot_t slot,
                                     z63_ipu_variant_t variant)
{
    if (!z63_ipu_variant_valid(slot, variant) ||
        variant == Z63_IPU_VARIANT_STOCK)
        return 0;
    if (slot == Z63_IPU_SLOT_BIRD) {
        switch (variant) {
        case Z63_IPU_VARIANT_BIRD_V2:
            return "PCNNP744_V2.BIN";
        case Z63_IPU_VARIANT_BIRD_V3:
            return "PCNNP744_V3.BIN";
        case Z63_IPU_VARIANT_BIRD_V3_CAL:
            return "PCNNP744_V3_CAL.BIN";
        case Z63_IPU_VARIANT_BIRD_V4:
            return "PCNNP744_V4.BIN";
        default:
            return 0;
        }
    }
    switch (slot) {
    case Z63_IPU_SLOT_PEOPLE:
        return "PCNNP700.BIN";
    case Z63_IPU_SLOT_ANIMAL:
        return "PCNNP740.BIN";
    case Z63_IPU_SLOT_VEHICLE:
        return "PCNNP750.BIN";
    case Z63_IPU_SLOT_AIRPLANE:
        return "PCNNP754.BIN";
    default:
        return 0;
    }
}

static int hdr_variant_known(const z63_ipu_spec_t *spec, uint32_t model_ver,
                             uint32_t payload_crc)
{
    if (spec->model_id == 744u) {
        return (model_ver == 2u && payload_crc == spec->opt_crc32) ||
               (model_ver == 3u &&
                (payload_crc == spec->alt_crc32 ||
                 payload_crc == spec->v3_cal_crc32)) ||
               (model_ver == 4u && payload_crc == spec->v4_crc32);
    }
    return model_ver == spec->model_id && payload_crc == spec->opt_crc32;
}

int z63_ipu_validate_z8m1_hdr(const uint8_t hdr[Z63_IPU_Z8M1_HDR_BYTES],
                              const z63_ipu_spec_t *spec,
                              z63_z8m1_hdr_t *out)
{
    z63_z8m1_hdr_t h;
    uint32_t calc_crc;

    if (!hdr || !spec)
        return Z63_IPU_ERR_INVALID;

    h.magic           = rd_le32(hdr + 0x00u);
    h.version         = rd_le32(hdr + 0x04u);
    h.arch_slot       = rd_le32(hdr + 0x08u);
    h.payload_len     = rd_le32(hdr + 0x10u);
    h.payload_crc32   = rd_le32(hdr + 0x14u);
    h.pcnnp_hoff      = rd_le32(hdr + 0x1Cu);
    h.model_id_or_ver = rd_le32(hdr + 0x20u);
    h.header_crc32    = rd_le32(hdr + 0x3Cu);

    if (h.magic != Z63_IPU_Z8M1_MAGIC || h.version != Z63_IPU_Z8M1_VERSION)
        return Z63_IPU_ERR_BAD_HDR;

    calc_crc = z63_ipu_crc32_update(0u, hdr, 0x3Cu);
    if (calc_crc != h.header_crc32)
        return Z63_IPU_ERR_BAD_HDR;

    if (h.payload_len != spec->plen || h.pcnnp_hoff != spec->hoff)
        return Z63_IPU_ERR_BAD_HDR;

    if (!hdr_variant_known(spec, h.model_id_or_ver, h.payload_crc32))
        return Z63_IPU_ERR_BAD_HDR;

    if (out) {
        out->magic           = h.magic;
        out->version         = h.version;
        out->arch_slot       = h.arch_slot;
        out->payload_len     = h.payload_len;
        out->payload_crc32   = h.payload_crc32;
        out->pcnnp_hoff      = h.pcnnp_hoff;
        out->model_id_or_ver = h.model_id_or_ver;
        out->header_crc32    = h.header_crc32;
    }
    return Z63_IPU_OK;
}

int z63_ipu_resolve_slot(const z63_ipu_ops_t *ops,
                         z63_ipu_slot_t slot,
                         uint64_t *out_slot_va)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    uint32_t load_cnt, pcnnp_off, entry_cnt, layout_end;
    uint64_t pool_base, desc, entry_tbl, pool_end;
    uint8_t rom_hdr[Z63_IPU_PCNNP_MIN_BYTES];
    uint8_t ram_hdr[Z63_IPU_PCNNP_MIN_BYTES];

    if (!spec || !ops || !ops->read_u64 || !ops->read_u32 || !ops->read_bytes)
        return Z63_IPU_ERR_INVALID;
    if (ops->pool_bytes < 0xA0u || ops->pool_lo >= ops->pool_hi)
        return Z63_IPU_ERR_INVALID;

    load_cnt = ops->read_u32(ops->ctx, ops->load_cnt_va);
    if (load_cnt < Z63_IPU_MIN_LOAD_COUNT)
        return Z63_IPU_ERR_NOT_READY;

    pool_base = ops->read_u64(ops->ctx, ops->pool_base_ptr_va);
    if ((pool_base & 0xFFFULL) != 0ULL ||
        !va_range_ok(pool_base, (uint64_t)ops->pool_bytes, ops->pool_lo, ops->pool_hi)) {
        return Z63_IPU_ERR_POOL_RANGE;
    }
    pool_end = pool_base + (uint64_t)ops->pool_bytes;

    desc = ops->read_u64(ops->ctx, ops->desc_ptr_va);
    if (!va_range_ok(desc, 0xA0ULL, pool_base, pool_end))
        return Z63_IPU_ERR_DESC_RANGE;

    entry_tbl = ops->read_u64(ops->ctx, desc + 0x78ULL);
    pcnnp_off = ops->read_u32(ops->ctx, desc + 0x80ULL);
    entry_cnt = ops->read_u32(ops->ctx, desc + 0x88ULL);
    layout_end = ops->read_u32(ops->ctx, desc + 0x98ULL);

    if (entry_cnt < Z63_IPU_MIN_ENTRIES || entry_cnt > Z63_IPU_MAX_ENTRIES)
        return Z63_IPU_ERR_ENTRY_COUNT;
    if (pcnnp_off >= ops->pool_bytes)
        return Z63_IPU_ERR_PCNNP_OFF;
    if (layout_end < pcnnp_off || layout_end > ops->pool_bytes)
        return Z63_IPU_ERR_SLOT_RANGE;
    if (!va_range_ok(entry_tbl, (uint64_t)entry_cnt * 16ULL, pool_base, pool_end))
        return Z63_IPU_ERR_ENTRY_TABLE;

    ops->read_bytes(ops->ctx, spec->stock_va, rom_hdr, sizeof(rom_hdr));
    if (!pcnnp_hdr_matches(rom_hdr, spec))
        return Z63_IPU_ERR_ROM_HDR;

    for (uint32_t i = 0u; i < entry_cnt; i++) {
        uint64_t ent = entry_tbl + (uint64_t)i * 16ULL;
        uint32_t mid = ops->read_u32(ops->ctx, ent + 0x00ULL);
        uint32_t sub = ops->read_u32(ops->ctx, ent + 0x04ULL);
        if (mid == spec->model_id && sub == 0u) {
            uint32_t rel = ops->read_u32(ops->ctx, ent + 0x08ULL);
            uint32_t span = ops->read_u32(ops->ctx, ent + 0x0CULL);
            uint64_t pcnnp_base = pool_base + (uint64_t)pcnnp_off;
            uint64_t slot_va;

            if (rel > pool_end - pcnnp_base)
                return Z63_IPU_ERR_SLOT_RANGE;
            slot_va = pcnnp_base + (uint64_t)rel;
            if ((slot_va & 3ULL) != 0ULL)
                return Z63_IPU_ERR_SLOT_RANGE;
            if ((uint64_t)spec->hoff + (uint64_t)spec->plen > (uint64_t)span)
                return Z63_IPU_ERR_SLOT_RANGE;
            if (!va_range_ok(slot_va, (uint64_t)span, pcnnp_base,
                             pool_base + (uint64_t)layout_end))
                return Z63_IPU_ERR_SLOT_RANGE;

            ops->read_bytes(ops->ctx, slot_va, ram_hdr, sizeof(ram_hdr));
            if (!pcnnp_hdr_matches(ram_hdr, spec))
                return Z63_IPU_ERR_SLOT_HDR;

            if (out_slot_va)
                *out_slot_va = slot_va;
            return Z63_IPU_OK;
        }
    }
    return Z63_IPU_ERR_ENTRY_MISS;
}

int z63_ipu_detect_slot(const z63_ipu_ops_t *ops,
                        z63_ipu_slot_t slot,
                        uint32_t *out_crc)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    uint64_t slot_va = 0ULL;
    uint64_t payload_va;
    uint8_t stack_buf[512u + 64u];
    void *raw_tmp = 0;
    uint8_t *buf;
    uint32_t buf_cap = 0u;
    uint32_t done = 0u;
    uint32_t crc = 0u;
    int rc;

    if (!spec || !ops)
        return Z63_IPU_STATE_ERR;

    rc = z63_ipu_resolve_slot(ops, slot, &slot_va);
    if (rc != Z63_IPU_OK)
        return Z63_IPU_STATE_ERR;

    buf = (uint8_t *)acquire_dma_buf(ops, stack_buf, (uint32_t)sizeof(stack_buf),
                                     &raw_tmp, &buf_cap);
    payload_va = slot_va + (uint64_t)spec->hoff;
    while (done < spec->plen) {
        uint32_t chunk = spec->plen - done;
        if (chunk > buf_cap)
            chunk = buf_cap;
        ops->read_bytes(ops->ctx, payload_va + done, buf, chunk);
        crc = z63_ipu_crc32_update(crc, buf, chunk);
        done += chunk;
    }
    release_dma_buf(ops, raw_tmp);

    if (out_crc)
        *out_crc = crc;

    if (crc == spec->stock_crc32)
        return Z63_IPU_STATE_STOCK;
    if (slot == Z63_IPU_SLOT_BIRD) {
        if (crc == spec->opt_crc32)
            return Z63_IPU_STATE_BIRD_V2;
        if (crc == spec->alt_crc32)
            return Z63_IPU_STATE_BIRD_V3;
        if (crc == spec->v3_cal_crc32)
            return Z63_IPU_STATE_BIRD_V3_CAL;
        if (crc == spec->v4_crc32)
            return Z63_IPU_STATE_BIRD_V4;
        return Z63_IPU_STATE_CUSTOM;
    }
    if (crc == spec->opt_crc32)
        return Z63_IPU_STATE_OPT;
    return Z63_IPU_STATE_CUSTOM;
}

static int apply_file_checked(const z63_ipu_ops_t *ops,
                              z63_ipu_slot_t slot,
                              const char *path,
                              int variant_check,
                              uint32_t expected_version,
                              uint32_t expected_crc)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    uint64_t slot_va = 0ULL;
    uint64_t dst_payload_va, stock_payload_va;
    uint8_t hdr[Z63_IPU_Z8M1_HDR_BYTES];
    uint8_t stack_buf[512u + 64u];
    uint8_t stock_cmd[Z63_IPU_CMD_HEAD_BYTES];
    uint8_t file_cmd[Z63_IPU_CMD_HEAD_BYTES];
    z63_z8m1_hdr_t z8h;
    void *raw_tmp = 0;
    uint8_t *buf;
    uint32_t buf_cap = 0u;
    uint32_t done = 0u;
    uint32_t crc = 0u;
    int fd = -1;
    int locked = 0;
    int rc;

    if (!spec || !ops || !path || !path[0] || !ops->write_bytes ||
        !ops->fs_open || !ops->fs_seek_set || !ops->fs_read || !ops->fs_close) {
        return Z63_IPU_ERR_INVALID;
    }

    rc = z63_ipu_resolve_slot(ops, slot, &slot_va);
    if (rc != Z63_IPU_OK)
        return rc;

    fd = ops->fs_open(ops->ctx, path);
    if (fd < 0)
        return Z63_IPU_ERR_IO;

    buf = (uint8_t *)acquire_dma_buf(ops, stack_buf, (uint32_t)sizeof(stack_buf),
                                     &raw_tmp, &buf_cap);

    /* Pass 1: header, command-stream prefix, exact EOF length, and payload CRC32. */
    if (read_hdr_aligned(ops, fd, buf, hdr) != 0) {
        rc = Z63_IPU_ERR_BAD_HDR;
        goto out_close;
    }

    rc = z63_ipu_validate_z8m1_hdr(hdr, spec, &z8h);
    if (rc != Z63_IPU_OK)
        goto out_close;
    if (variant_check) {
        if (z8h.model_id_or_ver != expected_version) {
            rc = Z63_IPU_ERR_BAD_HDR;
            goto out_close;
        }
        if (z8h.payload_crc32 != expected_crc) {
            rc = Z63_IPU_ERR_BAD_CRC;
            goto out_close;
        }
    }

    stock_payload_va = spec->stock_va + (uint64_t)spec->hoff;
    dst_payload_va = slot_va + (uint64_t)spec->hoff;
    ops->read_bytes(ops->ctx, stock_payload_va, stock_cmd, sizeof(stock_cmd));

    while (done < spec->plen) {
        uint32_t want = spec->plen - done;
        if (want > buf_cap)
            want = buf_cap;
        int n = ops->fs_read(ops->ctx, fd, buf, want);
        if (n <= 0 || (uint32_t)n > want) {
            rc = Z63_IPU_ERR_SHORT_READ;
            goto out_close;
        }
        uint32_t got = (uint32_t)n;
        if (done < Z63_IPU_CMD_HEAD_BYTES) {
            uint32_t head_avail = Z63_IPU_CMD_HEAD_BYTES - done;
            uint32_t take = (got < head_avail) ? got : head_avail;
            for (uint32_t i = 0u; i < take; i++)
                file_cmd[done + i] = buf[i];
            if (done + take == Z63_IPU_CMD_HEAD_BYTES &&
                !bytes_equal(file_cmd, stock_cmd, Z63_IPU_CMD_HEAD_BYTES)) {
                rc = Z63_IPU_ERR_CMD_MISMATCH;
                goto out_close;
            }
        }
        crc = z63_ipu_crc32_update(crc, buf, got);
        done += got;
    }

    /* Reject trailing bytes after the declared payload_len. */
    {
        int extra = ops->fs_read(ops->ctx, fd, buf, 16u);
        if (extra < 0) {
            rc = Z63_IPU_ERR_IO;
            goto out_close;
        }
        if (extra > 0) {
            rc = Z63_IPU_ERR_BAD_HDR;
            goto out_close;
        }
    }

    if (crc != z8h.payload_crc32) {
        rc = Z63_IPU_ERR_BAD_CRC;
        goto out_close;
    }

    /* Pass 2: rewind, lock MTX_IPUSVC, stream payload into DRAM pool, flush D-cache. */
    if (ops->fs_seek_set(ops->ctx, fd, Z63_IPU_Z8M1_HDR_BYTES) != 0) {
        rc = Z63_IPU_ERR_IO;
        goto out_close;
    }

    locked = lock_ipu(ops);
    if (!locked) {
        rc = Z63_IPU_ERR_BUSY;
        goto out_close;
    }

    done = 0u;
    while (done < spec->plen) {
        uint32_t want = spec->plen - done;
        int n;
        if (want > buf_cap)
            want = buf_cap;
        n = ops->fs_read(ops->ctx, fd, buf, want);
        if (n <= 0 || (uint32_t)n > want) {
            copy_rom_to_slot(ops, stock_payload_va, dst_payload_va,
                             spec->plen, buf, buf_cap);
            rc = Z63_IPU_ERR_SHORT_READ;
            goto out_unlock;
        }
        ops->write_bytes(ops->ctx, dst_payload_va + done, buf, (uint32_t)n);
        done += (uint32_t)n;
    }

    clean_payload_dcache(ops, dst_payload_va, spec->plen);
    rc = Z63_IPU_OK;

out_unlock:
    unlock_ipu(ops, locked);
out_close:
    release_dma_buf(ops, raw_tmp);
    ops->fs_close(ops->ctx, fd);
    return rc;
}

int z63_ipu_apply_file(const z63_ipu_ops_t *ops,
                       z63_ipu_slot_t slot,
                       const char *path)
{
    return apply_file_checked(ops, slot, path, 0, 0u, 0u);
}

int z63_ipu_apply_variant_file(const z63_ipu_ops_t *ops,
                               z63_ipu_slot_t slot,
                               z63_ipu_variant_t variant,
                               const char *path)
{
    uint32_t version = 0u;
    uint32_t crc = 0u;
    int rc = z63_ipu_variant_meta(slot, variant, &version, &crc);
    if (rc != Z63_IPU_OK)
        return rc;
    return apply_file_checked(ops, slot, path, 1, version, crc);
}

int z63_ipu_restore_stock(const z63_ipu_ops_t *ops, z63_ipu_slot_t slot)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    uint64_t slot_va = 0ULL;
    uint8_t stack_buf[512u + 64u];
    void *raw_tmp = 0;
    uint8_t *buf;
    uint32_t buf_cap = 0u;
    int locked;
    int rc;

    if (!spec || !ops || !ops->write_bytes)
        return Z63_IPU_ERR_INVALID;

    rc = z63_ipu_resolve_slot(ops, slot, &slot_va);
    if (rc != Z63_IPU_OK)
        return rc;

    locked = lock_ipu(ops);
    if (!locked)
        return Z63_IPU_ERR_BUSY;

    buf = (uint8_t *)acquire_dma_buf(ops, stack_buf, (uint32_t)sizeof(stack_buf),
                                     &raw_tmp, &buf_cap);
    copy_rom_to_slot(ops,
                     spec->stock_va + (uint64_t)spec->hoff,
                     slot_va + (uint64_t)spec->hoff,
                     spec->plen,
                     buf,
                     buf_cap);
    release_dma_buf(ops, raw_tmp);
    unlock_ipu(ops, locked);
    return Z63_IPU_OK;
}

int z63_ipu_restore_all_stock(const z63_ipu_ops_t *ops)
{
    int first_err = Z63_IPU_OK;
    int restored = 0;

    if (!ops)
        return Z63_IPU_ERR_INVALID;

    for (int s = 0; s < (int)Z63_IPU_SLOT_COUNT; s++) {
        z63_ipu_slot_t slot = (z63_ipu_slot_t)s;
        int st = z63_ipu_detect_slot(ops, slot, 0);
        if (st == Z63_IPU_STATE_ERR || st == Z63_IPU_STATE_STOCK)
            continue;
        int rc = z63_ipu_restore_stock(ops, slot);
        if (rc < 0) {
            if (first_err == Z63_IPU_OK)
                first_err = rc;
        } else {
            restored++;
        }
    }
    return (first_err < 0) ? first_err : restored;
}
