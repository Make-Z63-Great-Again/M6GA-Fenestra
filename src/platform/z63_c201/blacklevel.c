#include "blacklevel.h"
#include "item51.h"
#include "port.h"

/* C2.01 port of RdWing/z63patch G13 s7-blackseq (AGPL-3.0-only),
 * adapted from the ZR 2.00 sensor fast/slow steady-state sequence. */

/* C2.01 sensor state, verified against the pinned stock image by the host
 * preimage audit. The dispatcher encodes the type-9 table offsets +0x11f6d0
 * and +0x11f810 from the sensor block pointer at 0xa04ce57f0. */
#define FX_BL_CTX_ADDRESS   UINT64_C(0xa02b03f90)
#define FX_BL_STEP_ADDRESS  UINT64_C(0xa04ce57b8)
#define FX_BL_SKIP_ADDRESS  UINT64_C(0xa04ce5651)

/* 81 28 30 08 (fast settle) and 81 28 30 01 (slow settle), little endian;
 * the length list is the 32-bit word 4, i.e. u16 {4, 0}. */
#define FX_BL_PACKET_FAST UINT32_C(0x08302881)
#define FX_BL_PACKET_SLOW UINT32_C(0x01302881)
#define FX_BL_PACKET_LENS UINT32_C(0x00000004)

#define FX_BL_MODE_FIRST 8u
#define FX_BL_MODE_LAST  16u

extern uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx);
extern uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags);
extern uint32_t fx_z63_bl_stock_pass(void);
extern uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx);
extern uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens);
extern int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id);

#if defined(FX_Z63_BLACKLEVEL_HOST)
extern uint8_t *fx_test_bl_context;
extern uint32_t *fx_test_bl_step;
extern uint8_t *fx_test_bl_skip;
static uint64_t bl_ctx_address(void) { return (uint64_t)(uintptr_t)fx_test_bl_context; }
static uint32_t *bl_step(void) { return fx_test_bl_step; }
static uint8_t *bl_skip(void) { return fx_test_bl_skip; }
#else
static uint64_t bl_ctx_address(void) { return FX_BL_CTX_ADDRESS; }
static volatile uint32_t *bl_step(void) {
    return (volatile uint32_t *)(uintptr_t)FX_BL_STEP_ADDRESS;
}
static volatile uint8_t *bl_skip(void) {
    return (volatile uint8_t *)(uintptr_t)FX_BL_SKIP_ADDRESS;
}
#endif

static int blacklevel_enabled(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, "black_level");
}

static int mode_ok(uint64_t ctx) {
    if (!ctx) return 0;
    uint32_t mode = *(const volatile uint32_t *)(uintptr_t)ctx;
    uint8_t inhibit = *(const volatile uint8_t *)(uintptr_t)(ctx + UINT64_C(0x188));
    return mode >= FX_BL_MODE_FIRST && mode <= FX_BL_MODE_LAST && inhibit == 0u;
}

static void send_packet(uint32_t packet) {
    volatile uint32_t frame[2];
    frame[0] = packet;
    frame[1] = FX_BL_PACKET_LENS;
    (void)fx_z63_bl_stock_send((uint64_t)(uintptr_t)&frame[0],
                               (uint64_t)(uintptr_t)&frame[1]);
}

uint32_t fx_z63_blacklevel_gain(uint32_t type, uint64_t ctx) {
    uint32_t result = fx_z63_bl_stock_gain(type, ctx);
    if (result == 0u && blacklevel_enabled())
        send_packet(FX_BL_PACKET_FAST);
    return result;
}

uint32_t fx_z63_blacklevel_publish(uint32_t sel, uint32_t flags) {
    uint32_t result = fx_z63_bl_stock_publish(sel, flags);
    if (result != 0u || !blacklevel_enabled() || sel != 1u || (flags & 4u) != 0u)
        return result;
    uint64_t ctx = bl_ctx_address();
    if (!mode_ok(ctx) ||
        *bl_step() == 2u ||
        (*bl_skip() & 1u) != 0u ||
        *(const volatile uint32_t *)(uintptr_t)(ctx + UINT64_C(0x74)) == 1u)
        return result;
    send_packet(FX_BL_PACKET_SLOW);
    return result;
}

uint32_t fx_z63_blacklevel_pass(void) {
    uint32_t was = *bl_step();
    uint32_t result = fx_z63_bl_stock_pass();
    if (result != 0u || !blacklevel_enabled() || was != 2u ||
        *bl_step() != 0u || !mode_ok(bl_ctx_address()))
        return result;
    send_packet(FX_BL_PACKET_SLOW);
    return result;
}

uint32_t fx_z63_blacklevel_start(uint32_t type, uint64_t ctx) {
    uint32_t result = fx_z63_bl_stock_dispatch(type, ctx);
    if (result == 0u && blacklevel_enabled() && mode_ok(ctx))
        send_packet(FX_BL_PACKET_SLOW);
    return result;
}

uint32_t fx_z63_blacklevel_capture(uint32_t type, uint64_t ctx) {
    uint32_t result = fx_z63_bl_stock_dispatch(type, ctx);
    if (result != 0u || !blacklevel_enabled() || !ctx)
        return result;
    FxZ63PortState *port = fx_z63_port_state();
    if (!fx_z63_item51_blacklevel_stills(port))
        return result;
    uint32_t mode = *(const volatile uint32_t *)(uintptr_t)ctx;
    if (mode < FX_BL_MODE_FIRST || mode > FX_BL_MODE_LAST)
        return result;
    send_packet(FX_BL_PACKET_SLOW);
    return result;
}
