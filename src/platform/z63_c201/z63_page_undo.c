/* Z6III C2.01 gapless live code-page claim & restore helper, plus ev-8
 * route uninstall and control-page cleanup. Compiled only into Z6III PIE Port. */
#include "card_boot_profile.h"
#include "card_boot_native.h"
#include "../common/port_media.h"
#include "fenestra_memory.h"
#include "fenestra_mmu_context.h"
#include "native_translation_impl.h"
#include <stdatomic.h>

typedef struct {
    uint64_t gate;
    uint32_t site, before, link, reserved;
} FxPortRoute;

#include "card_port_routes.h"

extern _Atomic uint32_t fx_card_port_phase;
extern void fx_card_port_notify_shutdown(void);

#define PHASE_R ((const _Atomic uint32_t *)(uintptr_t)FX_BOOT_CONTROL_ADDRESS)
#define GATE_W(alias) ((_Atomic uint32_t *)((alias) + 4u))
#define ROUTE_COUNT (sizeof(fx_card_port_routes) / sizeof(fx_card_port_routes[0]))
#define FX_ROUTE_ALIAS_PTR(base, idx) ((base) + (idx) * FX_BOOT_PAGE)

static struct {
    uintptr_t ctrl_alias, alias_base;
    uintptr_t page_va[ROUTE_COUNT];
    uint16_t route_page[ROUTE_COUNT];
    uint16_t mapped;
    uint8_t armed;
} k_undo;
static _Atomic uint32_t s_attach_in_flight;
static _Atomic uint32_t s_loader_exited;
static _Atomic uint32_t s_resume_armed;
_Atomic uint32_t fx_port_media_lost;
static _Atomic uintptr_t s_orig_font_root;
static _Atomic uintptr_t s_orig_attr_root;

int fx_z63_app_ready(void) {
    /* Async Z63 loader publishes the observed APP_READY in control gate bit 13. */
    return (atomic_load_explicit(PHASE_R + 1, memory_order_acquire) & (1u << 13)) != 0u;
}

/* A retained RTOS cannot fit another Core plus the parked worker stacks. */
uint64_t fx_z63_off_dispatch(void *msg, uint32_t sync, uint64_t (*original)(void *, uint32_t)) {
    extern int fx_z63_resume(void);
    /* A removal while parked invalidates retained handles even if a card is reinserted. */
    if (msg && *(const uint32_t *)((const uint8_t *)msg + 32u) == 24u && fx_port_primary_media_event(msg, 24u))
        fx_port_latch_loss(0);
    if (fx_port_media_removed()) return original(msg, sync);
    if (!msg || *(const uint32_t *)((const uint8_t *)msg + 32u) != 16u ||
        !atomic_load_explicit(&s_resume_armed, memory_order_acquire)) return original(msg, sync);
    uintptr_t alias = k_undo.ctrl_alias;
    if (!fx_card_boot_alias_live(FX_BOOT_CONTROL_ADDRESS, alias)) return original(msg, sync);
    /* Loader v0.1.6 samples power after the original event. Discard any old snapshot. */
    _Atomic uint32_t *power = (_Atomic uint32_t *)(alias + 68u);
    atomic_store_explicit(power, 0u, memory_order_release);
    uint64_t result = original(msg, sync);
    if ((atomic_load_explicit(power, memory_order_acquire) & (1u << 25)) &&
        atomic_load_explicit(PHASE_R, memory_order_acquire) == 4u &&
        atomic_exchange_explicit(&s_resume_armed, 0u, memory_order_acq_rel)) {
        if (!fx_z63_resume()) atomic_store_explicit(&s_resume_armed, 1u, memory_order_release);
    }
    return result;
}

void fx_z63_set_loader_exited(uint32_t v) {
    atomic_store_explicit(&s_loader_exited, v, memory_order_release);
}
uint32_t fx_z63_loader_exited(void) {
    return atomic_load_explicit(&s_loader_exited, memory_order_acquire);
}
void fx_z63_record_roots(uintptr_t font_root, uintptr_t attr_root) {
    atomic_store_explicit(&s_orig_font_root, font_root, memory_order_release);
    atomic_store_explicit(&s_orig_attr_root, attr_root, memory_order_release);
}
void fx_z63_take_roots(uintptr_t *font_out, uintptr_t *attr_out) {
    *font_out = atomic_exchange_explicit(&s_orig_font_root, 0u, memory_order_acq_rel);
    *attr_out = atomic_exchange_explicit(&s_orig_attr_root, 0u, memory_order_acq_rel);
}

