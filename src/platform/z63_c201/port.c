/* Card Port lifecycle and stock Setup integration. */
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "port.h"

#if !defined(__aarch64__)
__attribute__((weak)) uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *worker)
{
    (void)worker;
    return 0u;
}
__attribute__((weak)) int fx_z63_worker_bind_menu(uint32_t owner, uint32_t feature_id)
{
    (void)owner;
    (void)feature_id;
    return 0;
}
__attribute__((weak)) int fx_z63_worker_action_feature(uint32_t feature_id, uint32_t action)
{
    (void)feature_id;
    (void)action;
    return 0;
}
#endif
#include "../../../core/extension_gate/z63_feature_catalog.h"
#include "fenestra_gate.h"
#include "ptp.h"
#include "debug_bridge.h"
#include "fn3.h"
#include "prores.h"
#include "prores_writer_routes.h"
#include "r3d_ne.h"
#include "fenestra_hooks.h"
#include "fenestra_memory.h"
#include "fenestra_module_bus.h"
#include "fenestra_native_apps.h"
#include "fenestra_native_display.h"
#include "fenestra_native_linux.h"
#include "fenestra_native_mapping.h"
#include "fenestra_native_ptp.h"
#include "fenestra_native_rtos.h"
#include "fenestra_native_ui_dispatch.h"
#include "fenestra_platform_native.h"
#include "boot_timing.h"
#include "boot_package_cache.h"

__attribute__((weak)) void fx_z63_photo_enhance_init(FxZ63PhotoEnhance *photo) { (void)photo; }
__attribute__((weak)) int fx_z63_photo_enhance_menu_allowed(const FxZ63PortState *port) { (void)port; return 0; }
__attribute__((weak)) void fx_z63_photo_enhance_arm(FxZ63PortState *port) { (void)port; }
__attribute__((weak)) void fx_z63_photo_enhance_reset(FxZ63PortState *port) { (void)port; }

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern void fx_card_port_notify_shutdown(void);
extern void fx_card_port_quiesce(void);
extern int fx_card_port_wait_attach_idle(uint32_t max_ms);
extern void fx_card_port_uninstall_ex(uint32_t sd_flags, uint32_t last_act, int threads_idle);
extern uint32_t fx_z63_startup_stop_status(void);
extern uint32_t fx_z63_menu_uninstall(FxZ63PortState *owner) __attribute__((weak));
extern FxResult fx_card_port_close_start_window(void);
extern uint64_t fx_z63_bootstrap_dispatch(void *, uint32_t);
extern uintptr_t fx_card_port_state_get(void);
extern uintptr_t fx_card_port_state_publish(uintptr_t);

/* C2.01 Sysc events. The generated card profile exposes the boot-stage
 * values, while these media values are stable in the stock event table. */
#ifndef FX_BOOT_CARD_INSERT
#define FX_BOOT_CARD_INSERT 23u
#endif
#ifndef FX_BOOT_CARD_REMOVE
#define FX_BOOT_CARD_REMOVE 24u
#endif
#ifndef FX_BOOT_CARD_MOUNT
#define FX_BOOT_CARD_MOUNT 25u
#endif
#ifndef FX_BOOT_CARD_MOUNT_ERROR
#define FX_BOOT_CARD_MOUNT_ERROR 26u
#endif
#ifndef FX_BOOT_CARD_UNMOUNT_COMPLETE
#define FX_BOOT_CARD_UNMOUNT_COMPLETE 27u
#endif
#ifndef FX_BOOT_CARD_UNMOUNT_ERROR
#define FX_BOOT_CARD_UNMOUNT_ERROR 28u
#endif
#define FX_Z63_MEDIA_REMOVED_ERROR UINT32_C(0x80005010)

FxZ63PortState *fx_z63_port_state(void) { return (FxZ63PortState *)fx_card_port_state_get(); }

static _Atomic uint32_t s_app_ready_claimed;
static _Atomic uint32_t s_app_ready_src;
static _Atomic uint32_t s_app_ready_req_src;
/* Port-judged readiness (ar_src=4): the stock APP_READY event is queued
 * asynchronously and, on the camera, lands before Core+Port install so the
 * Port never sees it. The settings worker instead raises APP_READY once the
 * plugins are active and the stock Setup/font roots are published. The Sysc
 * event ring below records which events the Port did observe, so one DIAG
 * read settles "which readiness source fired and why". */
