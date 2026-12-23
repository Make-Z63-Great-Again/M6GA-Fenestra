/* C40 burst: count switch, divider pattern, idle rule, worker tick and power-off. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "burst_c40.h"
#include "fenestra_gate.h"
#include "port.h"
#include "../core/extension_gate/z63_feature_catalog.h"

#define SLOTS 11u
static const struct { uint64_t va; uint32_t stock, target; } k_slots[SLOTS] = {
    {0xa02b0e8e8u, 18u, 12u}, {0xa02b0e8ecu, 30u, 20u}, {0xa02b0e8f0u, 60u, 40u},
    {0x441c1c24u, 18u, 12u}, {0x441c1c28u, 30u, 20u}, {0x441c1c2cu, 60u, 40u},
    {0x441e2578u, 18u, 12u}, {0x441e257cu, 30u, 20u}, {0x441e2580u, 60u, 40u},
    {0x40f829ecu, 0x52800788u, 0x52800508u}, {0x40f829f0u, 0x321e0fe9u, 0x52800509u},
};
enum { HALF, FULL, RELEASE, BURST, QUEUED, PEND_LOW, PEND_HIGH, FLAGS };
static const uint64_t k_flags[FLAGS] = {
    0xa03d8e97cu, 0xa03d8e980u, 0xa03d8ea40u, 0xa03d80fe0u,
    0xa03d810a8u, 0xa03d81260u, 0xa03d81264u,
};

static uint32_t mem[SLOTS], flags[FLAGS], reads, writes;
static uint32_t fail_target_mask, fail_stock_mask, silent_mask, locked_mask;
uint32_t fx_test_z63_c40_frame;
static uint32_t stock_calls, stock_result;
static uint64_t stock_args[8];

static FxZ63PortState *g_port;
static int g_master = 1, g_feature, g_aborted;

FxZ63PortState *fx_z63_port_state(void) { return g_port; }
int fx_z63_item51_master(const FxZ63Item51 *item) { (void)item; return g_master; }
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    return port && !strcmp(id, "burst_c40") && g_feature;
}
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *port, uint32_t id)
{
    return port && id == Z63_FEATURE_BURST_C40 && g_feature;
}
int fx_card_port_boot_aborted(void) { return g_aborted; }

uint64_t fx_z63_burst_stock_skip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    const uint64_t in[8] = {a0, a1, a2, a3, a4, a5, a6, a7};
    memcpy(stock_args, in, sizeof(in));
    ++stock_calls;
    return stock_result;
}

uint32_t fx_test_z63_c40_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    ++reads;
    for (uint32_t i = 0u; i < SLOTS; ++i)
        if (k_slots[i].va == va) return mem[i];
    for (uint32_t i = 0u; i < FLAGS; ++i)
        if (k_flags[i] == va) return flags[i];
    assert(!"read outside the known words");
    return 0u;
}
int32_t fx_test_z63_c40_patch32(void *ctx, uint64_t va, uint32_t value)
{
    (void)ctx;
    ++writes;
    for (uint32_t i = 0u; i < SLOTS; ++i) {
        if (k_slots[i].va != va) continue;
        assert(value == k_slots[i].stock || value == k_slots[i].target);
        if ((value == k_slots[i].target ? fail_target_mask : fail_stock_mask) & (1u << i)) return -1;
        if (value == k_slots[i].target && (silent_mask & (1u << i))) return 0;
        mem[i] = value;
        return 0;
    }
    assert(!"write outside the known words");
    return -1;
}
int fx_test_z63_c40_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    assert(len == 4u);
    for (uint32_t i = 0u; i < SLOTS; ++i)
        if (k_slots[i].va == va) return !(locked_mask & (1u << i));
    return 0;
}

static const z63_mem_io_t io = {
    .read32 = fx_test_z63_c40_read32, .patch32 = fx_test_z63_c40_patch32,
    .writable = fx_test_z63_c40_writable,
};

static int all(int target)
{
    for (uint32_t i = 0u; i < SLOTS; ++i)
        if (mem[i] != (target ? k_slots[i].target : k_slots[i].stock)) return 0;
    return 1;
}
static uint32_t state(void) { FxZ63BurstC40Status s; fx_z63_burst_c40_status(&s); return s.state; }

static void reset(void)
{
    fail_target_mask = fail_stock_mask = silent_mask = locked_mask = 0u;
    g_aborted = 0; g_feature = 1; g_master = 1;
    fx_z63_burst_c40_request(0);
    for (uint32_t i = 0u; i < SLOTS; ++i) mem[i] = k_slots[i].stock;
    memset(flags, 0, sizeof(flags));
    assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_OFF && all(0));
    reads = writes = 0u;
}

static uint64_t skip(uint64_t index, uint64_t mode)
{
    return fx_z63_burst_c40_skip(index, mode, 12, 13, 14, 15, 16, 17);
}

static void test_switch(void)
{
    reset();
    /* A word that is not stock: nothing is written, and it is not retried. */
    for (uint32_t i = 0u; i < SLOTS; ++i) {
        reset();
        mem[i] ^= 0x80u;
        const uint32_t odd = mem[i];
        fx_z63_burst_c40_request(1);
        for (uint32_t n = 0u; n < 3u; ++n)
            assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_FOREIGN);
        assert(writes == 0u && mem[i] == odd);
        mem[i] = k_slots[i].target; /* one word already C40: also foreign */
        fx_z63_burst_c40_request(0);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_OFF);
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_FOREIGN && writes == 0u);
        mem[i] = k_slots[i].stock;
    }
    for (uint32_t i = 0u; i < SLOTS; ++i) {
        reset();
        locked_mask = 1u << i;
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_NOT_WRITABLE && !writes && all(0));
    }
    /* Any single failed write, reported or silent: all stock again. */
    for (uint32_t i = 0u; i < 2u * SLOTS; ++i) {
        reset();
        if (i < SLOTS) fail_target_mask = 1u << i; else silent_mask = 1u << (i - SLOTS);
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_WRITE_FAILED && all(0));
        stock_calls = 0u;
        (void)skip(2, 5);
        assert(stock_calls == 1u);
        fail_target_mask = silent_mask = 0u;
        const uint32_t before = writes;
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_WRITE_FAILED && writes == before);
    }
    /* Failed restore: retried until stock, never switched on again meanwhile. */
    for (uint32_t i = 0u; i < SLOTS; ++i) {
        reset();
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_ACTIVE && all(1));
        fail_stock_mask = 1u << i;
        fx_z63_burst_c40_request(0);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_RESTORE_FAILED);
        for (uint32_t k = 0u; k < SLOTS; ++k)
            assert(mem[k] == (k == i ? k_slots[k].target : k_slots[k].stock));
        stock_calls = 0u;
        (void)skip(2, 5);
        assert(stock_calls == 1u); /* divider is stock at once */
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_RESTORE_FAILED && !all(1));
        fail_stock_mask = 0u;
        assert(fx_z63_burst_c40_sync(&io, 0) == FX_Z63_C40_RESTORE_FAILED);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_WRITE_FAILED && all(0));
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_WRITE_FAILED && all(0));
    }
    /* Not idle: no change in either direction. */
    reset();
    fx_z63_burst_c40_request(1);
    assert(fx_z63_burst_c40_sync(&io, 0) == FX_Z63_C40_WAIT_IDLE && !writes && all(0));
    assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_ACTIVE && all(1) && writes == SLOTS);
    fx_z63_burst_c40_request(0);
    assert(fx_z63_burst_c40_sync(&io, 0) == FX_Z63_C40_WAIT_IDLE && all(1) && writes == SLOTS);
    stock_calls = 0u;
    (void)skip(2, 5);
    assert(!stock_calls); /* the running burst keeps one rate */
    assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_OFF && all(0));
    /* Master or feature off counts as not wanted. */
    for (uint32_t n = 0u; n < 2u; ++n) {
        reset();
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_ACTIVE);
        if (n) g_master = 0; else g_feature = 0;
        assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_OFF && all(0));
    }
    printf("PASS switch\n");
}