void fx_z63_undo_begin(uintptr_t ctrl_alias) {
    uint8_t *p = (uint8_t *)&k_undo;
    for (size_t i = 0u; i < sizeof(k_undo); ++i) p[i] = 0u;
    k_undo.ctrl_alias = ctrl_alias;
}

void fx_z63_undo_arm(uintptr_t alias_base, const uintptr_t *pva, const uint16_t *rp, size_t mapped) {
    k_undo.alias_base = alias_base;
    k_undo.mapped = (uint16_t)mapped;
    for (size_t k = 0u; k < mapped; ++k) k_undo.page_va[k] = pva[k];
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) k_undo.route_page[i] = rp[i];
    k_undo.armed = 1u;
}

void fx_z63_attach_enter(void) {
    atomic_fetch_add_explicit(&s_attach_in_flight, 1u, memory_order_acq_rel);
}

void fx_z63_attach_leave(void) {
    atomic_fetch_sub_explicit(&s_attach_in_flight, 1u, memory_order_acq_rel);
}

#define NATIVE(addr, type) ((type)(uintptr_t)(addr))
#define PHYS_MASK UINT64_C(0x0000fffffffff000)
#define Z63_PAGE_UNDO_MAX 256u

typedef struct {
    uintptr_t va;
    uint64_t orig_pa;
    uint32_t orig_attr;
    uint32_t restored;
} FxZ63PageUndo;

static FxZ63PageUndo k_page_undo[Z63_PAGE_UNDO_MAX];
static uint32_t k_page_undo_count;

static int is_ddr_pa(uint64_t pa) {
    return pa >= FX_BOOT_DDR_MIN && pa < FX_BOOT_DDR_MAX;
}

static uint64_t z63_probe(uintptr_t va, uint64_t access) {
    return fx_translation_probe(va, access);
}

static int overlaps_page(uintptr_t address, uintptr_t target) {
    return (target & ~(uintptr_t)(FX_BOOT_PAGE - 1u)) == address;
}

static int is_guarded_page(uintptr_t page_va) {
    static const uintptr_t guarded[] = {
        FX_BOOT_UNMAP, FX_BOOT_MAP, FX_BOOT_INVALIDATE_ALL,
        FX_BOOT_CTX_MAP, FX_BOOT_CTX_UNMAP, FX_BOOT_CTX_PROTECT
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(guarded) / sizeof(guarded[0])); ++i) {
        if (overlaps_page(page_va, guarded[i])) return 1;
    }
    return 0;
}

static int32_t ctx_attr_query(FxNativeMmuContext *src, uintptr_t va, uint32_t *attr_out) {
    FxNativeMmuContext view = *src;
    view.root = src->root;
    view.private_roots = 0u;
    view.pages = fx_native_mmu_view_pages(src);
    return NATIVE(FX_BOOT_CTX_ATTRIBUTES,
                  int32_t (*)(void *, uint64_t, uint32_t *, int32_t))(&view, va, attr_out, -1);
}

static int32_t ctx_map_one(FxNativeMmuContext *src, uintptr_t root,
                           uintptr_t va, uint64_t pa, uint32_t attr) {
    extern _Atomic uint32_t fx_card_port_phase;
    FxNativeMmuContext view = *src;
    uint32_t before[5];
    memcpy(before, src->allocated, sizeof(before));
    view.root = root;
    view.private_roots = 0u;
    view.pages = fx_native_mmu_view_pages(src);
    uint32_t mode = attr & UINT32_C(0x9fffffff);
    uint32_t dev = (attr >> 30u) & 1u;
    int32_t st = NATIVE(FX_BOOT_CTX_MAP,
                        int32_t (*)(void *, uint64_t, uint64_t, uint64_t, uint32_t, uint32_t, int32_t))(
        &view, va, FX_BOOT_PAGE, pa, mode, dev, -1);
    if (!atomic_load_explicit(&fx_card_port_phase, memory_order_acquire)) {
        uint32_t after[5];
        memcpy(after, view.allocated, sizeof(after));
        for (uint32_t k = 0u; k < 5u; ++k) {
            uint32_t added = after[k] & ~before[k];
            if (added) {
                __atomic_fetch_or((uint32_t *)(void *)&src->allocated[k * 4u],
                                  added, __ATOMIC_RELEASE);
            }
        }
    }
    return st;
}

