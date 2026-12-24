#ifndef FX_PORT_INSTALL_TEST
#include "card_boot_profile.h"
#endif
#include "card_boot_native.h"
#include "fenestra_weak.h"
#ifdef FX_HOT_RESUME
#include "platform/z63_c201/hot_resume.h"
#endif
#include <stdatomic.h>

typedef struct {
    uint64_t gate;
    uint32_t site,before,link,reserved;
} FxPortRoute;

/* log.type 3 active bl-memcpy sites + 2 caves; same remap rule. */
static const uintptr_t k_log_pages[] = {
    0x41127000u, /* 0x411272D0 rgb_copy bl memcpy */
    0x41121000u, /* 0x411216B4 nlg_a bl memcpy */
    0x41125000u, /* 0x411258D4 nlg_b bl memcpy */
    0x416f1000u, /* 0x416F1000 log3g10 cave, 0x416F1800 slog3 cave */
};

enum { FX_VENEER_WORDS = 6u, FX_VENEER_BYTES = 24u };

#ifndef FX_PORT_INSTALL_TEST
#include "card_port_routes.h"
#define FX_ROUTE_SITE_PTR(s) ((uintptr_t)(s))
#define FX_ROUTE_ALIAS_PTR(base, idx) ((base) + (idx) * FX_BOOT_PAGE)
#define FX_ROUTE_WRITE_PTR(alias_base, off) ((alias_base) + (off))
#define FX_ACTIVE_ALIAS() fx_card_boot_active_alias()
#define FX_ROUTE_ALIASES_BASE(alias) ((alias) + UINT32_C(0x10000))
#define ROUTE_COUNT (sizeof(fx_card_port_routes)/sizeof(fx_card_port_routes[0]))
#else
#include "card_port_install_test_defs.h"
#ifndef FX_ACTIVE_ALIAS
#define FX_ACTIVE_ALIAS() ((uintptr_t)FX_BOOT_ALIAS_ADDRESS)
#endif
#ifndef FX_ROUTE_ALIASES_BASE
#define FX_ROUTE_ALIASES_BASE(alias) FX_ROUTE_ALIASES_ADDR
#endif
#endif

#ifndef FX_PORT_INSTALL_TEST
void fx_card_port_diag(uint32_t slot, uint32_t value);
#endif
extern _Atomic uint32_t fx_card_port_phase;
#ifdef FX_BOOT_Z63
FX_WEAK_DECL(int, fx_z63_port_media_removed, (void));
static int fx_card_port_runtime_media_removed(void) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_port_media_removed) && fx_z63_port_media_removed();
}
#else
static int fx_card_port_runtime_media_removed(void) { return 0; }
#endif
#ifndef FX_PORT_INSTALL_TEST
static int fx_diag_armed;
#endif
#ifndef FX_ROUTE_SKIP
#define FX_ROUTE_SKIP 0u
#endif
/* Diagnostic only: FX_ROUTE_SKIP is a 64-bit mask and cannot reach routes
 * past index 63, so "leave every site stock" needs its own switch.
 * FX_ROUTE_KEEP_ALL=0 patches only route FX_ROUTE_KEEP (an index out of
 * range means none at all). */
#ifndef FX_ROUTE_KEEP_ALL
#define FX_ROUTE_KEEP_ALL 1
#endif
#ifndef FX_ROUTE_KEEP
#define FX_ROUTE_KEEP 0
#endif
#ifdef FX_PORT_INSTALL_TEST
#ifndef FX_PORT_BOOT_CLEAN_POC
#define FX_PORT_BOOT_CLEAN_POC(a,n) fx_card_boot_clean((a),(n))
#endif
#define FX_PORT_BOOT_MAP_RAW(a,b) fx_card_boot_map_alias((a),(b))
#define FX_PORT_BOOT_UNMAP_RAW(a) fx_card_boot_unmap_alias(a)
#define FX_PORT_BOOT_TLB_SYNC() ((void)0)
#else
#define FX_PORT_BOOT_CLEAN_POC(a,n) fx_card_boot_clean_poc((a),(n))
#define FX_PORT_BOOT_MAP_RAW(a,b) fx_card_boot_map_alias_raw((a),(b))
#define FX_PORT_BOOT_UNMAP_RAW(a) fx_card_boot_unmap_alias_raw(a)
#define FX_PORT_BOOT_TLB_SYNC() fx_card_boot_invalidate_tlb()
#endif

static struct {
    uintptr_t alias_base;
    uintptr_t ctrl_alias;
    uintptr_t veneer_base;      /* 0: routes branch straight to their gates */
    uintptr_t page_va[ROUTE_COUNT];
    uint16_t route_page[ROUTE_COUNT];
    uint16_t mapped;
    uint8_t route_installed[ROUTE_COUNT];
    uint8_t armed;
} k_undo;

/* Port-local monotonic shutdown latch: survives clearing the control page so
 * any late thread in this Port instance still sees boot_aborted() == 1. */
static _Atomic uint32_t s_shutdown_latched;
static _Atomic uint32_t g_shutdown_aborted; /* this Port raised ABORT itself */
static _Atomic uint32_t s_attach_in_flight;
static _Atomic uint32_t s_install_claimed;
static _Atomic uint32_t s_pc_rec_valid;
static FxBootPcRecord s_pc_rec;

static void pc_copy(void *dst, const void *src, size_t n) {
    uint8_t *d = dst;
    const uint8_t *s = src;
    for (size_t i = 0u; i < n; ++i) d[i] = s[i];
}

static void pc_zero(void *dst, size_t n) {
    uint8_t *d = dst;
    for (size_t i = 0u; i < n; ++i) d[i] = 0u;
}

#ifdef FX_PORT_INSTALL_TEST
void fx_card_port_test_reset_latches(void) {
    atomic_store_explicit(&s_shutdown_latched, 0u, memory_order_release);
    atomic_store_explicit(&g_shutdown_aborted, 0u, memory_order_release);
    atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
    atomic_store_explicit(&s_install_claimed, 0u, memory_order_release);
    atomic_store_explicit(&s_pc_rec_valid, 0u, memory_order_release);
    pc_zero(&s_pc_rec, sizeof(s_pc_rec));
}
#endif

