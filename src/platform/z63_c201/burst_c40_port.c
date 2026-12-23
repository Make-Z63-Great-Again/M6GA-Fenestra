/* Runs the C40 divider from the Port settings worker: decides when the camera
 * is not taking pictures, and supplies the memory access for the switch. */
#include "burst_c40.h"
#include "fenestra_gate.h"
#include "port.h"
#include "../../card_boot_native.h"

#include "../../../core/extension_gate/z63_feature_catalog.h"

/* Stock release state, all plain RAM. */
#define C40_HALF_CONTACT  UINT64_C(0xa03d8e97c) /* 1 while half-pressed */
#define C40_FULL_CONTACT  UINT64_C(0xa03d8e980) /* 1 while fully pressed */
#define C40_RELEASE_STATE UINT64_C(0xa03d8ea40) /* every release source, 0 = none */
#define C40_BURST_STATE   UINT64_C(0xa03d80fe0) /* C15..C120 burst, 0 = none */
#define C40_BURST_QUEUED  UINT64_C(0xa03d810a8) /* request waiting for the stream */
/* Request bytes the burst loop has not taken yet: ..261, 262, 263, 264. */
#define C40_PENDING_LOW   UINT64_C(0xa03d81260)
#define C40_PENDING_HIGH  UINT64_C(0xa03d81264)

extern int fx_card_port_boot_aborted(void);

#define C40_DATA_BASE     UINT64_C(0xa00000000)
#define C40_IDLE_TICKS    6u /* About 0.2 s of quiet at the 33 ms worker tick. */

static uint32_t s_idle_ticks;

#if defined(__aarch64__)
static uint32_t live_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    return *(const volatile uint32_t *)(uintptr_t)va;
}

/* The code writer moves a page to a read-only copy. That is right for code and
 * constant tables, but stock keeps writing the page that holds the pre-release
 * counts, so data is stored in place. */
static int live_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    if (va >= C40_DATA_BASE)
        return !(fx_card_boot_translation((uintptr_t)va, 1u) & 1u);
    /* A page the Port has not touched yet only becomes writable as its copy;
     * the copy has the same bytes and power-off maps the original back. */
    const uintptr_t page = (uintptr_t)va & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    if (fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, 1u) != FX_OK)
        return 0;
    return fx_card_boot_code_writable((uintptr_t)va, len);
}

static int32_t live_patch32(void *ctx, uint64_t va, uint32_t value)
{
    if (va >= C40_DATA_BASE) {
        if (!live_writable(ctx, va, 4u))
            return -1;
        atomic_store_explicit((_Atomic uint32_t *)(uintptr_t)va, value, memory_order_release);
        return 0;
    }
    return fx_card_boot_code_write((uintptr_t)va, &value, 4u) == FX_OK ? 0 : -1;
}
#else
extern uint32_t fx_test_z63_c40_read32(void *ctx, uint64_t va);
extern int32_t fx_test_z63_c40_patch32(void *ctx, uint64_t va, uint32_t value);
extern int fx_test_z63_c40_writable(void *ctx, uint64_t va, uint32_t len);
#define live_read32 fx_test_z63_c40_read32
#define live_patch32 fx_test_z63_c40_patch32
#define live_writable fx_test_z63_c40_writable
#endif

static z63_mem_io_t c40_io(void)
{
    z63_mem_io_t io = {0};
    io.read32 = live_read32;
    io.patch32 = live_patch32;
    io.writable = live_writable;
    return io;
}

int fx_z63_burst_c40_idle(const z63_mem_io_t *io)
{
    if (!io || !io->read32)
        return 0;
    return !io->read32(io->ctx, C40_HALF_CONTACT) &&
           !io->read32(io->ctx, C40_FULL_CONTACT) &&
           !io->read32(io->ctx, C40_RELEASE_STATE) &&
           !io->read32(io->ctx, C40_BURST_STATE) &&
           !io->read32(io->ctx, C40_BURST_QUEUED) &&
           !(io->read32(io->ctx, C40_PENDING_LOW) & 0xffffff00u) &&
           !(io->read32(io->ctx, C40_PENDING_HIGH) & 0xffu);
}

void fx_z63_burst_c40_tick(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return;
    const int on = !fx_card_port_boot_aborted() &&
        fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_BURST_C40);
    FxZ63BurstC40Status status;
    fx_z63_burst_c40_request(on);
    fx_z63_burst_c40_status(&status);
    if (!on && status.state == FX_Z63_C40_OFF) {
        s_idle_ticks = 0u;
        return; /* Default: stock memory is not even read. */
    }
    const z63_mem_io_t io = c40_io();
    if (!fx_z63_burst_c40_idle(&io))
        s_idle_ticks = 0u;
    else if (s_idle_ticks < C40_IDLE_TICKS)
        ++s_idle_ticks;
    (void)fx_z63_burst_c40_sync(&io, s_idle_ticks >= C40_IDLE_TICKS);
}

void fx_z63_burst_c40_shutdown(void)
{
    const z63_mem_io_t io = c40_io();
    fx_z63_burst_c40_request(0);
    /* RAM must be stock before the Port leaves, whatever the burst is doing. */
    for (uint32_t i = 0u; i < 3u; ++i)
        if (fx_z63_burst_c40_sync(&io, 1) == FX_Z63_C40_OFF)
            break;
    s_idle_ticks = 0u;
}