static int32_t z63_map_all_roots(uintptr_t va, uint64_t pa, uint32_t attr) {
    FxNativeMmuContext *src = (FxNativeMmuContext *)(uintptr_t)FX_BOOT_MMU_CONTEXT;
    if (!src->root || (src->root & (FX_BOOT_PAGE - 1u))) return -1;
    uintptr_t roots[4] = {src->root, 0u, 0u, 0u};
    uint32_t count = 1u;
    if (src->private_roots) {
        for (uint32_t i = 0u; i < 3u; ++i) {
            uintptr_t r = src->roots[i];
            if (!r) continue;
            if (r & (FX_BOOT_PAGE - 1u)) return -1;
            int dup = 0;
            for (uint32_t j = 0u; j < count; ++j) {
                if (roots[j] == r) dup = 1;
            }
            if (!dup) roots[count++] = r;
        }
    }
    int32_t err = 0;
    for (uint32_t i = 0u; i < count; ++i) {
        int32_t st = ctx_map_one(src, roots[i], va, pa, attr);
        if (st && !err) err = st;
    }
    return err;
}

static uint64_t z63_irq_save(void) {
#if defined(__aarch64__)
    uint64_t daif;
    __asm__ volatile("mrs %0,daif; msr daifset,#3" : "=r"(daif) :: "memory");
    return daif;
#else
    return 0u;
#endif
}

static void z63_irq_restore(uint64_t daif) {
#if defined(__aarch64__)
    __asm__ volatile("msr daif,%0" :: "r"(daif) : "memory");
#else
    (void)daif;
#endif
}

static int find_page_undo(uintptr_t page_va) {
    for (uint32_t i = 0u; i < k_page_undo_count; ++i) {
        if (k_page_undo[i].va == page_va) return (int)i;
    }
    return -1;
}

typedef struct {
    uintptr_t va;
    uint64_t orig_pa;
    uint64_t ddr_pa;
    void *raw;
    uint32_t orig_attr;
    uint32_t perm;
} FxZ63PendingClaim;

static void release_pending_claims(FxZ63PendingClaim *pending, size_t count) {
    for (size_t i = 0u; i < count; ++i) {
        if (pending[i].raw) {
            fx_card_boot_release(0, pending[i].raw);
            pending[i].raw = 0;
        }
    }
}

static FxResult z63_prepare_claim(FxNativeMmuContext *src, uintptr_t page_va,
                                  uint32_t executable, uint32_t *new_undo_slots, uintptr_t ddr,
                                  FxZ63PendingClaim *out, int *skip_out) {
    *skip_out = 0;
    uint64_t r = z63_probe(page_va, FX_TRANSLATE_EL1_READ);
    if (r & 1u) return FX_CAPABILITY;
    uint64_t orig_pa = r & PHYS_MASK;
    if (is_ddr_pa(orig_pa)) {
        *skip_out = 1;
        return FX_OK;
    }
    if (is_guarded_page(page_va)) return FX_CAPABILITY;
    int already_recorded = (find_page_undo(page_va) >= 0);
    if (!already_recorded && k_page_undo_count + *new_undo_slots >= Z63_PAGE_UNDO_MAX)
        return FX_BUDGET;

    uint32_t orig_attr = 0u;
    if (ctx_attr_query(src, page_va, &orig_attr)) return FX_CAPABILITY;
    void *raw = 0;
    if (!ddr) {
        raw = fx_card_boot_allocate(0, (FX_BOOT_PAGE * 2u) - 1u);
        if (!raw) return FX_BUDGET;
        ddr = ((uintptr_t)raw + (FX_BOOT_PAGE - 1u)) & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    }
    uint64_t ddr_w = z63_probe(ddr, FX_TRANSLATE_EL1_WRITE);
    uint32_t ddr_attr = 0u;
    if ((ddr_w & 1u) || !is_ddr_pa(ddr_w & PHYS_MASK) || ctx_attr_query(src, ddr, &ddr_attr)) {
        if (raw) fx_card_boot_release(0, raw);
        return FX_CAPABILITY;
    }

    memcpy((void *)ddr, (const void *)page_va, FX_BOOT_PAGE);
    fx_card_boot_clean(ddr, FX_BOOT_PAGE);
    *out = (FxZ63PendingClaim){
        .va = page_va,
        .orig_pa = orig_pa,
        .ddr_pa = ddr_w & PHYS_MASK,
        .raw = raw,
        .orig_attr = orig_attr,
        .perm = (ddr_attr & ~3u) | (executable ? 3u : 1u),
    };
    if (!already_recorded) ++(*new_undo_slots);
    return FX_OK;
}

