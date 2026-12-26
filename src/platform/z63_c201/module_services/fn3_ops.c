/* camera.controls.fn3 v1 platform primitives and non-layout-table operations. */
#include "fn3_internal.h"

#include "../../common/port_media.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
#include "fenestra_port_card_shim.h"

extern int fx_z63_app_ready(void);
extern const uint8_t fx_z63_fn3_report[] __attribute__((visibility("hidden")));
extern const uint8_t fx_z63_fn3_report_end[] __attribute__((visibility("hidden")));
#endif

uint32_t fxi_fn3_report_size(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return (uint32_t)(fx_z63_fn3_report_end - fx_z63_fn3_report);
#else
    return 0u;
#endif
}

const uint8_t *fxi_fn3_report_bytes(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return fx_z63_fn3_report;
#else
    return 0;
#endif
}

int fxi_fn3_read_address_ok(uint64_t va, uint32_t bytes)
{
    return (va & 3ULL) == 0ULL && bytes && bytes <= FX_Z63_FN3_CODE_CHUNK_MAX &&
        va >= Z63_FN3_READ_MIN && va <= Z63_FN3_WORD_LIMIT &&
        (uint64_t)bytes <= Z63_FN3_WORD_LIMIT - va;
}

int fxi_fn3_app_ready(const FxZ63Fn3Ops *ops, uint32_t ops_set)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!fx_z63_app_ready() || fx_card_boot_mount_state(0) != FX_CARD_MOUNT_READY)
        return 0;
#endif
    if (ops_set && ops->app_ready)
        return ops->app_ready(ops->ctx) != 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return 1;
#else
    return 0;
#endif
}

int fxi_fn3_code_writable(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                          uint64_t va, uint32_t bytes)
{
    if (ops_set && ops->code_writable)
        return ops->code_writable(ops->ctx, va, bytes) != 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!bytes || va >= Z63_FN3_CODE_LIMIT || (uint64_t)bytes > Z63_FN3_CODE_LIMIT - va)
        return 0;
    if (va >= Z63_FN3_DATA_BASE)
        return fw_writable(va, bytes);
    uintptr_t page = (uintptr_t)va & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    uintptr_t end = ((uintptr_t)va + (uintptr_t)bytes + (uintptr_t)(FX_BOOT_PAGE - 1u)) &
                    ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    for (uintptr_t p = page; p < end; p += FX_BOOT_PAGE) {
        uint32_t exec = p < Z63_FN3_TEXT_END ? 1u : 0u;
        if (fx_card_boot_ensure_ddr_copy(p, FX_BOOT_PAGE, exec) != FX_OK)
            return 0;
    }
    return fw_view(va, bytes) != 0;
#else
    (void)va;
    (void)bytes;
    return 0;
#endif
}

FxResult fxi_fn3_code_write(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                            uint64_t va, const void *data, uint32_t bytes)
{
    if (!data || !bytes)
        return FX_ARGUMENT;
    if (ops_set && ops->code_write)
        return ops->code_write(ops->ctx, va, data, bytes) == 0 ? FX_OK : FX_IO;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (va >= Z63_FN3_DATA_BASE || fw_writable(va, bytes)) {
        if (!fw_writable(va, bytes))
            return FX_CAPABILITY;
        memcpy((void *)(uintptr_t)va, data, bytes);
        fw_flush(va, bytes);
        if (va < Z63_FN3_TEXT_END)
            fx_card_boot_sync_instructions();
        return FX_OK;
    }
    const uint8_t *src = (const uint8_t *)data;
    uint32_t done = 0u;
    int wrote_exec = 0;
    const uintptr_t alias_base = fx_card_boot_active_alias();
    while (done < bytes) {
        uintptr_t cur = (uintptr_t)va + done;
        uintptr_t page = cur & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
        uintptr_t off = cur & (uintptr_t)(FX_BOOT_PAGE - 1u);
        uint32_t chunk = (uint32_t)(FX_BOOT_PAGE - off);
        if (chunk > bytes - done)
            chunk = bytes - done;
        uint32_t exec = cur < Z63_FN3_TEXT_END ? 1u : 0u;
        if (fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, exec) != FX_OK)
            return FX_CAPABILITY;
        uintptr_t alias = 0u;
        for (uint32_t k = 1u; k < Z63_FN3_ALIAS_SLOTS; ++k) {
            uintptr_t cand = alias_base + (uintptr_t)k * FX_BOOT_PAGE;
            if (fx_card_boot_map_alias_raw(page, cand) == FX_OK) {
                alias = cand;
                break;
            }
        }
        if (!alias)
            return FX_BUSY;
        fx_card_boot_invalidate_tlb();
        memcpy((void *)(alias + off), src + done, chunk);
        fx_card_boot_clean(alias + off, chunk);
        FxResult unm = fx_card_boot_unmap_alias_raw(alias);
        fx_card_boot_invalidate_tlb();
        if (unm != FX_OK)
            return unm;
        if (exec)
            wrote_exec = 1;
        done += chunk;
    }
    if (wrote_exec)
        fx_card_boot_sync_instructions();
    return FX_OK;