static void test_skip(void)
{
    reset();
    /* Off: every call is the stock one, all eight arguments kept. */
    for (uint64_t mode = 0u; mode < 8u; ++mode) {
        stock_calls = 0u; stock_result = (uint32_t)mode;
        assert(skip(2, mode) == mode && stock_calls == 1u && stock_args[0] == 2u && stock_args[1] == mode);
        for (uint64_t k = 2u; k < 8u; ++k) assert(stock_args[k] == 10u + k);
    }
    fx_z63_burst_c40_request(1);
    assert(fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_ACTIVE);
    stock_calls = 0u;
    for (uint64_t mode = 0u; mode < 8u; ++mode)
        if (mode != 5u) (void)skip(2, mode);
    assert(stock_calls == 7u); /* C15, C30 and C120 stay stock */
    (void)skip(3, 5);
    assert(stock_calls == 8u); /* unknown base rate stays stock */
    uint32_t kept = 0u, last = 0u;
    for (uint32_t f = 1u; f <= 1200u; ++f) {
        fx_test_z63_c40_frame = f;
        const uint64_t drop = skip(2, 5);
        assert(skip(2, 5) == drop); /* both callers agree on one frame */
        if (drop) continue;
        assert(!last || f - last == 3u);
        last = f; ++kept;
    }
    FxZ63BurstC40Status s;
    fx_z63_burst_c40_status(&s);
    assert(kept == 400u && s.kept == 400u && s.last_gap == 3u && s.last_base_index == 2u && s.stock == 1u);
    kept = last = 0u;
    for (uint32_t f = 1u; f <= 1200u; ++f) {
        fx_test_z63_c40_frame = f;
        if (skip(4, 5)) continue;
        assert(!last || f - last == 1u || f - last == 2u);
        last = f; ++kept;
    }
    assert(kept == 800u && stock_calls == 8u);
    printf("PASS skip: 1 of 3 at index 2, 2 of 3 at index 4\n");
}

