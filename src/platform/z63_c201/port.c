/* Card Port lifecycle and stock Setup integration. */
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "port.h"
#include "port_drive.h"
#include "catalog.h"
#include "fenestra_text.h"
#include "save_diag.h"
#include "wlm_read.h"

#if !defined(__aarch64__)
__attribute__((weak)) uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *worker)
{
    (void)worker;
    return 0u;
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
#include "fenestra_resident.h"
#include "boot_timing.h"

__attribute__((weak)) void fx_z63_photo_enhance_init(FxZ63PhotoEnhance *photo) { (void)photo; }
__attribute__((weak)) int fx_z63_photo_enhance_menu_allowed(const FxZ63PortState *port) { (void)port; return 0; }
__attribute__((weak)) void fx_z63_photo_enhance_arm(FxZ63PortState *port) { (void)port; }
__attribute__((weak)) void fx_z63_photo_enhance_reset(FxZ63PortState *port) { (void)port; }

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern void fx_card_port_notify_shutdown(void);
extern FxResult fx_card_port_close_start_window(void);
extern uint64_t fx_z63_bootstrap_dispatch(void *, uint32_t);
extern uintptr_t fx_card_port_state_get(void);
extern uintptr_t fx_card_port_state_publish(uintptr_t);
extern int fx_card_port_app_ready(void) __attribute__((weak));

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

static FxZ63PortState *ensure_state(void) {
    FxZ63PortState *state = fx_z63_port_state();
    if (state) {
        fx_z63_port_merge_early_media(state);
        return state;
    }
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
    fx_z63_wav_shutter_init(&state->wav_shutter);
    fx_z63_ai_init(&state->ai);
    fx_z63_pixel_shift_init(&state->pixel_shift);
    fx_z63_photo_tools_init(&state->photo);
    fx_z63_photo_enhance_init(&state->photo_enhance);
    fx_z63_photo_waveform_init(state);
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

#ifdef FX_Z63_EMBEDDED
extern _Atomic uint32_t fx_card_port_phase;
_Atomic uint32_t fx_z63_ui_routes;
#if defined(FX_Z63_EMBEDDED) && (!defined(FX_Z63_MENU_PASS) || FX_Z63_MENU_PASS == 8)
/* Cache only the published winner, before any menu route is committed.
 * No fallback to the Loader control page during startup or teardown. */
static _Atomic(FxZ63PortState *) menu_owner;
FxZ63PortState *fx_z63_cached_menu_owner(void) {
    return atomic_load_explicit(&menu_owner, memory_order_acquire);
}
#endif

/* C2.01 late attach: the app-ready event is not replayed. Sample stock
 * power and UI state on the loader worker, never sleep on the event task. */
static FxResult wait_for_stock_ui(void) {
    unsigned stable = 0;
    for (unsigned i = 0; i < 100u; ++i) {
        if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted() ||
            *(volatile const uint32_t *)0xa035cef40ULL ||
            *(volatile const uint8_t *)0xa035cef35ULL)
            return FX_INTERRUPTED;
        const uint32_t power = *(volatile const uint32_t *)0xa035cef28ULL;
        if (power == 2u) return FX_INTERRUPTED;
        if (power == 1u && *(volatile const uint32_t *)0xa0291a7f0ULL == 0x03f70002u &&
            *(volatile const uintptr_t *)0xa0291a840ULL == 0xa028cd750ULL &&
            *(volatile const uint16_t *)0xa028cd770ULL == 24u) {
            if (++stable >= 11u) return FX_OK;
        } else stable = 0;
        if (fx_card_boot_wait_ms(0, 100u) != FX_OK) return FX_INTERRUPTED;
    }
    return FX_TIMEOUT;
}

static uint32_t marker(const char *path) {
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) return 0;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return 0;
    return fx_card_boot_close(0, fd) == 0;
}

