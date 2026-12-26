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
#define FN3_HAS_SITES 1u
#define FN3_COUNT(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))
#else
#define FN3_HAS_SITES 0u
#define FN3_REPORT_SITE 0u
#endif

extern const FxZ63ModuleService fx_z63_fn3_service;

/* Zero-initialized .bss state (no absolute pointer relocations, PIE-safe). */
static _Atomic uint32_t s_fn3_lock;
static FxZ63Fn3SaveDiag s_fn3_save_diag;
static _Atomic uint32_t s_fn3_report[2];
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
    return FN3_HAS_SITES;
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

#if FN3_HAS_SITES
static int ops_boot_aborted(void)
{
    if (s_fn3_ops_set && s_fn3_ops.boot_aborted)
        return s_fn3_ops.boot_aborted(s_fn3_ops.ctx) != 0;
    return 0;
}
#endif

static int store_word_ok(uint64_t va, uint32_t value)
{
#if FN3_HAS_SITES
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_page_words); ++i) {
        if (fn3_page_words[i].va == va)
            return value == fn3_page_words[i].stock || value == fn3_page_words[i].target;
    }
    return 0;
#else
    (void)va;
    (void)value;
    return 0;
#endif
}

static int code_range_ok(uint64_t va, uint32_t bytes)
{
#if FN3_HAS_SITES
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_blobs); ++i) {
        if (va >= fn3_blobs[i].va && bytes <= fn3_blobs[i].bytes &&
            va - fn3_blobs[i].va <= fn3_blobs[i].bytes - bytes)
            return 1;
    }
    return 0;
#else
    (void)va;
    (void)bytes;
    return 0;
#endif
}

static int patch_ok(const FxZ63Fn3Patch *patch)
{
#if FN3_HAS_SITES
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_sites); ++i) {
        const FxZ63Fn3Site *site = &fn3_sites[i];
        if (site->va == patch->va) {
            return (patch->expected == site->stock && patch->target == site->target) ||
                (patch->expected == site->target && patch->target == site->stock);
        }
    }
    return 0;
#else
    (void)patch;
    return 0;
#endif
}

static uint32_t saved_index(uint64_t va)
{
    uint32_t i = 0u;
    while (i < s_fn3_saved_count && s_fn3_saved[i].va != va)
        ++i;
    return i;
}

static int held_by_other(const FxPlatformOwner *owner)
{
    return (s_fn3_saved_count || s_fn3_code_live) && s_fn3_saved_owner &&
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

static FxResult op_install_report(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range req;
    memcpy(&req, q->data, sizeof(req));
    if (req.reserved)
        return FX_ARGUMENT;
#if FN3_HAS_SITES && defined(__aarch64__) && defined(FX_FREESTANDING)
    uint32_t size = fxi_fn3_report_size();
    const uint8_t *report = fxi_fn3_report_bytes();
    if (!report || size < 16u || size > 256u || req.va != FN3_REPORT_SITE ||
        !fxi_fn3_code_writable(&s_fn3_ops, s_fn3_ops_set, req.va, size))
        return FX_ARGUMENT;
    FxResult res = fxi_fn3_code_write(&s_fn3_ops, s_fn3_ops_set, req.va, report, size);
    if (res != FX_OK)
        return res;
    uint64_t state_va = (uint64_t)(uintptr_t)&s_fn3_report[0];
    res = fxi_fn3_code_write(&s_fn3_ops, s_fn3_ops_set, req.va + size - 8u, &state_va, 8u);
    if (res != FX_OK)
        return res;
    a->value[0] = size;
    return FX_OK;
#else
    (void)a;
    return FX_CAPABILITY;
#endif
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
    s_fn3_saved_owner = 0u;
    s_fn3_saved_generation = 0u;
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

static FxResult fn3_call(FxPlatformOwner *owner, uint32_t op,
                         const FxServiceRequest *q, FxServiceReply *a)
{
    if (!fx_z63_service_master_allowed())
        return FX_INTERRUPTED;
    if (!owner || !q || !a || q->arg[3])
        return FX_ARGUMENT;
    if (!fn3_take())
        return FX_BUSY;
    a->bytes = 0u;
    FxResult res = FX_ARGUMENT;
    switch (op) {
    case FX_Z63_FN3_READ:           res = fxi_fn3_op_read_words(q, a); break;
    case FX_Z63_FN3_CODE_WRITABLE:  res = fxi_fn3_op_code_writable(&s_fn3_ops, s_fn3_ops_set, q, a); break;
    case FX_Z63_FN3_CODE_WRITE:     res = op_code_write(q); break;
    case FX_Z63_FN3_INSTALL_REPORT: res = op_install_report(q, a); break;
    case FX_Z63_FN3_STORE_WORDS:    res = op_store_words(owner, q); break;
    case FX_Z63_FN3_PATCH_MANY:     res = op_patch_many(owner, q); break;
    case FX_Z63_FN3_SET_REPORT:     res = fxi_fn3_op_set_report(s_fn3_report, q); break;
    case FX_Z63_FN3_CFG_LOAD:       res = fxi_fn3_op_cfg_load(&s_fn3_ops, s_fn3_ops_set, q, a); break;
    case FX_Z63_FN3_CFG_STORE:      res = fxi_fn3_op_cfg_store(&s_fn3_ops, s_fn3_ops_set, &s_fn3_save_diag, q); break;
    case FX_Z63_FN3_SETTINGS_GET:   res = fxi_fn3_op_settings_get(&s_fn3_ops, s_fn3_ops_set, q, a); break;
    case FX_Z63_FN3_SETTINGS_SET:   res = fxi_fn3_op_settings_set(&s_fn3_ops, s_fn3_ops_set, q); break;
    case FX_Z63_FN3_PUBLISH_STATUS: res = fxi_fn3_op_publish_status(&s_fn3_status, &s_fn3_save_diag, q); break;
    case FX_Z63_FN3_REPORT_SIZE:
        if (!q->bytes) {
            a->value[0] = FN3_HAS_SITES ? fxi_fn3_report_size() : 0u;
            res = FN3_HAS_SITES ? FX_OK : FX_CAPABILITY;
        }
        break;
    case FX_Z63_FN3_REPORT_STATE:   res = fxi_fn3_op_report_state(q, a); break;
    case FX_Z63_FN3_BLOCK_STATE:    res = fxi_fn3_op_block_state(q, a); break;
    default:                        res = FX_ARGUMENT; break;
    }
    fn3_give();
    return res;
}

static void fn3_stop(void)
{
    if (!fn3_take())
        return;
    atomic_store_explicit(&s_fn3_report[0], 0u, memory_order_release);
    atomic_store_explicit(&s_fn3_report[1], 0u, memory_order_release);
    s_fn3_status.applied = 0u;
    s_fn3_status.state = 0;
    s_fn3_status.cfg_ready = 0u;
    FxPlatformOwner owner = {0};
    owner.owner = s_fn3_saved_owner;
    owner.generation = s_fn3_saved_generation;
    fn3_detach_locked(&owner);
    fn3_give();
}

const FxZ63ModuleService fx_z63_fn3_service = {
    .call = fn3_call,
    .stop = fn3_stop,
};
