#include "z63_ai.h"

#include "../port.h"
#include "../resources.h"
#include "fenestra_memory.h"
#include "z63_callbacks.h"

static uint32_t ai_revision;

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    static const uint32_t nibble[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
        0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
        0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
    };
    uint32_t c = crc ^ ~UINT32_C(0);
    for (uint32_t i = 0u; i < len; ++i) {
        c ^= buf[i];
        c = (c >> 4) ^ nibble[c & 0x0Fu];
        c = (c >> 4) ^ nibble[c & 0x0Fu];
    }
    return c ^ ~UINT32_C(0);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int bytes_equal(const uint8_t *a, const uint8_t *b, uint32_t len)
{
    for (uint32_t i = 0u; i < len; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

static int pcnnp_hdr_matches(const uint8_t buf[Z63_IPU_PCNNP_MIN_BYTES],
                             const FxZ63AiSpec *spec)
{
    return buf[0] == 'P' && buf[1] == 'C' && buf[2] == 'N' &&
        buf[3] == 'N' && buf[4] == 'P' && buf[5] == 0u &&
        buf[6] == 0u && buf[7] == 0u &&
        rd_le32(buf + 0x18u) == spec->hoff &&
        rd_le32(buf + 0x20u) == spec->plen;
}

static int va_range_ok(uint64_t base, uint64_t size, uint64_t lo, uint64_t hi)
{
    return lo < hi && base >= lo && base <= hi && size <= hi - base;
}

static int spec_valid(const FxZ63AiSpec *spec)
{
    if (!spec || spec->reserved || spec->slot >= Z63_IPU_SLOT_COUNT ||
        !spec->model_id || !spec->stock_va || !spec->hoff || !spec->plen ||
        spec->plen > 0x180000u || spec->hoff + spec->plen > 0x180000u)
        return 0;
    return 1;
}

static int lock_ipu(const z63_ipu_ops_t *ops)
{
    if (!ops->mtx_trylock) return 1;
    for (uint32_t i = 0u; i < Z63_IPU_LOCK_RETRIES; ++i) {
        if (ops->mtx_trylock(ops->ctx)) return 1;
        if (ops->sleep_ms) ops->sleep_ms(ops->ctx, Z63_IPU_LOCK_WAIT_MS);
    }
    return 0;
}

static void unlock_ipu(const z63_ipu_ops_t *ops, int locked)
{
    if (locked && ops->mtx_trylock && ops->mtx_unlock) ops->mtx_unlock(ops->ctx);
}

static void clean_payload(const z63_ipu_ops_t *ops, uint64_t va, uint32_t len)
{
    if (!ops->dcache_clean || !len) return;
    uint64_t start = va & ~63ULL;
    uint64_t end = (va + (uint64_t)len + 63ULL) & ~63ULL;
    if (end > start) ops->dcache_clean(ops->ctx, start, (uint32_t)(end - start));
}

static uint8_t *dma_buf(const z63_ipu_ops_t *ops, uint8_t *stack, uint32_t stack_bytes,
                        void **raw_out, uint32_t *cap_out)
{
    *raw_out = 0;
    if (ops->alloc_tmp && ops->free_tmp) {
        void *raw = ops->alloc_tmp(ops->ctx, Z63_IPU_DMA_BUF_BYTES + 64u);
        if (raw) {
            *raw_out = raw;
            *cap_out = Z63_IPU_DMA_BUF_BYTES;
            return (uint8_t *)(((uintptr_t)raw + 63u) & ~(uintptr_t)63u);
        }
    }
    *cap_out = stack_bytes - 64u;
    return (uint8_t *)(((uintptr_t)stack + 63u) & ~(uintptr_t)63u);
}

static void release_dma(const z63_ipu_ops_t *ops, void *raw)
{
    if (raw && ops->free_tmp) ops->free_tmp(ops->ctx, raw);
}

static int read_hdr(const z63_ipu_ops_t *ops, int fd, uint8_t *dma, uint8_t *hdr)
{
    uint32_t got = 0u;
    while (got < Z63_IPU_Z8M1_HDR_BYTES) {
        uint32_t need = Z63_IPU_Z8M1_HDR_BYTES - got;
        int n = ops->fs_read(ops->ctx, fd, dma, need);
        if (n <= 0 || (uint32_t)n > need) return -1;
        for (uint32_t i = 0u; i < (uint32_t)n; ++i) hdr[got + i] = dma[i];
        got += (uint32_t)n;
    }
    return 0;
}

static void copy_rom(const z63_ipu_ops_t *ops, uint64_t src, uint64_t dst,
                     uint32_t plen, uint8_t *buf, uint32_t cap)
{
    uint32_t done = 0u;
    while (done < plen) {
        uint32_t chunk = plen - done;
        if (chunk > cap) chunk = cap;
        ops->read_bytes(ops->ctx, src + done, buf, chunk);
        ops->write_bytes(ops->ctx, dst + done, buf, chunk);
        done += chunk;
    }
    clean_payload(ops, dst, plen);
}

static int resolve_slot(const z63_ipu_ops_t *ops, const FxZ63AiSpec *spec,
                        uint64_t *out_slot_va)
{
    uint32_t load, pcnnp_off, entry_cnt, layout_end;
    uint64_t pool, desc, entry_tbl, pool_end;
    uint8_t rom_hdr[Z63_IPU_PCNNP_MIN_BYTES];
    uint8_t ram_hdr[Z63_IPU_PCNNP_MIN_BYTES];
    if (!ops || !ops->read_u64 || !ops->read_u32 || !ops->read_bytes ||
        ops->pool_bytes < 0xA0u || ops->pool_lo >= ops->pool_hi)
        return Z63_IPU_ERR_INVALID;
    load = ops->read_u32(ops->ctx, ops->load_cnt_va);
    if (load < Z63_IPU_MIN_LOAD_COUNT) return Z63_IPU_ERR_NOT_READY;
    pool = ops->read_u64(ops->ctx, ops->pool_base_ptr_va);
    if ((pool & 0xFFFULL) || !va_range_ok(pool, ops->pool_bytes,
                                          ops->pool_lo, ops->pool_hi))
        return Z63_IPU_ERR_POOL_RANGE;
    pool_end = pool + ops->pool_bytes;
    desc = ops->read_u64(ops->ctx, ops->desc_ptr_va);
    if (!va_range_ok(desc, 0xA0ULL, pool, pool_end)) return Z63_IPU_ERR_DESC_RANGE;
    entry_tbl = ops->read_u64(ops->ctx, desc + 0x78ULL);
    pcnnp_off = ops->read_u32(ops->ctx, desc + 0x80ULL);
    entry_cnt = ops->read_u32(ops->ctx, desc + 0x88ULL);
    layout_end = ops->read_u32(ops->ctx, desc + 0x98ULL);
    if (entry_cnt < Z63_IPU_MIN_ENTRIES || entry_cnt > Z63_IPU_MAX_ENTRIES)
        return Z63_IPU_ERR_ENTRY_COUNT;
    if (pcnnp_off >= ops->pool_bytes) return Z63_IPU_ERR_PCNNP_OFF;
    if (layout_end < pcnnp_off || layout_end > ops->pool_bytes)
        return Z63_IPU_ERR_SLOT_RANGE;
    if (!va_range_ok(entry_tbl, (uint64_t)entry_cnt * 16ULL, pool, pool_end))
        return Z63_IPU_ERR_ENTRY_TABLE;
    ops->read_bytes(ops->ctx, spec->stock_va, rom_hdr, sizeof(rom_hdr));
    if (!pcnnp_hdr_matches(rom_hdr, spec)) return Z63_IPU_ERR_ROM_HDR;
    for (uint32_t i = 0u; i < entry_cnt; ++i) {
        uint64_t ent = entry_tbl + (uint64_t)i * 16ULL;
        if (ops->read_u32(ops->ctx, ent) != spec->model_id ||
            ops->read_u32(ops->ctx, ent + 4ULL) != 0u) continue;
        uint32_t rel = ops->read_u32(ops->ctx, ent + 8ULL);
        uint32_t span = ops->read_u32(ops->ctx, ent + 12ULL);
        uint64_t base = pool + pcnnp_off;
        if (rel > pool_end - base) return Z63_IPU_ERR_SLOT_RANGE;
        uint64_t slot_va = base + rel;
        if ((slot_va & 3ULL) ||
            (uint64_t)spec->hoff + spec->plen > span ||
            !va_range_ok(slot_va, span, base, pool + layout_end))
            return Z63_IPU_ERR_SLOT_RANGE;
        ops->read_bytes(ops->ctx, slot_va, ram_hdr, sizeof(ram_hdr));
        if (!pcnnp_hdr_matches(ram_hdr, spec)) return Z63_IPU_ERR_SLOT_HDR;
        if (out_slot_va) *out_slot_va = slot_va;
        return Z63_IPU_OK;
    }
    return Z63_IPU_ERR_ENTRY_MISS;
}

static int detect_slot(const z63_ipu_ops_t *ops, const FxZ63AiSpec *spec,
                       uint32_t *out_crc)
{
    uint64_t slot_va = 0u;
    uint8_t stack[512u + 64u];
    void *raw = 0;
    uint32_t cap = 0u, done = 0u, crc = 0u;
    int rc = resolve_slot(ops, spec, &slot_va);
    if (rc != Z63_IPU_OK) return Z63_IPU_STATE_ERR;
    uint8_t *buf = dma_buf(ops, stack, sizeof(stack), &raw, &cap);
    uint64_t payload = slot_va + spec->hoff;
    while (done < spec->plen) {
        uint32_t chunk = spec->plen - done;
        if (chunk > cap) chunk = cap;
        ops->read_bytes(ops->ctx, payload + done, buf, chunk);
        crc = crc32_update(crc, buf, chunk);
        done += chunk;
    }
    release_dma(ops, raw);
    if (out_crc) *out_crc = crc;
    if (crc == spec->stock_crc) return Z63_IPU_STATE_STOCK;
    if (spec->slot == (uint32_t)Z63_IPU_SLOT_BIRD) {
        if (crc == spec->opt_crc) return Z63_IPU_STATE_BIRD_V2;
        if (crc == spec->alt_crc) return Z63_IPU_STATE_BIRD_V3;
        if (crc == spec->v3_cal_crc) return Z63_IPU_STATE_BIRD_V3_CAL;
        if (crc == spec->v4_crc) return Z63_IPU_STATE_BIRD_V4;
        return Z63_IPU_STATE_CUSTOM;
    }
    return crc == spec->opt_crc ? Z63_IPU_STATE_OPT : Z63_IPU_STATE_CUSTOM;
}

static int apply_exec(const z63_ipu_ops_t *ops, const FxZ63AiSpec *spec,
                      const char *path, uint32_t expected_version,
                      uint32_t expected_crc)
{
    uint64_t slot_va = 0u, dst, stock;
    uint8_t hdr[Z63_IPU_Z8M1_HDR_BYTES];
    uint8_t stack[512u + 64u];
    uint8_t stock_cmd[Z63_IPU_CMD_HEAD_BYTES], file_cmd[Z63_IPU_CMD_HEAD_BYTES];
    void *raw = 0;
    uint32_t cap = 0u, done = 0u, crc = 0u;
    int rc = resolve_slot(ops, spec, &slot_va);
    if (rc != Z63_IPU_OK) return rc;
    int fd = ops->fs_open(ops->ctx, path);
    if (fd < 0) return Z63_IPU_ERR_IO;
    uint8_t *buf = dma_buf(ops, stack, sizeof(stack), &raw, &cap);
    if (read_hdr(ops, fd, buf, hdr) != 0) { rc = Z63_IPU_ERR_BAD_HDR; goto close; }
    if (rd_le32(hdr) != Z63_IPU_Z8M1_MAGIC ||
        rd_le32(hdr + 4u) != Z63_IPU_Z8M1_VERSION ||
        crc32_update(0u, hdr, 0x3Cu) != rd_le32(hdr + 0x3Cu) ||
        rd_le32(hdr + 0x10u) != spec->plen ||
        rd_le32(hdr + 0x1Cu) != spec->hoff ||
        rd_le32(hdr + 0x20u) != expected_version ||
        rd_le32(hdr + 0x14u) != expected_crc) {
        rc = Z63_IPU_ERR_BAD_HDR;
        goto close;
    }
    stock = spec->stock_va + spec->hoff;
    dst = slot_va + spec->hoff;
    ops->read_bytes(ops->ctx, stock, stock_cmd, sizeof(stock_cmd));
    while (done < spec->plen) {
        uint32_t want = spec->plen - done;
        if (want > cap) want = cap;
        int n = ops->fs_read(ops->ctx, fd, buf, want);
        if (n <= 0 || (uint32_t)n > want) { rc = Z63_IPU_ERR_SHORT_READ; goto close; }
        uint32_t got = (uint32_t)n;
        if (done < Z63_IPU_CMD_HEAD_BYTES) {
            uint32_t avail = Z63_IPU_CMD_HEAD_BYTES - done;
            uint32_t take = got < avail ? got : avail;
            for (uint32_t i = 0u; i < take; ++i) file_cmd[done + i] = buf[i];
            if (done + take == Z63_IPU_CMD_HEAD_BYTES &&
                !bytes_equal(file_cmd, stock_cmd, Z63_IPU_CMD_HEAD_BYTES)) {
                rc = Z63_IPU_ERR_CMD_MISMATCH; goto close;
            }
        }
        crc = crc32_update(crc, buf, got);
        done += got;
    }
    {
        int extra = ops->fs_read(ops->ctx, fd, buf, 16u);
        if (extra < 0) { rc = Z63_IPU_ERR_IO; goto close; }
        if (extra > 0) { rc = Z63_IPU_ERR_BAD_HDR; goto close; }
    }
    if (crc != expected_crc) { rc = Z63_IPU_ERR_BAD_CRC; goto close; }
    if (ops->fs_seek_set(ops->ctx, fd, Z63_IPU_Z8M1_HDR_BYTES) != 0) {
        rc = Z63_IPU_ERR_IO; goto close;
    }
    int locked = lock_ipu(ops);
    if (!locked) { rc = Z63_IPU_ERR_BUSY; goto close; }
    done = 0u;
    while (done < spec->plen) {
        uint32_t want = spec->plen - done;
        if (want > cap) want = cap;
        int n = ops->fs_read(ops->ctx, fd, buf, want);
        if (n <= 0 || (uint32_t)n > want) {
            copy_rom(ops, stock, dst, spec->plen, buf, cap);
            rc = Z63_IPU_ERR_SHORT_READ;
            goto unlock;
        }
        ops->write_bytes(ops->ctx, dst + done, buf, (uint32_t)n);
        done += (uint32_t)n;
    }
    clean_payload(ops, dst, spec->plen);
    rc = Z63_IPU_OK;
unlock:
    unlock_ipu(ops, locked);
close:
    release_dma(ops, raw);
    ops->fs_close(ops->ctx, fd);
    return rc;
}

static int restore_exec(const z63_ipu_ops_t *ops, const FxZ63AiSpec *spec)
{
    uint64_t slot_va = 0u;
    uint8_t stack[512u + 64u];
    void *raw = 0;
    uint32_t cap = 0u;
    int rc = resolve_slot(ops, spec, &slot_va);
    if (rc != Z63_IPU_OK) return rc;
    int locked = lock_ipu(ops);
    if (!locked) return Z63_IPU_ERR_BUSY;
    uint8_t *buf = dma_buf(ops, stack, sizeof(stack), &raw, &cap);
    copy_rom(ops, spec->stock_va + spec->hoff, slot_va + spec->hoff,
             spec->plen, buf, cap);
    release_dma(ops, raw);
    unlock_ipu(ops, locked);
    return Z63_IPU_OK;
}

static FxResult map_rc(int rc)
{
    if (rc >= 0) return FX_OK;
    switch (rc) {
    case Z63_IPU_ERR_INVALID: return FX_ARGUMENT;
    case Z63_IPU_ERR_NOT_READY: return FX_STATE;
    case Z63_IPU_ERR_BUSY: return FX_BUSY;
    case Z63_IPU_ERR_IO:
    case Z63_IPU_ERR_SHORT_READ: return FX_IO;
    default: return FX_CAPABILITY;
    }
}

static void note_model(FxZ63PortState *port, const FxZ63AiSpec *spec,
                       int rc, FxResult result)
{
    (void)spec;
    if (!port) return;
    if (rc < 0) port->ai.last_detail = Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
    atomic_store_explicit(&port->ai.last_result, (uint32_t)result,
                          memory_order_release);
}

int fx_z63_ai_rollback(FxZ63PortState *port)
{
    (void)port;
    FxResult result = fx_z63_callback_call(FX_Z63_CB_AI_MODEL,
                                           FX_Z63_CB_AI_ROLLBACK, 0u, 0u, 2000u);
    return result == FX_OK || result == FX_CAPABILITY ? 0 : -1;
}

FxResult z63_svc_ai_call(FxZ63PortState *port, uint64_t token,
                         const FxServiceRequest *q, FxServiceReply *a)
{
    (void)token;
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b) return FX_STATE;
    const z63_ipu_ops_t *ops = &b->model;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_AI_STATUS) {
        if (q->bytes) return FX_ARGUMENT;
        uint32_t load = ops->read_u32(ops->ctx, ops->load_cnt_va);
        uint64_t pool = ops->read_u64(ops->ctx, ops->pool_base_ptr_va);
        uint64_t desc = ops->read_u64(ops->ctx, ops->desc_ptr_va);
        FxZ63AiStatus status = {ai_revision++, load, ops->pool_bytes,
            desc ? ops->read_u32(ops->ctx, desc + 0x98u) : 0u,
            UINT32_MAX, atomic_load_explicit(&port->ai.last_result, memory_order_acquire),
            atomic_load_explicit(&port->ai.last_result, memory_order_acquire),
            port->ai.last_detail};
        if (pool == 0u) status.pool_id = 0u;
        for (uint32_t i = 0u; i < Z63_IPU_SLOT_COUNT; ++i)
            if (atomic_load_explicit(&port->ai.active_mask, memory_order_acquire) &
                (UINT32_C(1) << i)) { status.active_slot = i; break; }
        memcpy(a->data, &status, sizeof(status));
        a->bytes = sizeof(status);
        return FX_OK;
    }
    if (op == FX_Z63_AI_DETECT) {
        if (q->bytes != (uint32_t)sizeof(FxZ63AiSpec)) return FX_ARGUMENT;
        FxZ63AiSpec spec;
        memcpy(&spec, q->data, sizeof(spec));
        if (!spec_valid(&spec)) return FX_ARGUMENT;
        uint32_t crc = 0u;
        int state = detect_slot(ops, &spec, &crc);
        a->value[0] = (uint64_t)(uint32_t)state;
        a->value[1] = crc;
        return FX_OK;
    }
    if (op == FX_Z63_AI_APPLY) {
        if (q->bytes != (uint32_t)sizeof(FxZ63AiApply)) return FX_ARGUMENT;
        FxZ63AiApply request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved || request.spec.reserved || !spec_valid(&request.spec))
            return FX_ARGUMENT;
        uint32_t n = 0u, prefix = 0u;
        while (n < sizeof(request.path) && request.path[n]) {
            if (request.path[n] == '.' && n + 1u < sizeof(request.path) &&
                request.path[n + 1u] == '.') return FX_ARGUMENT;
            ++n;
        }
        while (prefix < sizeof(request.path) && Z63_ASSETS_MODEL_DIR[prefix]) {
            if (request.path[prefix] != Z63_ASSETS_MODEL_DIR[prefix])
                return FX_ARGUMENT;
            ++prefix;
        }
        if (n == sizeof(request.path) || n <= prefix) return FX_ARGUMENT;
        int rc = apply_exec(ops, &request.spec, request.path,
                            request.version, request.payload_crc);
        FxResult result = map_rc(rc);
        if (result == FX_OK) {
            atomic_store_explicit(&port->ai.variants[request.spec.slot],
                                  request.variant, memory_order_release);
            atomic_fetch_or_explicit(&port->ai.active_mask,
                                     UINT32_C(1) << request.spec.slot,
                                     memory_order_acq_rel);
        }
        note_model(port, &request.spec, rc, result);
        return result;
    }
    if (op == FX_Z63_AI_RESTORE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63AiSpec)) return FX_ARGUMENT;
        FxZ63AiSpec spec;
        memcpy(&spec, q->data, sizeof(spec));
        if (!spec_valid(&spec)) return FX_ARGUMENT;
        int rc = restore_exec(ops, &spec);
        FxResult result = map_rc(rc);
        if (rc == Z63_IPU_OK) {
            atomic_store_explicit(&port->ai.variants[spec.slot],
                                  (uint32_t)Z63_IPU_VARIANT_STOCK, memory_order_release);
            atomic_fetch_and_explicit(&port->ai.active_mask,
                                      ~(UINT32_C(1) << spec.slot), memory_order_acq_rel);
        } else if (rc == Z63_IPU_ERR_NOT_READY) {
            result = FX_OK;
        }
        note_model(port, &spec, rc, result);
        return result;
    }
    if (op == FX_Z63_AI_RESTORE_ALL) {
        if (q->bytes < 8u || q->bytes > (uint32_t)sizeof(FxZ63AiRestoreAll))
            return FX_ARGUMENT;
        FxZ63AiRestoreAll request;
        memcpy(&request, q->data, q->bytes);
        if (request.reserved || !request.count || request.count > FX_Z63_AI_SLOT_COUNT ||
            q->bytes != 8u + request.count * (uint32_t)sizeof(FxZ63AiSpec))
            return FX_ARGUMENT;
        FxResult first = FX_OK;
        for (uint32_t i = 0u; i < request.count; ++i) {
            if (!spec_valid(&request.specs[i])) return FX_ARGUMENT;
            int state = detect_slot(ops, &request.specs[i], 0);
            if (state == Z63_IPU_STATE_ERR || state == Z63_IPU_STATE_STOCK) continue;
            int rc = restore_exec(ops, &request.specs[i]);
            if (rc == Z63_IPU_OK) {
                atomic_store_explicit(&port->ai.variants[request.specs[i].slot],
                                      (uint32_t)Z63_IPU_VARIANT_STOCK, memory_order_release);
                atomic_fetch_and_explicit(&port->ai.active_mask,
                    ~(UINT32_C(1) << request.specs[i].slot), memory_order_acq_rel);
            } else if (first == FX_OK) {
                first = map_rc(rc);
            }
        }
        if (first == FX_OK)
            atomic_store_explicit(&port->ai.active_mask, 0u, memory_order_release);
        return first;
    }
    if (op == FX_Z63_AI_PUBLISH) {
        if (q->bytes != (uint32_t)sizeof(FxZ63AiMirror)) return FX_ARGUMENT;
        FxZ63AiMirror mirror;
        memcpy(&mirror, q->data, sizeof(mirror));
        if (mirror.reserved || mirror.subject >= FX_Z63_AI_SUBJECT_COUNT)
            return FX_ARGUMENT;
        for (uint32_t i = 0u; i < FX_Z63_AI_SLOT_COUNT; ++i) {
            if (mirror.variants[i] >= FX_Z63_AI_VARIANT_COUNT) return FX_ARGUMENT;
            atomic_store_explicit(&port->ai.variants[i], mirror.variants[i],
                                  memory_order_release);
        }
        atomic_store_explicit(&port->ai.subject, mirror.subject, memory_order_release);
        atomic_store_explicit(&port->ai.active_mask, mirror.active_mask, memory_order_release);
        atomic_store_explicit(&port->ai.last_result, mirror.last_result, memory_order_release);
        port->ai.last_detail = mirror.last_detail;
        ++ai_revision;
        return FX_OK;
    }
    return FX_ARGUMENT;
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int ai_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    (void)op;
    return fx_z63_ai_rollback(port);
}

Z63_GATE_REGISTER_FEATURE(ai_model_switch, {
    .id_code = Z63_FEATURE_AI_MODEL_SWITCH,
    .ops_mask = Z63_GATE_HAS_ROLLBACK,
    .control = ai_gate_ctrl,
});