/* Worker only. No card diagnostics from the shutdown path. */
void fx_z63_trace_attach(FxZ63PortState *s) {
    if (!marker("A:\\FENESTRA\\TRACE.ON")) return;
    _Alignas(512) char buf[1024];
    unsigned n = 0;
#ifdef FX_Z63_MENU_PASS
    const uint32_t pass = FX_Z63_MENU_PASS;
#else
    const uint32_t pass = 0u;
#endif
    const char *keys[] = {"base","menu_pass","owner_cached","ui_routes","loader_sysc","watch_only","no_hif","hif_active","journal","installed","started","disabled","skipped","workers","error","menu","fn3",
        "step","mode","rows","headers","files","body_ok","scan_rc","found","io","size","font_rc","font_armed","font_bytes",
        "armed","arm_fail","row_fail","ptp_ready"};
    uint64_t values[] = {s->base_only, pass, (pass == 0u || pass == 8u) && fx_z63_cached_menu_owner() == s, atomic_load(&fx_z63_ui_routes), 1u, s->watch_only, s->no_hif,
        !!atomic_load(&s->hif_ptrs), atomic_load(&s->journal_status), s->installed_wlm,
        s->started_wlm, s->disabled_wlm, s->skipped_wlm, atomic_load(&s->worker_count),
        s->launch_error, !!atomic_load(&s->menu), s->fn3_applied,
        s->scan_step,s->scan_mode,s->scan_rows,s->scan_headers,s->scan_files,s->scan_valid,
        s->scan_rc,s->scan_count,s->scan_io,s->scan_size,
        (uint32_t)s->fenestra_adapter.font_last_result, !!s->fenestra_adapter.font_armed,
        s->font_read_bytes, s->fenestra_adapter.gate.armed_mask,
        s->fenestra_adapter.gate.failed_arm_mask, s->fenestra_adapter.gate.failed_row_mask,
        atomic_load(&s->ptp_ready)};
    for (const char *p = "drive="; *p; ++p) buf[n++] = *p;
    buf[n++] = z63_port_drive();
    buf[n++] = '\n';
    for (unsigned i = 0; i < sizeof(values)/sizeof(*values); ++i) {
        if (n + 32 > sizeof(buf)) return;
        for (const char *p = keys[i]; *p; ++p) buf[n++] = *p;
        buf[n++] = '='; buf[n++] = '0'; buf[n++] = 'x';
        for (int j = 60; j >= 0; j -= 4)
            buf[n++] = "0123456789abcdef"[(values[i] >> j) & 15u];
        buf[n++] = '\n';
    }
    const char *path = "A:\\FENESTRA\\PORT.LOG";
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) return;
    (void)fx_z63_journal_native_remove(path);
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) return;
    int32_t fd = fx_z63_journal_native_open(path, 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return;
    uint32_t done = 0;
    /* Keep the DMA source private and clean through the last partial sector. */
    wlm_sync(buf,n);
    (void)fx_z63_journal_native_write(fd, buf, n, &done, 0);
    (void)fx_card_boot_close(0, fd);
}

/* Keep glyph storage alive for stock readers already in flight. */
void fx_z63_power_detach(FxZ63PortState *s) {
    if (!s) return;
    fx_z63_menu_detach(s);
    uint64_t ptrs = atomic_exchange(&s->hif_ptrs, 0);
    if (!ptrs) return;
    const struct z63_font_ops *f = s->fenestra_adapter.font;
    if (!f || *f->ptrs_slot != ptrs || *f->sizes_slot != atomic_load(&s->hif_sizes)) return;
    *f->sizes_slot = f->stock_sizes_va;
    atomic_thread_fence(memory_order_seq_cst);
    *f->ptrs_slot = f->stock_ptrs_va;
    atomic_thread_fence(memory_order_seq_cst);
}

/* Only the maintenance task or the attach failure path owns cleanup.
 * Never call into the Loader's event dispatcher or repair page tables. */
extern void fx_z63_local_stop(void);
void fx_z63_power_stop(FxZ63PortState *state) {
    /* Stop new entries before retiring state. Existing readers retain storage. */
    atomic_store_explicit(&fx_z63_ui_routes, 0u, memory_order_release);
    atomic_store_explicit(&fx_card_port_phase, 0u, memory_order_release);
#if defined(FX_Z63_EMBEDDED) && (!defined(FX_Z63_MENU_PASS) || FX_Z63_MENU_PASS == 8)
    atomic_store_explicit(&menu_owner, 0, memory_order_release);
#endif
    fx_z63_local_stop();
    fx_z63_startup_stop(state);
    fx_z63_power_detach(state);
#if FX_Z63_PRO_RES_WRITER
    fx_z63_prores_writer_restore(state);
#endif
}

/* The install and attach calls share a single authenticated inventory.
 * Failure/empty card leaves only framework routes and the built-in font. */
