/* C40 on the C60 release mode.
 *
 * Stock drops a sensor frame when counter % (base / target) != 0. C40 replaces
 * that decision for C60 only, and picks the pattern from the base-rate index
 * stock passes in, never from the image area:
 *   index 2 (120 fps): keep 1 frame in 3, uniform 25.0 ms.
 *   index 4 (60 fps):  keep 2 frames in 3, 40 fps on average, intervals
 *                      alternate 16.7 / 33.3 ms.
 *   anything else:     the stock decision.
 * Which index C60 really passes in FX and in DX is not known; the status
 * reports it.
 *
 * Pre/post-release bursts are frame counts, so C60's counts must become 2/3
 * of stock while C40 is on and only then. One state covers both parts. */
#include "burst_c40.h"
#include "fenestra_gate.h"
#include "port.h"
#include "z63_a64_emit.h"

#define C40_RELEASE_C60 5u
#define C40_FRAME_COUNTER UINT64_C(0xa03d811d0)

#define C40_TRIPLE(va) {(va), 18u, 12u}, {(va) + 4u, 30u, 20u}, {(va) + 8u, 60u, 40u}
static const z63_a64_word_slot_t c40_slots[] = {
    C40_TRIPLE(UINT64_C(0xa02b0e8e8)), /* Pre-release count, 0x40f86b78. */
    C40_TRIPLE(UINT64_C(0x441c1c24)),  /* Remaining-shots estimate. */
    C40_TRIPLE(UINT64_C(0x441e2578)),  /* Read at 0x4086e748. */
    /* Post-release: C60's branch returns choice * w8 + w9 for choice 0..2. */
    {UINT64_C(0x40f829ec), 0x52800788u, 0x52800508u}, /* mov w8,#60 -> #40 */
    {UINT64_C(0x40f829f0), 0x321e0fe9u, 0x52800509u}, /* orr w9,wzr,#60 -> mov w9,#40 */
};
#define C40_SLOTS ((uint32_t)(sizeof(c40_slots) / sizeof(c40_slots[0])))

extern uint64_t fx_z63_burst_stock_skip(uint64_t, uint64_t, uint64_t, uint64_t,
                                        uint64_t, uint64_t, uint64_t, uint64_t);

#if defined(__aarch64__)
static uint32_t c40_frame(void)
{
    return *(const volatile uint32_t *)(uintptr_t)C40_FRAME_COUNTER;
}
#else
extern uint32_t fx_test_z63_c40_frame;
static uint32_t c40_frame(void) { return fx_test_z63_c40_frame; }
#endif

static _Atomic uint32_t c40_requested, c40_active, c40_state;
static _Atomic uint32_t c40_kept, c40_skipped, c40_stock;
static _Atomic uint32_t c40_last_index, c40_last_frame, c40_last_gap;

static uint32_t get(_Atomic uint32_t *v) { return atomic_load_explicit(v, memory_order_acquire); }
static void set(_Atomic uint32_t *v, uint32_t x) { atomic_store_explicit(v, x, memory_order_release); }
static uint32_t add(_Atomic uint32_t *v) { return atomic_fetch_add_explicit(v, 1u, memory_order_relaxed); }

void fx_z63_burst_c40_request(int on)
{
    set(&c40_requested, on ? 1u : 0u);
}

void fx_z63_burst_c40_status(FxZ63BurstC40Status *out)
{
    if (!out)
        return;
    out->requested = get(&c40_requested);
    out->state = get(&c40_state);
    out->kept = get(&c40_kept);
    out->skipped = get(&c40_skipped);
    out->stock = get(&c40_stock);
    out->last_base_index = get(&c40_last_index);
    out->last_gap = get(&c40_last_gap);
}

static int c40_wanted(void)
{
    const FxZ63PortState *port = fx_z63_port_state();
    return get(&c40_requested) && port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_BURST_C40_FEATURE_ID);
}

