/* C40 burst policy on the Z6III C2.01 C60 release mode (PIE-safe module_service).
 *
 * Stock drops a sensor frame when counter % (base / target) != 0. C40 replaces
 * that decision for C60 only, picking the pattern from the base-rate index:
 *   index 2 (120 fps): keep 1 frame in 3, uniform 25.0 ms.
 *   index 4 (60 fps):  keep 2 frames in 3, 40 fps avg (16.7 / 33.3 ms alternating).
 *   anything else:     delegate to stock divider via PIE_JUMP.
 *
 * Pre/post-release counts are scaled to 2/3 of stock while C40 is active, and
 * restored to stock whenever disabled, master-off, or during shutdown. */
#include "services.h"
#include "firmware.h"
#include "burst_c40_addrs.h"
#include "port_burst_c40.h"

#include <stdatomic.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
#endif

#define C40_RELEASE_C60 5u
#define C40_IDLE_TICKS  6u /* ~0.2 s quiet at the 33 ms worker tick */
#define C40_ALIAS_SLOTS 16u

typedef struct {
    uint64_t va;
    uint32_t stock;
    uint32_t target;
} C40WordSlot;

#define C40_TRIPLE(va) {(va), 18u, 12u}, {(va) + 4u, 30u, 20u}, {(va) + 8u, 60u, 40u}
static const C40WordSlot k_c40_slots[] = {
    C40_TRIPLE(Z63_C40_PRE_COUNTS),
    C40_TRIPLE(Z63_C40_SHOTS_COUNTS),
    C40_TRIPLE(Z63_C40_OTHER_COUNTS),
    {Z63_C40_POST_W8_SITE, Z63_C40_POST_W8_STOCK, Z63_C40_POST_W8_TARGET},
    {Z63_C40_POST_W9_SITE, Z63_C40_POST_W9_STOCK, Z63_C40_POST_W9_TARGET},
};
#define C40_SLOTS ((uint32_t)(sizeof(k_c40_slots) / sizeof(k_c40_slots[0])))

extern uint64_t fx_z63_burst_stock_skip(uint64_t, uint64_t, uint64_t, uint64_t,
                                        uint64_t, uint64_t, uint64_t, uint64_t);

static _Atomic uint32_t c40_requested, c40_active, c40_state;
static _Atomic uint32_t c40_kept, c40_skipped, c40_stock;
static _Atomic uint32_t c40_last_index, c40_last_frame, c40_last_gap;
static uint32_t s_idle_ticks;

static uint32_t c40_get(_Atomic uint32_t *v) { return atomic_load_explicit(v, memory_order_acquire); }
static void c40_set(_Atomic uint32_t *v, uint32_t x) { atomic_store_explicit(v, x, memory_order_release); }
static uint32_t c40_add(_Atomic uint32_t *v) { return atomic_fetch_add_explicit(v, 1u, memory_order_relaxed); }

static uint32_t c40_frame(void)
{
    const volatile uint8_t *p = fw_view(Z63_C40_FRAME_COUNTER, 4u);
    return p ? *(const volatile uint32_t *)(const volatile void *)p : 0u;
}

static int c40_inspect(const FxBurstC40Io *io)
{
    int all_stock = 1;
    int all_target = 1;
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        const uint32_t v = io->read32(io->ctx, k_c40_slots[i].va);
        if (v != k_c40_slots[i].stock)
            all_stock = 0;
        if (v != k_c40_slots[i].target)
            all_target = 0;
    }
    if (all_stock)
        return 0;
    if (all_target)
        return 1;
    return -1;
}

static int c40_write_all(const FxBurstC40Io *io, int to_target)
{
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        const uint32_t word = to_target ? k_c40_slots[i].target : k_c40_slots[i].stock;
        if (io->patch32(io->ctx, k_c40_slots[i].va, word) != 0)
            return -1;
    }
    return 0;
}

/* Tries every slot even if one fails, so a bad page strands only itself. */
static int c40_restore(const FxBurstC40Io *io)
{
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        if (io->read32(io->ctx, k_c40_slots[i].va) == k_c40_slots[i].target)
            (void)io->patch32(io->ctx, k_c40_slots[i].va, k_c40_slots[i].stock);
    }
    return c40_inspect(io) == 0;
}