FxResult fx_z63_select_routes(uint64_t *selected, uint32_t *watch_only) {
    *watch_only = 0;
    *selected = 0;
    if (!z63_port_drive()) return FX_ARGUMENT;
    FxResult ready = wait_for_stock_ui();
    if (ready != FX_OK) return ready;
    FxZ63PortState *state = ensure_state();
    if (!state) return FX_BUDGET;
#if defined(FX_Z63_EMBEDDED) && (!defined(FX_Z63_MENU_PASS) || FX_Z63_MENU_PASS == 8)
    atomic_store_explicit(&menu_owner, state, memory_order_release);
#endif
    state->base_only = marker("A:\\FENESTRA\\BASE.ON");
#ifdef FX_Z63_MENU_PASS
    /* This image cannot publish menus or start modules, even if copied
     * to a card without diagnostic markers. Keep framework routes only. */
    state->base_only = 1u;
    state->no_hif = 1u;
    return FX_OK;
#endif
    if (state->base_only) {
        state->watch_only = marker("A:\\FENESTRA\\WATCH.ON");
        *watch_only = state->watch_only;
        if (!state->watch_only) state->no_hif = marker("A:\\FENESTRA\\NOHIF.ON");
        return FX_OK;
    }
    state->scan_step=1u;
    state->scan_rc=(uint32_t)fx_z63_startup_inspect(state);
    if(state->scan_rc!=FX_OK || atomic_load(&state->journal_status)!=FX_Z63_JOURNAL_ON)return FX_OK;
    state->scan_step=2u;
    if(fx_z63_safe_mode_requested())return FX_OK;
    state->scan_step=3u;
    FxModuleInventory *inventory = &state->boot_inventory;
    FxResult result = fx_z63_catalog_collect(inventory);
    state->scan_rc=(uint32_t)result;
    state->scan_count=inventory->count;
    state->scan_step=4u;
    if (result != FX_OK) {
        state->launch_error = (uint32_t)result;
        fx_modules_destroy(inventory);
        return result == FX_INTERRUPTED || result == FX_CLOSE ? result : FX_OK;
    }
    uint64_t modules = 0u;
    for (uint32_t i = 0; i < inventory->count; ++i) {
        const FxDiscoveredModule *entry = &inventory->entries[i];
        if (!entry->enabled) continue;
        if (entry->entry_abi == FX_MODULE_ENTRY_SERVICES) {
            *selected |= fx_z63_module_bit(entry->id);
            modules = UINT64_C(1) << 63;
        } else if (entry->entry_abi == FX_MODULE_ENTRY_NATIVE) {
            modules = UINT64_C(1) << 63;
        }
    }
    state->installed_wlm = *selected;
    /* Mandatory NVM/NOR guards install whenever any module can start. */
    *selected |= modules;
    return FX_OK;
}
#endif

FxResult fx_z63_card_port_attach(void) {
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    const uint64_t attach_began = fx_card_boot_clock_ms(0);
    FxZ63PortState *state = ensure_state();
    if (!state) return FX_BUDGET;
    fx_z63_timing_begin();
#ifdef FX_Z63_EMBEDDED
    /* Diagnostic baseline plus the same power observer as normal mode.
     * No UI publication, font activation, module discovery or feature probes. */
#ifndef FX_Z63_MENU_PASS
    if (state->watch_only)
#endif
    {
        fx_z63_startup_settings_start(state);
        if (atomic_load(&state->settings) & FX_Z63_SETTINGS_STOP) {
            fx_z63_power_stop(state);
            return FX_INTERRUPTED;
        }
        fx_z63_trace_attach(state);
        return fx_card_port_boot_aborted() ? FX_INTERRUPTED : FX_OK;
    }
    /* Probe before the gate tries to arm the installed debug bridge. */
    if (state->installed_wlm & z63_wlm_bit(Z63_FEATURE_DEBUG_BRIDGE))
        fx_z63_ptp_probe(state);
#else
    /* Probe before the gate arms features: arming the debug bridge opens the
     * PTP endpoint only when the preimage check has passed. */
    fx_z63_ptp_probe(state);
#endif
    /* Read-only: record whether the native R3D NE sites are stock or foreign. */
    atomic_store_explicit(&state->r3d_state, (uint32_t)fx_z63_r3d_ne_state(),
                          memory_order_release);
#if FX_Z63_PRO_RES_WRITER
    /* Availability is the stock NCTG preimage; the pointer itself is only
     * swapped while a lease has selected ProRes. */
    fx_z63_prores_writer_probe(state);
#endif
    /* Start last so shutdown cannot race a later publication/probe. */
    fx_z63_startup_settings_start(state);
#ifdef FX_Z63_EMBEDDED
    if (atomic_load(&state->settings) & FX_Z63_SETTINGS_STOP) {
        fx_z63_power_stop(state);
        return FX_INTERRUPTED;
    }
#endif
    fx_z63_timing_end(FX_T_SETTINGS);
    state->deferred_boot = 1u;
    /* Create the persistent worker after mount; it does no card I/O or
     * maintenance until APP_READY releases the deferred startup. */
    if (fx_card_port_app_ready && fx_card_port_app_ready() && !fx_card_port_boot_aborted()) {
        (void)fx_z63_startup_after_app_ready(state);
    }
    fx_z63_timing_set(FX_T_ATTACH_TOTAL, (uint32_t)(fx_card_boot_clock_ms(0) - attach_began));
    return FX_OK;
}