static int looks_like_veneer_branch(uint32_t word, uint32_t site,
                                    uintptr_t veneer_base, uint32_t capacity) {
    uint32_t op = word & UINT32_C(0xfc000000);
    if (op != UINT32_C(0x14000000) && op != UINT32_C(0x94000000)) return 0;
    int32_t imm = (int32_t)(word & UINT32_C(0x03ffffff));
    if (imm & (1 << 25)) imm -= (1 << 26);
    int64_t target = (int64_t)site + ((int64_t)imm << 2);
    return target >= (int64_t)veneer_base &&
           target < (int64_t)veneer_base + (int64_t)capacity;
}

static void pc_rec_load_or_init(uintptr_t ctrl_alias, int stale_abort) {
    if (atomic_load_explicit(&s_pc_rec_valid, memory_order_acquire)) return;
    FxBootPcRecord cur;
    pc_copy(&cur, (const void *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + FX_BOOT_PC_RECORD_OFFSET),
            sizeof(cur));
    if (cur.magic != FX_BOOT_PC_RECORD_MAGIC || cur.version != FX_BOOT_PC_RECORD_VER) {
        pc_zero(&cur, sizeof(cur));
        cur.magic = FX_BOOT_PC_RECORD_MAGIC;
        cur.version = FX_BOOT_PC_RECORD_VER;
        cur.boot_seq = 1u;
        cur.verdict = FX_PC_VERDICT_COLD;
        cur.bad_route_idx = UINT32_MAX;
    }
    if (stale_abort) cur.verdict = FX_PC_VERDICT_STALE_ABORT;
    s_pc_rec = cur;
    atomic_store_explicit(&s_pc_rec_valid, 1u, memory_order_release);
    if (ctrl_alias) {
        pc_copy((void *)(ctrl_alias + FX_BOOT_PC_RECORD_OFFSET), &cur, sizeof(cur));
        FX_PORT_BOOT_CLEAN_POC(ctrl_alias + FX_BOOT_PC_RECORD_OFFSET, (uint32_t)sizeof(cur));
    }
}

static void pc_rec_flush(uintptr_t ctrl_alias) {
    if (!atomic_load_explicit(&s_pc_rec_valid, memory_order_acquire) || !ctrl_alias) return;
    pc_copy((void *)(ctrl_alias + FX_BOOT_PC_RECORD_OFFSET), &s_pc_rec, sizeof(s_pc_rec));
    FX_PORT_BOOT_CLEAN_POC(ctrl_alias + FX_BOOT_PC_RECORD_OFFSET, (uint32_t)sizeof(s_pc_rec));
}

int fx_card_port_pc_record_get(FxBootPcRecord *out) {
    if (!out || !atomic_load_explicit(&s_pc_rec_valid, memory_order_acquire)) return 0;
    *out = s_pc_rec;
    return 1;
}

static int attach_busy(void) {
#ifdef FX_HOT_RESUME
    if (fx_hot_resume_busy()) return 1;
#endif
    return atomic_load_explicit(&s_attach_in_flight, memory_order_acquire) != 0u;
}

int fx_card_port_wait_attach_idle(uint32_t max_ms) {
    uint32_t ticks = (max_ms + 4u) / 5u;
    if (!attach_busy()) return 1;
    for (uint32_t i = 0u; i < ticks; ++i) {
        if (!attach_busy()) return 1;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
    }
    return !attach_busy();
}

__attribute__((unused)) static int route_skipped(size_t i) {
    if (!FX_ROUTE_KEEP_ALL) return i != (size_t)FX_ROUTE_KEEP;
    return i < 64u && (((uint64_t)FX_ROUTE_SKIP >> i) & 1u) != 0u;
}

#define PHASE_R ((const _Atomic uint32_t *)(uintptr_t)FX_BOOT_CONTROL_ADDRESS)
#define GATE_R ((const _Atomic uint32_t *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + 4u))
#define STATE_R ((const _Atomic uintptr_t *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + 8u))
#define PROGRESS_R ((const _Atomic uint32_t *)(uintptr_t)FX_BOOT_PROGRESS_ADDRESS)
#define GATE_W(alias) ((_Atomic uint32_t *)((alias) + 4u))
#define STATE_W(alias) ((_Atomic uintptr_t *)((alias) + 8u))

static void gate_finish_commit(uintptr_t alias, uint32_t set_bits) {
    uint32_t g = atomic_load_explicit(GATE_R, memory_order_acquire);
    for (;;) {
        uint32_t next = (g & ~(uint32_t)FX_BOOT_GATE_COMMITTING) | set_bits;
        if (atomic_compare_exchange_weak_explicit(
                GATE_W(alias), &g, next, memory_order_acq_rel, memory_order_acquire))
            return;
    }
}

FxResult fx_card_port_install(const FxCardPayloadBoot *boot) {
#ifdef FX_HOT_RESUME
    /* Before anything in .data changes: this is the image a reinstall starts from. */
    fx_hot_resume_capture(boot);
#endif
    const uintptr_t ctrl_alias = (boot && boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->alias_address)
        ? (uintptr_t)boot->alias_address : FX_ACTIVE_ALIAS();
    const int have_ctrl_alias = (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, ctrl_alias) == FX_OK);
    if (atomic_load_explicit(&s_shutdown_latched, memory_order_acquire) ||
        (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT)) {
        pc_rec_load_or_init(have_ctrl_alias ? ctrl_alias : 0u, 1);
        return FX_INTERRUPTED;
    }
    uint32_t claimed = 0u;
    if (atomic_load_explicit(&fx_card_port_phase, memory_order_acquire) ||
        !atomic_compare_exchange_strong_explicit(&s_install_claimed, &claimed, 1u,
                                                 memory_order_acq_rel, memory_order_acquire))
        return FX_STATE;
    if (!have_ctrl_alias) {
        atomic_store_explicit(&s_install_claimed, 0u, memory_order_release);
        return fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, ctrl_alias);
    }
    pc_rec_load_or_init(ctrl_alias, 0);
    uint8_t *undo_bytes = (uint8_t *)&k_undo;
    for (size_t clear = 0u; clear < sizeof(k_undo); ++clear) undo_bytes[clear] = 0u;
    k_undo.ctrl_alias = ctrl_alias;

