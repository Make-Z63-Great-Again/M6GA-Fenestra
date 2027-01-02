/* camera.ai.model v1 PIE-safe FxZ63ModuleService for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_ai.c.
 * Raw firmware hex addresses live solely in ai_model_addrs.h (R-ARCH-11). */
#include "services.h"
#include "firmware.h"
#include "ai_model_addrs.h"
#include "port_ai_model.h"
#include "fenestra_memory.h"
#include "fenestra_card_payload.h"
#include <stdatomic.h>

extern int fx_z63_app_ready(void);

static _Atomic uint32_t s_ai_lock, s_ai_revision, s_ai_subject;
static _Atomic uint32_t s_ai_variants[FX_Z63_AI_SLOT_COUNT];
static _Atomic uint32_t s_ai_active_mask, s_ai_last_result, s_ai_last_detail, s_ai_stop_pending;
static uint32_t s_ai_applied_valid;
static FxZ63AiSpec s_ai_applied_specs[FX_Z63_AI_SLOT_COUNT];

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int pcnnp_ok(const uint8_t b[Z63_IPU_PCNNP_MIN_BYTES], const FxZ63AiSpec *s) {
    return b[0] == 'P' && b[1] == 'C' && b[2] == 'N' && b[3] == 'N' && b[4] == 'P' &&
           b[5] == 0u && b[6] == 0u && b[7] == 0u &&
           rd_le32(b + 0x18u) == s->hoff && rd_le32(b + 0x20u) == s->plen;
}

static int va_ok(uint64_t base, uint64_t sz, uint64_t lo, uint64_t hi) {
    return lo < hi && base >= lo && base <= hi && sz <= hi - base;
}

static int variant_ok(uint32_t slot, uint32_t v) {
    if (slot >= FX_Z63_AI_SLOT_COUNT || v >= FX_Z63_AI_VARIANT_COUNT) return 0;
    if (slot == FX_Z63_AI_SLOT_BIRD)
        return v == FX_Z63_AI_VARIANT_STOCK || (v >= FX_Z63_AI_VARIANT_BIRD_V2 && v <= FX_Z63_AI_VARIANT_BIRD_V4);
    return v == FX_Z63_AI_VARIANT_STOCK || v == FX_Z63_AI_VARIANT_OPT;
}

static int stock_allowed(const FxZ63AiSpec *s) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    static const struct { uint32_t id; uint64_t va; } k_st[FX_Z63_AI_SLOT_COUNT] = {
        {700u, Z63_AI_PCNNP_700}, {740u, Z63_AI_PCNNP_740}, {744u, Z63_AI_PCNNP_744},
        {750u, Z63_AI_PCNNP_750}, {754u, Z63_AI_PCNNP_754},
    };
    return s->slot < FX_Z63_AI_SLOT_COUNT && s->model_id == k_st[s->slot].id && s->stock_va == k_st[s->slot].va;
#else
    (void)s; return 1;
#endif
}

static int spec_ok(const FxZ63AiSpec *s) {
    return s && !s->reserved && s->slot < FX_Z63_AI_SLOT_COUNT && s->model_id && s->stock_va &&
           s->hoff >= Z63_IPU_PCNNP_MIN_BYTES && s->plen >= Z63_IPU_CMD_HEAD_BYTES &&
           s->hoff <= Z63_AI_SLOT_MAX_BYTES &&
           s->plen <= Z63_AI_SLOT_MAX_BYTES - s->hoff && stock_allowed(s);
}

static int path_ok(const char p[64]) {
    static const char pfx[] = Z63_AI_MODEL_DIR;
    const uint32_t pl = (uint32_t)(sizeof(pfx) - 1u);
    if ((p[0] != 'A' && p[0] != 'B') || memcmp(p + 1, pfx + 1, pl - 1u)) return 0;
    uint32_t n = pl;
    while (n < 64u && p[n] != '.') {
        const char c = p[n];
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '_') return 0;
        ++n;
    }
    return n > pl && n + 5u <= 64u && !memcmp(p + n, ".BIN", 5u);
}

static int lock_ipu(const FxZ63AiOps *o) {
    if (!o->mtx_trylock) return 1;
    for (uint32_t i = 0u; i < Z63_IPU_LOCK_RETRIES; ++i) {
        if (o->mtx_trylock(o->ctx)) return 1;
        if (o->sleep_ms) o->sleep_ms(o->ctx, Z63_IPU_LOCK_WAIT_MS);
    }
    return 0;
}

static void unlock_ipu(const FxZ63AiOps *o, int locked) {
    if (locked && o->mtx_trylock && o->mtx_unlock) o->mtx_unlock(o->ctx);
}