#else
    (void)va;
    return FX_CAPABILITY;
#endif
}

FxResult fxi_fn3_op_read_words(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range req;
    memcpy(&req, q->data, sizeof(req));
    if (req.reserved || !req.count || req.count > FX_Z63_FN3_WORD_READ_MAX ||
        !fxi_fn3_read_address_ok(req.va, req.count * 4u))
        return FX_ARGUMENT;
    const volatile uint8_t *view = fw_view(req.va, (uint64_t)req.count * 4u);
    if (!view)
        return FX_STATE;
    for (uint32_t i = 0u; i < req.count; ++i) {
        uint32_t word = 0u;
        memcpy(&word, (const void *)(uintptr_t)(view + (uint64_t)i * 4u), 4u);
        memcpy(a->data + i * 4u, &word, 4u);
    }
    a->bytes = req.count * 4u;
    return FX_OK;
}

FxResult fxi_fn3_op_code_writable(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                  const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range req;
    memcpy(&req, q->data, sizeof(req));
    if (req.reserved || !req.count || req.count > 4096u ||
        (req.va & 3ULL) || req.va < Z63_FN3_READ_MIN ||
        req.va > Z63_FN3_CODE_LIMIT ||
        (uint64_t)req.count > Z63_FN3_CODE_LIMIT - req.va)
        return FX_ARGUMENT;
    if (!fx_z63_fn3_sites_present())
        return FX_CAPABILITY;
    a->value[0] = (uint64_t)(uint32_t)(fxi_fn3_code_writable(ops, ops_set, req.va, req.count) ? 1u : 0u);
    return FX_OK;
}

FxResult fxi_fn3_op_set_report(_Atomic uint32_t report_slot[2],
                               const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3ReportState))
        return FX_ARGUMENT;
    FxZ63Fn3ReportState st;
    memcpy(&st, q->data, sizeof(st));
    if (st.reserved[0] || st.reserved[1] || st.enabled > 1u || st.latch > 1u)
        return FX_ARGUMENT;
    if ((st.enabled || st.latch) && !fx_z63_fn3_sites_present())
        return FX_CAPABILITY;
    atomic_store_explicit(&report_slot[0], st.enabled, memory_order_release);
    atomic_store_explicit(&report_slot[1], st.latch, memory_order_release);
    return FX_OK;
}

FxResult fxi_fn3_op_cfg_load(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes)
        return FX_ARGUMENT;
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    if (!fxi_fn3_app_ready(ops, ops_set))
        return FX_STATE;
    if (ops_set && ops->cfg_load) {
        uint32_t out_bytes = 0u;
        int rc = ops->cfg_load(ops->ctx, a->data, FX_Z63_FN3_CFG_MAX_BYTES, &out_bytes);
        if (rc == 1)
            return FX_EMPTY;
        if (rc != 0 || out_bytes > FX_Z63_FN3_CFG_MAX_BYTES)
            return FX_IO;
        a->bytes = out_bytes;
        return FX_OK;
    }
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    static const char rel[] = Z63_FN3_CFG_REL_PATH;
    char path[32];
    char d = fx_port_active_drive();
    path[0] = (d >= 'A' && d <= 'Z') ? d : (char)FX_BOOT_DRIVE;
    path[1] = ':';
    path[2] = '\\';
    memcpy(path + 3, rel, sizeof(rel));
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0)
        return FX_EMPTY;
    uint8_t _Alignas(64) raw[FX_Z63_FN3_CFG_MAX_BYTES];
    uint32_t total = 0u;
    while (total < sizeof(raw)) {
        uint32_t chunk = 0u;
        uint32_t rem = (uint32_t)sizeof(raw) - total;
        fw_flush((uint64_t)(uintptr_t)raw, (uint64_t)sizeof(raw));
        if (fx_port_media_removed()) return FX_INTERRUPTED;
        uint32_t rc = fx_card_boot_read_native(0, fd, raw + total, rem, &chunk);
        fw_flush((uint64_t)(uintptr_t)raw, (uint64_t)sizeof(raw));
        if (rc != 0u || chunk > rem) {
            /* A partial record can look like the legacy one-byte enable flag. */
            (void)fx_card_boot_close(0, fd);
            return FX_IO;
        }
        if (!chunk) break;
        total += chunk;
    }
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    (void)fx_card_boot_close(0, fd);
    memcpy(a->data, raw, total);
    a->bytes = total;
    return FX_OK;
#else
    return FX_CAPABILITY;
#endif
}

