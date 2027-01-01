#ifndef FX_INTERNAL_CARD_PORT_XIP_BBM_H
#define FX_INTERNAL_CARD_PORT_XIP_BBM_H
/* Upstream WonderLantern/Fenestra release/v1.0 (cee55a8c) multi-root L3 BBM
 * cold-XIP route page migration, extracted to keep card_port_install.c under core_sloc. */
#include "fenestra_native_mmu.h"
#include "fenestra_memory.h"
#ifndef FX_BOOT_DDR_MIN
#define FX_BOOT_DDR_MIN UINT64_C(0xa00000000)
#endif
#ifndef FX_BOOT_DDR_MAX
#define FX_BOOT_DDR_MAX UINT64_C(0xa40000000)
#endif
#define FX_XIP_SWAP_ATTRS UINT64_C(0x31c)        /* AttrIndx[4:2] | SH[9:8] taken from the DDR leaf */
#define FX_XIP_PTE_EL0 (UINT64_C(1) << 6)         /* AP[1] */
#define FX_XIP_PTE_RO (UINT64_C(1) << 7)          /* AP[2] */
#define FX_XIP_PTE_AF (UINT64_C(1) << 10)
#define FX_XIP_PTE_CONTIG (UINT64_C(1) << 52)
#define FX_XIP_PTE_PXN (UINT64_C(1) << 53)
#if defined(__aarch64__)
static uint64_t xip_bbm_enter(void) { uint64_t d; __asm__ volatile("mrs %0,daif; msr daifset,#3" : "=r"(d) :: "memory"); return d; }
static void xip_bbm_tlbi(void) { __asm__ volatile("dsb ishst; tlbi vmalle1is; dsb ish; isb" ::: "memory"); }
static void xip_bbm_leave(uint64_t d) { __asm__ volatile("msr daif,%0" :: "r"(d) : "memory"); }
static uint64_t xip_read_tcr(void) { uint64_t v; __asm__ volatile("mrs %0,tcr_el1" : "=r"(v)); return v; }
static uint64_t xip_read_mmfr0(void) { uint64_t v; __asm__ volatile("mrs %0,id_aa64mmfr0_el1" : "=r"(v)); return v; }
static uint64_t xip_read_mair(void) { uint64_t v; __asm__ volatile("mrs %0,mair_el1" : "=r"(v)); return v; }
#else
static uint64_t g_xip_host_tcr = UINT64_C(0x200803519), g_xip_host_mmfr0 = UINT64_C(2), g_xip_host_mair = UINT64_C(0xff);
static uint32_t g_xip_host_tlbi_count = 0u;
static void (*g_xip_host_before_enter_hook)(void) = 0;
void fxi_card_port_set_host_mmu_regs(uint64_t tcr, uint64_t mmfr0, uint64_t mair) { g_xip_host_tcr = tcr; g_xip_host_mmfr0 = mmfr0; g_xip_host_mair = mair; }
void fxi_card_port_set_host_toctou_hook(void (*fn)(void)) { g_xip_host_before_enter_hook = fn; }
uint32_t fxi_card_port_host_tlbi_count(void) { return g_xip_host_tlbi_count; }
static uint64_t xip_bbm_enter(void) { if (g_xip_host_before_enter_hook) g_xip_host_before_enter_hook(); return 0u; }
static void xip_bbm_tlbi(void) { ++g_xip_host_tlbi_count; }
static void xip_bbm_leave(uint64_t d) { (void)d; }
static uint64_t xip_read_tcr(void) { return g_xip_host_tcr; }
static uint64_t xip_read_mmfr0(void) { return g_xip_host_mmfr0; }
static FxResult xip_swap_mmu_page(uintptr_t page);
FxResult fxi_card_port_xip_swap_mmu_page(uintptr_t page) { return xip_swap_mmu_page(page); }
static uint64_t xip_read_mair(void) { return g_xip_host_mair; }
#endif

static FxNativeL3Pool g_xip_l3_pool;
FxNativeL3Pool *fxi_card_port_xip_l3_pool(void) { return &g_xip_l3_pool; }

static int xip_mair_is_normal(uint64_t pte, uint64_t mair) {
    uint64_t attr = (mair >> (((pte >> 2u) & 7u) * 8u)) & 0xffu;
    return (attr & 0xf0u) != 0u && (attr & 0x0fu) != 0u;
}

static int xip_source_pte_ok(uint64_t pte, uint32_t level, uint64_t mair) {
    if ((level != 2u && level != 3u) || !(pte & FX_XIP_PTE_AF) || !(pte & FX_XIP_PTE_RO)) return 0;
    if (pte & (FX_XIP_PTE_EL0 | FX_XIP_PTE_PXN | FX_XIP_PTE_CONTIG)) return 0;
    return xip_mair_is_normal(pte, mair);
}

