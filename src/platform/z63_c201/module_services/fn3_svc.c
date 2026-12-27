/* camera.controls.fn3 v1 PIE-safe FxZ63ModuleService for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_fn3.{c,h},
 * fn3.h, and fn3_report.S.
 *
 * Security & repo hygiene:
 * - Generated firmware layout tables (fn3_sites.h) are never committed to the
 *   repository and are guarded with __has_include("fn3_sites.h"). When absent,
 *   all layout-gated mutation ops fail closed with FX_CAPABILITY without
 *   blocking compilation.
 * - All firmware address boundaries reside in fn3_addrs.h (R-ARCH-11). */
#include "fn3_internal.h"

#if __has_include("fn3_sites.h")
#include "fn3_sites.h"
#endif
#if defined(FN3_INPUT_ROUTE_ID) && defined(FX_CARD_PORT_INPUTS)
#include "fn3_route.h"
#define FN3_HAS_ROUTE 1u
#else
#define FN3_HAS_ROUTE 0u
#endif
/* The legacy tables are test fixtures only. They never grant the production
 * input route permission to write code, page descriptors or menu data. */
#if __has_include("fn3_sites.h") && !defined(FN3_INPUT_ROUTE_ID) && !defined(FX_FREESTANDING)
#define FN3_HAS_SITES 1u
#define FN3_COUNT(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))
#else
#define FN3_HAS_SITES 0u
#endif

extern const FxZ63ModuleService fx_z63_fn3_service;

/* Zero-initialized .bss state (no absolute pointer relocations, PIE-safe). */
static _Atomic uint32_t s_fn3_lock;
static FxZ63Fn3SaveDiag s_fn3_save_diag;
__attribute__((visibility("hidden"))) _Atomic uint32_t fx_z63_fn3_report_slot_ram[2];
#define s_fn3_report fx_z63_fn3_report_slot_ram
static _Atomic uint32_t s_fn3_stop_pending;
static void fn3_stop(void);
static struct {
    uint64_t va;
    uint32_t stock;
    uint32_t value;
} s_fn3_saved[FN3_SAVED_WORDS];
static uint32_t s_fn3_saved_count;
static uint32_t s_fn3_saved_owner;
static uint32_t s_fn3_saved_generation;
static uint32_t s_fn3_code_live;
static FxZ63Fn3Ops s_fn3_ops;
static uint32_t s_fn3_ops_set;

/* Published plugin status snapshot (queried locally or by future UI wiring). */
static FxZ63Fn3Status s_fn3_status;

