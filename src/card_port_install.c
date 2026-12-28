#ifndef FX_PORT_INSTALL_TEST
#include "card_boot_profile.h"
#endif
#include "card_boot_native.h"
#include "platform/common/port_media.h"
#include <stdatomic.h>

typedef struct {
    uint64_t gate;
    uint32_t site,before,link,reserved;
} FxPortRoute;

enum { FX_VENEER_WORDS = 6u, FX_VENEER_BYTES = 24u };

#ifndef FX_PORT_INSTALL_TEST
#include "card_port_routes.h"
#define FX_CP_USE_BATCH_CLAIM
#define FX_ROUTE_SITE_PTR(s) ((uintptr_t)(s))
#define FX_ROUTE_ALIAS_PTR(base, idx) ((base) + (idx) * FX_BOOT_PAGE)
#define FX_ROUTE_WRITE_PTR(alias_base, off) ((alias_base) + (off))
#define FX_ACTIVE_ALIAS() fx_card_boot_active_alias()
#define FX_ROUTE_ALIASES_BASE(alias) ((alias) + UINT32_C(0x10000))
#include "internal/card_port_xip_bbm.h"
#define ROUTE_COUNT (sizeof(fx_card_port_routes)/sizeof(fx_card_port_routes[0]))
#else
#include "card_port_install_test_defs.h"
#define FX_MIGRATE_ROUTE_PAGE(va) fx_card_boot_ensure_ddr_copy((va), FX_BOOT_PAGE, 1u)
#ifndef FX_ACTIVE_ALIAS
#define FX_ACTIVE_ALIAS() ((uintptr_t)FX_BOOT_ALIAS_ADDRESS)
#endif
#ifndef FX_ROUTE_ALIASES_BASE
#define FX_ROUTE_ALIASES_BASE(alias) FX_ROUTE_ALIASES_ADDR
#endif
#endif

extern _Atomic uint32_t fx_card_port_phase;

#define PHASE_R ((const _Atomic uint32_t *)(uintptr_t)FX_BOOT_CONTROL_ADDRESS)
#define GATE_R ((const _Atomic uint32_t *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + 4u))
#define STATE_R ((const _Atomic uintptr_t *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + 8u))
#define PROGRESS_R ((const _Atomic uint32_t *)(uintptr_t)FX_BOOT_PROGRESS_ADDRESS)
#define GATE_W(alias) ((_Atomic uint32_t *)((alias) + 4u))
#define STATE_W(alias) ((_Atomic uintptr_t *)((alias) + 8u))

#ifdef FX_Z63_SHUTDOWN_CLEANUP
char fx_port_media_drive;
_Atomic uint32_t fx_port_format_state;
#include "fenestra_load_sequence.h"
#include "card_port_timing.h"

/* Only the winning attach publishes the cold install to the loader task. */
static FxZ63InstallTiming install_timing;
static _Atomic uint32_t timing_ready;

const FxZ63InstallTiming *fx_z63_install_timing(uint64_t loader_start) {
    const FxZ63InstallTiming *t = &install_timing;
    if (!atomic_load_explicit(&timing_ready, memory_order_acquire) || !t->install ||
        t->install > t->claim || t->claim > t->claimed || t->claimed > t->routes ||
        t->routes > t->attach || t->attach > loader_start) return 0;
    return t;
}

#define FX_CP_TICK(name) const uint64_t name = fx_load_ticks_now()
#define FX_CP_INSTALL_TIMING(start, before, after) \
    install_timing = (FxZ63InstallTiming){start, before, after, fx_load_ticks_now(), 0u}
#define FX_CP_ATTACH_TIMING(start) do { \
    install_timing.attach = (start); \
    atomic_store_explicit(&timing_ready, 1u, memory_order_release); \
} while (0)