FxResult fxi_fn3_op_cfg_store(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                              FxZ63Fn3SaveDiag *save_diag,
                              const FxServiceRequest *q)
{
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    if (!fxi_fn3_app_ready(ops, ops_set))
        return FX_STATE;
    if (!q->bytes || q->bytes > FX_Z63_FN3_CFG_MAX_BYTES)
        return FX_ARGUMENT;
    if (!fx_z63_fn3_sites_present())
        return FX_CAPABILITY;
    if (ops_set && ops->cfg_store) {
        return ops->cfg_store(ops->ctx, q->data, q->bytes, save_diag) == 0
            ? FX_OK : FX_IO;
    }
    /* Atomic .NEW write/verify/remove/rename helper is not yet wired on main. */
    return FX_CAPABILITY;
}

FxResult fxi_fn3_op_settings_get(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    if (!fxi_fn3_app_ready(ops, ops_set))
        return FX_STATE;
    if (q->bytes != 12u)
        return FX_ARGUMENT;
    if (!ops_set || !ops->setting_get)
        return FX_CAPABILITY;
    uint32_t keys[3];
    memcpy(keys, q->data, sizeof(keys));
    for (uint32_t i = 0u; i < 3u; ++i)
        a->value[i] = ops->setting_get(ops->ctx, keys[i]);
    return FX_OK;
}

FxResult fxi_fn3_op_settings_set(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const FxServiceRequest *q)
{
    if (!fxi_fn3_app_ready(ops, ops_set))
        return FX_STATE;
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Setting) * 3u)
        return FX_ARGUMENT;
    if (!fx_z63_fn3_sites_present() || !ops_set || !ops->setting_set || !ops->setting_get)
        return FX_CAPABILITY;
    FxZ63Fn3Setting settings[3];
    memcpy(settings, q->data, sizeof(settings));
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (ops->setting_set(ops->ctx, settings[i].key, settings[i].value) != 1u ||
            ops->setting_get(ops->ctx, settings[i].key) != settings[i].value)
            return FX_IO;
    }
    return FX_OK;
}

FxResult fxi_fn3_op_publish_status(FxZ63Fn3Status *status_out,
                                   FxZ63Fn3SaveDiag *save_diag,
                                   const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Status))
        return FX_ARGUMENT;
    FxZ63Fn3Status st;
    memcpy(&st, q->data, sizeof(st));
    if (st.reserved || st.applied > 1u)
        return FX_ARGUMENT;
    if ((st.applied || st.state > 0 || st.cfg_ready) && !fx_z63_fn3_sites_present())
        return FX_CAPABILITY;
    memcpy(status_out, &st, sizeof(st));
    save_diag->step = st.diag_step;
    save_diag->rc = st.diag_rc;
    save_diag->bytes = st.diag_bytes;
    return FX_OK;
}

FxResult fxi_fn3_op_block_state(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes < 16u || q->bytes > 16u + FX_Z63_FN3_CODE_CHUNK_MAX)
        return FX_ARGUMENT;
    FxZ63Fn3Block req;
    memcpy(&req, q->data, sizeof(req));
    uint32_t size = req.size;
    if (!size || size > FX_Z63_FN3_CODE_CHUNK_MAX || q->bytes != 16u + size ||
        req.va > UINT64_MAX - req.offset ||
        !fxi_fn3_read_address_ok(req.va + req.offset, size))
        return FX_ARGUMENT;
    const volatile uint8_t *view = fw_view(req.va + req.offset, size);
    if (!view)
        return FX_STATE;
    uint32_t zero = 1u, same = 1u;
    for (uint32_t i = 0u; i < size; ++i) {
        uint8_t current = view[i];
        uint8_t want = q->data[16u + i];
        if (current)
            zero = 0u;
        if (current != want)
            same = 0u;
        if (!zero && !same)
            break;
    }
    a->value[0] = (uint64_t)((zero ? 1u : 0u) | (same ? 2u : 0u));
    return FX_OK;
}

FxResult fxi_fn3_op_report_state(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range req;
    memcpy(&req, q->data, sizeof(req));
    uint32_t size = fxi_fn3_report_size();
    if (req.reserved || !size || size < 16u || size > 256u ||
        (req.va & 3ULL) || !fxi_fn3_read_address_ok(req.va, size))
        return FX_ARGUMENT;
    const volatile uint8_t *view = fw_view(req.va, size);
    if (!view)
        return FX_STATE;
    const uint8_t *report = fxi_fn3_report_bytes();
    uint32_t zero = 1u, same = 1u;
    for (uint32_t i = 0u; i + 8u < size; ++i) {
        uint8_t current = view[i];
        uint8_t want = report ? report[i] : 0u;
        if (current)
            zero = 0u;
        if (current != want)
            same = 0u;
    }
    uint64_t literal = 0u;
    memcpy(&literal, (const void *)(uintptr_t)(view + size - 8u), 8u);
    a->value[0] = (uint64_t)((zero ? 1u : 0u) | (same ? 2u : 0u) | (literal ? 4u : 0u));
    return FX_OK;
}