static _Atomic uint32_t s_sysc_seen[4];
static _Atomic uint32_t s_sysc_event_count;

/* C2.01 power-off order: ev 8 starts the shutdown, ev 15 ends it. A user who
 * switches the camera back on in between gets a cancel (ev 12/9, then 13, 64
 * and 16) and the same RAM image keeps running, so tearing the Port down at
 * ev 8 leaves the live UI on half-removed state. Once the boot has settled,
 * ev 8 therefore only pauses background card work; ev 15 does the uninstall. */
#define Z63_EV_SHUTDOWN_CANCEL       9u
#define Z63_EV_SHUTDOWN_CANCEL_SYNC  12u
#define Z63_EV_SHUTDOWN_CANCEL_START 13u
#define Z63_EV_POWER_DOWN_DONE       15u
#define Z63_EV_POWER_DOWN_CANCELLED  16u
#define Z63_EV_CONNECT_SD_CANCEL     64u
static _Atomic uint32_t s_shutdown_pending;
static _Atomic uint32_t s_hot_resume_count;
static _Atomic uint64_t s_hot_resume_ms;

int fx_z63_port_shutdown_pending(void) {
    return atomic_load_explicit(&s_shutdown_pending, memory_order_acquire) != 0u;
}

uint32_t fx_z63_port_hot_resume_count(void) {
    return atomic_load_explicit(&s_hot_resume_count, memory_order_acquire);
}

/* Background card work (boot records, config upgrade, package sync) stays off
 * the card until the camera has been up, or back up, for a while. */
int fx_z63_port_card_quiet(const FxZ63PortState *state) {
    enum { BOOT_QUIET_MS = 12000u, RESUME_QUIET_MS = 5000u };
    if (!state || fx_z63_port_shutdown_pending()) return 1;
    const uint64_t now = fx_card_boot_clock_ms(0);
    const uint64_t resumed = atomic_load_explicit(&s_hot_resume_ms, memory_order_acquire);
    if (now < (uint64_t)state->boot_app_ready_ms + BOOT_QUIET_MS) return 1;
    return resumed != 0u && now < resumed + RESUME_QUIET_MS;
}

#if defined(__aarch64__)
__attribute__((naked)) static uint64_t stock_dispatch_trampoline(void *message __attribute__((unused)),
                                                                  uint32_t synchronous __attribute__((unused))) {
    __asm__ volatile(
        "stp x30, x25, [sp, #-0x40]!\n"
        "movz x16, #0x6ef4\n"
        "movk x16, #0x40d6, lsl #16\n"
        "br x16\n"
    );
}
static uint64_t call_stock_dispatch_direct(void *message, uint32_t synchronous) {
    /* Verified C2.01 stock instructions at 0x40d66ef4..0x40d66efc. */
    const volatile uint32_t *w = (const volatile uint32_t *)(uintptr_t)UINT64_C(0x40d66ef4);
    if (w[0] == UINT32_C(0xa9015ff8) && w[1] == UINT32_C(0xa90257f6) && w[2] == UINT32_C(0xa9034ff4))
        return stock_dispatch_trampoline(message, synchronous);
    return fx_z63_bootstrap_dispatch(message, synchronous);
}
#else
extern uint64_t fx_z63_test_stock_dispatch_direct(void *, uint32_t) __attribute__((weak));
static uint64_t call_stock_dispatch_direct(void *message, uint32_t synchronous) {
    if (fx_z63_test_stock_dispatch_direct)
        return fx_z63_test_stock_dispatch_direct(message, synchronous);
    return fx_z63_bootstrap_dispatch(message, synchronous);
}
#endif


/* First 32 Sysc event ids seen through the Port dispatch, as a bitmask split
 * over four words (bit n of word n/32). Diagnostics only; never a gate. */
void fx_z63_port_sysc_seen(uint32_t out[4]) {
    for (uint32_t i = 0u; i < 4u; ++i) out[i] = atomic_load_explicit(&s_sysc_seen[i], memory_order_acquire);
}

uint32_t fx_z63_port_sysc_event_count(void) {
    return atomic_load_explicit(&s_sysc_event_count, memory_order_acquire);
}

static void note_sysc_event(uint32_t event) {
    if (event >= 128u) return;
    atomic_fetch_or_explicit(&s_sysc_seen[event >> 5], 1u << (event & 31u), memory_order_release);
    atomic_fetch_add_explicit(&s_sysc_event_count, 1u, memory_order_relaxed);
}