static void clean_range(const FxZ63AiOps *o, uint64_t va, uint32_t len) {
    if (!o->dcache_clean || !len) return;
    uint64_t a = va & ~UINT64_C(63), e = (va + (uint64_t)len + UINT64_C(63)) & ~UINT64_C(63);
    if (e > a) o->dcache_clean(o->ctx, a, (uint32_t)(e - a));
}

static uint8_t *dma_acquire(const FxZ63AiOps *o, uint8_t *stk, uint32_t ssz, void **raw, uint32_t *cap) {
    *raw = 0;
    if (o->alloc_tmp && o->free_tmp) {
        void *p = o->alloc_tmp(o->ctx, Z63_IPU_DMA_BUF_BYTES + 64u);
        if (p) { *raw = p; *cap = Z63_IPU_DMA_BUF_BYTES; return (uint8_t *)(((uintptr_t)p + 63u) & ~(uintptr_t)63u); }
    }
    *cap = ssz - 64u;
    return (uint8_t *)(((uintptr_t)stk + 63u) & ~(uintptr_t)63u);
}

static void dma_release(const FxZ63AiOps *o, void *raw) {
    if (raw && o->free_tmp) o->free_tmp(o->ctx, raw);
}

static int read_exact(const FxZ63AiOps *o, int fd, uint8_t *buf, uint32_t cap, uint8_t *out, uint32_t tot) {
    for (uint32_t got = 0u; got < tot; ) {
        uint32_t need = (tot - got) < cap ? (tot - got) : cap;
        int n = o->fs_read(o->ctx, fd, buf, need);
        if (n <= 0 || (uint32_t)n > need) return -1;
        if (out) memcpy(out + got, buf, (uint32_t)n);
        got += (uint32_t)n;
    }
    return 0;
}

static void copy_rom(const FxZ63AiOps *o, uint64_t src, uint64_t dst, uint32_t plen, uint8_t *buf, uint32_t cap) {
    for (uint32_t done = 0u; done < plen; ) {
        uint32_t ch = (plen - done) < cap ? (plen - done) : cap;
        o->read_bytes(o->ctx, src + done, buf, ch);
        o->write_bytes(o->ctx, dst + done, buf, ch);
        done += ch;
    }
    clean_range(o, dst, plen);
}

static int resolve_slot(const FxZ63AiOps *o, const FxZ63AiSpec *s, uint64_t *out_va) {
    uint8_t rh[Z63_IPU_PCNNP_MIN_BYTES], mh[Z63_IPU_PCNNP_MIN_BYTES];
    if (!o || !o->read_u64 || !o->read_u32 || !o->read_bytes || o->pool_bytes < 0xA0u || o->pool_lo >= o->pool_hi)
        return Z63_IPU_ERR_INVALID;
    if (!fw_view(o->load_cnt_va, 4u) || !fw_view(o->pool_base_ptr_va, 8u) || !fw_view(o->desc_ptr_va, 8u))
        return Z63_IPU_ERR_NOT_READY;
    if (o->read_u32(o->ctx, o->load_cnt_va) < Z63_IPU_MIN_LOAD_COUNT) return Z63_IPU_ERR_NOT_READY;
    uint64_t pool = o->read_u64(o->ctx, o->pool_base_ptr_va);
    if ((pool & 0xFFFULL) || !va_ok(pool, o->pool_bytes, o->pool_lo, o->pool_hi)) return Z63_IPU_ERR_POOL_RANGE;
    uint64_t pool_end = pool + o->pool_bytes, desc = o->read_u64(o->ctx, o->desc_ptr_va);
    if (!va_ok(desc, 0xA0ULL, pool, pool_end) || !fw_view(desc, 0xA0u)) return Z63_IPU_ERR_DESC_RANGE;
    uint64_t tbl = o->read_u64(o->ctx, desc + 0x78ULL);
    uint32_t poff = o->read_u32(o->ctx, desc + 0x80ULL), ecnt = o->read_u32(o->ctx, desc + 0x88ULL);
    uint32_t lend = o->read_u32(o->ctx, desc + 0x98ULL);
    if (ecnt < Z63_IPU_MIN_ENTRIES || ecnt > Z63_IPU_MAX_ENTRIES) return Z63_IPU_ERR_ENTRY_COUNT;
    if (poff >= o->pool_bytes) return Z63_IPU_ERR_PCNNP_OFF;
    if (lend < poff || lend > o->pool_bytes) return Z63_IPU_ERR_SLOT_RANGE;
    if (!va_ok(tbl, (uint64_t)ecnt * 16ULL, pool, pool_end) || !fw_view(tbl, (uint64_t)ecnt * 16u))
        return Z63_IPU_ERR_ENTRY_TABLE;
    if (!fw_view(s->stock_va, sizeof(rh))) return Z63_IPU_ERR_ROM_HDR;
    o->read_bytes(o->ctx, s->stock_va, rh, (uint32_t)sizeof(rh));
    if (!pcnnp_ok(rh, s)) return Z63_IPU_ERR_ROM_HDR;
    for (uint32_t i = 0u; i < ecnt; ++i) {
        uint64_t e = tbl + (uint64_t)i * 16ULL;
        if (o->read_u32(o->ctx, e) != s->model_id || o->read_u32(o->ctx, e + 4ULL) != 0u) continue;
        uint32_t rel = o->read_u32(o->ctx, e + 8ULL), span = o->read_u32(o->ctx, e + 12ULL);
        uint64_t base = pool + poff;
        if (rel > pool_end - base) return Z63_IPU_ERR_SLOT_RANGE;
        uint64_t sva = base + rel;
        if ((sva & 3ULL) || (uint64_t)s->hoff + s->plen > span ||
            !va_ok(sva, span, base, pool + lend) || !fw_view(sva, sizeof(mh))) return Z63_IPU_ERR_SLOT_RANGE;
        o->read_bytes(o->ctx, sva, mh, (uint32_t)sizeof(mh));
        if (!pcnnp_ok(mh, s)) return Z63_IPU_ERR_SLOT_HDR;
        if (out_va) *out_va = sva;
        return Z63_IPU_OK;
    }
    return Z63_IPU_ERR_ENTRY_MISS;
}