static int xip_ddr_leaf_ok(uint64_t pte, uint64_t ddr_pa, uint64_t xip_pa,
                           const FxNativeMmuGeometry *geo, uint64_t mair) {
    if (!(pte & FX_XIP_PTE_AF) || (pte & FX_XIP_PTE_RO) || ((pte >> 2u) & 7u) != geo->wbwa_mair_idx) return 0;
    if (ddr_pa < FX_BOOT_DDR_MIN || ddr_pa >= FX_BOOT_DDR_MAX || ddr_pa == xip_pa) return 0;
    return xip_mair_is_normal(pte, mair);
}

typedef struct { const FxNativeMmuContext *mmu; const FxNativeMmuGeometry *geo; uint64_t root0, mair; } FxXipPoolCtx;

static void *xip_pool_alloc(uint32_t bytes, uint32_t flags) { (void)flags; return fx_card_boot_allocate(0, bytes); }
static void xip_pool_free(void *ptr) { if (ptr) fx_card_boot_release(0, ptr); }

static FxResult xip_pool_va_to_pa(void *ctx, uintptr_t va, uint64_t *pa_out) {
    const FxXipPoolCtx *c = (const FxXipPoolCtx *)ctx;
    uint64_t *pte = NULL, pa = 0u;
    uint32_t lvl = 0u;
    if (fx_native_mmu_walk_locked(c->mmu, &g_xip_l3_pool, c->geo, c->root0, (uint64_t)va, NULL, NULL, &pte, &pa, &lvl) != FX_OK ||
        !xip_ddr_leaf_ok(*pte, pa, 0u, c->geo, c->mair))
        return FX_CAPABILITY;
    *pa_out = pa;
    return FX_OK;
}

static void xip_return_l3_pa(uint64_t pa) {
    for (FxNativeL3Chunk *c = atomic_load_explicit(&g_xip_l3_pool.chunks, memory_order_acquire); c; c = c->next)
        for (uint32_t i = 0u; i < c->count; ++i)
            if (c->entries[i].pa == pa && c->entries[i].in_use) {
                c->entries[i].in_use = 0u;
                atomic_fetch_add_explicit(&g_xip_l3_pool.counts, 1u, memory_order_acq_rel);
                return;
            }
}

static void xip_reclaim_unused_chunks(FxNativeL3Chunk *prev_head) {
    for (;;) {
        FxNativeL3Chunk *head = atomic_load_explicit(&g_xip_l3_pool.chunks, memory_order_acquire);
        if (!head || head == prev_head) return;
        for (uint32_t i = 0u; i < head->count; ++i)
            if (head->entries[i].in_use) return;
        atomic_store_explicit(&g_xip_l3_pool.chunks, head->next, memory_order_release);
        atomic_fetch_sub_explicit(&g_xip_l3_pool.counts, ((uint64_t)head->count << 32u) | head->count, memory_order_acq_rel);
        xip_pool_free(head->raw_alloc);
        xip_pool_free(head);
    }
}

static void xip_rollback_splits_locked(uint64_t *const *l2_slots, const uint64_t *l2_origs,
                                       const uint64_t *l3_pas, uint32_t split_count) {
    if (!split_count) return;
    for (uint32_t s = split_count; s > 0u; --s) fx_native_mmu_write_pte_locked(l2_slots[s - 1u], 0u);
    xip_bbm_tlbi();
    for (uint32_t s = split_count; s > 0u; --s) fx_native_mmu_write_pte_locked(l2_slots[s - 1u], l2_origs[s - 1u]);
    xip_bbm_tlbi();
    fx_card_boot_sync_instructions();
    for (uint32_t s = 0u; s < split_count; ++s) xip_return_l3_pa(l3_pas[s]);
}

static FxResult xip_precheck_roots(const FxNativeMmuContext *mmu, const FxNativeMmuGeometry *geo,
                                   uint64_t mair, uint64_t roots[FX_NOR_CPU_MAX_ROOTS],
                                   uint32_t *count_out, uint64_t *xip_pa_out, uint32_t *need_l3_out) {
    uint64_t *l2_seen[FX_NOR_CPU_MAX_ROOTS];
    uint32_t count = 0u, need_l3 = 0u;
    uint64_t xip_pa = 0u;
    if (fx_native_mmu_collect_roots_locked(mmu, roots, &count) != FX_OK || !count)
        return FX_CAPABILITY;
    for (uint32_t i = 0u; i < count; ++i) {
        uint64_t *pte = NULL, pa = 0u;
        uint32_t level = 0u;
        if (fx_native_mmu_walk_locked(mmu, &g_xip_l3_pool, geo, roots[i], *xip_pa_out,
                                      NULL, NULL, &pte, &pa, &level) != FX_OK ||
            !xip_source_pte_ok(*pte, level, mair) || (i && pa != xip_pa))
            return FX_CAPABILITY;
        xip_pa = pa;
        if (level == 2u) {
            uint32_t j = 0u;
            while (j < need_l3 && l2_seen[j] != pte) ++j;
            if (j == need_l3) l2_seen[need_l3++] = pte;
        }
    }
    *count_out = count;
    *xip_pa_out = xip_pa;
    *need_l3_out = need_l3;
    return FX_OK;
}