static FxZ63PortState *ensure_state(void) {
    FxZ63PortState *state = fx_z63_port_state();
    if (state) {
        fx_z63_port_merge_early_media(state);
        return state;
    }
    atomic_store_explicit(&s_app_ready_claimed, 0u, memory_order_release);
    atomic_store_explicit(&s_app_ready_src, 0u, memory_order_release);
    atomic_store_explicit(&s_app_ready_req_src, 0u, memory_order_release);
    /* The event record starts with the Port state: events that arrived before
     * there was any state to act on are not evidence of this boot. */
    for (uint32_t i = 0u; i < 4u; ++i) atomic_store_explicit(&s_sysc_seen[i], 0u, memory_order_release);
    atomic_store_explicit(&s_sysc_event_count, 0u, memory_order_release);
    state = fx_card_boot_allocate(0, (uint32_t)sizeof(*state));
    if (!state) return 0;
    memset(state, 0, sizeof(*state));
    fx_z63_record_session_init(&state->record);
    fx_z63_nraw_init(&state->nraw);
    fx_z63_ptp_init(&state->ptp);
    fx_z63_debug_prepare(state);
    fx_z63_item51_init(&state->item51);
    atomic_init(&state->lut_config_restored, 0u);
    fx_z63_pc_ring_init(&state->precapture);
    fx_z63_pixel_shift_service_init(&state->pixel_shift.service);
    fx_z63_photo_tools_init(&state->photo);
    fx_z63_photo_enhance_init(&state->photo_enhance);
    fx_z63_gyro_init(state);
    FxZ63PortState *published = (FxZ63PortState *)fx_card_port_state_publish((uintptr_t)state);
    if (published != state) {
        fx_card_boot_release(0, state);
        fx_z63_port_merge_early_media(published);
    } else {
        /* Publish before consuming the early latch so a concurrent event sees
         * the state and cannot land in a gap between the two representations. */
        fx_z63_port_merge_early_media(state);
    }
    return published;
}

FxResult fx_z63_card_port_attach(void) {
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    const uint64_t attach_began = fx_card_boot_clock_ms(0);
    fx_z63_bootdiag_write("port_attach");
    FxZ63PortState *state = ensure_state();
    if (!state) return FX_BUDGET;
    fx_z63_timing_begin();
    /* Probe before the gate arms features: arming the debug bridge opens the
     * PTP endpoint only when the preimage check has passed. */
    fx_z63_ptp_probe(state);
    /* Reserve FxZ63Menu RAM before plugin workers claim heap (no card/UI I/O). */
    fx_z63_menu_reserve(state);
    /* Start RAW pre-capture first: with FX_Z63_BOOT_GUARD=0 startup_inspect
     * does zero card I/O and startup_activate reads BOOTPKG.BIN in 3 ops
     * (open + single read + close) before touching GATE.CFG or ZH_CN.HIF. */
    const uint64_t journal_began = fx_card_boot_clock_ms(0);
    if (fx_z63_startup_inspect(state) == FX_OK)
        fx_z63_startup_activate(state);
    fx_z63_timing_set(FX_T_JOURNAL, (uint32_t)(fx_card_boot_clock_ms(0) - journal_began));
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    fx_z63_timing_begin();
#if defined(__aarch64__)
    /* Boot Fenestra gate (first boot defaults ON -> auto-enables MiSans ZH_CN.HIF
     * as fid 2; saved OFF keeps stock font). Runs after rawprec is started so
     * GATE.CFG / MODULES.CFG never delay pre-capture readiness, and defers the
     * ~1000-op HIF load to settings_worker's non-blocking poll so port_attach
     * reaches phase=4 without blocking on zh_font. */
    (void)fx_z63_fenestra_gate_boot_defer_font(state);
    fx_z63_timing_end(FX_T_GATE_BOOT);
    fx_z63_timing_begin();
#endif
    fx_z63_timing_end(FX_T_FONT_BOOT);
    fx_z63_timing_begin();
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    fx_z63_startup_settings_start(state);
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    /* Read-only: record whether the native R3D NE sites are stock or foreign. */
    atomic_store_explicit(&state->r3d_state, (uint32_t)fx_z63_r3d_ne_state(),
                          memory_order_release);
#if FX_Z63_PRO_RES_WRITER
    /* Availability is the stock NCTG preimage; the pointer itself is only
     * swapped while a lease has selected ProRes. */
    fx_z63_prores_writer_probe(state);
#endif
    fx_z63_timing_end(FX_T_SETTINGS);
    fx_z63_timing_set(FX_T_ATTACH_TOTAL, (uint32_t)(fx_card_boot_clock_ms(0) - attach_began));
    return FX_OK;
}