static uint32_t model_crc(const FxZ63AiOps *o, uint64_t src, uint32_t bytes, uint8_t *buf, uint32_t cap) {
    uint32_t crc = 0u;
    for (uint32_t done = 0u; done < bytes; ) {
        uint32_t ch = (bytes - done) < cap ? (bytes - done) : cap;
        o->read_bytes(o->ctx, src + done, buf, ch);
        crc = ~fx_card_payload_crc32_step(~crc, buf, ch);
        done += ch;
    }
    return crc;
}

static int detect_slot(const FxZ63AiOps *o, const FxZ63AiSpec *s, uint32_t *out_crc) {
    uint64_t sva = 0u; uint8_t stk[576] __attribute__((aligned(64)));
    void *raw = 0; uint32_t cap = 0u;
    if (resolve_slot(o, s, &sva) != Z63_IPU_OK || !fw_view(sva + s->hoff, s->plen)) return Z63_IPU_STATE_ERR;
    uint8_t *buf = dma_acquire(o, stk, (uint32_t)sizeof(stk), &raw, &cap);
    const uint32_t crc = model_crc(o, sva + s->hoff, s->plen, buf, cap);
    dma_release(o, raw);
    if (out_crc) *out_crc = crc;
    return crc == s->stock_crc ? Z63_IPU_STATE_STOCK : Z63_IPU_STATE_CUSTOM;
}

static int verify_z8m1(const FxZ63AiOps *o, int fd, const FxZ63AiSpec *s, uint64_t stock,
                       uint32_t ver, uint32_t exp_crc, uint8_t *buf, uint32_t cap,
                       uint8_t *staged) {
    uint8_t hdr[Z63_IPU_Z8M1_HDR_BYTES], scmd[Z63_IPU_CMD_HEAD_BYTES], fcmd[Z63_IPU_CMD_HEAD_BYTES];
    if (read_exact(o, fd, buf, cap, hdr, Z63_IPU_Z8M1_HDR_BYTES) != 0) return Z63_IPU_ERR_BAD_HDR;
    if (rd_le32(hdr) != Z63_IPU_Z8M1_MAGIC || rd_le32(hdr + 4u) != Z63_IPU_Z8M1_VERSION ||
        ~fx_card_payload_crc32_step(~0u, hdr, 0x3Cu) != rd_le32(hdr + 0x3Cu) || rd_le32(hdr + 0x10u) != s->plen ||
        rd_le32(hdr + 0x1Cu) != s->hoff || rd_le32(hdr + 0x20u) != ver || rd_le32(hdr + 0x14u) != exp_crc)
        return Z63_IPU_ERR_BAD_HDR;
    o->read_bytes(o->ctx, stock, scmd, (uint32_t)sizeof(scmd));
    uint32_t crc = 0u;
    for (uint32_t done = 0u; done < s->plen; ) {
        uint32_t want = (s->plen - done) < cap ? (s->plen - done) : cap;
        int n = o->fs_read(o->ctx, fd, buf, want);
        if (n <= 0 || (uint32_t)n > want) return Z63_IPU_ERR_SHORT_READ;
        uint32_t got = (uint32_t)n;
        if (staged) memcpy(staged + done, buf, got);
        if (done < Z63_IPU_CMD_HEAD_BYTES) {
            uint32_t av = Z63_IPU_CMD_HEAD_BYTES - done, tk = got < av ? got : av;
            memcpy(fcmd + done, buf, tk);
            if (done + tk == Z63_IPU_CMD_HEAD_BYTES && memcmp(fcmd, scmd, Z63_IPU_CMD_HEAD_BYTES) != 0)
                return Z63_IPU_ERR_CMD_MISMATCH;
        }
        crc = ~fx_card_payload_crc32_step(~crc, buf, got);
        done += got;
    }
    int extra = o->fs_read(o->ctx, fd, buf, 16u);
    if (extra < 0) return Z63_IPU_ERR_IO;
    if (extra > 0) return Z63_IPU_ERR_BAD_HDR;
    return crc == exp_crc ? Z63_IPU_OK : Z63_IPU_ERR_BAD_CRC;
}