static int fn3_take(void)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&s_fn3_lock, 1u, memory_order_acquire)) {
        if (++tries >= FN3_LOCK_TRIES)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void fn3_give(void)
{
    atomic_store_explicit(&s_fn3_lock, 0u, memory_order_release);
}

uint32_t fx_z63_fn3_sites_present(void)
{
#if FN3_HAS_ROUTE
    return (uint32_t)fn3_route_owned();
#else
    return FN3_HAS_SITES;
#endif
}

const FxZ63Fn3SaveDiag *fx_z63_fn3_save_diag(void)
{
    return &s_fn3_save_diag;
}

void fx_z63_fn3_status_snapshot(FxZ63Fn3Status *out)
{
    if (!out)
        return;
    if (!fn3_take()) {
        memset(out, 0, sizeof(*out));
        return;
    }
    memcpy(out, &s_fn3_status, sizeof(*out));
    fn3_give();
}

uint32_t *fx_z63_fn3_report_slot(void)
{
    return (uint32_t *)s_fn3_report;
}

void fx_z63_fn3_set_ops(const FxZ63Fn3Ops *ops)
{
    if (!fn3_take())
        return;
    if (ops) {
        memcpy(&s_fn3_ops, ops, sizeof(s_fn3_ops));
        s_fn3_ops_set = 1u;
    } else {
        memset(&s_fn3_ops, 0, sizeof(s_fn3_ops));
        s_fn3_ops_set = 0u;
    }
    fn3_give();
}

#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
void fx_z63_fn3_test_reset(void)
{
    atomic_store_explicit(&s_fn3_lock, 0u, memory_order_release);
    atomic_store(&s_fn3_stop_pending, 0u);
    (void)fxi_fn3_restore_settings(&s_fn3_ops, s_fn3_ops_set);
    memset(&s_fn3_save_diag, 0, sizeof(s_fn3_save_diag));
    atomic_store_explicit(&s_fn3_report[0], 0u, memory_order_release);
    atomic_store_explicit(&s_fn3_report[1], 0u, memory_order_release);
    memset(s_fn3_saved, 0, sizeof(s_fn3_saved));
    s_fn3_saved_count = 0u;
    s_fn3_saved_owner = 0u;
    s_fn3_saved_generation = 0u;
    s_fn3_code_live = 0u;
    memset(&s_fn3_ops, 0, sizeof(s_fn3_ops));
    s_fn3_ops_set = 0u;
    memset(&s_fn3_status, 0, sizeof(s_fn3_status));
}
#endif

#include "fn3_legacy.h"

static uint32_t saved_index(uint64_t va)
{
    uint32_t i = 0u;
    while (i < s_fn3_saved_count && s_fn3_saved[i].va != va)
        ++i;
    return i;
}

static int held_by_other(const FxPlatformOwner *owner)
{
    return (s_fn3_saved_count || s_fn3_code_live || fxi_fn3_settings_held() ||
            atomic_load(&s_fn3_report[0])) && s_fn3_saved_owner &&
        (owner->owner != s_fn3_saved_owner || owner->generation != s_fn3_saved_generation);
}

static void claim(const FxPlatformOwner *owner)
{
    s_fn3_saved_owner = owner->owner;
    s_fn3_saved_generation = owner->generation;
}

static FxResult op_code_write(const FxServiceRequest *q)
{
    if (q->bytes < 16u || q->bytes > 16u + FX_Z63_FN3_CODE_CHUNK_MAX)
        return FX_ARGUMENT;
    uint64_t va = 0u;
    uint32_t bytes = 0u, reserved = 0u;
    memcpy(&va, q->data, 8u);
    memcpy(&bytes, q->data + 8u, 4u);
    memcpy(&reserved, q->data + 12u, 4u);
    if (reserved || !bytes || bytes > FX_Z63_FN3_CODE_CHUNK_MAX ||
        q->bytes != 16u + bytes || (va & 3ULL))
        return FX_ARGUMENT;
    if (!FN3_HAS_SITES)
        return FX_CAPABILITY;
    if (!code_range_ok(va, bytes) || !fxi_fn3_code_writable(&s_fn3_ops, s_fn3_ops_set, va, bytes))
        return FX_ARGUMENT;
    return fxi_fn3_code_write(&s_fn3_ops, s_fn3_ops_set, va, q->data + 16u, bytes);
}

static FxResult set_report(const FxPlatformOwner *owner, const FxServiceRequest *q)
{
    if (q->bytes != sizeof(FxZ63Fn3ReportState)) return FX_ARGUMENT;
    FxZ63Fn3ReportState state;
    memcpy(&state, q->data, sizeof(state));
    if (state.reserved[0] || state.reserved[1] || state.enabled > 1u || state.latch > 1u)
        return FX_ARGUMENT;
    if (held_by_other(owner)) return FX_BUSY;
#if FN3_HAS_ROUTE
    if (state.latch) return FX_ARGUMENT; /* Only the input filter owns this bit. */
    if (state.enabled) {
        FxResult checked = fxi_fn3_check_report(&s_fn3_ops, s_fn3_ops_set);
        if (checked != FX_OK) return checked;
    }
#endif
    FxResult rc = fxi_fn3_op_set_report(s_fn3_report, q);
    if (rc == FX_OK && state.enabled) claim(owner);
    if (rc != FX_OK || state.enabled || state.latch) return rc;
    s_fn3_status.applied = s_fn3_status.cfg_ready = 0u;
    s_fn3_status.state = 0;
    rc = fxi_fn3_restore_settings(&s_fn3_ops, s_fn3_ops_set);
    if (rc != FX_OK) atomic_store(&s_fn3_stop_pending, 1u);
    return rc;
}

static void fn3_detach_locked(const FxPlatformOwner *owner)
{
    if (!owner || owner->owner != s_fn3_saved_owner ||
        owner->generation != s_fn3_saved_generation)
        return;
#if FN3_HAS_SITES
    if (s_fn3_code_live && !ops_boot_aborted()) {
        s_fn3_code_live = 0u;
        for (uint32_t i = 0u; i < FN3_COUNT(fn3_sites); ++i) {
            const FxZ63Fn3Site *site = &fn3_sites[i];
            const volatile uint8_t *v = fw_view(site->va, 4u);
            if (!v) {
                s_fn3_code_live = 1u;
                continue;
            }
            uint32_t cur = 0u;
            memcpy(&cur, (const void *)(uintptr_t)v, 4u);
            if (cur == site->target &&
                fxi_fn3_code_write(&s_fn3_ops, s_fn3_ops_set, site->va, &site->stock, 4u) != FX_OK)
                s_fn3_code_live = 1u;
        }
        if (s_fn3_code_live) {
            s_fn3_saved_owner = 0u;
            return;
        }
    }
#else
    s_fn3_code_live = 0u;
#endif
    while (s_fn3_saved_count) {
        uint32_t i = --s_fn3_saved_count;
        if (fw_writable(s_fn3_saved[i].va, 4u)) {
            const volatile uint8_t *v = fw_view(s_fn3_saved[i].va, 4u);
            if (!v)
                continue;
            _Atomic uint32_t *word = (_Atomic uint32_t *)(uintptr_t)v;
            if (atomic_load_explicit(word, memory_order_acquire) == s_fn3_saved[i].value)
                atomic_store_explicit(word, s_fn3_saved[i].stock, memory_order_release);
        }
    }
    if (!fxi_fn3_settings_held()) {
        s_fn3_saved_owner = 0u;
        s_fn3_saved_generation = 0u;
    }
}

static FxResult op_store_words(const FxPlatformOwner *owner, const FxServiceRequest *q)
{
    if (!q->bytes || q->bytes > FX_Z63_FN3_BATCH_MAX * (uint32_t)sizeof(FxZ63Fn3Word) ||
        q->bytes % (uint32_t)sizeof(FxZ63Fn3Word))
        return FX_ARGUMENT;
    uint32_t count = q->bytes / (uint32_t)sizeof(FxZ63Fn3Word);
    FxZ63Fn3Word words[FX_Z63_FN3_BATCH_MAX];
    memcpy(words, q->data, q->bytes);
    for (uint32_t i = 0u; i < count; ++i) {
        if (words[i].reserved)
            return FX_ARGUMENT;
    }
    if (!FN3_HAS_SITES)
        return FX_CAPABILITY;
    for (uint32_t i = 0u; i < count; ++i) {
        if (!store_word_ok(words[i].va, words[i].value))
            return FX_ARGUMENT;
    }
    if (held_by_other(owner))
        return FX_BUSY;
    uint32_t fresh = 0u;
    for (uint32_t i = 0u; i < count; ++i)
        fresh += saved_index(words[i].va) == s_fn3_saved_count ? 1u : 0u;
    if (fresh > FN3_SAVED_WORDS - s_fn3_saved_count)
        return FX_BUSY;
    for (uint32_t i = 0u; i < count; ++i) {
        if (!fw_writable(words[i].va, 4u) || !fw_view(words[i].va, 4u))
            return FX_CAPABILITY;
    }
    claim(owner);
    for (uint32_t i = 0u; i < count; ++i) {
        const volatile uint8_t *v = fw_view(words[i].va, 4u);
        _Atomic uint32_t *word = (_Atomic uint32_t *)(uintptr_t)v;
        uint32_t slot = saved_index(words[i].va);
        if (slot == s_fn3_saved_count) {
            s_fn3_saved[slot].va = words[i].va;
            s_fn3_saved[slot].stock = atomic_load_explicit(word, memory_order_acquire);
            ++s_fn3_saved_count;
        }
        s_fn3_saved[slot].value = words[i].value;
        atomic_store_explicit(word, words[i].value, memory_order_release);
    }
    return FX_OK;
}

static FxResult op_patch_many(const FxPlatformOwner *owner, const FxServiceRequest *q)
{
    if (!q->bytes || q->bytes > FX_Z63_FN3_BATCH_MAX * (uint32_t)sizeof(FxZ63Fn3Patch) ||
        q->bytes % (uint32_t)sizeof(FxZ63Fn3Patch))
        return FX_ARGUMENT;
    if (!FN3_HAS_SITES)
        return FX_CAPABILITY;
    uint32_t count = q->bytes / (uint32_t)sizeof(FxZ63Fn3Patch);
    FxZ63Fn3Patch patches[FX_Z63_FN3_BATCH_MAX];
    memcpy(patches, q->data, q->bytes);
    for (uint32_t i = 0u; i < count; ++i) {
        if (!patch_ok(&patches[i]))
            return FX_ARGUMENT;
        const volatile uint8_t *v = fw_view(patches[i].va, 4u);
        if (!v)
            return FX_STATE;
        uint32_t cur = 0u;
        memcpy(&cur, (const void *)(uintptr_t)v, 4u);
        if (cur != patches[i].expected && cur != patches[i].target)
            return FX_STALE;
    }
    if (held_by_other(owner))
        return FX_BUSY;
    claim(owner);
    s_fn3_code_live = 1u;
    for (uint32_t i = 0u; i < count; ++i) {
        const volatile uint8_t *v = fw_view(patches[i].va, 4u);
        if (!v)
            return FX_STATE;
        uint32_t cur = 0u;
        memcpy(&cur, (const void *)(uintptr_t)v, 4u);
        if (cur == patches[i].target)
            continue;
        if (!fxi_fn3_code_writable(&s_fn3_ops, s_fn3_ops_set, patches[i].va, 4u))
            return FX_CAPABILITY;
        FxResult res = fxi_fn3_code_write(&s_fn3_ops, s_fn3_ops_set, patches[i].va,
                                          &patches[i].target, 4u);
        if (res != FX_OK)
            return res;
    }
    return FX_OK;
}

static FxResult fn3_check_request(const FxPlatformOwner *owner, uint32_t op,
                                  const FxServiceRequest *q)
{
    if (held_by_other(owner)) return FX_BUSY;
#if FN3_HAS_ROUTE
    /* Deactivation is always available to the lease, even after a lost
     * gate or route. A production input module has no address-based ops. */
    if ((op < FX_Z63_FN3_SET_REPORT || op > FX_Z63_FN3_REPORT_SIZE) && op != FX_Z63_FN3_ASSIGN) {
        return FX_CAPABILITY;
    }
    int off = op == FX_Z63_FN3_SET_REPORT && q->bytes == sizeof(FxZ63Fn3ReportState) &&
              !q->data[0] && !q->data[1] && !q->data[2] && !q->data[3];
    if (op == FX_Z63_FN3_PUBLISH_STATUS && q->bytes == sizeof(FxZ63Fn3Status)) {
        FxZ63Fn3Status status;
        memcpy(&status, q->data, sizeof(status));
        off = !status.applied && status.state <= 0 && !status.cfg_ready;
        if (status.applied != atomic_load(&s_fn3_report[0])) return FX_STATE;
    }
    if (!off && (!fn3_authorized(owner) || !fxi_fn3_app_ready(&s_fn3_ops, s_fn3_ops_set) ||
                 !fn3_route_owned() || atomic_load(&s_fn3_stop_pending))) {
        atomic_store(&s_fn3_stop_pending, 1u);
        return FX_INTERRUPTED;
    }
    if (op == FX_Z63_FN3_SETTINGS_SET && atomic_load(&s_fn3_report[0])) {
        return FX_STATE;
    }
#else
    (void)op;
    (void)q;
#endif
    return FX_OK;
}

static FxResult fn3_dispatch(const FxPlatformOwner *owner, uint32_t op,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    FxResult res = FX_ARGUMENT;
    switch (op) {
    case FX_Z63_FN3_READ:           res = fxi_fn3_op_read_words(q, a); break;
    case FX_Z63_FN3_CODE_WRITABLE:  res = fxi_fn3_op_code_writable(&s_fn3_ops, s_fn3_ops_set, q, a); break;
    case FX_Z63_FN3_CODE_WRITE:     res = op_code_write(q); break;
    case FX_Z63_FN3_INSTALL_REPORT: res = FX_CAPABILITY; break; /* PIE route only */
    case FX_Z63_FN3_STORE_WORDS:    res = op_store_words(owner, q); break;
    case FX_Z63_FN3_PATCH_MANY:     res = op_patch_many(owner, q); break;
    case FX_Z63_FN3_SET_REPORT:     res = set_report(owner, q); break;
    case FX_Z63_FN3_CFG_LOAD:       res = fxi_fn3_op_cfg_load(&s_fn3_ops, s_fn3_ops_set, q, a); break;
    case FX_Z63_FN3_CFG_STORE:      res = fxi_fn3_op_cfg_store(&s_fn3_ops, s_fn3_ops_set, &s_fn3_save_diag, q); break;
    case FX_Z63_FN3_SETTINGS_GET:   res = fxi_fn3_op_settings_get(&s_fn3_ops, s_fn3_ops_set, q, a); break;
    case FX_Z63_FN3_SETTINGS_SET:
        res = fxi_fn3_op_settings_set(&s_fn3_ops, s_fn3_ops_set, q);
        if (fxi_fn3_settings_held()) claim(owner);
        break;
#if FN3_HAS_ROUTE
    case FX_Z63_FN3_ASSIGN: {
        uint32_t slot, index;
        if (!s_fn3_status.cfg_ready) { res = FX_STATE; break; }
        if (atomic_load(&s_fn3_report[1])) { res = FX_BUSY; break; }
        res = fx_z63_fn3_choice(owner, q, &slot, &index);
        if (res != FX_OK) break;
        /* No chord may run with a half-applied assignment. The WLM
         * arms again only after receiving the committed record. */
        atomic_store(&s_fn3_report[0], 0u);
        claim(owner);
        s_fn3_save_diag = (FxZ63Fn3SaveDiag){0};
        res = fxi_fn3_assign(&s_fn3_ops, s_fn3_ops_set, slot, index, &s_fn3_save_diag, a);
        if (res == FX_BUSY || res == FX_EMPTY) res = FX_IO;
        s_fn3_save_diag.rc = (uint32_t)res;
        if (res != FX_OK) {
            s_fn3_status.cfg_save_rc = s_fn3_status.diag_rc = (uint32_t)res;
            s_fn3_status.diag_step = s_fn3_save_diag.step;
            s_fn3_status.diag_bytes = s_fn3_save_diag.bytes;
            atomic_store(&s_fn3_stop_pending, 1u);
        }
        break;
    }
#endif
    case FX_Z63_FN3_PUBLISH_STATUS: res = fxi_fn3_op_publish_status(&s_fn3_status, &s_fn3_save_diag, q); break;
    case FX_Z63_FN3_REPORT_SIZE:
        if (!q->bytes) {
            a->value[0] = fx_z63_fn3_sites_present() ? fxi_fn3_report_size() : 0u;
#if FN3_HAS_ROUTE
            res = a->value[0] >= 16u && a->value[0] <= 256u && !(a->value[0] & 7u)
                ? FX_OK : FX_CAPABILITY;
#else
            res = FN3_HAS_SITES ? FX_OK : FX_CAPABILITY;
#endif
        }
        break;
    case FX_Z63_FN3_REPORT_STATE:   res = fxi_fn3_op_report_state(q, a); break;
    case FX_Z63_FN3_BLOCK_STATE:    res = fxi_fn3_op_block_state(q, a); break;
    default:                        res = FX_ARGUMENT; break;
    }
    return res;
}

static FxResult fn3_call(FxPlatformOwner *owner, uint32_t op,
                         const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_Z63_FN3_REPORT_SIZE && a) {
        /* Never expose a stale route ID on missing sites or early errors. */
        a->bytes = 0u;
        a->value[0] = a->value[1] = a->value[2] = 0u;
    }
    if (!fx_z63_service_master_allowed())
        return FX_INTERRUPTED;
    if (!owner || !owner->owner || !q || !a || q->arg[3])
        return FX_ARGUMENT;
#if !FN3_HAS_ROUTE && (defined(FX_CARD_PORT_INPUTS) || defined(FX_FREESTANDING))
    /* No production route means no service, including configuration reads.
     * Standalone host fixtures may still exercise the legacy primitives. */
    return FX_CAPABILITY;
#endif
    if (!fn3_take())
        return FX_BUSY;
    a->bytes = 0u;
    FxResult res = fn3_check_request(owner, op, q);
    if (res != FX_OK) goto done;
    res = fn3_dispatch(owner, op, q, a);
#if FN3_HAS_ROUTE
    /* Losing the primary or the medium revokes the report in this call.
     * The owning worker may never get another tick after removal. */
    if (res == FX_STALE || (op == FX_Z63_FN3_CFG_STORE &&
        (res == FX_STATE || res == FX_EMPTY || !fxi_fn3_app_ready(&s_fn3_ops, s_fn3_ops_set)))) {
        if (op == FX_Z63_FN3_CFG_STORE) {
            s_fn3_status.cfg_save_rc = s_fn3_status.diag_rc = (uint32_t)res;
            s_fn3_status.diag_step = s_fn3_save_diag.step;
            s_fn3_status.diag_bytes = s_fn3_save_diag.bytes;
        }
        atomic_store(&s_fn3_stop_pending, 1u);
    }
#endif
done:
    fn3_give();
    if (atomic_load(&s_fn3_stop_pending)) {
        fn3_stop();
        if (res == FX_OK) res = FX_INTERRUPTED;
    }
#if FN3_HAS_ROUTE
    if (op == FX_Z63_FN3_REPORT_SIZE && res == FX_OK) {
        a->value[1] = FN3_INPUT_ROUTE_ID;
        a->value[2] = FX_Z63_FN3_PICKER_V1;
    }
#endif
    return res;
}