#ifndef FX_Z63_PORT_DISPATCH_PASSTHROUGH
#define FX_Z63_PORT_DISPATCH_PASSTHROUGH 0
#endif

static void shutdown_port(void) {
    atomic_store_explicit(&s_shutdown_pending, 0u, memory_order_release);
    FxZ63PortState *state = fx_z63_port_state();
    /* 1. Latch abort (Port-local + control page) and close gates first. */
    fx_card_port_notify_shutdown();
    fx_card_port_quiesce();
    /* 2. Wait (bounded) for attach to exit before tearing down state or code pages. */
    int attach_idle = fx_card_port_wait_attach_idle(500u);
    uint32_t sd_flags = attach_idle ? 0u : FX_PC_FLAG_ATTACH_TIMEOUT;
    uint32_t last_act = state ? atomic_load_explicit(&state->last_act_code, memory_order_acquire) : 0u;
    fx_z63_debug_shutdown(state);
#if FX_Z63_PRO_RES_WRITER
    fx_z63_prores_writer_restore(state);
#endif
    /* 3. Give the stock Setup/font/attribute roots back, then stop all workers
     * (even when unconfirmed) and settings_worker (bounded). The second call
     * catches an install that was already past its abort check. */
    if (state && fx_z63_menu_uninstall) (void)fx_z63_menu_uninstall(state);
    fx_z63_startup_stop(state);
    if (state && fx_z63_menu_uninstall) (void)fx_z63_menu_uninstall(state);
    sd_flags |= fx_z63_startup_stop_status();
    int all_idle = attach_idle && !(sd_flags & (FX_PC_FLAG_WORKERS_TIMEOUT | FX_PC_FLAG_SETTINGS_TIMEOUT));
    /* 4. Restore routes + code pages, then clear control page ONLY if safe. */
    fx_card_port_uninstall_ex(sd_flags, last_act, all_idle);
}

/* Only a settled boot may be paused and resumed. A power-off while the attach
 * or the plugin loads are still running takes the full uninstall instead. */
static int can_pause(void) {
    extern void fx_z63_startup_diag(FxZ63StartupDiag *) __attribute__((weak));
    FxZ63PortState *state = fx_z63_port_state();
    if (!state || !atomic_load_explicit(&state->app_ready, memory_order_acquire) ||
        !fx_z63_startup_diag || fx_card_port_boot_aborted() ||
        !fx_card_port_wait_attach_idle(0u))
        return 0;
    FxZ63StartupDiag diag;
    fx_z63_startup_diag(&diag);
    return diag.bg_done != 0u;
}

static int is_cancel_event(uint32_t event) {
    return event == Z63_EV_SHUTDOWN_CANCEL || event == Z63_EV_SHUTDOWN_CANCEL_SYNC ||
        event == Z63_EV_SHUTDOWN_CANCEL_START || event == Z63_EV_POWER_DOWN_CANCELLED ||
        event == Z63_EV_CONNECT_SD_CANCEL;
}

static void resume_port(void) {
    if (!atomic_exchange_explicit(&s_shutdown_pending, 0u, memory_order_acq_rel)) return;
    atomic_store_explicit(&s_hot_resume_ms, fx_card_boot_clock_ms(0), memory_order_release);
    atomic_fetch_add_explicit(&s_hot_resume_count, 1u, memory_order_relaxed);
    FxZ63PortState *state = fx_z63_port_state();
    if (state) atomic_fetch_or_explicit(&state->boot_files_pending, 2u, memory_order_release);
}

void fx_z63_port_request_late_app_ready(uint32_t src) {
    uint32_t expected = 0u;
    if (src && !atomic_load_explicit(&s_app_ready_claimed, memory_order_acquire))
        (void)atomic_compare_exchange_strong_explicit(&s_app_ready_req_src, &expected, src,
                                                      memory_order_release, memory_order_relaxed);
}

uint32_t fx_z63_port_take_late_app_ready(void) {
    return atomic_exchange_explicit(&s_app_ready_req_src, 0u, memory_order_acq_rel);
}

uint32_t fx_z63_port_app_ready_src(void) {
    return atomic_load_explicit(&s_app_ready_src, memory_order_acquire);
}