#ifdef FX_PORT_INSTALL_TEST
    const int use_veneers = (boot && boot->copy != 0);
#else
    /* Production PIE gates pop (x16, x17) pushed by the 24-byte veneer island;
     * branching directly to route->gate without veneers would corrupt SP. */
    if (!boot || !boot->copy) {
        s_pc_rec.verdict = FX_PC_VERDICT_INSTALL_FAIL;
        pc_rec_flush(ctrl_alias);
        return FX_ARGUMENT;
    }
    const int use_veneers = 1;
#endif
    const uintptr_t veneer_base = (boot && boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->arena_address)
        ? (uintptr_t)boot->arena_address : (uintptr_t)FX_CARD_PAYLOAD_ADDRESS;
    const uint32_t veneer_cap = (boot && boot->capacity) ? boot->capacity : FX_CARD_PAYLOAD_CAPACITY;
    FxResult result = FX_OK;
    /* Read-only preimage & stale-branch scan BEFORE copying veneers or
     * migrating any log/route pages: a foreign or stale route exits cleanly
     * with zero mutations (no half-install). */
    {
        uint32_t bad_count = 0u;
        uint32_t bad_idx = UINT32_MAX;
        uint32_t bad_word = 0u;
        int stale_veneer = 0;
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            const FxPortRoute *route = &fx_card_port_routes[i];
            uintptr_t site_ptr = FX_ROUTE_SITE_PTR(route->site);
#ifndef FX_PORT_INSTALL_TEST
            uintptr_t page = site_ptr & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
            if (fx_card_boot_translation(page, 0u) & 1u) {
                result = FX_INTEGRITY;
                if (!bad_count) { bad_idx = (uint32_t)i; bad_word = 0u; }
                ++bad_count;
                continue;
            }
#endif
            int64_t dest = use_veneers ? (int64_t)(veneer_base + i * FX_VENEER_BYTES) : (int64_t)route->gate;
            int64_t delta = dest - (int64_t)route->site;
            uint32_t cur = *(const volatile uint32_t *)site_ptr;
            if ((delta & 3) || delta < -(INT64_C(1) << 27) || delta >= (INT64_C(1) << 27) ||
                cur != route->before) {
                result = FX_INTEGRITY;
                if (!bad_count) { bad_idx = (uint32_t)i; bad_word = cur; }
                ++bad_count;
                if (cur != route->before &&
                    looks_like_veneer_branch(cur, route->site, veneer_base, veneer_cap))
                    stale_veneer = 1;
            }
        }
        if (result != FX_OK) {
            s_pc_rec.verdict = FX_PC_VERDICT_STALE_ROUTE;
            s_pc_rec.bad_route_idx = bad_idx;
            s_pc_rec.bad_route_word = bad_word;
            s_pc_rec.bad_route_count = bad_count;
            if (stale_veneer) s_pc_rec.sd_flags |= FX_PC_FLAG_STALE_VENEER_HIT;
            pc_rec_flush(ctrl_alias);
            return result;
        }
    }
    if (use_veneers) {
        const uint32_t veneer_bytes = (uint32_t)(ROUTE_COUNT * FX_VENEER_BYTES);
        if (veneer_bytes > boot->capacity) return FX_BOUNDS;
        uint32_t veneers[ROUTE_COUNT * FX_VENEER_WORDS];
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            uint64_t target = fx_card_port_routes[i].gate;
            if (!target || (target & 3u)) return FX_INTEGRITY;
            uint32_t *v = &veneers[i * FX_VENEER_WORDS];
            v[0] = UINT32_C(0xa9bf47f0); /* stp x16, x17, [sp, #-16]! */
            v[1] = UINT32_C(0x58000070); /* ldr x16, [pc, #12]        */
            v[2] = UINT32_C(0xd61f0200); /* br  x16                   */
            v[3] = UINT32_C(0xd503201f); /* nop                       */
            v[4] = (uint32_t)(target & UINT32_C(0xffffffff));
            v[5] = (uint32_t)(target >> 32);
        }
        result = boot->copy(0u, veneers, veneer_bytes);
        if (result != FX_OK) return result;
    }

    uintptr_t page_va[ROUTE_COUNT];
    uintptr_t page_alias[ROUTE_COUNT];
    uint8_t page_open[ROUTE_COUNT];
    uint16_t route_page[ROUTE_COUNT];
    uint16_t route_off[ROUTE_COUNT];
    uint32_t branches[ROUTE_COUNT];
    size_t unique_pages = 0u;
    size_t mapped = 0u;
    int pages_touched = 0;
    const uintptr_t route_aliases_base = FX_ROUTE_ALIASES_BASE(ctrl_alias);

    /* Validate all preimages and gather unique route pages before any MMU mutation. */
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
        const FxPortRoute *route = &fx_card_port_routes[i];
        uintptr_t site_ptr = FX_ROUTE_SITE_PTR(route->site);
        uintptr_t page = site_ptr & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
#ifndef FX_PORT_INSTALL_TEST
        if (fx_card_boot_translation(page, 0u) & 1u) {
            result = FX_INTEGRITY;
            break;
        }
#endif
        int64_t dest = use_veneers ? (int64_t)(veneer_base + i * FX_VENEER_BYTES) : (int64_t)route->gate;
        int64_t delta = dest - (int64_t)route->site;
        if ((delta & 3) || delta < -(INT64_C(1) << 27) || delta >= (INT64_C(1) << 27) ||
            *(const volatile uint32_t *)site_ptr != route->before) {
            result = FX_INTEGRITY;
            break;
        }
        size_t pi = unique_pages;
        for (size_t k = 0u; k < unique_pages; ++k) {
            if (page_va[k] == page) { pi = k; break; }
        }
        if (pi == unique_pages) {
            page_va[unique_pages] = page;
            page_alias[unique_pages] = FX_ROUTE_ALIAS_PTR(route_aliases_base, unique_pages);
            page_open[unique_pages] = 0u;
            k_undo.page_va[unique_pages] = page;
            ++unique_pages;
        }
        route_page[i] = (uint16_t)pi;
        route_off[i] = (uint16_t)(site_ptr - page);
        branches[i] = (route->link ? UINT32_C(0x94000000) : UINT32_C(0x14000000)) |
                      ((uint32_t)(delta / 4) & UINT32_C(0x3ffffff));
    }

    for (size_t i = 0u; result == FX_OK && i < sizeof(k_log_pages)/sizeof(k_log_pages[0]); ++i) {
        pages_touched = 1;
        result = fx_card_boot_ensure_ddr_copy(k_log_pages[i], FX_BOOT_PAGE, 1u);
    }
    /* Migrate one 4 KiB route page at a time so multiple live XIP pages are never
     * simultaneously unmapped during early boot (C-03). Each page goes to a private
     * DDR copy; its origin is journaled for shutdown restore. */
