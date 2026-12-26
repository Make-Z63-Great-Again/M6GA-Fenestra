/* camera.controls.fn3 v1 platform primitives and non-layout-table operations. */
#include "fn3_internal.h"

#include "../../common/port_media.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
#ifdef FX_CARD_PORT_INPUTS
#include "platform_port_profile.h"
#endif
#include "fenestra_port_card_shim.h"
#endif

#if defined(FX_CARD_PORT_INPUTS) || (defined(__aarch64__) && defined(FX_FREESTANDING))
extern int fx_z63_app_ready(void);
extern const uint8_t fx_z63_fn3_report[] __attribute__((visibility("hidden")));
extern const uint8_t fx_z63_fn3_report_end[] __attribute__((visibility("hidden")));
#endif

uint32_t fxi_fn3_report_size(void)
{
#if defined(FX_CARD_PORT_INPUTS) || (defined(__aarch64__) && defined(FX_FREESTANDING))
    return (uint32_t)((uintptr_t)fx_z63_fn3_report_end - (uintptr_t)fx_z63_fn3_report);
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
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_Z63_SHUTDOWN_CLEANUP)
    if (!fx_z63_app_ready() || fx_port_media_removed() ||
        fx_card_port_boot_status() != FX_CARD_MOUNT_READY) return 0;
#elif defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!fx_z63_app_ready() || fx_card_boot_mount_state(0) != FX_CARD_MOUNT_READY)
        return 0;
#endif
    if (fx_port_media_removed()) return 0;
    if (ops_set && ops->boot_aborted && ops->boot_aborted(ops->ctx)) return 0;
    if (ops_set && ops->app_ready) return ops->app_ready(ops->ctx) != 0;
#if (defined(FX_CARD_PORT_INPUTS) && defined(FX_Z63_SHUTDOWN_CLEANUP)) || \
    (defined(__aarch64__) && defined(FX_FREESTANDING))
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
    if (!st.enabled) atomic_store_explicit(&report_slot[0], 0u, memory_order_release);
    atomic_store_explicit(&report_slot[1], st.latch, memory_order_release);
    if (st.enabled) atomic_store_explicit(&report_slot[0], 1u, memory_order_release);
    return FX_OK;
}

/* Assignments exercised by the C2.01 native OK handlers for these keys.
 * An unchanged live value is never submitted to the setter. */
static int value_allowed(uint32_t slot, uint32_t value)
{
    if (value == 0u) return 1;
    if (slot == 1u) return value == 24u;
    if (value == 18u || value == 34u) return 1;
    return slot == 0u && (value == 4u || value == 9u || value == 39u);
}

#ifdef FX_CARD_PORT_INPUTS
static FxResult check_assignments(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                  const uint8_t *record, int saving);
#include "fn3_storage.h"
#endif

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
#ifdef FX_CARD_PORT_INPUTS
    return cfg_load_native(a);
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
#ifdef FX_CARD_PORT_INPUTS
    FxResult rc = cfg_store_native(ops, ops_set, q, save_diag);
    save_diag->rc = (uint32_t)rc;
    return rc;
#else
    return FX_CAPABILITY;
#endif
}

/* All accesses are serialized by the Fn3 service lock. A slot belongs to
 * this lease only while it still contains our last verified write. */
static const uint32_t setting_keys[3] = {Z63_FN3_KEY_F2, Z63_FN3_KEY_F3, Z63_FN3_KEY_G2};
static struct {
    uint32_t saved[3], applied[3], observed[3], mask, seen;
#ifdef FX_CARD_PORT_INPUTS
    uint32_t baseline[3];
#endif
} managed;

#if defined(__aarch64__) && defined(FX_FREESTANDING) && defined(FX_CARD_PORT_INPUTS)
#include "fenestra_nvm_guard.h"
#include "photo_enhance_addrs.h"
static uint32_t setting_read(void *ctx, uint32_t key)
{
    (void)ctx;
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_PE_STOCK_SETTING_GET)(key);
}

static uint32_t setting_write(void *ctx, uint32_t key, uint32_t value)
{
    (void)ctx;
    if (!fx_port_nvm_guard_active() || !fx_z63_app_ready() ||
        FW_AT(uint32_t, Z63_PE_STOCK_SET) != Z63_PE_STOCK_SET_W) return 0u;
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_PE_STOCK_SET)(key, value);
}
#endif

static FxResult settings_io(const FxZ63Fn3Ops *ops, uint32_t ops_set, FxZ63Fn3Ops *io)
{
    if (ops_set) {
        *io = *ops;
        return io->setting_get ? FX_OK : FX_CAPABILITY;
    }
#if defined(__aarch64__) && defined(FX_FREESTANDING) && defined(FX_CARD_PORT_INPUTS)
    if (!fx_port_nvm_guard_active() || !fx_z63_app_ready() ||
        FW_AT(uint32_t, Z63_PE_STOCK_SETTING_GET) != Z63_PE_STOCK_SETTING_GET_W ||
        FW_AT(uint32_t, Z63_PE_STOCK_SET) != Z63_PE_STOCK_SET_W) return FX_STALE;
    io->ctx = 0;
    io->setting_get = setting_read;
    io->setting_set = setting_write;
    return FX_OK;
#else
    return FX_CAPABILITY;
#endif
}

#ifdef FX_CARD_PORT_INPUTS
/* A first assignment requires an observed change, including a change to zero.
 * A stale poll or a caller-supplied bitmap cannot authorize a new slot. */