void fx_z63_port_run_app_ready_once(FxZ63PortState *state, uint32_t src) {
    if (!state || fx_card_port_boot_aborted()) return;
    if (atomic_exchange_explicit(&s_app_ready_claimed, 1u, memory_order_acq_rel)) return;
    atomic_store_explicit(&s_app_ready_src, src, memory_order_release);
    const char *label = src == 1u ? "app_ready" : src == 2u ? "app_ready_late_gate" :
                        src == 4u ? "app_ready_port" : "app_ready_late_ui";
    /* Table only: card I/O starts once the settings worker runs. */
    fx_z63_bootdiag_write(label);
    fx_z63_bootdiag_enable();
    /* Boot record in the ring log so a DIAG.TXT store that fails at
     * APP_READY still leaves a readable trace (DIAG head / bridge). */
    const uint64_t app_began = fx_card_boot_clock_ms(0);
    state->boot_app_ready_ms = (uint32_t)app_began;
    fx_z63_debug_log(&state->debug, 1u /* info */,
                     (uint32_t)app_began,
                     src == 1u ? "boot app_ready" : src == 2u ? "boot app_ready late(gate)" :
                     src == 4u ? "boot app_ready(port)" : "boot app_ready late(ui)");
    fx_z63_gyro_mark_app_ready(state);
    fx_z63_timing_begin();
#if defined(__aarch64__)
    (void)fx_z63_fenestra_gate_boot_defer_font(state);
#endif
    atomic_store_explicit(&state->app_ready, 1u, memory_order_release);
    fx_z63_note_activity(state, FX_Z63_ACT_APP_READY);
    fx_z63_bootdiag_set_app_ready(1u, src, state->boot_app_ready_ms, 0u);
    (void)fx_z63_fenestra_gate_r3d_retry(state);
    if (fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_GYRO_GCSV)) {
        fx_z63_gyro_set_enabled(state, 1);
        if (fx_z63_gyro_route_set(state, 1) < 0) {
            fx_z63_gyro_set_enabled(state, 0);
            (void)fx_z63_fenestra_gate_set_feature(state, Z63_FEATURE_GYRO_GCSV, 0);
        }
    }
    fx_z63_timing_end(FX_T_APP_GATE);
    if (fx_z63_photo_enhance_menu_allowed(state))
        fx_z63_photo_enhance_arm(state);
    fx_z63_timing_begin();
    fx_z63_port_menu_try_install(state);
#if defined(__aarch64__)
    /* After the Port menu: Fn3 touches only stock sites it does not use. */
    fx_z63_fn3_boot(state);
#endif
    fx_z63_timing_end(FX_T_MENU_INSTALL);
    fx_z63_timing_set(FX_T_MENU_MS, (uint32_t)fx_card_boot_clock_ms(0));
    fx_z63_card_io_mark_phase(FX_Z63_IOP_MENU);
    fx_z63_timing_set(FX_T_APP_TOTAL, (uint32_t)(fx_card_boot_clock_ms(0) - app_began));
    uint32_t workers = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    if (workers > 16u) workers = 16u;
    for (uint32_t i = 0u; i < workers; ++i)
        state->boot_worker_ms[i] = (uint32_t)fx_z63_worker_load_ms(state->workers[i]);
    state->boot_worker_count = workers;
    /* No card I/O from the Sysc dispatch: the file-service wait is refused
     * outside task context (E_CTX) and the wrapper drops that error, so a
     * write issued here returns 0 bytes on the camera. The settings worker
     * writes BOOTDIAG, LOADTIME, BOOTREC, DIAG and any deferred FXGT upgrade
     * save on its next tick (bits 1|2|4|8 = 15u). */
    atomic_store_explicit(&state->boot_files_pending, 15u, memory_order_release);
}

/* Idempotent and safe to retry from the settings worker: fx_z63_menu_install
 * verifies the stock Setup descriptor and font/attribute roots before it
 * publishes anything, and bails out with a reason otherwise. The stock roots
 * may come up after the plugins do, so a failed first attempt must not be the
 * last one. */
void fx_z63_port_menu_try_install(FxZ63PortState *state) {
    if (!state || fx_card_port_boot_aborted()) return;
    fx_z63_menu_reserve(state);
    /* Same gate as before: reserve is unconditional, install only under master. */
    if (atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire))
        fx_z63_menu_install(state);
}