static int seek_or_reopen(const FxZ63AiOps *o, int *fd, const char *path, uint8_t *buf, uint32_t cap, uint32_t off) {
    if (o->fs_seek_set && o->fs_seek_set(o->ctx, *fd, off) == 0) return 0;
    o->fs_close(o->ctx, *fd);
    int fd2 = o->fs_open(o->ctx, path);
    if (fd2 < 0) { *fd = -1; return -1; }
    *fd = fd2;
    return read_exact(o, fd2, buf, cap, 0, off);
}

static void clear_slot(uint32_t slot) {
    uint32_t bit = UINT32_C(1) << slot;
    s_ai_applied_valid &= ~bit;
    atomic_store_explicit(&s_ai_variants[slot], FX_Z63_AI_VARIANT_STOCK, memory_order_release);
    atomic_fetch_and_explicit(&s_ai_active_mask, ~bit, memory_order_acq_rel);
}

static int apply_exec(const FxZ63AiOps *o, const FxZ63AiSpec *s, const char *path, uint32_t ver, uint32_t crc) {
    uint64_t sva = 0u; uint8_t stk[576] __attribute__((aligned(64)));
    void *raw = 0, *stage_raw = 0; uint32_t cap = 0u; uint8_t *staged = 0;
    if (!o || !o->fs_open || !o->fs_read || !o->fs_close || !o->write_bytes) return Z63_IPU_ERR_INVALID;
    int rc = resolve_slot(o, s, &sva);
    if (rc != Z63_IPU_OK) return rc;
    uint64_t stock = s->stock_va + s->hoff, dst = sva + s->hoff;
    if (!fw_view(stock, s->plen) || !fw_writable(dst, s->plen)) return Z63_IPU_ERR_SLOT_RANGE;
    int fd = o->fs_open(o->ctx, path);
    if (fd < 0) return Z63_IPU_ERR_IO;
    uint8_t *buf = dma_acquire(o, stk, (uint32_t)sizeof(stk), &raw, &cap);
    if (o->alloc_tmp && o->free_tmp) {
        stage_raw = o->alloc_tmp(o->ctx, s->plen + 64u);
        if (stage_raw)
            staged = (uint8_t *)(((uintptr_t)stage_raw + 63u) & ~(uintptr_t)63u);
    }
    rc = verify_z8m1(o, fd, s, stock, ver, crc, buf, cap, staged);
    if (rc != Z63_IPU_OK) goto close;
    if (model_crc(o, stock, s->plen, buf, cap) != s->stock_crc) { rc = Z63_IPU_ERR_ROM_HDR; goto close; }
    if (staged) {
        /* All card I/O and CRC verification finished outside lock_ipu(). */
        o->fs_close(o->ctx, fd);
        fd = -1;
        int locked = lock_ipu(o);
        if (!locked) { rc = Z63_IPU_ERR_BUSY; goto close; }
        o->write_bytes(o->ctx, dst, staged, s->plen);
        clean_range(o, dst, s->plen);
        unlock_ipu(o, locked);
        goto close;
    }
    if (seek_or_reopen(o, &fd, path, buf, cap, Z63_IPU_Z8M1_HDR_BYTES) != 0) { rc = Z63_IPU_ERR_IO; goto close; }
    int locked = lock_ipu(o);
    if (!locked) { rc = Z63_IPU_ERR_BUSY; goto close; }
    uint32_t loaded_crc = 0u;
    for (uint32_t done = 0u; done < s->plen; ) {
        uint32_t want = (s->plen - done) < cap ? (s->plen - done) : cap;
        int n = o->fs_read(o->ctx, fd, buf, want);
        if (n <= 0 || (uint32_t)n > want) { rc = Z63_IPU_ERR_SHORT_READ; break; }
        loaded_crc = ~fx_card_payload_crc32_step(~loaded_crc, buf, (uint32_t)n);
        o->write_bytes(o->ctx, dst + done, buf, (uint32_t)n);
        done += (uint32_t)n;
    }
    if (rc == Z63_IPU_OK && loaded_crc != crc) rc = Z63_IPU_ERR_BAD_CRC;
    if (rc != Z63_IPU_OK) {
        copy_rom(o, stock, dst, s->plen, buf, cap);
        clear_slot(s->slot);
    } else clean_range(o, dst, s->plen);
    unlock_ipu(o, locked);
close:
    dma_release(o, stage_raw);
    dma_release(o, raw);
    if (fd >= 0) o->fs_close(o->ctx, fd);
    return rc;
}