static FxResult check_assignments(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                  const uint8_t *record, int saving)
{
    if (!managed.seen) return FX_STATE;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK) return rc;
    uint32_t mask = loaded_bytes == 28u ? loaded[9] : 0u;
    for (uint32_t i = 0; i < 3u; ++i) {
        uint32_t bit = 1u << i;
        if (saving && managed.baseline[i] != managed.observed[i]) mask |= bit;
        if (!(record[9] & bit)) continue;
        uint32_t value;
        memcpy(&value, record + 12u + 4u * i, 4u);
        if (saving && value != managed.observed[i]) return FX_ARGUMENT;
        if (io.setting_get(io.ctx, setting_keys[i]) != value) return FX_STALE;
    }
    return record[9] == mask ? FX_OK : FX_ARGUMENT;
}

FxResult fxi_fn3_check_report(const FxZ63Fn3Ops *ops, uint32_t ops_set)
{
    if (!record_enabled(loaded, loaded_bytes)) return FX_CAPABILITY;
    if (!primary_current()) return FX_STALE;
    return loaded_bytes == 1u ? FX_OK : check_assignments(ops, ops_set, loaded, 0);
}
#endif

int fxi_fn3_settings_held(void) { return managed.mask != 0u; }

FxResult fxi_fn3_restore_settings(const FxZ63Fn3Ops *ops, uint32_t ops_set)
{
    managed.seen = 0u;
#ifdef FX_CARD_PORT_INPUTS
    loaded_bytes = 0u;
#endif
    if (!managed.mask) return FX_OK;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK || !io.setting_set) return FX_CAPABILITY;
    for (uint32_t i = 3u; i-- > 0u;) {
        uint32_t bit = 1u << i;
        if (!(managed.mask & bit)) continue;
        uint32_t key = setting_keys[i];
        uint32_t live = io.setting_get(io.ctx, key);
        if (live == UINT32_MAX) continue; /* Unknown, retry under the same lease. */
        if (live == managed.applied[i]) {
            if (io.setting_set(io.ctx, key, managed.saved[i]) != 1u ||
                io.setting_get(io.ctx, key) != managed.saved[i]) continue;
        }
        managed.mask &= ~bit;
    }
    return managed.mask ? FX_IO : FX_OK;
}

FxResult fxi_fn3_op_settings_get(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    if (!fxi_fn3_app_ready(ops, ops_set)) return FX_STATE;
    if (q->bytes != sizeof(setting_keys) || memcmp(q->data, setting_keys, sizeof(setting_keys)))
        return FX_ARGUMENT;
#ifdef FX_CARD_PORT_INPUTS
    uint32_t first = !managed.seen;
#endif
    managed.seen = 0u;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK) return rc;
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t v = io.setting_get(io.ctx, setting_keys[i]);
        if (v == UINT32_MAX) return FX_IO;
        if ((managed.mask & (1u << i)) && v != managed.applied[i]) managed.mask &= ~(1u << i);
        a->value[i] = managed.observed[i] = v;
    }
#ifdef FX_CARD_PORT_INPUTS
    if (first) memcpy(managed.baseline, managed.observed, sizeof(managed.baseline));
#endif
    managed.seen = 1u;
    return FX_OK;
}

FxResult fxi_fn3_op_settings_set(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const FxServiceRequest *q)
{
    if (!fxi_fn3_app_ready(ops, ops_set)) return FX_STATE;
    FxZ63Fn3Setting settings[3];
    if (q->bytes != sizeof(settings)) return FX_ARGUMENT;
    if (!fx_z63_fn3_sites_present()) return FX_CAPABILITY;
    memcpy(settings, q->data, sizeof(settings));
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (settings[i].key != setting_keys[i] ||
            (settings[i].value != managed.observed[i] && !value_allowed(i, settings[i].value)))
            return FX_ARGUMENT;
    }
    if (!managed.seen || managed.mask) return FX_STATE;
#ifdef FX_CARD_PORT_INPUTS
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (settings[i].value != managed.observed[i] &&
            !cfg_authorizes(i, settings[i].value)) return FX_CAPABILITY;
    }
    if (!primary_current()) return FX_STALE;
#endif
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK || !io.setting_set) return FX_CAPABILITY;
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t key = setting_keys[i], want = settings[i].value;
        uint32_t old = io.setting_get(io.ctx, key);
        if (old != managed.observed[i]) { rc = FX_STALE; break; }
        if (old == want) continue;
        if (!value_allowed(i, old)) { rc = FX_STALE; break; }
        /* A failed setter can still have written want. An unrelated third
         * value never belongs to us. Recheck an unreadable result on undo. */
        managed.saved[i] = old;
        uint32_t result = io.setting_set(io.ctx, key, want);
        uint32_t actual = io.setting_get(io.ctx, key);
        if (actual == want || actual == UINT32_MAX) {
            managed.applied[i] = want;
            managed.mask |= 1u << i;
        }
        if (result != 1u || actual != want) { rc = FX_IO; break; }
    }
    if (rc != FX_OK && fxi_fn3_restore_settings(ops, ops_set) != FX_OK) return FX_IO;
    return rc;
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
#ifdef FX_CARD_PORT_INPUTS
    status_out->diag_step = save_diag->step;
    status_out->diag_rc = save_diag->rc;
    status_out->diag_bytes = save_diag->bytes;
#else
    save_diag->step = st.diag_step;
    save_diag->rc = st.diag_rc;
    save_diag->bytes = st.diag_bytes;
#endif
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