static void fn3_stop(void)
{
    atomic_store(&s_fn3_stop_pending, 1u);
    atomic_store(&s_fn3_report[0], 0u);
    atomic_store(&s_fn3_report[1], 0u);
    if (!fn3_take()) return;
    atomic_store(&s_fn3_stop_pending, 0u);
    atomic_store_explicit(&s_fn3_report[0], 0u, memory_order_release);
    atomic_store_explicit(&s_fn3_report[1], 0u, memory_order_release);
    s_fn3_status.applied = 0u;
    s_fn3_status.state = 0;
    s_fn3_status.cfg_ready = 0u;
    s_fn3_status.cfg_enabled = s_fn3_status.cfg_valid_mask = 0u;
    memset(s_fn3_status.cfg_values, 0, sizeof(s_fn3_status.cfg_values));
    FxPlatformOwner owner = {0};
    owner.owner = s_fn3_saved_owner;
    owner.generation = s_fn3_saved_generation;
    if (fxi_fn3_restore_settings(&s_fn3_ops, s_fn3_ops_set) != FX_OK) {
        s_fn3_status.state = -(int32_t)FX_IO;
        atomic_store(&s_fn3_stop_pending, 1u);
    }
    fn3_detach_locked(&owner);
    fn3_give();
}

void fx_z63_fn3_tick(void)
{
    if (atomic_load(&s_fn3_stop_pending)) { fn3_stop(); return; }
#if FN3_HAS_ROUTE
    /* A live card transaction can take longer than one service tick. */
    if (atomic_exchange_explicit(&s_fn3_lock, 1u, memory_order_acquire)) return;
    if (!atomic_load(&s_fn3_report[0]) && !fxi_fn3_settings_held()) { fn3_give(); return; }
    FxPlatformOwner owner = {.owner = s_fn3_saved_owner, .generation = s_fn3_saved_generation};
    int stop = !fn3_authorized(&owner) || !fn3_route_owned() ||
               !fxi_fn3_app_ready(&s_fn3_ops, s_fn3_ops_set);
    fn3_give();
    if (stop) fn3_stop();
#endif
}

const FxZ63ModuleService fx_z63_fn3_service = {
    .call = fn3_call,
    .stop = fn3_stop,
};