#ifndef FX_PORT_INSTALL_TEST
    for (size_t i = 0u; i < unique_pages && result == FX_OK; ++i)
        result = fx_card_boot_ensure_ddr_copy(page_va[i], FX_BOOT_PAGE, 1u);
#endif

    /* Batch raw alias mappings and perform ONE TLB invalidation before verifying preimages (P1-03). */
    if (result == FX_OK) {
        for (size_t k = 0u; k < unique_pages; ++k) {
#ifndef FX_PORT_INSTALL_TEST
            result = fx_card_boot_map_alias_raw(page_va[k], page_alias[k]);
#else
            result = fx_card_boot_map_alias(page_va[k], page_alias[k]);
#endif
            if (result != FX_OK) break;
            page_open[k] = 1u;
            ++mapped;
        }
    }

#ifndef FX_PORT_INSTALL_TEST
    if (mapped) fx_card_boot_invalidate_tlb();
#endif
    if (result == FX_OK) {
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            if (*(const volatile uint32_t *)FX_ROUTE_WRITE_PTR(page_alias[route_page[i]], route_off[i]) !=
                fx_card_port_routes[i].before) {
                result = FX_INTEGRITY;
                break;
            }
        }
    }

#ifdef FX_PORT_HAS_PREIMAGE_CHECK
    if (result == FX_OK) {
        extern FxResult fx_card_port_preimage_check(void);
        result = fx_card_port_preimage_check();
    }
#endif

    int committing = 0;
    if (result == FX_OK) {
        /* Atomically enter COMMITTING only if ABORT has not been set. */
        uint32_t g = atomic_load_explicit(GATE_R, memory_order_acquire);
        for (;;) {
            if (g & FX_BOOT_GATE_ABORT) {
                result = FX_INTERRUPTED;
                break;
            }
            if (atomic_compare_exchange_weak_explicit(
                    GATE_W(ctrl_alias), &g, g | FX_BOOT_GATE_COMMITTING,
                    memory_order_acq_rel, memory_order_acquire)) {
                committing = 1;
#ifndef FX_PORT_INSTALL_TEST
                fx_diag_armed = 1;
#endif
                break;
            }
        }
    }

    int written = 0;
#ifndef FX_PORT_INSTALL_TEST
    if (result == FX_OK && committing) {
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            if (route_skipped(i)) continue;
            uintptr_t dst = FX_ROUTE_WRITE_PTR(page_alias[route_page[i]], route_off[i]);
            if (fx_card_boot_translation(dst & ~(uintptr_t)(FX_BOOT_PAGE - 1u), 1u) & 1u) {
                result = FX_INTEGRITY;
                break;
            }
        }
    }
#endif
    if (result == FX_OK && committing) {
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
#ifndef FX_PORT_INSTALL_TEST
            if (route_skipped(i)) continue; /* diagnostic: leave this site stock */
#endif
            uintptr_t dst = FX_ROUTE_WRITE_PTR(page_alias[route_page[i]], route_off[i]);
            atomic_store_explicit((_Atomic uint32_t *)dst, branches[i], memory_order_relaxed);
            fx_card_boot_clean(dst, 4u);
        }
        fx_card_boot_sync_instructions();
#ifndef FX_PORT_INSTALL_TEST
        /* Registration proof: one bit per plugin owner that has at least
        * one installed route (bit n = owner id n). */
        {
            uint32_t owners = 0u;
            for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
                uint32_t owner = fx_card_port_routes[i].reserved;
                if (owner && owner < 32u && !route_skipped(i)) owners |= UINT32_C(1) << owner;
            }
            fx_card_port_diag(9u, owners);
        }
#endif
        written = 1;
        /* Cancel BEFORE unmapping if ABORT arrived while COMMITTING was held. */
        if (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT)
            result = FX_INTERRUPTED;
    }

    if (result == FX_OK) {
        int any_unmapped = 0;
        for (size_t k = mapped; k > 0u; --k) {
            size_t idx = k - 1u;
#ifndef FX_PORT_INSTALL_TEST
            FxResult cleanup = fx_card_boot_unmap_alias_raw(page_alias[idx]);
#else
            FxResult cleanup = fx_card_boot_unmap_alias(page_alias[idx]);
#endif
            if (cleanup == FX_OK) {
                page_open[idx] = 0u;
                any_unmapped = 1;
            } else {
                /* Mark uncertain (2) so rollback verifies/re-maps via ensure_alias before writing. */
                page_open[idx] = 2u;
                result = cleanup;
                break;
            }
        }
#ifndef FX_PORT_INSTALL_TEST
        if (any_unmapped || result != FX_OK) fx_card_boot_invalidate_tlb();
#else
        (void)any_unmapped;
#endif
        /* Re-check ABORT after unmap before publishing fx_card_port_phase = 1 (R4-01). */
        if (result == FX_OK &&
            (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT)) {
            result = FX_INTERRUPTED;
        }
    }

    uint32_t finish_bits = 0u;
    if (result != FX_OK && written) {
        /* Revert every patched route back to route->before on post-write failure. */
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            size_t pi = route_page[i];
            if (page_open[pi] == 0u) {
                if (fx_card_boot_map_alias(page_va[pi], page_alias[pi]) == FX_OK)
                    page_open[pi] = 1u;
            } else if (page_open[pi] == 2u) {
                /* Previous unmap failed; verify alias is still writable or re-map safely (F-14). */
                if (fx_card_boot_ensure_alias(page_va[pi], page_alias[pi]) == FX_OK)
                    page_open[pi] = 1u;
                else
                    page_open[pi] = 0u;
            }
            if (page_open[pi] == 1u) {
                uintptr_t dst = FX_ROUTE_WRITE_PTR(page_alias[pi], route_off[i]);
                atomic_store_explicit((_Atomic uint32_t *)dst, fx_card_port_routes[i].before,
                                      memory_order_relaxed);
                fx_card_boot_clean(dst, 4u);
            }
        }
        fx_card_boot_sync_instructions();
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            uintptr_t site_ptr = FX_ROUTE_SITE_PTR(fx_card_port_routes[i].site);
            if (*(const volatile uint32_t *)site_ptr != fx_card_port_routes[i].before)
                finish_bits |= FX_BOOT_GATE_ROLLBACK_FAILED;
        }
    }

    int any_cleanup = 0;
    for (size_t k = mapped; k > 0u; --k) {
        size_t idx = k - 1u;
        if (page_open[idx]) {
#ifndef FX_PORT_INSTALL_TEST
            (void)fx_card_boot_unmap_alias_raw(page_alias[idx]);
#else
            (void)fx_card_boot_unmap_alias(page_alias[idx]);
#endif
            page_open[idx] = 0u;
            any_cleanup = 1;
        }
    }