extern void fx_z63_undo_begin(uintptr_t ctrl_alias);
extern void fx_z63_undo_arm(uintptr_t alias_base, const uintptr_t *pva, const uint16_t *rp, size_t mapped, uintptr_t arena);
extern FxResult fx_z63_claim_code_page(uintptr_t page_va, uint32_t executable);
extern FxResult fx_z63_claim_code_pages_batch(const uintptr_t *pages, size_t count, uint32_t executable);
extern FxResult fx_z63_restore_code_pages(void);
extern void fx_z63_attach_enter(void);
extern void fx_z63_attach_leave(void);
static void install_begin(uintptr_t alias, const FxCardPayloadBoot *boot) {
    /* Publish the Core's boot letter before any route can run on FileService. */
    fx_port_media_drive = boot && boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->boot_drive
        ? (char)boot->boot_drive : 'A';
    fx_z63_undo_begin(alias);
}
#define FX_CP_CLAIM_PAGE(p) fx_z63_claim_code_page((p), 1u)
/* Batch-claim all unique route pages so TLB/IC invalidation runs once per install. */
#define FX_CP_CLAIM_PAGES(p,n,res) do { (res) = fx_z63_claim_code_pages_batch((p), (n), 1u); } while (0)
#define FX_CP_UNDO_ARM(a,p,r,m) fx_z63_undo_arm((a),(p),(r),(m),veneer_base)
#define FX_CP_UNDO_FAIL(r) do { if ((r) != FX_OK) (void)fx_z63_restore_code_pages(); } while (0)
#define FX_CP_ATTACH_ENTER() fx_z63_attach_enter()
#define FX_CP_ATTACH_LEAVE() fx_z63_attach_leave()
#else
#define FX_CP_TICK(name) ((void)0)
#define FX_CP_INSTALL_TIMING(start, before, after) ((void)0)
#define FX_CP_ATTACH_TIMING(start) ((void)0)
#define install_begin(alias,boot) ((void)(alias))
#define FX_CP_CLAIM_PAGE(p) FX_MIGRATE_ROUTE_PAGE(p)
#define FX_CP_CLAIM_PAGES(p,n,res) do { \
    for (size_t _ci = 0u; _ci < (n) && (res) == FX_OK; ++_ci) \
        (res) = FX_CP_CLAIM_PAGE((p)[_ci]); \
} while (0)
#define FX_CP_UNDO_ARM(a,p,r,m) ((void)(a),(void)(p),(void)(r),(void)(m))
#define FX_CP_UNDO_FAIL(r) ((void)(r))
#define FX_CP_ATTACH_ENTER() ((void)0)
#define FX_CP_ATTACH_LEAVE() ((void)0)
#endif

static void gate_finish_commit(uintptr_t alias, uint32_t set_bits) {
    uint32_t g = atomic_load_explicit(GATE_R, memory_order_acquire);
    for (;;) {
        uint32_t next = (g & ~(uint32_t)FX_BOOT_GATE_COMMITTING) | set_bits;
        if (atomic_compare_exchange_weak_explicit(
                GATE_W(alias), &g, next, memory_order_acq_rel, memory_order_acquire))
            return;
    }
}

static void record_clean_line(uintptr_t dst, uintptr_t *lines, size_t *count) {
    uintptr_t line = dst & ~(uintptr_t)63u;
    for (size_t k = 0u; k < *count; ++k) {
        if (lines[k] == line) return;
    }
    lines[(*count)++] = line;
}

static void flush_unique_lines(const uintptr_t *lines, size_t count) {
    for (size_t i = 0u; i < count; ++i)
        fx_card_boot_clean(lines[i], 64u);
    fx_card_boot_sync_instructions();
}

static void write_patched_routes(const uintptr_t *page_alias, const uint16_t *route_page,
                                 const uint16_t *route_off, const uint32_t *branches) {
    uintptr_t lines[ROUTE_COUNT];
    size_t line_count = 0u;
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
        uintptr_t dst = FX_ROUTE_WRITE_PTR(page_alias[route_page[i]], route_off[i]);
        atomic_store_explicit((_Atomic uint32_t *)dst, branches[i], memory_order_relaxed);
        record_clean_line(dst, lines, &line_count);
    }
    flush_unique_lines(lines, line_count);
}

static void rollback_patched_routes(const uintptr_t *page_va, const uintptr_t *page_alias,
                                    uint8_t *page_open, const uint16_t *route_page,
                                    const uint16_t *route_off) {
    uintptr_t lines[ROUTE_COUNT];
    size_t line_count = 0u;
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
            record_clean_line(dst, lines, &line_count);
        }
    }
    flush_unique_lines(lines, line_count);
}