FxResult fx_z63_claim_code_pages_batch(const uintptr_t *pages, size_t count, uint32_t executable) {
    if (!count) return FX_OK;
    if (!pages) return FX_ARGUMENT;
    if (count > Z63_PAGE_UNDO_MAX) return FX_BUDGET;

    FxZ63PendingClaim single;
    FxZ63PendingClaim *pending = &single;
    if (count > 1u) {
        pending = fx_card_boot_allocate(0, (uint32_t)(count * sizeof(*pending)));
        if (!pending) return FX_BUDGET;
    }

    FxNativeMmuContext *src = (FxNativeMmuContext *)(uintptr_t)FX_BOOT_MMU_CONTEXT;
    size_t pending_count = 0u;
    uint32_t new_undo_slots = 0u;
    FxResult err = FX_OK;

    /* Align the whole batch once. Fragmented heaps can still supply individual pages. */
    void *batch = count > 1u ? fx_card_boot_allocate(0, ((uint32_t)count + 1u) * FX_BOOT_PAGE - 1u) : 0;
    uintptr_t base = ((uintptr_t)batch + FX_BOOT_PAGE - 1u) & ~(uintptr_t)(FX_BOOT_PAGE - 1u);

    /* Phase 1 (IRQs enabled, zero page-table writes): validate, allocate DDR, copy & clean. */
    for (size_t i = 0u; i < count; ++i) {
        uintptr_t page_va = pages[i];
        if (page_va & (FX_BOOT_PAGE - 1u)) { err = FX_ARGUMENT; break; }
        int dup = 0;
        for (size_t j = 0u; j < pending_count; ++j) {
            if (pending[j].va == page_va) { dup = 1; break; }
        }
        if (dup) continue;
        int skip = 0;
        err = z63_prepare_claim(src, page_va, executable, &new_undo_slots,
                                batch ? base + pending_count * FX_BOOT_PAGE : 0u,
                                &pending[pending_count], &skip);
        if (err != FX_OK) break;
        if (!skip) ++pending_count;
    }

    if (err != FX_OK || !pending_count) {
        if (batch) fx_card_boot_release(0, batch);
        release_pending_claims(pending, pending_count);
        if (count > 1u) fx_card_boot_release(0, pending);
        return err;
    }

    /* Phase 2 (short IRQ-disabled section): map all roots; roll back batch on any failure. */
    uint64_t irq = z63_irq_save();
    for (size_t i = 0u; i < pending_count; ++i) {
        if (z63_map_all_roots(pending[i].va, pending[i].ddr_pa, pending[i].perm)) {
            int retained = 0;
            for (size_t j = i + 1u; j > 0u; --j) {
                const FxZ63PendingClaim *c = &pending[j - 1u];
                if (z63_map_all_roots(c->va, c->orig_pa, c->orig_attr)) retained = 1;
            }
            fx_card_boot_invalidate_tlb();
            if (executable) fx_card_boot_sync_instructions();
            z63_irq_restore(irq);
            if (!retained) {
                if (batch) fx_card_boot_release(0, batch);
                release_pending_claims(pending, pending_count);
            }
            if (count > 1u) fx_card_boot_release(0, pending);
            return FX_IO;
        }
    }

    /* Phase 3: single TLB/IC invalidation and undo-log commit for the whole batch. */
    fx_card_boot_invalidate_tlb();
    if (executable) fx_card_boot_sync_instructions();
    for (size_t i = 0u; i < pending_count; ++i) {
        if (find_page_undo(pending[i].va) < 0) {
            k_page_undo[k_page_undo_count++] = (FxZ63PageUndo){
                pending[i].va, pending[i].orig_pa, pending[i].orig_attr, 0u
            };
        }
    }
    z63_irq_restore(irq);
    if (count > 1u) fx_card_boot_release(0, pending);
    return FX_OK;
}