#ifndef FX_PORT_INSTALL_TEST
    if (any_cleanup) fx_card_boot_invalidate_tlb();
#else
    (void)any_cleanup;
#endif

    if (result != FX_OK && pages_touched) {
        if (fx_card_boot_restore_code_pages() == FX_OK)
            s_pc_rec.sd_flags |= FX_PC_FLAG_PARTIAL_INSTALL_CLEANED;
        else
            s_pc_rec.sd_flags |= FX_PC_FLAG_PAGE_RESTORE_FAIL;
        if (s_pc_rec.verdict == FX_PC_VERDICT_NONE)
            s_pc_rec.verdict = FX_PC_VERDICT_INSTALL_FAIL;
        pc_rec_flush(ctrl_alias);
    }

    if (result == FX_OK && committing) {
        k_undo.alias_base = route_aliases_base;
        k_undo.veneer_base = use_veneers ? veneer_base : 0u;
        k_undo.mapped = (uint16_t)mapped;
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
#ifndef FX_PORT_INSTALL_TEST
            if (route_skipped(i)) continue;
#endif
            k_undo.route_page[i] = route_page[i];
            k_undo.route_installed[i] = 1u;
        }
        k_undo.armed = 1u;
        /* PIE Port has real writable .data: publish phase directly without alias churn. */
        atomic_store_explicit(&fx_card_port_phase, 1u, memory_order_release);
        fx_card_boot_sync_instructions();
        finish_bits |= FX_BOOT_GATE_COMMITTED;
        /* Publication owns these retained routes for the rest of the boot. */
    }
    if (committing)
        gate_finish_commit(ctrl_alias, finish_bits);
    return result;
}

/* 1 when the instruction at `site` is `stock`, or is exactly the branch this
 * Port's own route table wrote over `stock` in the current install. Runtime
 * checks of firmware code use this instead of comparing with the stock word:
 * a site the Port patches itself would otherwise refuse the Port's own services.
 * Anything else (another patch, an unknown firmware) still answers 0. */
int fx_card_port_site_intact(uintptr_t site, uint32_t stock) {
    const uint32_t word = *(const volatile uint32_t *)FX_ROUTE_SITE_PTR(site);
    if (word == stock) return 1;
    if (!k_undo.armed) return 0;
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
        const FxPortRoute *route = &fx_card_port_routes[i];
        if (route->site != site) continue;
        /* Ours only when this install put it there, over the word the caller
         * expects, and it still is exactly the branch that was written. */
        if (!k_undo.route_installed[i] || route->before != stock) return 0;
        const uintptr_t to = k_undo.veneer_base ? k_undo.veneer_base + i * FX_VENEER_BYTES
                                                : (uintptr_t)route->gate;
        const int64_t delta = (int64_t)to - (int64_t)site;
        return word == ((route->link ? UINT32_C(0x94000000) : UINT32_C(0x14000000)) |
                        ((uint32_t)(delta / 4) & UINT32_C(0x3ffffff)));
    }
    return 0;
}

void fx_card_port_quiesce(void) {
    atomic_store_explicit(&s_shutdown_latched, 1u, memory_order_release);
    atomic_store_explicit(&fx_card_port_phase, 0u, memory_order_release);
    uintptr_t alias = k_undo.ctrl_alias ? k_undo.ctrl_alias : FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) == FX_OK)
        atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_ABORT, memory_order_release);
}

/* Put the stock word back at every installed route. Returns how many sites do
 * not read back as stock; *result keeps the first error. */