static int restore_exec(const FxZ63AiOps *o, const FxZ63AiSpec *s) {
    uint64_t sva = 0u; uint8_t stk[576] __attribute__((aligned(64)));
    void *raw = 0; uint32_t cap = 0u;
    if (!o || !o->write_bytes) return Z63_IPU_ERR_INVALID;
    int rc = resolve_slot(o, s, &sva);
    if (rc != Z63_IPU_OK) return rc;
    uint64_t stock = s->stock_va + s->hoff, dst = sva + s->hoff;
    if (!fw_view(stock, s->plen) || !fw_writable(dst, s->plen)) return Z63_IPU_ERR_SLOT_RANGE;
    uint8_t *buf = dma_acquire(o, stk, (uint32_t)sizeof(stk), &raw, &cap);
    if (model_crc(o, stock, s->plen, buf, cap) != s->stock_crc) {
        dma_release(o, raw);
        return Z63_IPU_ERR_ROM_HDR;
    }
    int locked = lock_ipu(o);
    if (!locked) { dma_release(o, raw); return Z63_IPU_ERR_BUSY; }
    copy_rom(o, stock, dst, s->plen, buf, cap);
    dma_release(o, raw);
    unlock_ipu(o, locked);
    return Z63_IPU_OK;
}

static FxResult map_rc(int rc) {
    if (rc >= 0) return FX_OK;
    if (rc == Z63_IPU_ERR_INVALID) return FX_ARGUMENT;
    if (rc == Z63_IPU_ERR_NOT_READY) return FX_STATE;
    if (rc == Z63_IPU_ERR_BUSY) return FX_BUSY;
    return (rc == Z63_IPU_ERR_IO || rc == Z63_IPU_ERR_SHORT_READ) ? FX_IO : FX_CAPABILITY;
}