FxResult fx_z63_claim_code_page(uintptr_t page_va, uint32_t executable) {
    return fx_z63_claim_code_pages_batch(&page_va, 1u, executable);
}

FxResult fx_z63_restore_code_pages(void) {
    FxResult result = FX_OK;
    int changed = 0;
    uint64_t irq = z63_irq_save();
    for (uint32_t i = 0u; i < k_page_undo_count; ++i) {
        FxZ63PageUndo *page = &k_page_undo[i];
        if (page->restored) continue;
        uint64_t cur = z63_probe(page->va, FX_TRANSLATE_EL1_READ);
        FxNativeMmuContext *src = (FxNativeMmuContext *)(uintptr_t)FX_BOOT_MMU_CONTEXT;
        uint32_t cur_attr = 0u;
        int have_cur = !(cur & 1u) && !ctx_attr_query(src, page->va, &cur_attr);
        if (z63_map_all_roots(page->va, page->orig_pa, page->orig_attr)) {
            if (have_cur) {
                (void)z63_map_all_roots(page->va, cur & PHYS_MASK, cur_attr);
            }
            if (result == FX_OK) result = FX_IO;
            changed = 1;
            continue;
        }
        page->restored = 1u;
        changed = 1;
    }
    if (changed) {
        fx_card_boot_invalidate_tlb();
        fx_card_boot_sync_instructions();
    }
    z63_irq_restore(irq);
    return result;
}

static void z63_keep_loader_out(uintptr_t ctrl_alias) {
    _Atomic uint32_t *phase = (_Atomic uint32_t *)ctrl_alias;
    uint32_t seen = atomic_load_explicit(phase, memory_order_acquire);
    while ((seen == 2u || seen == 4u) &&
           !atomic_compare_exchange_weak_explicit(phase, &seen, 3u,
               memory_order_acq_rel, memory_order_acquire)) {}
    atomic_store_explicit((_Atomic uint32_t *)(ctrl_alias + 64u), 0u, memory_order_release);
}

static uint32_t z63_restore_routes(FxResult *result_out) {
    FxResult result = *result_out;
    uint32_t not_restored = 0u;
    if (!k_undo.armed) return 0u;
    uint8_t page_open[ROUTE_COUNT] = {0};
    for (size_t k = 0u; k < k_undo.mapped; ++k) {
        uintptr_t alias = FX_ROUTE_ALIAS_PTR(k_undo.alias_base, k);
        FxResult mapped = fx_card_boot_map_alias_raw(k_undo.page_va[k], alias);
        if (mapped == FX_OK) page_open[k] = 1u;
        else if (mapped == FX_BUSY && fx_card_boot_ensure_alias(k_undo.page_va[k], alias) == FX_OK)
            page_open[k] = 2u;
        else if (result == FX_OK) result = mapped;
    }
    fx_card_boot_invalidate_tlb();
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
        size_t k = k_undo.route_page[i];
        if (!page_open[k]) { if (result == FX_OK) result = FX_CAPABILITY; continue; }
        const FxPortRoute *route = &fx_card_port_routes[i];
        uintptr_t dst = FX_ROUTE_ALIAS_PTR(k_undo.alias_base, k) + (route->site & (FX_BOOT_PAGE - 1u));
        atomic_store_explicit((_Atomic uint32_t *)dst, route->before, memory_order_relaxed);
        fx_card_boot_clean(dst, 4u);
    }
    fx_card_boot_sync_instructions();
    for (size_t k = 0u; k < k_undo.mapped; ++k) {
        if (page_open[k] != 1u) continue;
        FxResult unm = fx_card_boot_unmap_alias_raw(FX_ROUTE_ALIAS_PTR(k_undo.alias_base, k));
        if (unm != FX_OK && result == FX_OK) result = unm;
    }
    fx_card_boot_invalidate_tlb();
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
        const FxPortRoute *route = &fx_card_port_routes[i];
        if (*(const volatile uint32_t *)(uintptr_t)route->site != route->before)
            ++not_restored;
    }
    if (not_restored && result == FX_OK) result = FX_INTEGRITY;
    *result_out = result;
    return not_restored;
}