uint64_t fx_z63_card_port_dispatch(void *message, uint32_t synchronous) {
    uint32_t event = message ? *(const uint32_t *)((const uint8_t *)message + 32u) : UINT32_MAX;
    if (message) note_sysc_event(event);
    if (event == FX_BOOT_SHUTDOWN) {
        if (can_pause()) {
            atomic_store_explicit(&s_shutdown_pending, 1u, memory_order_release);
            /* Past the Loader's ev 8 handler: it latches ABORT, which a
             * cancelled shutdown has no way to clear. */
            return call_stock_dispatch_direct(message, synchronous);
        }
        shutdown_port();
    } else if (fx_z63_port_shutdown_pending()) {
        if (event == Z63_EV_POWER_DOWN_DONE) shutdown_port();
        else if (is_cancel_event(event)) resume_port();
    }
#if FX_Z63_PORT_DISPATCH_PASSTHROUGH
    /* Diagnostic only: the entry patch is installed and the gate runs, but
     * Port adds nothing beyond the Core dispatch the BOOT already installs. */
    return fx_z63_bootstrap_dispatch(message, synchronous);
#else
    /* Sysc ordinary messages only guarantee the event word. The slot word is
     * part of the card-media payload, so do not inspect +40 for other events. */
    const int media_event = event == FX_BOOT_CARD_INSERT ||
        event == FX_BOOT_CARD_REMOVE || event == FX_BOOT_CARD_MOUNT ||
        event == FX_BOOT_CARD_MOUNT_ERROR ||
        event == FX_BOOT_CARD_UNMOUNT_COMPLETE ||
        event == FX_BOOT_CARD_UNMOUNT_ERROR;
    uint32_t slot = UINT32_MAX;
    if (message && media_event)
        slot = *(const uint32_t *)((const uint8_t *)message + 40u);
    const int slot0 = media_event && slot == 0u;
    const int removed_event = slot0 &&
        (event == FX_BOOT_CARD_REMOVE || event == FX_BOOT_CARD_MOUNT_ERROR ||
         /* Stock unmounts the card on the way down; that is not a removal. */
         (event == FX_BOOT_CARD_UNMOUNT_COMPLETE && !fx_z63_port_shutdown_pending()) ||
         event == FX_BOOT_CARD_UNMOUNT_ERROR);
    const int mount_event = slot0 && event == FX_BOOT_CARD_MOUNT;
    const int removed_before_mount = mount_event && fx_z63_port_media_removed();
    if (removed_event)
        fx_z63_port_media_latch(fx_z63_port_state(), FX_Z63_MEDIA_REMOVED_ERROR);
    uint64_t result = fx_z63_bootstrap_dispatch(message, synchronous);
    if (removed_before_mount)
        fx_z63_port_media_reinsert(fx_z63_port_state());
    if (event == FX_BOOT_APP_READY && !fx_card_port_boot_aborted()) {
        FxZ63PortState *state = ensure_state();
        if (state)
            fx_z63_port_run_app_ready_once(state, 1u);
    }
    return result;
#endif
}

const FxNativeDisplayProfile fx_native_display_profile = {
    .ram_begin = UINT64_C(0xa00000000), .ram_end = UINT64_C(0xa40000000),
};
const FxNativeLinuxProfile fx_native_linux_profile = {0};
const FxNativeRtosProfile fx_native_rtos_profile = {0};
const FxNativeUiDispatchProfile fx_native_ui_dispatch_profile = {0};

FxHookRegistry *fx_native_hooks(void) { return 0; }
FxNativeApps *fx_native_apps_domain(void) { return 0; }
FxNativeMappingRegistry *fx_native_mappings(void) { return 0; }
FxModuleBus *fx_native_module_bus(void) { return 0; }
FxNativeUiDispatch *fx_native_ui_dispatch_domain(void) { return 0; }
uint32_t fx_native_module_loaded(const char *id) { (void)id; return 0u; }
FxResult fx_native_apps_flush_native(void) { return FX_CAPABILITY; }
FxResult fx_native_ui_flush_owner(FxPlatformOwner *owner) { (void)owner; return FX_CAPABILITY; }
void fx_native_module_fault(FxPlatformOwner *owner, FxResult error) {
    if (!owner) return;
    uint32_t first = 0u;
    uint32_t result = error == FX_OK ? FX_INTEGRITY : (uint32_t)error;
    (void)atomic_compare_exchange_strong(&owner->first_error, &first, result);
    atomic_store_explicit(&owner->phase, FX_OWNER_FAULT, memory_order_release);
}