static void note_model(int rc, FxResult res) {
    if (rc < 0) atomic_store_explicit(&s_ai_last_detail, Z63_AI_DETAIL_MODEL_BASE + (uint32_t)(-rc), memory_order_release);
    atomic_store_explicit(&s_ai_last_result, (uint32_t)res, memory_order_release);
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
#include "port_card_dma.h"
#include "platform_port_profile.h"
#include "fenestra_port_card_shim.h"
extern void *fx_port_allocate(uint32_t bytes);
extern void fx_port_release(void *memory);
static uint32_t hw_r32(void *c, uint64_t va) {
    (void)c; const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)va;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t hw_r64(void *c, uint64_t va) {
    (void)c; const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)va;
    uint64_t v = 0u; for (uint32_t i = 0u; i < 8u; ++i) v |= (uint64_t)p[i] << (i * 8u);
    return v;
}
static void hw_rb(void *c, uint64_t va, void *dst, uint32_t n) {
    (void)c; const volatile uint8_t *s = (const volatile uint8_t *)(uintptr_t)va;
    for (uint32_t i = 0u; i < n; ++i) ((uint8_t *)dst)[i] = s[i];
}
static void hw_wb(void *c, uint64_t va, const void *src, uint32_t n) {
    (void)c; volatile uint8_t *d = (volatile uint8_t *)(uintptr_t)va;
    for (uint32_t i = 0u; i < n; ++i) d[i] = ((const uint8_t *)src)[i];
}
static void hw_clean(void *c, uint64_t va, uint32_t n) {
    (void)c; ((void (*)(void *, uint32_t))(uintptr_t)Z63_AI_DCACHE_CLEAN)((void *)(uintptr_t)va, n);
}
static int hw_try(void *c) {
    (void)c; if (!fw_view(Z63_AI_IPU_MTX_SVC, 4u)) return 0;
    return hw_r32(0, Z63_AI_IPU_MTX_SVC) == 0u ||
           ((int (*)(void *))(uintptr_t)Z63_AI_OS_MTX_TRYLOCK)((void *)(uintptr_t)Z63_AI_IPU_MTX_SVC) != 0;
}
static void hw_unl(void *c) {
    (void)c; if (fw_view(Z63_AI_IPU_MTX_SVC, 4u) && hw_r32(0, Z63_AI_IPU_MTX_SVC) != 0u)
        ((void (*)(void *))(uintptr_t)Z63_AI_OS_MTX_UNLOCK)((void *)(uintptr_t)Z63_AI_IPU_MTX_SVC);
}
static void hw_slp(void *c, uint32_t ms) { (void)c; (void)fx_card_boot_wait_ms(0, ms); }
static int hw_open(void *c, const char *path) {
    (void)c;
    return fx_z63_app_ready() && !fx_port_media_removed() && path_ok(path) ? (int)fx_port_card_open(path, 0u, 0u) : -1;
}
static int hw_seek(void *c, int fd, uint32_t off) {
    (void)c; uint64_t pos = 0u;
    if (fx_port_media_removed()) return -1;
    uint32_t mv = ((uint32_t (*)(int32_t, int64_t, uint32_t, uint64_t *))(uintptr_t)Z63_AI_CARD_SEEK64)((int32_t)fd, (int64_t)off, 0u, &pos);
    return (mv != 0u && mv < UINT32_C(0x80000000) && pos == (uint64_t)off) ? 0 : -1;
}
static int hw_read(void *c, int fd, void *buf, uint32_t len) {
    (void)c; uint32_t got = 0u;
    fx_port_dma_sync_buf(buf, len);
    if (fx_port_media_removed()) return -1;
    uint32_t rc = fx_card_boot_read_native(0, (int32_t)fd, buf, len, &got);
    fx_port_dma_sync_buf(buf, got <= len ? got : len);
    return (rc != 0u || got > len) ? -1 : (int)got;
}
static void hw_close(void *c, int fd) {
    (void)c;
    if (!fx_port_media_removed()) (void)fx_card_boot_close(0, (int32_t)fd);
}
static void *hw_alloc(void *c, uint32_t n) { (void)c; return fx_port_allocate(n); }
static void hw_free(void *c, void *p) { (void)c; fx_port_release(p); }
static const FxZ63AiOps *get_ops(void) {
    static const FxZ63AiOps k_ops = {
        Z63_AI_IPU_POOL_BASE_PTR, Z63_AI_IPU_DESC_PTR, Z63_AI_IPU_LOAD_COUNT,
        Z63_AI_IPU_POOL_LO, Z63_AI_IPU_POOL_HI, Z63_AI_IPU_POOL_MAX_BYTES,
        hw_r64, hw_r32, hw_rb, hw_wb, hw_clean, hw_try, hw_unl, hw_slp,
        hw_open, hw_seek, hw_read, hw_close, hw_alloc, hw_free, 0
    };
    return &k_ops;
}
#else
static FxZ63AiOps s_test_ops;
static int s_test_ops_set;
void fx_z63_ai_test_set_ops(const FxZ63AiOps *o) {
    if (o) { memcpy(&s_test_ops, o, sizeof(s_test_ops)); s_test_ops_set = 1; }
    else { memset(&s_test_ops, 0, sizeof(s_test_ops)); s_test_ops_set = 0; }
}
void fx_z63_ai_test_reset(void) {
    atomic_store_explicit(&s_ai_lock, 0u, memory_order_release);
    atomic_store_explicit(&s_ai_revision, 0u, memory_order_release);
    atomic_store_explicit(&s_ai_subject, 0u, memory_order_release);
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        atomic_store_explicit(&s_ai_variants[i], 0u, memory_order_release);
    atomic_store_explicit(&s_ai_active_mask, 0u, memory_order_release);
    atomic_store_explicit(&s_ai_stop_pending, 0u, memory_order_release);
    atomic_store_explicit(&s_ai_last_result, 0u, memory_order_release);
    atomic_store_explicit(&s_ai_last_detail, 0u, memory_order_release);
    s_ai_applied_valid = 0u;
    memset(s_ai_applied_specs, 0, sizeof(s_ai_applied_specs));
}
static const FxZ63AiOps *get_ops(void) { return s_test_ops_set ? &s_test_ops : 0; }
#endif