static uint32_t restore_routes(FxResult *result_out) {
    FxResult result = *result_out;
    uint32_t not_restored = 0u;
    if (k_undo.armed) {
        uint8_t page_open[ROUTE_COUNT] = {0};
        uint8_t page_needed[ROUTE_COUNT] = {0};
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            if (!k_undo.route_installed[i]) continue;
            page_needed[k_undo.route_page[i]] = 1u;
        }
        for (size_t k = 0u; k < k_undo.mapped; ++k) {
            if (!page_needed[k]) continue;
            uintptr_t alias = FX_ROUTE_ALIAS_PTR(k_undo.alias_base, k);
            FxResult mapped = FX_PORT_BOOT_MAP_RAW(k_undo.page_va[k], alias);
            if (mapped == FX_OK) {
                page_open[k] = 1u;
            } else if (mapped == FX_BUSY &&
                       fx_card_boot_ensure_alias(k_undo.page_va[k], alias) == FX_OK) {
                /* Reuse an existing verified alias to the same page without
                 * unmapping someone else's entry. */
                page_open[k] = 2u;
                s_pc_rec.sd_flags |= FX_PC_FLAG_BUSY_ALIAS_REUSED;
            } else if (result == FX_OK) {
                result = mapped;
            }
        }
        FX_PORT_BOOT_TLB_SYNC();
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            if (!k_undo.route_installed[i]) continue;
            size_t k = k_undo.route_page[i];
            if (!page_open[k]) {
                if (result == FX_OK) result = FX_CAPABILITY;
                continue;
            }
            const FxPortRoute *route = &fx_card_port_routes[i];
            uintptr_t alias = FX_ROUTE_ALIAS_PTR(k_undo.alias_base, k);
            uintptr_t dst = FX_ROUTE_WRITE_PTR(alias, route->site & (FX_BOOT_PAGE - 1u));
            atomic_store_explicit((_Atomic uint32_t *)dst, route->before, memory_order_relaxed);
            FX_PORT_BOOT_CLEAN_POC(dst, 4u);
        }
        fx_card_boot_sync_instructions();
        for (size_t k = 0u; k < k_undo.mapped; ++k) {
            if (page_open[k] != 1u) continue;
            FxResult unmapped = FX_PORT_BOOT_UNMAP_RAW(FX_ROUTE_ALIAS_PTR(k_undo.alias_base, k));
            if (unmapped != FX_OK && result == FX_OK) result = unmapped;
        }
        FX_PORT_BOOT_TLB_SYNC();
        for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
            if (!k_undo.route_installed[i]) continue;
            const FxPortRoute *route = &fx_card_port_routes[i];
            uint32_t cur = *(const volatile uint32_t *)FX_ROUTE_SITE_PTR(route->site);
            if (cur != route->before) {
                if (!not_restored) {
                    s_pc_rec.bad_route_idx = (uint32_t)i;
                    s_pc_rec.bad_route_word = cur;
                }
                ++not_restored;
            }
        }
        if (not_restored) {
            s_pc_rec.sd_flags |= FX_PC_FLAG_ROUTE_RESTORE_FAIL;
            if (result == FX_OK) result = FX_INTEGRITY;
        }
    }
    *result_out = result;
    return not_restored;
}

void fx_card_port_uninstall_ex(uint32_t sd_flags, uint32_t last_act, int threads_idle) {
    FxResult result = FX_OK;
    atomic_store_explicit(&s_shutdown_latched, 1u, memory_order_release);
    atomic_store_explicit(&fx_card_port_phase, 0u, memory_order_release);

    uintptr_t ctrl_alias = k_undo.ctrl_alias ? k_undo.ctrl_alias : FX_ACTIVE_ALIAS();
    const int have_ctrl = (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, ctrl_alias) == FX_OK);
    if (have_ctrl) {
        /* Keep FX_BOOT_GATE_ABORT asserted across the entire cleanup window. */
        atomic_fetch_or_explicit(GATE_W(ctrl_alias), FX_BOOT_GATE_ABORT, memory_order_release);
    }
    pc_rec_load_or_init(have_ctrl ? ctrl_alias : 0u, 0);
    s_pc_rec.prev_phase = atomic_load_explicit(PHASE_R, memory_order_acquire);
    s_pc_rec.prev_gate = atomic_load_explicit(GATE_R, memory_order_acquire);
    s_pc_rec.prev_stage = atomic_load_explicit(
        (const _Atomic uint32_t *)(uintptr_t)FX_BOOT_STAGE_ADDRESS, memory_order_acquire);
    s_pc_rec.sd_last_act = last_act;
    s_pc_rec.sd_flags |= sd_flags;

    if (threads_idle < 0) {
        threads_idle = fx_card_port_wait_attach_idle(500u);
        if (!threads_idle) s_pc_rec.sd_flags |= FX_PC_FLAG_ATTACH_TIMEOUT;
    }

    if (!threads_idle) {
        /* Do NOT unmap code pages or wipe FX_BOOT_GATE_ABORT/phase while a
         * thread may still be executing Port code: keeping ABORT latched lets
         * it exit cleanly when its blocking call returns and tells the next
         * warm boot that the previous shutdown was incomplete.
         * The route words themselves can go back: with phase 0 each gate
         * already falls through to stock, so this only stops new entries. */
        s_pc_rec.sd_not_restored = restore_routes(&result);
        s_pc_rec.prev_result = (uint32_t)FX_BUSY;
        s_pc_rec.sd_flags |= FX_PC_FLAG_CTRL_KEPT_ABORT;
        pc_rec_flush(have_ctrl ? ctrl_alias : 0u);
        return;
    }

    /* If shutdown interrupted an in-flight Loader worker (phase == HANDED_OFF),
     * give the unmodified Loader worker a short bounded window after attach
     * exits to finish its trailing `CTRL+0 = READY (4)` store so it does not
     * stamp phase=4 onto the control page AFTER we clear [0, 192). */
    if (s_pc_rec.prev_phase == 3u) {
        for (uint32_t w = 0u; w < 10u; ++w) {
            if (atomic_load_explicit(PHASE_R, memory_order_acquire) == 4u) break;
            if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
        }
    }

    uint32_t not_restored = restore_routes(&result);

    /* Always restore copy-on-remap code pages once threads are idle, even when
     * k_undo.armed == 0 (e.g. partial install before COMMITTING). */
    FxResult restored = fx_card_boot_restore_code_pages();
    if (restored != FX_OK) {
        s_pc_rec.sd_flags |= FX_PC_FLAG_PAGE_RESTORE_FAIL;
        if (result == FX_OK) result = restored;
    }
    FX_PORT_BOOT_TLB_SYNC();
    fx_card_boot_sync_instructions();

    s_pc_rec.prev_result = (uint32_t)result;
    s_pc_rec.sd_not_restored = not_restored;

    if (result != FX_OK || not_restored != 0u || !have_ctrl) {
        /* Incomplete restore: keep k_undo.armed and keep FX_BOOT_GATE_ABORT /
         * phase in the control page so the next warm boot never silently
         * installs over patched sites. */
        if (have_ctrl && not_restored)
            atomic_fetch_or_explicit(GATE_W(ctrl_alias), FX_BOOT_GATE_ROLLBACK_FAILED,
                                     memory_order_release);
        s_pc_rec.sd_flags |= FX_PC_FLAG_CTRL_KEPT_ABORT;
        pc_rec_flush(have_ctrl ? ctrl_alias : 0u);
        return;
    }

    k_undo.armed = 0u;
    s_pc_rec.sd_flags |= FX_PC_FLAG_CLEAN_UNINSTALL;
    /* Persist FXPC record at +192 BEFORE clearing [0, 192). */
    pc_rec_flush(ctrl_alias);
    for (uintptr_t off = 0u; off < 192u; off += 4u)
        *(volatile uint32_t *)(ctrl_alias + off) = 0u;
    FX_PORT_BOOT_CLEAN_POC(ctrl_alias, FX_BOOT_PAGE);
}