/* Tries every slot even if one fails, so a bad page strands only itself. */
static int c40_restore(const z63_mem_io_t *io)
{
    for (uint32_t i = 0u; i < C40_SLOTS; ++i)
        if (io->read32(io->ctx, c40_slots[i].va) == c40_slots[i].target)
            (void)io->patch32(io->ctx, c40_slots[i].va, c40_slots[i].stock);
    return z63_a64_inspect_slots(io, c40_slots, C40_SLOTS) == 0;
}

static FxZ63BurstC40State c40_turn_on(const z63_mem_io_t *io)
{
    if (z63_a64_inspect_slots(io, c40_slots, C40_SLOTS) != 0)
        return FX_Z63_C40_FOREIGN;
    for (uint32_t i = 0u; i < C40_SLOTS; ++i)
        if (!io->writable(io->ctx, c40_slots[i].va, 4u))
            return FX_Z63_C40_NOT_WRITABLE;
    if (z63_a64_write_slots(io, c40_slots, C40_SLOTS, 1) != 0 ||
        z63_a64_inspect_slots(io, c40_slots, C40_SLOTS) != 1)
        return c40_restore(io) ? FX_Z63_C40_WRITE_FAILED : FX_Z63_C40_RESTORE_FAILED;
    set(&c40_kept, 0u);
    set(&c40_skipped, 0u);
    set(&c40_stock, 0u);
    set(&c40_last_index, UINT32_MAX);
    set(&c40_last_gap, 0u);
    set(&c40_active, 1u);
    return FX_Z63_C40_ACTIVE;
}

FxZ63BurstC40State fx_z63_burst_c40_sync(const z63_mem_io_t *io, int idle)
{
    uint32_t state = get(&c40_state);
    int on = get(&c40_active) != 0u, want = c40_wanted();
    int stranded = state == FX_Z63_C40_RESTORE_FAILED;

    if (!io || !io->read32 || !io->patch32 || !io->writable)
        return (FxZ63BurstC40State)state;
    if (on == want && !stranded) {
        /* Settled. Forget an old refusal once the user turns C40 off. */
        if (!want)
            state = FX_Z63_C40_OFF;
        else
            state = FX_Z63_C40_ACTIVE;
    } else if (want && !stranded && state != FX_Z63_C40_OFF &&
               state != FX_Z63_C40_WAIT_IDLE) {
        /* Refused: stay stock until the request is cleared, do not retry. */
    } else if (!idle) {
        if (!stranded)
            state = FX_Z63_C40_WAIT_IDLE;
    } else if (want && !stranded) {
        state = c40_turn_on(io);
    } else {
        set(&c40_active, 0u); /* Divider first: stock again whatever follows. */
        state = !c40_restore(io) ? FX_Z63_C40_RESTORE_FAILED :
            want ? FX_Z63_C40_WRITE_FAILED : FX_Z63_C40_OFF;
    }
    set(&c40_state, state);
    return (FxZ63BurstC40State)state;
}

uint64_t fx_z63_burst_c40_skip(uint64_t base_index, uint64_t mode, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7)
{
    uint32_t index = (uint32_t)base_index;
    if ((uint32_t)mode == C40_RELEASE_C60 && get(&c40_active)) {
        set(&c40_last_index, index);
        if (index == 2u || index == 4u) {
            uint32_t frame = c40_frame(), phase = frame % 3u;
            if (index == 2u ? phase != 0u : phase == 1u) {
                (void)add(&c40_skipped);
                return 1u;
            }
            uint32_t last = atomic_exchange_explicit(&c40_last_frame, frame,
                                                     memory_order_relaxed);
            /* Both stock call sites may ask about one frame, and stock resets
             * the counter, so only a step forward is a gap. */
            if ((!get(&c40_kept) || last != frame) && add(&c40_kept) && frame > last)
                set(&c40_last_gap, frame - last);
            return 0u;
        }
        (void)add(&c40_stock);
    }
    return fx_z63_burst_stock_skip(base_index, mode, a2, a3, a4, a5, a6, a7);
}