static FxResult op_status(const FxZ63AiOps *o, const FxServiceRequest *q, FxServiceReply *a) {
    if (q->bytes != 0u) return FX_ARGUMENT;
    if (!fw_view(o->load_cnt_va, 4u) || !fw_view(o->pool_base_ptr_va, 8u) || !fw_view(o->desc_ptr_va, 8u)) return FX_STATE;
    uint32_t load = o->read_u32(o->ctx, o->load_cnt_va), used = 0u;
    uint64_t pool = o->read_u64(o->ctx, o->pool_base_ptr_va), desc = o->read_u64(o->ctx, o->desc_ptr_va);
    if (pool && desc && va_ok(pool, o->pool_bytes, o->pool_lo, o->pool_hi) &&
        va_ok(desc, 0xA0ULL, pool, pool + o->pool_bytes) && fw_view(desc + 0x98ULL, 4u))
        used = o->read_u32(o->ctx, desc + 0x98ULL);
    uint32_t lr = atomic_load_explicit(&s_ai_last_result, memory_order_acquire);
    uint32_t mk = atomic_load_explicit(&s_ai_active_mask, memory_order_acquire);
    FxZ63AiStatus st = {
        atomic_fetch_add_explicit(&s_ai_revision, 1u, memory_order_relaxed),
        pool ? load : 0u, o->pool_bytes, used, UINT32_MAX, lr, lr,
        atomic_load_explicit(&s_ai_last_detail, memory_order_acquire)
    };
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        if (mk & (UINT32_C(1) << i)) { st.active_slot = i; break; }
    memcpy(a->data, &st, sizeof(st));
    a->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

static FxResult op_detect(const FxZ63AiOps *o, const FxServiceRequest *q, FxServiceReply *a) {
    if (q->bytes != (uint32_t)sizeof(FxZ63AiSpec)) return FX_ARGUMENT;
    FxZ63AiSpec s; memcpy(&s, q->data, sizeof(s));
    if (!spec_ok(&s)) return FX_ARGUMENT;
    uint32_t crc = 0u; int state = detect_slot(o, &s, &crc);
    a->value[0] = (uint64_t)(uint32_t)state; a->value[1] = crc;
    return FX_OK;
}

static FxResult op_apply(const FxZ63AiOps *o, const FxServiceRequest *q) {
    if (q->bytes != (uint32_t)sizeof(FxZ63AiApply)) return FX_ARGUMENT;
    FxZ63AiApply r; memcpy(&r, q->data, sizeof(r));
    if (r.reserved || r.spec.reserved || !spec_ok(&r.spec) ||
        r.variant == FX_Z63_AI_VARIANT_STOCK || !variant_ok(r.spec.slot, r.variant) || !path_ok(r.path))
        return FX_ARGUMENT;
    const uint32_t expected = r.variant == FX_Z63_AI_VARIANT_BIRD_V4 ? r.spec.v4_crc :
        r.variant == FX_Z63_AI_VARIANT_BIRD_V3_CAL ? r.spec.v3_cal_crc :
        r.variant == FX_Z63_AI_VARIANT_BIRD_V3 ? r.spec.alt_crc : r.spec.opt_crc;
    if (!expected || r.payload_crc != expected) return FX_CAPABILITY;
    if (!fx_z63_app_ready()) return FX_STATE;
    int rc = apply_exec(o, &r.spec, r.path, r.version, r.payload_crc);
    FxResult res = map_rc(rc);
    if (res == FX_OK) {
        memcpy(&s_ai_applied_specs[r.spec.slot], &r.spec, sizeof(r.spec));
        s_ai_applied_valid |= UINT32_C(1) << r.spec.slot;
        atomic_store_explicit(&s_ai_variants[r.spec.slot], r.variant, memory_order_release);
        atomic_fetch_or_explicit(&s_ai_active_mask, UINT32_C(1) << r.spec.slot, memory_order_acq_rel);
    }
    note_model(rc, res);
    return res;
}

static FxResult op_restore(const FxZ63AiOps *o, const FxServiceRequest *q) {
    if (q->bytes != (uint32_t)sizeof(FxZ63AiSpec)) return FX_ARGUMENT;
    FxZ63AiSpec s; memcpy(&s, q->data, sizeof(s));
    if (!spec_ok(&s)) return FX_ARGUMENT;
    int rc = restore_exec(o, &s);
    FxResult res = map_rc(rc);
    if (rc == Z63_IPU_OK) clear_slot(s.slot);
    note_model(rc, res);
    return res;
}

static FxResult op_restore_all(const FxZ63AiOps *o, const FxServiceRequest *q) {
    if (q->bytes < 8u || q->bytes > (uint32_t)sizeof(FxZ63AiRestoreAll)) return FX_ARGUMENT;
    FxZ63AiRestoreAll r; memset(&r, 0, sizeof(r)); memcpy(&r, q->data, q->bytes);
    if (r.reserved || !r.count || r.count > FX_Z63_AI_SLOT_COUNT ||
        q->bytes != 8u + r.count * (uint32_t)sizeof(FxZ63AiSpec)) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < r.count; ++i)
        if (!spec_ok(&r.specs[i])) return FX_ARGUMENT;
    FxResult first = FX_OK;
    for (uint32_t i = 0u; i < r.count; ++i) {
        int st = detect_slot(o, &r.specs[i], 0);
        if (st == Z63_IPU_STATE_ERR) { if (first == FX_OK) first = FX_STATE; continue; }
        if (st == Z63_IPU_STATE_STOCK) { clear_slot(r.specs[i].slot); continue; }
        int rc = restore_exec(o, &r.specs[i]);
        if (rc == Z63_IPU_OK) clear_slot(r.specs[i].slot);
        else if (first == FX_OK) first = map_rc(rc);
    }
    return first;
}