static FxZ63BurstC40State c40_turn_on(const FxBurstC40Io *io)
{
    if (c40_inspect(io) != 0)
        return FX_Z63_C40_FOREIGN;
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        if (!io->writable(io->ctx, k_c40_slots[i].va, 4u))
            return FX_Z63_C40_NOT_WRITABLE;
    }
    if (c40_write_all(io, 1) != 0 || c40_inspect(io) != 1)
        return c40_restore(io) ? FX_Z63_C40_WRITE_FAILED : FX_Z63_C40_RESTORE_FAILED;
    c40_set(&c40_kept, 0u);
    c40_set(&c40_skipped, 0u);
    c40_set(&c40_stock, 0u);
    c40_set(&c40_last_index, UINT32_MAX);
    c40_set(&c40_last_gap, 0u);
    c40_set(&c40_active, 1u);
    return FX_Z63_C40_ACTIVE;
}

static int c40_wanted(void)
{
    return c40_get(&c40_requested) != 0u && fx_z63_service_master_allowed();
}

void fx_z63_burst_c40_request(int on)
{
    c40_set(&c40_requested, on ? 1u : 0u);
}

void fx_z63_burst_c40_status(FxZ63BurstC40Status *out)
{
    if (!out)
        return;
    out->requested = c40_get(&c40_requested);
    out->state = c40_get(&c40_state);
    out->kept = c40_get(&c40_kept);
    out->skipped = c40_get(&c40_skipped);
    out->stock = c40_get(&c40_stock);
    out->last_base_index = c40_get(&c40_last_index);
    out->last_gap = c40_get(&c40_last_gap);
}

FxZ63BurstC40State fx_z63_burst_c40_sync(const FxBurstC40Io *io, int idle)
{
    uint32_t state = c40_get(&c40_state);
    const int on = c40_get(&c40_active) != 0u;
    const int want = c40_wanted();
    const int stranded = state == (uint32_t)FX_Z63_C40_RESTORE_FAILED;

    if (!io || !io->read32 || !io->patch32 || !io->writable)
        return (FxZ63BurstC40State)state;
    if (on == want && !stranded) {
        state = want ? (uint32_t)FX_Z63_C40_ACTIVE : (uint32_t)FX_Z63_C40_OFF;
    } else if (want && !stranded && state != (uint32_t)FX_Z63_C40_OFF &&
               state != (uint32_t)FX_Z63_C40_WAIT_IDLE) {
        /* Refused earlier: stay stock until the request is cleared. */
    } else if (!idle) {
        if (!stranded)
            state = (uint32_t)FX_Z63_C40_WAIT_IDLE;
    } else if (want && !stranded) {
        state = (uint32_t)c40_turn_on(io);
    } else {
        c40_set(&c40_active, 0u); /* Divider first: stock again whatever follows. */
        state = !c40_restore(io) ? (uint32_t)FX_Z63_C40_RESTORE_FAILED
              : want ? (uint32_t)FX_Z63_C40_WRITE_FAILED
              : (uint32_t)FX_Z63_C40_OFF;
    }
    c40_set(&c40_state, state);
    return (FxZ63BurstC40State)state;
}

uint64_t fx_z63_burst_c40_skip(uint64_t base_index, uint64_t mode, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7)
{
    const uint32_t index = (uint32_t)base_index;
    if ((uint32_t)mode == C40_RELEASE_C60 && c40_get(&c40_active) != 0u &&
        fx_z63_service_master_allowed()) {
        c40_set(&c40_last_index, index);
        if (index == 2u || index == 4u) {
            const uint32_t frame = c40_frame();
            const uint32_t phase = frame % 3u;
            if (index == 2u ? phase != 0u : phase == 1u) {
                (void)c40_add(&c40_skipped);
                return 1u;
            }
            const uint32_t last = atomic_exchange_explicit(&c40_last_frame, frame,
                                                           memory_order_relaxed);
            /* Both stock call sites may ask about one frame, and stock resets
             * the counter, so only a step forward after the first kept frame is a gap. */
            if ((c40_get(&c40_kept) == 0u || last != frame) && c40_add(&c40_kept) != 0u &&
                frame > last) {
                c40_set(&c40_last_gap, frame - last);
            }
            return 0u;
        }
        (void)c40_add(&c40_stock);
    }
    return fx_z63_burst_stock_skip(base_index, mode, a2, a3, a4, a5, a6, a7);
}