static int xip_page_hosts_mmu_primitive(uintptr_t page) {
    static const uintptr_t prims[] = {FX_BOOT_UNMAP, FX_BOOT_MAP, FX_BOOT_INVALIDATE_ALL,
                                      FX_BOOT_CTX_MAP, FX_BOOT_CTX_UNMAP, FX_BOOT_CTX_PROTECT};
    for (size_t g = 0u; g < sizeof(prims) / sizeof(prims[0]); ++g)
        if ((prims[g] & ~(uintptr_t)(FX_BOOT_PAGE - 1u)) == page) return 1;
    return 0;
}

/* #123: fx_card_boot_ensure_ddr_copy() refuses (FX_CAPABILITY) a cold-XIP page that hosts a
 * native MMU primitive, because its unmap->map window would execute the very page being
 * remapped. This Port already runs from PIE DDR, so copy the page into DDR and swap the L3
 * output address in every active root with an IRQ/FIQ-masked break-before-make that never
 * executes XIP code. Supports 1..4 roots (including transactional 2 MiB L2->L3 BBM splits
 * with full rollback on root-k failure), rejects invalid/writable/EL0/PXN/contiguous/Device
 * PTEs, returns FX_OK idempotently if all roots already map to DDR, and re-verifies all roots
 * and PTEs under DAIF mask to close pre-allocation walk TOCTOU. */