static FxResult op_publish(const FxServiceRequest *q) {
    if (q->bytes != (uint32_t)sizeof(FxZ63AiMirror)) return FX_ARGUMENT;
    FxZ63AiMirror m; memcpy(&m, q->data, sizeof(m));
    const uint32_t mask_all = (UINT32_C(1) << FX_Z63_AI_SLOT_COUNT) - 1u;
    if (m.reserved || m.subject >= FX_Z63_AI_SUBJECT_COUNT || (m.active_mask & ~mask_all)) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        if (!variant_ok(i, m.variants[i])) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i)
        atomic_store_explicit(&s_ai_variants[i], m.variants[i], memory_order_release);
    atomic_store_explicit(&s_ai_subject, m.subject, memory_order_release);
    atomic_store_explicit(&s_ai_active_mask, m.active_mask, memory_order_release);
    atomic_store_explicit(&s_ai_last_result, m.last_result, memory_order_release);
    atomic_store_explicit(&s_ai_last_detail, m.last_detail, memory_order_release);
    atomic_fetch_add_explicit(&s_ai_revision, 1u, memory_order_relaxed);
    return FX_OK;
}

static uint32_t ai_call_dispatch(const FxZ63AiOps *o, uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    if (op == FX_Z63_AI_STATUS) return op_status(o, q, a);
    if (op == FX_Z63_AI_DETECT) return op_detect(o, q, a);
    if (op == FX_Z63_AI_APPLY) return op_apply(o, q);
    if (op == FX_Z63_AI_RESTORE) return op_restore(o, q);
    if (op == FX_Z63_AI_RESTORE_ALL) return op_restore_all(o, q);
    return op == FX_Z63_AI_PUBLISH ? op_publish(q) : FX_ARGUMENT;
}
static FxResult ai_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    (void)owner;
    if (!fx_z63_service_master_allowed()) return FX_INTERRUPTED;
    if (!q || !a || q->arg[3] || q->arg[2] > UINT32_MAX) return FX_ARGUMENT;
    const FxZ63AiOps *o = get_ops();
    if (!o || !o->read_u32 || !o->read_u64 || !o->read_bytes) return FX_STATE;
    uint32_t exp = 0u;
    if (!atomic_compare_exchange_strong_explicit(&s_ai_lock, &exp, 1u, memory_order_acquire, memory_order_relaxed)) return FX_BUSY;
    a->bytes = 0u;
    FxResult res = (FxResult)ai_call_dispatch(o, op, q, a);
    atomic_store_explicit(&s_ai_lock, 0u, memory_order_release);
    return res;
}
static void ai_stop(void) {
    atomic_store_explicit(&s_ai_stop_pending, 1u, memory_order_release); fx_z63_ai_model_tick();
}
void fx_z63_ai_model_tick(void) {
    if (!atomic_load_explicit(&s_ai_stop_pending, memory_order_acquire)) return;
    uint32_t exp = 0u; if (!atomic_compare_exchange_strong_explicit(&s_ai_lock, &exp, 1u, memory_order_acquire, memory_order_relaxed)) return;
    const FxZ63AiOps *o = get_ops();
    if (o && o->read_u32 && o->read_u64 && o->read_bytes && o->write_bytes) for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i) if ((s_ai_applied_valid & (1u << i)) && restore_exec(o, &s_ai_applied_specs[i]) == Z63_IPU_OK) clear_slot(i);
    if (!s_ai_applied_valid) atomic_store_explicit(&s_ai_stop_pending, 0u, memory_order_release); atomic_store_explicit(&s_ai_lock, 0u, memory_order_release);
}
uint32_t fx_z63_ai_model_peek(int *active) {
    if (active) *active = fx_z63_service_master_allowed() &&
        (atomic_load_explicit(&s_ai_active_mask, memory_order_acquire) != 0u ||
         atomic_load_explicit(&s_ai_revision, memory_order_acquire) != 0u);
    return atomic_load_explicit(&s_ai_subject, memory_order_acquire);
}
const FxZ63ModuleService fx_z63_ai_model_service = {.call = ai_call, .stop = ai_stop};