int fx_z63_burst_c40_idle(const FxBurstC40Io *io)
{
    if (!io || !io->read32)
        return 0;
    return !io->read32(io->ctx, Z63_C40_HALF_CONTACT) &&
           !io->read32(io->ctx, Z63_C40_FULL_CONTACT) &&
           !io->read32(io->ctx, Z63_C40_RELEASE_STATE) &&
           !io->read32(io->ctx, Z63_C40_BURST_STATE) &&
           !io->read32(io->ctx, Z63_C40_BURST_QUEUED) &&
           !(io->read32(io->ctx, Z63_C40_PENDING_LOW) & UINT32_C(0xffffff00)) &&
           !(io->read32(io->ctx, Z63_C40_PENDING_HIGH) & UINT32_C(0xff));
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t live_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    return *(const volatile uint32_t *)(uintptr_t)va;
}

static int live_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    if (va >= Z63_C40_DATA_BASE)
        return fw_writable(va, len);
    const uintptr_t page = (uintptr_t)va & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    const uint32_t exec = va < Z63_C40_TEXT_END ? 1u : 0u;
    if (fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, exec) != FX_OK)
        return 0;
    return fw_view(va, len) != 0;
}

static int32_t live_patch32(void *ctx, uint64_t va, uint32_t value)
{
    (void)ctx;
    const uint32_t exec = va < Z63_C40_TEXT_END ? 1u : 0u;
    if (va >= Z63_C40_DATA_BASE || fw_writable(va, 4u)) {
        if (!fw_writable(va, 4u))
            return -1;
        atomic_store_explicit((_Atomic uint32_t *)(uintptr_t)va, value, memory_order_release);
        fw_flush(va, 4u);
        if (exec)
            fx_card_boot_sync_instructions();
        return 0;
    }
    const uintptr_t page = (uintptr_t)va & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    const uintptr_t off = (uintptr_t)va & (uintptr_t)(FX_BOOT_PAGE - 1u);
    if (fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, exec) != FX_OK)
        return -1;
    const uintptr_t base = fx_card_boot_active_alias();
    uintptr_t alias = 0u;
    for (uint32_t k = 1u; k < C40_ALIAS_SLOTS; ++k) {
        const uintptr_t cand = base + (uintptr_t)k * FX_BOOT_PAGE;
        if (fx_card_boot_map_alias_raw(page, cand) == FX_OK) {
            alias = cand;
            break;
        }
    }
    if (!alias)
        return -1;
    fx_card_boot_invalidate_tlb();
    atomic_store_explicit((_Atomic uint32_t *)(alias + off), value, memory_order_release);
    fx_card_boot_clean(alias + off, 4u);
    if (exec)
        fx_card_boot_sync_instructions();
    const FxResult unm = fx_card_boot_unmap_alias_raw(alias);
    fx_card_boot_invalidate_tlb();
    return unm == FX_OK ? 0 : -1;
}
#else
extern uint32_t fx_test_z63_c40_read32(void *ctx, uint64_t va);
extern int32_t fx_test_z63_c40_patch32(void *ctx, uint64_t va, uint32_t value);
extern int fx_test_z63_c40_writable(void *ctx, uint64_t va, uint32_t len);
#define live_read32 fx_test_z63_c40_read32
#define live_patch32 fx_test_z63_c40_patch32
#define live_writable fx_test_z63_c40_writable
#endif

static FxBurstC40Io c40_io(void)
{
    FxBurstC40Io io = {0};
    io.read32 = live_read32;
    io.patch32 = live_patch32;
    io.writable = live_writable;
    return io;
}

void fx_z63_burst_c40_tick(int enabled)
{
    const int on = enabled && fx_z63_service_master_allowed();
    FxZ63BurstC40Status status;
    fx_z63_burst_c40_request(on);
    fx_z63_burst_c40_status(&status);
    if (!on && status.state == (uint32_t)FX_Z63_C40_OFF) {
        s_idle_ticks = 0u;
        return; /* Default OFF: stock memory is not even read. */
    }
    const FxBurstC40Io io = c40_io();
    if (!fx_z63_burst_c40_idle(&io))
        s_idle_ticks = 0u;
    else if (s_idle_ticks < C40_IDLE_TICKS)
        ++s_idle_ticks;
    (void)fx_z63_burst_c40_sync(&io, s_idle_ticks >= C40_IDLE_TICKS);
}

void fx_z63_burst_c40_shutdown(void)
{
    const FxBurstC40Io io = c40_io();
    fx_z63_burst_c40_request(0);
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_OFF)
            break;
    }
    s_idle_ticks = 0u;
}