#ifdef FX_HOT_RESUME
/* Every stock word is back and the control page was cleared. */
int fx_card_port_undone(void) {
    return !k_undo.armed && !atomic_load_explicit(GATE_R, memory_order_acquire) &&
        !atomic_load_explicit(STATE_R, memory_order_acquire);
}

/* The Port could not give everything back: a second one must not be loaded on
 * top of it. Loader v0.1.4 clears ABORT and loads BOOT.BIN again when a cancelled
 * power-off finds the phase finished (2 or 4) and its shutdown mark set. The mark
 * alone is not enough, the Port is no longer called at the next power-off. No
 * Loader starts from phase 3, and a later complete undo clears the page. */
void fx_card_port_keep_loader_out(void) {
    if (fx_card_port_undone()) return;
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return;
    if (!(atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT)) return;
    _Atomic uint32_t *phase = (_Atomic uint32_t *)alias;
    uint32_t seen = atomic_load_explicit(phase, memory_order_acquire);
    while ((seen == 2u || seen == 4u) &&
           !atomic_compare_exchange_weak_explicit(phase, &seen, 3u, memory_order_acq_rel, memory_order_acquire)) {}
    atomic_store_explicit((_Atomic uint32_t *)(alias + FX_BOOT_SHUTDOWN_SEEN_OFFSET), 0u, memory_order_release);
}
#endif

void fx_card_port_uninstall(void) {
    fx_card_port_uninstall_ex(0u, 0u, -1);
}

uintptr_t fx_card_port_state_get(void) {
    return atomic_load_explicit(STATE_R, memory_order_acquire);
}

#ifndef FX_PORT_INSTALL_TEST
/* Boot-diagnostic mirrors at control-page +64..+124 (unused by the protocol). */
void fx_card_port_diag(uint32_t slot, uint32_t value) {
    if (!fx_diag_armed || slot >= 16u) return;
    *(volatile uint32_t *)(FX_ACTIVE_ALIAS() + 64u + slot * 4u) = value;
}
#endif

uintptr_t fx_card_port_state_publish(uintptr_t candidate) {
    uintptr_t current = fx_card_port_state_get();
    if (current || !candidate) return current;
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return 0u;
    uintptr_t expected = 0u;
    if (atomic_compare_exchange_strong_explicit(STATE_W(alias), &expected, candidate,
            memory_order_acq_rel, memory_order_acquire)) {
        return candidate;
    }
    return expected;
}

void fx_card_port_notify_shutdown(void) {
    /* Always latch the Port-owned flag even if a private TTBR0 root lacks the alias (M-11). */
    atomic_store_explicit(&s_shutdown_latched, 1u, memory_order_release);
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (atomic_load_explicit(PHASE_R, memory_order_acquire) != 0u &&
        fx_card_boot_alias_live(FX_BOOT_CONTROL_ADDRESS, alias)) {
        uint32_t prev = atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_ABORT, memory_order_acq_rel);
        if (!(prev & FX_BOOT_GATE_ABORT))
            atomic_store_explicit(&g_shutdown_aborted, 1u, memory_order_release);
    }
}

void fx_card_port_cancel_shutdown(void) {
    atomic_store_explicit(&s_shutdown_latched, 0u, memory_order_release);
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (!atomic_exchange_explicit(&g_shutdown_aborted, 0u, memory_order_acq_rel))
        return;
    if (atomic_load_explicit(PHASE_R, memory_order_acquire) != 0u &&
        fx_card_boot_alias_live(FX_BOOT_CONTROL_ADDRESS, alias))
        atomic_fetch_and_explicit(GATE_W(alias), ~(uint32_t)FX_BOOT_GATE_ABORT, memory_order_release);
}

int fx_card_port_stopping(void) {
    return atomic_load_explicit(&s_shutdown_latched, memory_order_acquire) != 0u ||
        (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT) != 0u;
}

int fx_card_port_boot_aborted(void) {
    if (fx_card_port_stopping())
        return 1;
    return fx_card_boot_mount_state(0) == FX_CARD_MOUNT_FAILED;
}

int fx_card_port_card_mounted(void) {
    return !fx_card_port_runtime_media_removed() &&
        fx_card_boot_mount_state(0) == FX_CARD_MOUNT_READY;
}

#ifdef FX_BOOT_Z63
int fx_card_port_attachment_ready(void) {
    return (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_READY) != 0u;
}

static FxResult change_worker_gate(uint32_t bit, uint32_t required) {
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return FX_IO;
    uint32_t gate = atomic_load_explicit(GATE_R, memory_order_acquire);
    for (;;) {
        if (gate & (FX_BOOT_GATE_START_CLOSED | FX_BOOT_GATE_ABORT)) return FX_INTERRUPTED;
        if (!fx_boot_start_window_open(gate) || (gate & required) != required) return FX_STATE;
        if (gate & bit) return FX_BUSY;
        if (atomic_compare_exchange_weak_explicit(
                GATE_W(alias), &gate, gate | bit,
                memory_order_acq_rel, memory_order_acquire))
            return FX_OK;
    }
}

FxResult fx_card_port_claim_workers(void) {
    return change_worker_gate(FX_BOOT_GATE_WORKERS_CLAIMED, 0u);
}

FxResult fx_card_port_close_start_window(void) {
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return FX_IO;
    atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_START_CLOSED, memory_order_release);
    return FX_OK;
}

FxResult fx_card_port_confirm_workers(void) {
    return change_worker_gate(FX_BOOT_GATE_WORKERS_CONFIRMED, FX_BOOT_GATE_WORKERS_CLAIMED);
}