FxResult fx_card_port_install(const FxCardPayloadBoot *boot) {
    FX_CP_TICK(install_start);
    if (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT)
        return FX_INTERRUPTED;
    if (atomic_load_explicit(&fx_card_port_phase, memory_order_acquire))
        return FX_STATE;
    const uintptr_t ctrl_alias = (boot && boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->alias_address)
        ? (uintptr_t)boot->alias_address : FX_ACTIVE_ALIAS();
    FxResult result = fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, ctrl_alias);
    if (result != FX_OK) return result;
    install_begin(ctrl_alias, boot);

#ifdef FX_PORT_INSTALL_TEST
    const int use_veneers = (boot && boot->copy != 0);
#else
    /* Production PIE gates pop (x16, x17) pushed by the 24-byte veneer island;
     * branching directly to route->gate without veneers would corrupt SP. */
    if (!boot || !boot->copy) return FX_ARGUMENT;
    const int use_veneers = 1;
#endif
    const uintptr_t veneer_base = (boot && boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->arena_address)
        ? (uintptr_t)boot->arena_address : (uintptr_t)FX_CARD_PAYLOAD_ADDRESS;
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

    uintptr_t page_va[ROUTE_COUNT], page_alias[ROUTE_COUNT];
    uint8_t page_open[ROUTE_COUNT];
    uint16_t route_page[ROUTE_COUNT], route_off[ROUTE_COUNT];
    uint32_t branches[ROUTE_COUNT];
    size_t unique_pages = 0u, mapped = 0u;
    const uintptr_t route_aliases_base = FX_ROUTE_ALIASES_BASE(ctrl_alias);

    /* Validate all preimages and gather unique route pages before any MMU mutation. */
    for (size_t i = 0u; i < ROUTE_COUNT; ++i) {
        const FxPortRoute *route = &fx_card_port_routes[i];
        uintptr_t site_ptr = FX_ROUTE_SITE_PTR(route->site);
        uintptr_t page = site_ptr & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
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
            ++unique_pages;
        }
        route_page[i] = (uint16_t)pi;
        route_off[i] = (uint16_t)(site_ptr - page);
        branches[i] = (route->link ? UINT32_C(0x94000000) : UINT32_C(0x14000000)) |
                      ((uint32_t)(delta / 4) & UINT32_C(0x3ffffff));
    }

    FX_CP_TICK(claim_start);
#ifdef FX_CP_USE_BATCH_CLAIM
    if (result == FX_OK && unique_pages)
        FX_CP_CLAIM_PAGES(page_va, unique_pages, result);
#endif
    FX_CP_TICK(claim_end);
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
                break;
            }
        }
    }

    int written = 0;
    if (result == FX_OK && committing) {
        write_patched_routes(page_alias, route_page, route_off, branches);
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
        rollback_patched_routes(page_va, page_alias, page_open, route_page, route_off);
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

    if (result == FX_OK && committing) {
        FX_CP_UNDO_ARM(route_aliases_base, page_va, route_page, mapped);
        atomic_store_explicit(&fx_card_port_phase, 1u, memory_order_release);
        fx_card_boot_sync_instructions();
        FX_CP_INSTALL_TIMING(install_start, claim_start, claim_end);
        finish_bits |= FX_BOOT_GATE_COMMITTED;
    }
    FX_CP_UNDO_FAIL(result);
    if (committing)
        gate_finish_commit(ctrl_alias, finish_bits);
    return result;
}

uintptr_t fx_card_port_state_get(void) {
    return atomic_load_explicit(STATE_R, memory_order_acquire);
}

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

static _Atomic uint32_t g_shutdown_aborted;
static _Atomic uint32_t g_shutdown_requested;

void fx_card_port_notify_shutdown(void) {
    /* Always latch Port-owned shutdown flag even if a private TTBR0 root lacks alias (M-11). */
    atomic_store_explicit(&g_shutdown_requested, 1u, memory_order_release);
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (atomic_load_explicit(PHASE_R, memory_order_acquire) != 0u &&
        fx_card_boot_alias_live(FX_BOOT_CONTROL_ADDRESS, alias)) {
        uint32_t prev = atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_ABORT, memory_order_acq_rel);
        if (!(prev & FX_BOOT_GATE_ABORT))
            atomic_store_explicit(&g_shutdown_aborted, 1u, memory_order_release);
    }
}