uint64_t fx_z63_card_port_dispatch(void *message, uint32_t synchronous) {
#ifdef FX_Z63_EMBEDDED
    return fx_z63_bootstrap_dispatch(message, synchronous);
#else
    uint32_t event = message ? *(const uint32_t *)((const uint8_t *)message + 32u) : UINT32_MAX;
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
    const int boot_slot = media_event && z63_boot_slot(z63_port_drive(), slot);
    const int removed_event = boot_slot &&
        (event == FX_BOOT_CARD_REMOVE || event == FX_BOOT_CARD_MOUNT_ERROR ||
         event == FX_BOOT_CARD_UNMOUNT_COMPLETE ||
         event == FX_BOOT_CARD_UNMOUNT_ERROR);
    const int mount_event = boot_slot && event == FX_BOOT_CARD_MOUNT;
    const int removed_before_mount = mount_event && fx_z63_port_media_removed();
    if (removed_event)
        fx_z63_port_media_latch(fx_z63_port_state(), FX_Z63_MEDIA_REMOVED_ERROR);
    if (event == FX_BOOT_SHUTDOWN) {
        /* Sysc must forward shutdown even if every other task is suspended.
         * No file calls, waits or debug lock acquisition in this context. */
        FxZ63PortState *state = fx_z63_port_state();
        fx_card_port_notify_shutdown();
        fx_z63_startup_stop(state);
        fx_z63_photo_waveform_stop(state);
#ifdef FX_Z63_EMBEDDED
        fx_z63_power_detach(state);
#if FX_Z63_PRO_RES_WRITER
        fx_z63_prores_writer_restore(state);
#endif
        /* Use existing fallback veneers. Do not rewrite live instructions
         * or free memory which an in-flight stock callback may still hold. */
        atomic_store_explicit(&fx_card_port_phase, 0u, memory_order_release);
#endif
    }
    uint64_t result = fx_z63_bootstrap_dispatch(message, synchronous);
    if (removed_before_mount)
        fx_z63_port_media_reinsert(fx_z63_port_state());
    if (event == FX_BOOT_APP_READY && !fx_card_port_boot_aborted()) {
        FxZ63PortState *state = fx_z63_port_state();
        if (state) (void)fx_z63_startup_after_app_ready(state);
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

extern const FxNorCpuNativeProfile fx_z63_nor_cpu_profile __attribute__((weak));
static FxHookRegistry fx_z63_hooks;
FxHookRegistry *fx_native_hooks(void) {
    if (!fx_z63_hooks.nor_cpu.profile)
        fx_z63_hooks.nor_cpu.profile = &fx_z63_nor_cpu_profile;
    return &fx_z63_hooks;
}
FxNativeApps *fx_native_apps_domain(void) { return 0; }
FxNativeMappingRegistry *fx_native_mappings(void) { return 0; }
FxModuleBus *fx_native_module_bus(void) { return 0; }
FxNativeUiDispatch *fx_native_ui_dispatch_domain(void) { return 0; }
static int z63_module_id_equal(const char *a,const char *b) {
    if(!a||!b)return 0;
    for(uint32_t i=0u;i<FX_MODULE_ID_BYTES;++i) {
        if(a[i]!=b[i])return 0;
        if(!a[i])return 1;
    }
    return 1;
}
uint32_t fx_native_module_loaded(const char *id) {
    FxZ63PortState *state=fx_z63_port_state();
    if(!state||!id)return 0u;
    uint32_t count=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    for(uint32_t i=0u;i<count;++i) {
        FxResident *resident=state->residents?state->residents[i]:0;
        if(resident && fx_resident_phase(resident)==FX_RESIDENT_RUNNING &&
           z63_module_id_equal(fx_resident_identity(resident),id))
            return 1u;
    }
    return 0u;
}
FxResult fx_native_apps_flush_native(void) { return FX_CAPABILITY; }
FxResult fx_native_ui_flush_owner(FxPlatformOwner *owner) { (void)owner; return FX_CAPABILITY; }
void fx_native_module_fault(FxPlatformOwner *owner, FxResult error) {
    if (!owner) return;
    uint32_t first = 0u;
    uint32_t result = error == FX_OK ? FX_INTEGRITY : (uint32_t)error;
    (void)atomic_compare_exchange_strong(&owner->first_error, &first, result);
    atomic_store_explicit(&owner->phase, FX_OWNER_FAULT, memory_order_release);
}