int fx_card_port_can_start_workers(void) {
    uint32_t gate = atomic_load_explicit(GATE_R, memory_order_acquire);
    return fx_boot_start_window_open(gate) && (gate & FX_BOOT_GATE_WORKERS_CLAIMED);
}

int fx_card_port_workers_confirmed(void) {
    return (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_WORKERS_CONFIRMED) != 0u;
}

int fx_card_port_workers_can_run(void) {
    return fx_boot_workers_can_run(atomic_load_explicit(GATE_R, memory_order_acquire));
}

int fx_card_port_app_ready_seen(void) {
    return (atomic_load_explicit(GATE_R, memory_order_acquire) &
            FX_BOOT_GATE_APP_READY_SEEN) != 0u;
}
#endif

void fx_card_port_wait_boot(void) {
#ifndef FX_PORT_INSTALL_TEST
    fx_card_port_diag(10u, 1u); /* entered */
#endif
    uint32_t phase = atomic_load_explicit(PHASE_R, memory_order_acquire);
    if (phase == 0u || phase == 2u || phase == 4u) return;
    if (atomic_load_explicit(&s_shutdown_latched, memory_order_acquire) != 0u) return;
    if (atomic_load_explicit(GATE_R, memory_order_acquire) &
        (FX_BOOT_GATE_READY | FX_BOOT_GATE_ABORT | FX_BOOT_GATE_BARRIER_EXPIRED))
        return;
    const uint64_t began = fx_card_boot_clock_ms(0);
    uint64_t last_progress_ms = began;
    uint32_t last_seq = atomic_load_explicit(PROGRESS_R, memory_order_acquire);
    uint32_t idle_iters = 0u;
#ifndef FX_PORT_INSTALL_TEST
    uint32_t iters_done = 0u;
#endif
    /* Progress-lease wait (SL-10): renews 10 s idle lease while progress_seq advances,
     * bounded by 30 s hard cap and independent iteration caps. */
    for (uint32_t iter = 0u; iter < 6001u; ++iter) {
#ifndef FX_PORT_INSTALL_TEST
        iters_done = iter;
#endif
        phase = atomic_load_explicit(PHASE_R, memory_order_acquire);
        if (phase == 0u || phase == 2u || phase == 4u) return;
        if (atomic_load_explicit(&s_shutdown_latched, memory_order_acquire) != 0u) return;
        uint32_t gate = atomic_load_explicit(GATE_R, memory_order_acquire);
        if (gate & (FX_BOOT_GATE_READY | FX_BOOT_GATE_ABORT | FX_BOOT_GATE_BARRIER_EXPIRED)) return;
        if (phase == 1u && fx_card_boot_mount_state(0) == FX_CARD_MOUNT_FAILED) return;
        uint64_t now = fx_card_boot_clock_ms(0);
        uint32_t seq = atomic_load_explicit(PROGRESS_R, memory_order_acquire);
        if (seq != last_seq) {
            last_seq = seq;
            last_progress_ms = now;
            idle_iters = 0u;
        } else {
            ++idle_iters;
        }
        if (idle_iters >= 2001u ||
            (now >= last_progress_ms && (now - last_progress_ms) >= 10000u) ||
            (now >= began && (now - began) >= 30000u))
            break;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
    }
#ifndef FX_PORT_INSTALL_TEST
    fx_card_port_diag(11u, (iters_done & 0xffffu) | ((idle_iters & 0xffffu) << 16));
#endif
    /* Latch BARRIER_EXPIRED so subsequent Stage-4 events never stack hangs (P1-05). */
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) == FX_OK)
        atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_BARRIER_EXPIRED, memory_order_release);
}

#if !defined(FX_PORT_INSTALL_TEST) || defined(FX_PORT_INSTALL_TEST_ATTACH)
FxResult fx_card_port_attach(void) {
    if (atomic_load_explicit(&s_shutdown_latched, memory_order_acquire))
        return FX_INTERRUPTED;
    uintptr_t alias = FX_ACTIVE_ALIAS();
    FxResult r = fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias);
    if (r != FX_OK) return r;
    uint32_t state = atomic_load_explicit(GATE_R, memory_order_acquire);
    if (state & FX_BOOT_GATE_ABORT) return FX_INTERRUPTED;
    if (state & FX_BOOT_GATE_ATTACHED) return FX_BUSY;
    uint32_t expected_idle = 0u;
    if (!atomic_compare_exchange_strong_explicit(&s_attach_in_flight, &expected_idle, 1u,
                                                 memory_order_acq_rel, memory_order_acquire))
        return FX_BUSY;
    if (atomic_load_explicit(&s_shutdown_latched, memory_order_acquire) ||
        (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT)) {
        atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
        return FX_INTERRUPTED;
    }
    uint32_t prev = atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_ATTACHED, memory_order_acq_rel);
    if (prev & FX_BOOT_GATE_ABORT) {
        atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
        return FX_INTERRUPTED;
    }
    if (prev & FX_BOOT_GATE_ATTACHED) {
        atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
        return FX_BUSY;
    }
#ifdef FX_PORT_INSTALL_TEST_ATTACH
    extern FxResult fx_test_port_attach_hook(void);
    r = fx_test_port_attach_hook();
#elif defined(FX_CARD_PORT_ATTACH)
    extern FxResult FX_CARD_PORT_ATTACH(void);
    r = FX_CARD_PORT_ATTACH();
#else
    extern FxResult fx_port_card_attach(void);
    r = fx_port_card_attach();
#endif
    if (r != FX_OK || atomic_load_explicit(&s_shutdown_latched, memory_order_acquire)) {
        atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
        return r != FX_OK ? r : FX_INTERRUPTED;
    }
    state = atomic_load_explicit(GATE_R, memory_order_acquire);
    for (;;) {
        if (atomic_load_explicit(&s_shutdown_latched, memory_order_acquire) ||
            (state & FX_BOOT_GATE_ABORT)) {
            atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
            return FX_INTERRUPTED;
        }
        if (atomic_compare_exchange_weak_explicit(
                GATE_W(alias), &state, state | FX_BOOT_GATE_READY,
                memory_order_acq_rel, memory_order_acquire)) {
            atomic_store_explicit(&s_attach_in_flight, 0u, memory_order_release);
            return FX_OK;
        }
    }
}
#endif