static void ticks(uint32_t n) { while (n--) fx_z63_burst_c40_tick(g_port); }

static void test_tick(void)
{
    reset();
    g_feature = 0;
    atomic_store(&g_port->app_ready, 1u);
    ticks(50u);
    assert(!reads && !writes && state() == FX_Z63_C40_OFF); /* default: nothing touched */
    g_feature = 1;
    atomic_store(&g_port->app_ready, 0u);
    ticks(50u);
    assert(!reads && !writes);
    atomic_store(&g_port->app_ready, 1u);
    /* Each release flag alone blocks both directions. */
    static const uint32_t bits[] = {1u, 1u, 1u, 3u, 2u, 0x100u, 1u};
    for (uint32_t i = 0u; i < FLAGS; ++i) {
        reset();
        flags[i] = bits[i];
        assert(!fx_z63_burst_c40_idle(&io));
        ticks(50u);
        assert(state() == FX_Z63_C40_WAIT_IDLE && all(0) && !writes);
        flags[i] = 0u;
        ticks(5u);
        assert(all(0)); /* must stay quiet for a while */
        ticks(1u);
        assert(state() == FX_Z63_C40_ACTIVE && all(1));
        flags[i] = bits[i];
        ticks(1u);
        g_feature = 0;
        ticks(50u);
        assert(state() == FX_Z63_C40_WAIT_IDLE && all(1));
        flags[i] = 0u;
        ticks(5u);
        assert(all(1));
        ticks(1u);
        assert(state() == FX_Z63_C40_OFF && all(0));
    }
    /* Neighbour bytes of the four pending flags are not ours. */
    reset();
    flags[PEND_LOW] = 0xffu; flags[PEND_HIGH] = 0xffffff00u;
    assert(fx_z63_burst_c40_idle(&io));
    for (uint32_t b = 0u; b < 4u; ++b) {
        flags[PEND_LOW] = b < 3u ? 0x100u << (8u * b) : 0u;
        flags[PEND_HIGH] = b == 3u ? 1u : 0u;
        assert(!fx_z63_burst_c40_idle(&io));
    }
    printf("PASS tick and idle\n");
}

static void test_shutdown(void)
{
    reset();
    ticks(10u);
    assert(all(1));
    flags[BURST] = 3u; /* power-off in the middle of a burst */
    g_aborted = 1;
    ticks(3u);
    assert(all(1));
    fx_z63_burst_c40_shutdown();
    assert(all(0) && state() == FX_Z63_C40_OFF);
    ticks(50u);
    assert(all(0));
    reset();
    fx_z63_burst_c40_shutdown(); /* never on: nothing written */
    assert(!writes && all(0));
    printf("PASS power-off\n");
}

int main(void)
{
    static FxZ63PortState port;
    g_port = &port;
    size_t count = 0u;
    const z63_extension_desc_t *cat = z63_feature_catalog(&count);
    assert(count == 35u && cat[34].id_code == Z63_FEATURE_BURST_C40 && !strcmp(cat[34].id, "burst_c40"));
    assert(cat[34].flags == Z63_EXT_FLAG_DEFAULT_OFF);
    test_switch();
    test_skip();
    test_tick();
    test_shutdown();
    return 0;
}