void fx_card_port_cancel_shutdown(void) {
    atomic_store_explicit(&g_shutdown_requested, 0u, memory_order_release);
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (!atomic_exchange_explicit(&g_shutdown_aborted, 0u, memory_order_acq_rel))
        return;
    if (atomic_load_explicit(PHASE_R, memory_order_acquire) != 0u &&
        fx_card_boot_alias_live(FX_BOOT_CONTROL_ADDRESS, alias))
        atomic_fetch_and_explicit(GATE_W(alias), ~(uint32_t)FX_BOOT_GATE_ABORT, memory_order_release);
}

int fx_card_port_stopping(void) {
    return fx_port_media_removed() || atomic_load_explicit(&g_shutdown_requested, memory_order_acquire) ||
           (atomic_load_explicit(GATE_R, memory_order_acquire) & FX_BOOT_GATE_ABORT);
}

FxCardMountState fx_card_port_boot_status(void) {
    if (fx_card_port_stopping())
        return FX_CARD_MOUNT_FAILED;
    return fx_card_boot_mount_state(0);
}

int fx_card_port_boot_aborted(void) {
    return fx_card_port_boot_status() == FX_CARD_MOUNT_FAILED;
}

int fx_card_port_card_mounted(void) {
    if (fx_port_format_busy()) return 0;
    return !fx_port_media_removed() && fx_card_boot_mount_state(0) == FX_CARD_MOUNT_READY;
}

void fx_card_port_wait_boot(void) {
    uint32_t phase = atomic_load_explicit(PHASE_R, memory_order_acquire);
    if (phase == 0u || phase == 2u || phase == 4u) return;
    if (atomic_load_explicit(&g_shutdown_requested, memory_order_acquire) != 0u) return;
    if (atomic_load_explicit(GATE_R, memory_order_acquire) &
        (FX_BOOT_GATE_READY | FX_BOOT_GATE_ABORT | FX_BOOT_GATE_BARRIER_EXPIRED))
        return;
    const uint64_t began = fx_card_boot_clock_ms(0);
    uint64_t last_progress_ms = began;
    uint32_t last_seq = atomic_load_explicit(PROGRESS_R, memory_order_acquire);
    uint32_t idle_iters = 0u;
    /* Progress-lease wait (SL-10): renews 10 s idle lease while progress_seq advances,
     * bounded by 30 s hard cap and independent iteration caps. */
    for (uint32_t iter = 0u; iter < 6001u; ++iter) {
        phase = atomic_load_explicit(PHASE_R, memory_order_acquire);
        if (phase == 0u || phase == 2u || phase == 4u) return;
        if (atomic_load_explicit(&g_shutdown_requested, memory_order_acquire) != 0u) return;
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
    /* Latch BARRIER_EXPIRED so subsequent Stage-4 events never stack hangs (P1-05). */
    uintptr_t alias = FX_ACTIVE_ALIAS();
    if (fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) == FX_OK)
        atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_BARRIER_EXPIRED, memory_order_release);
}

#if !defined(FX_PORT_INSTALL_TEST) || defined(FX_PORT_INSTALL_TEST_ATTACH)
FxResult fx_card_port_attach(void) {
    FX_CP_TICK(attach_start);
    FX_CP_ATTACH_ENTER();
    uintptr_t alias = FX_ACTIVE_ALIAS();
    FxResult r = fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias);
    if (r != FX_OK) { FX_CP_ATTACH_LEAVE(); return r; }
    uint32_t state = atomic_load_explicit(GATE_R, memory_order_acquire);
    if (state & FX_BOOT_GATE_ABORT) { FX_CP_ATTACH_LEAVE(); return FX_INTERRUPTED; }
    if (state & FX_BOOT_GATE_ATTACHED) { FX_CP_ATTACH_LEAVE(); return FX_BUSY; }
    uint32_t prev = atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_ATTACHED, memory_order_acq_rel);
    if (prev & FX_BOOT_GATE_ABORT) { FX_CP_ATTACH_LEAVE(); return FX_INTERRUPTED; }
    if (prev & FX_BOOT_GATE_ATTACHED) { FX_CP_ATTACH_LEAVE(); return FX_BUSY; }
    FX_CP_ATTACH_TIMING(attach_start);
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
    if (r == FX_OK)
        atomic_fetch_or_explicit(GATE_W(alias), FX_BOOT_GATE_READY, memory_order_release);
    FX_CP_ATTACH_LEAVE();
    return r;
}
#endif