void fx_card_port_quiesce(void) {
    atomic_store_explicit(&fx_card_port_phase, 0u, memory_order_release);
    uintptr_t alias = k_undo.ctrl_alias ? k_undo.ctrl_alias : fx_card_boot_active_alias();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) == FX_OK)
        atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_ABORT, memory_order_release);
}

int fx_card_port_wait_attach_idle(uint32_t max_ms) {
    uint32_t ticks = (max_ms + 4u) / 5u;
    for (uint32_t i = 0u; i <= ticks; ++i) {
        if (!atomic_load_explicit(&s_attach_in_flight, memory_order_acquire)) return 1;
        if (i < ticks && fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
    }
    return !atomic_load_explicit(&s_attach_in_flight, memory_order_acquire);
}

void fx_card_port_uninstall(int threads_idle) {
    FxResult result = FX_OK;
    fx_card_port_notify_shutdown();
    atomic_store_explicit(&fx_card_port_phase, 0u, memory_order_release);
    uintptr_t ctrl_alias = k_undo.ctrl_alias ? k_undo.ctrl_alias : fx_card_boot_active_alias();
    int have_ctrl = (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, ctrl_alias) == FX_OK);
    if (have_ctrl)
        atomic_fetch_or_explicit(GATE_W(ctrl_alias), FX_BOOT_GATE_ABORT, memory_order_release);
    if (!have_ctrl) return;
    if (!threads_idle || fx_port_media_removed()) {
        z63_keep_loader_out(ctrl_alias);
        return;
    }
    if (atomic_load_explicit(PHASE_R, memory_order_acquire) == 3u) {
        for (uint32_t w = 0u; w < 10u; ++w) {
            if (atomic_load_explicit(PHASE_R, memory_order_acquire) == 4u) break;
            if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
        }
    }
    /* The outer loader publishes READY after returning from the Port attach. */
    if (atomic_load_explicit(PHASE_R, memory_order_acquire) != 4u || !k_undo.armed) {
        z63_keep_loader_out(ctrl_alias);
        return;
    }
    uint32_t stage = atomic_load(PHASE_R + 5), rc = atomic_load(PHASE_R + 6);
    if (fx_z63_app_ready() && fx_z63_loader_exited() && atomic_load(PHASE_R + 2) &&
        !atomic_load(PHASE_R + 16) && ((stage == FX_BOOT_STAGE_COMPLETE && rc == FX_OK) ||
        (stage == FX_BOOT_STAGE_ATTACH_DEFERRED && rc == FX_INTERRUPTED))) {
        /* Every gate now falls through to stock. Only the power event observes wake. */
        atomic_store_explicit(&s_resume_armed, 1u, memory_order_release);
        return;
    }
    uint32_t not_restored = z63_restore_routes(&result);
    FxResult pg = fx_z63_restore_code_pages();
    if (pg != FX_OK && result == FX_OK) result = pg;
    fx_card_boot_invalidate_tlb();
    fx_card_boot_sync_instructions();
    if (result != FX_OK || not_restored != 0u) {
        atomic_fetch_or_explicit(GATE_W(ctrl_alias), FX_BOOT_GATE_ROLLBACK_FAILED, memory_order_release);
        z63_keep_loader_out(ctrl_alias);
        return;
    }
    k_undo.armed = 0u;
    /* Keep the alias at +40 for the loader's ev16 check. Publish resume last. */
    atomic_store_explicit((_Atomic uintptr_t *)(ctrl_alias + 8u), 0u, memory_order_release);
    atomic_store_explicit((_Atomic uint32_t *)(ctrl_alias + 64u), 1u, memory_order_release);
    fx_card_boot_clean(ctrl_alias, FX_BOOT_PAGE);
}