static FxResult xip_swap_mmu_page(uintptr_t page) {
    if (page & (FX_BOOT_PAGE - 1u)) return FX_ARGUMENT;
    const FxNativeMmuContext *mmu = (const FxNativeMmuContext *)(uintptr_t)FX_BOOT_MMU_CONTEXT;
    const uint64_t mair = xip_read_mair();
    FxNativeMmuGeometry geo = {0};
    if (fx_native_mmu_geometry_from_regs(xip_read_tcr(), xip_read_mmfr0(), mair, &geo) != FX_OK)
        return FX_CAPABILITY;
    uint64_t pre_roots[FX_NOR_CPU_MAX_ROOTS], xip_pa = (uint64_t)page;
    uint32_t pre_count = 0u, need_l3 = 0u;
    if (xip_precheck_roots(mmu, &geo, mair, pre_roots, &pre_count, &xip_pa, &need_l3) != FX_OK)
        return FX_CAPABILITY;
    if (!need_l3 && xip_pa >= FX_BOOT_DDR_MIN && xip_pa < FX_BOOT_DDR_MAX)
        return FX_OK;

    void *raw = fx_card_boot_allocate(0, 2u * FX_BOOT_PAGE - 1u);
    if (!raw) return FX_BUDGET;
    const uintptr_t ddr = ((uintptr_t)raw + (FX_BOOT_PAGE - 1u)) & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    uint64_t *leaf = NULL, ddr_pa = 0u;
    uint32_t leaf_level = 0u;
    if (fx_native_mmu_walk_locked(mmu, &g_xip_l3_pool, &geo, pre_roots[0], ddr,
                                  NULL, NULL, &leaf, &ddr_pa, &leaf_level) != FX_OK ||
        !xip_ddr_leaf_ok(*leaf, ddr_pa, xip_pa, &geo, mair)) {
        fx_card_boot_release(0, raw);
        return FX_CAPABILITY;
    }
    const uint64_t pre_leaf = *leaf;
    FxNativeL3Chunk *const prev_head = atomic_load_explicit(&g_xip_l3_pool.chunks, memory_order_acquire);
    if (need_l3) {
        uint32_t avail = fx_native_l3_pool_available(&g_xip_l3_pool);
        uint32_t ask = need_l3 <= avail ? need_l3 : avail;
        if (ask) {
            FxXipPoolCtx pctx = {mmu, &geo, pre_roots[0], mair};
            FxResult pr = fx_native_l3_pool_ensure(&g_xip_l3_pool, ask,
                xip_pool_alloc, xip_pool_free, xip_pool_va_to_pa, &pctx);
            if (pr != FX_OK) {
                xip_reclaim_unused_chunks(prev_head);
                fx_card_boot_release(0, raw);
                return pr;
            }
        }
    }
    memcpy((void *)ddr, (const void *)page, FX_BOOT_PAGE);
    fx_card_boot_clean(ddr, FX_BOOT_PAGE);

    uint64_t roots[FX_NOR_CPU_MAX_ROOTS], olds[FX_NOR_CPU_MAX_ROOTS], news[FX_NOR_CPU_MAX_ROOTS];
    uint64_t *ptes[FX_NOR_CPU_MAX_ROOTS], *split_l2[FX_NOR_CPU_MAX_ROOTS];
    uint64_t split_orig[FX_NOR_CPU_MAX_ROOTS], split_pa[FX_NOR_CPU_MAX_ROOTS];
    uint32_t count = 0u, unique = 0u, splits = 0u;
    FxResult tx_err = FX_OK;
    const uint64_t daif = xip_bbm_enter();
    if (fx_native_mmu_collect_roots_locked(mmu, roots, &count) != FX_OK ||
        count != pre_count || *leaf != pre_leaf) {
        tx_err = FX_CAPABILITY;
    }
    for (uint32_t i = 0u; i < count && tx_err == FX_OK; ++i) {
        if (roots[i] != pre_roots[i]) { tx_err = FX_CAPABILITY; break; }
        uint64_t *pte = NULL, pa = 0u;
        uint32_t level = 0u, k = 0u;
        if (fx_native_mmu_walk_locked(mmu, &g_xip_l3_pool, &geo, roots[i], page,
                                      NULL, NULL, &pte, &pa, &level) != FX_OK ||
            pa != xip_pa || !xip_source_pte_ok(*pte, level, mair)) {
            tx_err = FX_CAPABILITY;
            break;
        }
        if (level == 2u) {
            uint64_t *l2_slot = pte, l2_orig = *pte, *l3_pte = NULL;
            FxResult sr = fx_native_mmu_ensure_l3_locked(
                mmu, &g_xip_l3_pool, &geo, roots[i], page, 0, NULL, NULL, xip_bbm_tlbi, &l3_pte);
            if (sr != FX_OK) {
                tx_err = (sr == FX_BUDGET) ? FX_BUDGET : FX_CAPABILITY;
                break;
            }
            split_l2[splits] = l2_slot;
            split_orig[splits] = l2_orig;
            split_pa[splits] = (*l2_slot) & FX_MMU_PA_MASK;
            ++splits;
            pte = l3_pte;
            if (!pte || !xip_source_pte_ok(*pte, 3u, mair) || ((*pte) & FX_MMU_PA_MASK) != xip_pa) {
                tx_err = FX_CAPABILITY;
                break;
            }
        }
        while (k < unique && ptes[k] != pte) ++k;
        if (k == unique) {
            ptes[unique] = pte;
            olds[unique] = *pte;
            news[unique] = (olds[unique] & ~(FX_MMU_PA_MASK | FX_XIP_SWAP_ATTRS)) |
                           (ddr_pa & FX_MMU_PA_MASK) | (pre_leaf & FX_XIP_SWAP_ATTRS) | FX_XIP_PTE_RO;
            ++unique;
        }
    }
    if (tx_err != FX_OK) {
        xip_rollback_splits_locked(split_l2, split_orig, split_pa, splits);
        xip_bbm_leave(daif);
        xip_reclaim_unused_chunks(prev_head);
        fx_card_boot_release(0, raw);
        return tx_err;
    }
    for (uint32_t k = 0u; k < unique; ++k) fx_native_mmu_write_pte_locked(ptes[k], 0u);
    xip_bbm_tlbi();
    for (uint32_t k = 0u; k < unique; ++k) fx_native_mmu_write_pte_locked(ptes[k], news[k]);
    xip_bbm_tlbi();
    fx_card_boot_sync_instructions();
    xip_bbm_leave(daif);
    return FX_OK; /* the DDR copy now backs live code and is never released */
}

static inline FxResult migrate_route_page(uintptr_t page) {
    if (xip_page_hosts_mmu_primitive(page)) return xip_swap_mmu_page(page);
    return fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, 1u);
}
#define FX_MIGRATE_ROUTE_PAGE(va) migrate_route_page(va)
#define FX_MAP_ALIAS_BATCH(va, al) fx_card_boot_map_alias_raw((va), (al))
#define FX_UNMAP_ALIAS_BATCH(al) fx_card_boot_unmap_alias_raw(al)
#define FX_INVALIDATE_BATCH(cond) do { if (cond) fx_card_boot_invalidate_tlb(); } while (0)
#endif
