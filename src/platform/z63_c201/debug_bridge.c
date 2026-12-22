/* C2.01 controlled debug bridge. Flash/NVM/firmware writes stay outside this interface. */
#include "debug_bridge.h"
#include "port.h"
#include "ptp.h"
#include "module_worker.h"
#include "storage_paths.h"
#include "fenestra_gate.h"
#include "z63_feature_catalog.h"
#include "log_pipeline.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_memory.h"
#include "fenestra_ptp.h"
#include "fenestra_services.h"
#include "fenestra_sha256.h"
#include "save_diag.h"
#include "z63_debug_card_fs.h"
#include "raw_precapture.h"
#include "z63_assets.h"
#include "h265_log3g10.h"
#include "z63_fw_addrs.h"
#include "item51_runtime.h"
#include "log_interlock.h"
#include "view_assist_runtime.h"
#include "sdk_services/z63_video_color.h"
#include "sdk_services/z63_menu_declare.h"
#if defined(__aarch64__)
#include "z63_debug_profile.h"
#endif

extern int fx_card_port_card_mounted(void);
extern uint64_t fx_z63_menu_navigate(uint32_t page);
extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void) __attribute__((weak));
extern const FxZ63SaveDiag *fx_z63_lut3d_save_diag(void) __attribute__((weak));
extern const FxZ63SaveDiag *fx_z63_fn3_save_diag(void) __attribute__((weak));
extern void fx_z63_dehaze_diag(int *preimage, int *provider, int *error,
                               uint32_t *strength, const char **route)
    __attribute__((weak));
/* Unconfirmed C2.01 ABIs stay fail-closed behind weak/preimage-gated hooks. */
extern uint32_t fx_z63_card_seek64(int32_t, int64_t, uint32_t, uint64_t *) __attribute__((weak));
extern uint32_t fx_z63_card_mkdir(const char *) __attribute__((weak));
extern uint32_t fx_z63_directory_open(const char *, int32_t *) __attribute__((weak));
extern uint32_t fx_z63_directory_next(int32_t, void *) __attribute__((weak));
extern uint32_t fx_z63_directory_close(int32_t) __attribute__((weak));
extern int fx_z63_card_write_power_ok(void) __attribute__((weak));
extern int fx_z63_ui_tap_preimage_ok(void) __attribute__((weak));
extern int fx_z63_ui_tap_inject(uint32_t norm_x, uint32_t norm_y, uint32_t action) __attribute__((weak));

#define DEBUG_DIAG_PATH FX_Z63_CONFIG_DIR "\\DIAG.TXT"
#define DEBUG_DIAG_TEMP_PATH FX_Z63_CONFIG_DIR "\\DIAG.NEW"
#define DEBUG_FLAG_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".FLG"
#define DEBUG_FLAG_BAK_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".BAK"
#define DEBUG_CARD_PREFIX FX_Z63_CONFIG_DIR "\\"
#define DEBUG_FS_OPEN_WRITE 0x301u
#define DEBUG_FS_OPEN_CREATE 0x302u
#define DEBUG_DIAG_OPEN_CREATE 0x302u

static int32_t debug_fs_write_fd = -1;
static uint8_t debug_fs_audit_buf[4096];
static uint32_t debug_last_page_id = 690u;
static uint32_t debug_diag_len;
static uint32_t debug_diag_crc;
/* Last DIAG.TXT store: 0 ok, 1 not mounted, 2 no rename, 3 build overflow,
 * 4 open, 5 write/close, 6 readback, 7 remove old, 8 rename. Survives in RAM
 * so the next store (or the bridge log) shows why an earlier one was lost. */
static uint32_t debug_diag_step;

enum { FX_Z63_LOG_INFO = 1u, FX_Z63_LOG_WARNING = 2u, FX_Z63_LOG_ERROR = 3u };
extern int fx_card_port_boot_aborted(void);
extern uint32_t fx_z63_color_read_setting(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);

static uint32_t now_ms(void) {
    return (uint32_t)fx_card_boot_clock_ms(0);
}

static uint32_t text_len(const char *text) {
    uint32_t n = 0u;
    if (text) while (text[n]) ++n;
    return n;
}

static void debug_fs_abort_locked(FxZ63PortState *state);
static void native_list_cache_invalidate(void);
#ifdef FX_Z63_QEMU_CARD_FS_TEST
static void fx_z63_qemu_card_fs_test(FxZ63PortState *state);
#endif

/* Never spin forever: the USB/session task also takes this lock while the
 * worker may be servicing a slow card job. Callers fail closed with BUSY.
 * The wait yields so the holder (same priority) can finish its card job
 * instead of being starved by a busy loop. ~1 s total. */
enum { FX_Z63_DEBUG_LOCK_WAITS = 200u };
static int lock(FxZ63PortState *state) {
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_LOCK_WAITS; ++i) {
        if (!atomic_exchange_explicit(&state->debug_lock, 1u, memory_order_acquire)) return 1;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) return 0;
    }
    return !atomic_exchange_explicit(&state->debug_lock, 1u, memory_order_acquire);
}

static void unlock(FxZ63PortState *state) {
    atomic_store_explicit(&state->debug_lock, 0u, memory_order_release);
}

static int binding_match(const FxZ63PortState *state, FxPlatformOwner *owner, uint64_t token) {
    return token && owner && state->debug_token == token &&
           state->debug_owner == (uintptr_t)owner;
}

static int master_allowed(const FxZ63PortState *state) {
    if (!state) return 0;
    if (!atomic_load_explicit(&state->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    if (atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) == 0u)
        return 0;
    return state->fenestra_allowed_fn &&
        state->fenestra_allowed_fn(&state->fenestra_adapter, "debug_bridge");
}

static int debug_runtime_words_ok(void) {
#if defined(__aarch64__)
#define CHECK_WORD(address, word) \
    if (*(const volatile uint32_t *)(uintptr_t)(address) != (uint32_t)(word)) return 0
    FX_Z63_DEBUG_RUNTIME_CHECKS(CHECK_WORD);
#undef CHECK_WORD
#endif
    return 1;
}

static void resume_workers(FxZ63PortState *state) {
    if (!state || !state->workers) return;
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    for (uint32_t i = 0u; i < count; ++i)
        (void)fx_z63_worker_set_runtime_enabled(state->workers[i], 1u);
}

static void disable_locked(FxZ63PortState *state, const char *reason) {
    fx_ptp_enable(&state->ptp, 0);
    state->debug.enabled = 0u;
    state->debug.write_enabled = 0u;
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    debug_fs_abort_locked(state);
    resume_workers(state);
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(), reason);
}

/* Shared by BIND_ENABLE and the menu arm path; caller holds debug_lock. */
static int enable_locked(FxZ63PortState *state) {
    if (!state->debug.enabled) {
        fx_ptp_enable(&state->ptp, 1);
        state->debug.enabled =
            atomic_load_explicit(&state->ptp.enabled, memory_order_acquire) ? 1u : 0u;
        state->debug.trigger_pending = 0u;
        state->debug.trigger_action = 0u;
        if (state->debug.enabled)
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             "USB debug enabled; Flash/NVM writes prohibited");
    }
    return state->debug.enabled != 0u;
}

static FxResult copy_status(FxZ63PortState *state, FxServiceReply *reply) {
    if (!reply) return FX_ARGUMENT;
    FxZ63DebugBindingStatus status;
    fx_z63_debug_binding_status(&state->debug, &status);
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

void fx_z63_debug_prepare(FxZ63PortState *state) {
    if (!state) return;
    fx_z63_debug_init(&state->debug);
    debug_fs_write_fd = -1;
    native_list_cache_invalidate();
    atomic_store_explicit(&state->debug_lock, 0u, memory_order_relaxed);
    state->debug_owner = 0u;
    state->debug_token = 0u;
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "bridge initialized; disabled; Flash/NVM writes prohibited");
}

void fx_z63_debug_set_preimage(FxZ63PortState *state, int ready) {
    if (!state) return;
    if (!lock(state)) return;
    state->debug.preimage_ok = ready && debug_runtime_words_ok() ? 1u : 0u;
    if (!state->debug.preimage_ok) {
        state->debug.write_enabled = 0u;
        debug_fs_abort_locked(state);
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_ERROR, now_ms(),
                         "stock preimage mismatch; bridge disabled");
    }
    unlock(state);
}

void fx_z63_debug_session_changed(FxZ63PortState *state) {
    if (!state) return;
    if (!lock(state)) return;
    native_list_cache_invalidate();
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    debug_fs_abort_locked(state);
    if (!state->debug.enabled || !state->debug.preimage_ok) {
        state->debug.write_enabled = 0u;
    } else if (atomic_load_explicit(&state->fenestra_gate_enforced,
                                    memory_order_acquire)) {
        /* USB reconnect keeps the menu's explicit write consent; an old
         * session never revokes a menu switch. Aborted partial uploads are
         * restarted from scratch by the next FS_WRITE_BEGIN. */
        state->debug.write_enabled =
            fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_CARD_WRITE)
                ? 1u : 0u;
    }
    resume_workers(state);
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "PTP session changed; pending job dropped");
    unlock(state);
}

void fx_z63_debug_revoke(FxZ63PortState *state) {
    if (!state) return;
    if (!lock(state)) return;
    disable_locked(state, "Fenestra master switch OFF; debug bridge disabled");
    unlock(state);
}

/* C2.01 renders no module UI, so the menu's "debug bridge" feature arm is the
 * explicit ENABLE. The gate arms features only while its master is on; the
 * master mirror is still stale on the first boot pass, so require the probed
 * preimage state here instead of fx_z63_ptp_ready(). */
int fx_z63_debug_arm(FxZ63PortState *state) {
    if (!state || fx_card_port_boot_aborted()) return 0;
    if (!lock(state)) return 0;
    const int ready = atomic_load_explicit(&state->ptp_ready, memory_order_acquire) != 0u &&
                      state->debug.preimage_ok && debug_runtime_words_ok();
    int ok = 0;
    if (ready) {
        ok = enable_locked(state);
    } else {
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_WARNING, now_ms(),
                         "USB debug arm refused: PTP not ready");
    }
    unlock(state);
    return ok;
}

/* Card write permission is armed only by the Fenestra menu feature, never by
 * a host request. It is revoked with the debug bridge and defaults OFF. */
int fx_z63_debug_write_arm(FxZ63PortState *state, int enable) {
    if (!state) return 0;
    if (!lock(state)) return 0;
    int ok = 0;
    const uint32_t was = state->debug.write_enabled;
    if (enable) {
        ok = state->debug.enabled && state->debug.preimage_ok &&
             debug_runtime_words_ok();
        state->debug.write_enabled = ok ? 1u : 0u;
    } else {
        state->debug.write_enabled = 0u;
        debug_fs_abort_locked(state);
        ok = 1;
    }
    if (enable ? (!ok || was != state->debug.write_enabled) : was != 0u)
        fx_z63_debug_log(&state->debug, ok ? FX_Z63_LOG_INFO : FX_Z63_LOG_WARNING,
                         now_ms(), enable
                             ? (ok ? "card write permission enabled by menu"
                                   : "card write permission refused")
                             : "card write permission disabled");
    unlock(state);
#ifdef FX_Z63_QEMU_CARD_FS_TEST
    if (enable && ok) fx_z63_qemu_card_fs_test(state);
#endif
    return ok;
}

void fx_z63_debug_shutdown(FxZ63PortState *state) {
    if (!state) return;
    /* Shutdown must never wait on a bridge that is stuck inside the card
     * driver: a hung SD transaction would otherwise freeze the camera at
     * power-off until the battery is pulled. Revoke without the lock if so. */
    const int held = lock(state);
    fx_ptp_enable(&state->ptp, 0);
    state->debug.enabled = 0u;
    state->debug.write_enabled = 0u;
    state->debug.attached = 0u;
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    state->debug_owner = 0u;
    state->debug_token = 0u;
    /* Without the lock the card and the fs state belong to the stuck holder:
     * leave both alone rather than touch the media that is hanging. */
    if (held) {
        debug_fs_abort_locked(state);
        resume_workers(state);
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                         "shutdown revoked debug bridge and resumed workers");
        unlock(state);
    }
}

static uint32_t probe_time(void *context) {
    (void)context;
    return now_ms();
}

static uint32_t probe_registers(void *context, uint64_t values[10]) {
    (void)context;
#if defined(__aarch64__)
    __asm__ volatile(
        "mrs %0,CurrentEL; mrs %1,daif; mrs %2,ttbr0_el1; mrs %3,ttbr1_el1;"
        "mrs %4,tcr_el1; mrs %5,mair_el1; mrs %6,vbar_el1; mrs %7,tpidrro_el0;"
        "mrs %8,cntpct_el0; mrs %9,cntfrq_el0"
        : "=r"(values[0]), "=r"(values[1]), "=r"(values[2]), "=r"(values[3]),
          "=r"(values[4]), "=r"(values[5]), "=r"(values[6]), "=r"(values[7]),
          "=r"(values[8]), "=r"(values[9])
        :
        : "memory");
    return FX_Z63_DEBUG_OK;
#else
    memset(values, 0, sizeof(uint64_t) * 10u);
    return FX_Z63_DEBUG_NOT_READY;
#endif
}

static uint32_t probe_read_memory(void *context, uint64_t address, uint8_t *output,
                                  uint32_t bytes) {
    (void)context;
    if (!output || !bytes || address < FX_Z63_DEBUG_RAM_BEGIN ||
        address >= FX_Z63_DEBUG_RAM_END || bytes > FX_Z63_DEBUG_RAM_END - address)
        return FX_Z63_DEBUG_DENIED;
    const uint64_t last = address + (uint64_t)(bytes - 1u);
    for (uint64_t page = address & ~UINT64_C(4095);; page += UINT64_C(4096)) {
        if (fx_card_boot_translation((uintptr_t)page, 0u) & 1u)
            return FX_Z63_DEBUG_DENIED;
        if (page >= (last & ~UINT64_C(4095))) break;
    }
    const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)address;
    for (uint32_t i = 0u; i < bytes; ++i) output[i] = source[i];
    return FX_Z63_DEBUG_OK;
}

/* Every catalog plugin, including one whose worker could not be created, so a
 * failed plugin stays visible in the module list. Index i lines up with the
 * activation result record i. */
static uint32_t listed_plugins(const FxZ63PortState *state) {
    if (!state) return 0u;
    const uint32_t workers = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    const uint32_t plugins = fx_z63_plugin_result_count(state);
    return workers > plugins ? workers : plugins;
}

static uint32_t probe_module_count(void *context) { return listed_plugins(context); }

static uint32_t probe_module_get(void *context, uint32_t index, FxZ63DebugModule *output) {
    const FxZ63PortState *state = context;
    if (!state || !output) return FX_Z63_DEBUG_ARGUMENT;
    if (index >= listed_plugins(state)) return FX_Z63_DEBUG_BOUNDS;
    if (state->workers && state->workers[index] &&
        fx_z63_worker_snapshot(state->workers[index], output))
        return FX_Z63_DEBUG_OK;
    FxZ63PluginResult plugin;
    if (!fx_z63_plugin_result_get(state, index, &plugin)) return FX_Z63_DEBUG_NOT_READY;
    memset(output, 0, sizeof(*output));
    for (uint32_t i = 0u; plugin.name[i] && i + 1u < sizeof(output->name); ++i)
        output->name[i] = plugin.name[i];
    output->phase = plugin.phase;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_plugin_result_count(void *context) { return fx_z63_plugin_result_count(context); }

static uint32_t probe_stack_water(void *context, uint32_t index, uint32_t *native_used, uint32_t *user_used) {
    return fx_z63_plugin_stack_water(context, index, native_used, user_used) ? FX_Z63_DEBUG_OK
                                                                             : FX_Z63_DEBUG_BOUNDS;
}

/* An outcome still being waited on is a stage-0 row, so one undecided plugin
 * never hides the decided ones behind it. */
static uint32_t probe_plugin_result_get(void *context, uint32_t index, FxZ63DebugPluginResult *output) {
    FxZ63PluginResult plugin;
    if (!output) return FX_Z63_DEBUG_ARGUMENT;
    memset(output, 0, sizeof(*output));
    if (!fx_z63_plugin_result_get(context, index, &plugin)) return FX_Z63_DEBUG_OK;
    for (uint32_t i = 0u; plugin.name[i] && i + 1u < sizeof(output->name); ++i)
        output->name[i] = plugin.name[i];
    output->stage = plugin.stage;
    output->result = plugin.result;
    output->phase = plugin.phase;
    output->elapsed_ms = plugin.elapsed_ms;
    output->fail_kind = plugin.fail.kind;
    output->requested = plugin.fail.requested;
    output->native = plugin.fail.native;
    output->created = plugin.fail.created;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_menu(void *context, FxZ63DebugMenu *output) {
    (void)context;
    return output && fx_z63_menu_snapshot(output) ? FX_Z63_DEBUG_OK
                                                  : FX_Z63_DEBUG_NOT_READY;
}

static uint32_t key_mask(uint32_t code) {
    switch (code) {
    case FX_Z63_DEBUG_KEY_UP: return UINT32_C(1) << 5;
    case FX_Z63_DEBUG_KEY_DOWN: return UINT32_C(1) << 4;
    case FX_Z63_DEBUG_KEY_LEFT: return UINT32_C(1) << 6;
    case FX_Z63_DEBUG_KEY_RIGHT: return UINT32_C(1) << 7;
    case FX_Z63_DEBUG_KEY_OK: return UINT32_C(1) << 16;
    case FX_Z63_DEBUG_KEY_MENU: return UINT32_C(1) << 31;
    case FX_Z63_DEBUG_KEY_BACK: return UINT32_C(1) << 30;
    default: return 0u;
    }
}

static uint32_t probe_remote_key(void *context, uint32_t code, uint32_t *mask) {
    FxZ63PortState *state = context;
    const uint32_t selected = key_mask(code);
    if (!state || !mask || !selected) return FX_Z63_DEBUG_ARGUMENT;
    if (!state->debug.preimage_ok || !debug_runtime_words_ok())
        return FX_Z63_DEBUG_INTEGRITY;
    *mask = selected;
#if defined(__aarch64__)
    typedef uintptr_t (*group_fn)(void);
    typedef void (*set_fn)(uintptr_t, uint32_t);
    const uintptr_t group = ((group_fn)(uintptr_t)FX_Z63_DEBUG_EVENT_GROUP_FN)();
    if (group < FX_Z63_DEBUG_RAM_BEGIN || group >= FX_Z63_DEBUG_RAM_END)
        return FX_Z63_DEBUG_INTEGRITY;
    ((set_fn)(uintptr_t)FX_Z63_DEBUG_EVENT_SET_FN)(group, selected);
#else
    extern int fx_z63_test_debug_key(uint32_t mask) __attribute__((weak));
    if (!fx_z63_test_debug_key || !fx_z63_test_debug_key(selected))
        return FX_Z63_DEBUG_NOT_READY;
#endif
    return FX_Z63_DEBUG_OK;
}

static int module_allowed(const char *name) {
    static const char *const allowed[] = {
        "ai_model_switch", "battery_guard", "cfgmenu", "compose", "debug_bridge",
        "false_color", "gyro_gcsv", "h265_quality", "nraw_tier", "paired_hdr",
        "photo_presets", "prores_ctrl", "r3d_ne", "raw_quality", "video_color_lut",
    };
    if (!name || !*name) return 0;
    for (uint32_t i = 0u; i < sizeof(allowed) / sizeof(allowed[0]); ++i) {
        uint32_t j = 0u;
        while (allowed[i][j] && name[j] == allowed[i][j]) ++j;
        if (allowed[i][j]) continue;
        if (!name[j] || (name[j] == '.' && name[j + 1u] == 'w' &&
                         name[j + 2u] == 'l' && name[j + 3u] == 'm' &&
                         !name[j + 4u]))
            return 1;
    }
    return 0;
}

static FxZ63ModuleWorker *worker_at(FxZ63PortState *state, uint32_t index) {
    if (!state || !state->workers) return 0;
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    return index < count ? state->workers[index] : 0;
}

static uint32_t probe_remote_toggle(void *context, uint32_t index, uint32_t enabled,
                                    FxZ63DebugToggle *output) {
    FxZ63PortState *state = context;
    FxZ63ModuleWorker *worker = worker_at(state, index);
    if (!output || !worker) return FX_Z63_DEBUG_BOUNDS;
    FxZ63DebugModule module;
    if (!fx_z63_worker_snapshot(worker, &module)) return FX_Z63_DEBUG_NOT_READY;
    if (!module_allowed(module.name)) return FX_Z63_DEBUG_DENIED;
    if (fx_z63_worker_phase(worker) != 1u) return FX_Z63_DEBUG_NOT_READY;
    if (!fx_z63_worker_set_runtime_enabled(worker, enabled))
        return FX_Z63_DEBUG_NOT_READY;
    (void)fx_z63_worker_snapshot(worker, &module);
    memset(output, 0, sizeof(*output));
    output->index = index;
    output->enabled = fx_z63_worker_runtime_enabled(worker);
    output->applied = output->enabled == enabled ? 1u : 0u;
    output->phase = module.phase;
    output->entered = module.entered;
    return output->applied ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_NOT_READY;
}

static uint32_t probe_remote_test(void *context, uint32_t index,
                                  FxZ63DebugTestRecord *output) {
    FxZ63PortState *state = context;
    FxZ63ModuleWorker *worker = worker_at(state, index);
    if (!output || !worker) return FX_Z63_DEBUG_BOUNDS;
    FxZ63DebugModule module;
    if (!fx_z63_worker_snapshot(worker, &module)) return FX_Z63_DEBUG_NOT_READY;
    memset(output, 0, sizeof(*output));
    output->index = index;
    output->phase = module.phase;
    output->entered = module.entered;
    output->runtime_enabled = fx_z63_worker_runtime_enabled(worker);
    if (!state || !state->debug.preimage_ok) output->result = FX_Z63_DEBUG_INTEGRITY;
    else if (!module_allowed(module.name)) output->result = FX_Z63_DEBUG_DENIED;
    else if (module.phase == 4u) output->result = FX_Z63_DEBUG_INTEGRITY;
    else if (module.phase != 1u || !module.entered) output->result = FX_Z63_DEBUG_NOT_READY;
    else output->result = FX_Z63_DEBUG_OK;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_probe_allowed(void *context, uint32_t offset, uint32_t bytes,
                                    uint32_t write) {
    FxZ63PortState *state = context;
    if (!state || offset >= sizeof(state->debug.probe) ||
        bytes > sizeof(state->debug.probe) - offset)
        return FX_Z63_DEBUG_DENIED;
#if defined(__aarch64__)
    const uint64_t base = (uint64_t)(uintptr_t)&state->debug.probe[offset];
    const uint64_t end = base + bytes;
    if (base < FX_Z63_DEBUG_RAM_BEGIN || end > FX_Z63_DEBUG_RAM_END || end < base)
        return FX_Z63_DEBUG_DENIED;
    for (uint64_t page = base & ~UINT64_C(4095);; page += UINT64_C(4096)) {
        if (fx_card_boot_translation((uintptr_t)page, write) & 1u)
            return FX_Z63_DEBUG_DENIED;
        if (page >= ((end - 1u) & ~UINT64_C(4095))) break;
    }
#else
    (void)write;
#endif
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_gate_get(void *context, uint32_t feature_id,
                               FxZ63DebugGateRecord *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    out->feature_id = feature_id;
    out->master_on = atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) ? 1u : 0u;
    if (feature_id == FX_Z63_DEBUG_GATE_MASTER) {
        out->armed = (uint32_t)state->fenestra_adapter.gate.armed_mask;
        out->visible = (uint32_t)state->fenestra_adapter.gate.failed_arm_mask;
        out->persisted = state->fenestra_adapter.gate.count;
        return FX_Z63_DEBUG_OK;
    }
    const z63_extension_gate_t *gate = &state->fenestra_adapter.gate;
    for (uint32_t i = 0u; i < gate->count; ++i) {
        if (gate->entries[i].desc.id_code == feature_id) {
            out->armed = gate->entries[i].armed ? 1u : 0u;
            out->visible = gate->entries[i].row_visible ? 1u : 0u;
            out->persisted = gate->booted ? 1u : 0u;
            return FX_Z63_DEBUG_OK;
        }
    }
    return FX_Z63_DEBUG_BOUNDS;
}

static uint32_t probe_gate_set(void *context, uint32_t feature_id, uint32_t enable,
                               uint32_t persist, FxZ63DebugGateRecord *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (feature_id == FX_Z63_DEBUG_GATE_MASTER) {
        if (!atomic_load_explicit(&state->fenestra_booted, memory_order_acquire))
            return FX_Z63_DEBUG_NOT_READY;
        if (persist) {
            const int rc = fx_z63_fenestra_gate_set_master(state, enable ? 1 : 0);
            if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        } else {
            state->fenestra_adapter.gate.master_on = enable ? 1 : 0;
            atomic_store_explicit(&state->fenestra_master_on, enable ? 1u : 0u, memory_order_release);
            if (!enable) disable_locked(state, "gate master turned OFF (volatile)");
        }
        return probe_gate_get(context, feature_id, out);
    }
    if (persist) {
        const int rc = fx_z63_fenestra_gate_set_feature(state, feature_id, enable ? 1 : 0);
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        return probe_gate_get(context, feature_id, out);
    }
    z63_extension_gate_t *gate = &state->fenestra_adapter.gate;
    for (uint32_t i = 0u; i < gate->count; ++i) {
        z63_extension_entry_t *entry = &gate->entries[i];
        if (entry->desc.id_code != feature_id) continue;
        if (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) return FX_Z63_DEBUG_DENIED;
        if (enable) {
            int rc = gate->port.feature_arm
                ? gate->port.feature_arm(gate->port.ctx, &entry->desc)
                : Z63_GATE_OK;
            entry->last_arm_result = rc;
            if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
            entry->armed = 1u;
            gate->armed_mask |= (UINT64_C(1) << i);
            gate->failed_arm_mask &= ~(UINT64_C(1) << i);
            if (entry->row_bound && gate->port.menu_show) {
                (void)gate->port.menu_show(gate->port.ctx, entry->row_handle, 1);
                entry->row_visible = 1u;
            }
        } else {
            int rc = gate->port.feature_rollback
                ? gate->port.feature_rollback(gate->port.ctx, &entry->desc)
                : Z63_GATE_OK;
            entry->last_rollback_result = rc;
            if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
            entry->armed = 0u;
            gate->armed_mask &= ~(UINT64_C(1) << i);
            if (entry->row_bound && gate->port.menu_show) {
                (void)gate->port.menu_show(gate->port.ctx, entry->row_handle, 0);
                entry->row_visible = 0u;
            }
        }
        memset(out, 0, sizeof(*out));
        out->feature_id = feature_id;
        out->master_on = atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) ? 1u : 0u;
        out->armed = entry->armed ? 1u : 0u;
        out->visible = entry->row_visible ? 1u : 0u;
        out->persisted = persist ? 1u : 0u;
        return FX_Z63_DEBUG_OK;
    }
    return FX_Z63_DEBUG_BOUNDS;
}

static uint32_t diag_append_str(char *buf, uint32_t cap, uint32_t pos, const char *text) {
    while (text && *text && pos + 1u < cap) buf[pos++] = *text++;
    return pos;
}

static uint32_t diag_append_u32(char *buf, uint32_t cap, uint32_t pos, uint32_t value) {
    char tmp[10];
    uint32_t n = 0u;
    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && n < sizeof(tmp));
    while (n && pos + 1u < cap) buf[pos++] = tmp[--n];
    return pos;
}

static uint32_t diag_append_hex32(char *buf, uint32_t cap, uint32_t pos, uint32_t value) {
    static const char hex[] = "0123456789ABCDEF";
    char tmp[8];
    for (uint32_t i = 0u; i < sizeof(tmp); ++i) {
        tmp[sizeof(tmp) - 1u - i] = hex[value & 15u];
        value >>= 4;
    }
    for (uint32_t i = 0u; i < sizeof(tmp) && pos + 1u < cap; ++i)
        buf[pos++] = tmp[i];
    return pos;
}

static uint32_t diag_append_u64(char *buf, uint32_t cap, uint32_t pos,
                                uint64_t value) {
    char tmp[20];
    uint32_t n = 0u;
    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && n < sizeof(tmp));
    while (n && pos + 1u < cap) buf[pos++] = tmp[--n];
    return pos;
}

static uint32_t diag_append_i32(char *buf, uint32_t cap, uint32_t pos,
                                int32_t value) {
    if (value < 0) {
        pos = diag_append_str(buf, cap, pos, "-");
        return diag_append_u32(buf, cap, pos,
                               (uint32_t)(-(value + 1)) + 1u);
    }
    return diag_append_u32(buf, cap, pos, (uint32_t)value);
}

static uint32_t diag_append_save(char *buf, uint32_t cap, uint32_t pos,
                                 const char *name, const FxZ63SaveDiag *diag) {
    pos = diag_append_str(buf, cap, pos, name);
    if (!diag) return diag_append_str(buf, cap, pos, "=none");
    pos = diag_append_str(buf, cap, pos, "=");
    pos = diag_append_u32(buf, cap, pos, diag->step);
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_hex32(buf, cap, pos, diag->rc);
    pos = diag_append_str(buf, cap, pos, ":");
    return diag_append_u32(buf, cap, pos, diag->bytes);
}

static int name_stem_eq(const char *name, const char *stem)
{
    uint32_t i = 0u;
    if (!name || !stem) return 0;
    while (stem[i] && name[i] == stem[i]) ++i;
    return !stem[i] && (!name[i] || (name[i] == '.' && name[i + 1u] == 'w' &&
                                     name[i + 2u] == 'l' && name[i + 3u] == 'm' &&
                                     !name[i + 4u]));
}

static int gyro_module_name(const char *name)
{
    return name_stem_eq(name, "gyro_gcsv") || name_stem_eq(name, "gyroside");
}

static int gyro_module_snapshot(const FxZ63PortState *state, FxZ63DebugModule *out)
{
    uint32_t count;
    if (!state || !out || !state->workers)
        return 0;
    count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63DebugModule module;
        if (fx_z63_worker_snapshot(state->workers[i], &module) &&
            gyro_module_name(module.name)) {
            *out = module;
            return 1;
        }
    }
    memset(out, 0, sizeof(*out));
    return 0;
}

static void diag_debug_module(const FxZ63PortState *state, uint32_t *loaded,
                              uint32_t *phase, uint32_t *entered) {
    if (loaded) *loaded = 0u;
    if (phase) *phase = 0u;
    if (entered) *entered = 0u;
    if (!state || !state->workers) return;
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63DebugModule module;
        if (!fx_z63_worker_snapshot(state->workers[i], &module)) continue;
        /* FxZ63DebugModule.name is a 16-byte wire field; match both legacy
         * long stem and deployed 8.3 filename. */
        if (memcmp(module.name, "debug_bridge", 12u) != 0 &&
            !name_stem_eq(module.name, "dbgbrdg")) continue;
        if (loaded) *loaded = 1u;
        if (phase) *phase = module.phase;
        if (entered) *entered = module.entered;
        return;
    }
}

static uint32_t diag_build(const FxZ63PortState *state, char *buf, uint32_t cap) {
    uint32_t debug_loaded = 0u, debug_phase = 0u, debug_entered = 0u;
    diag_debug_module(state, &debug_loaded, &debug_phase, &debug_entered);
    uint32_t pos = 0u;
    const FxZ63PhotoTools *photo = &state->photo;
    const uint32_t wide_stage =
        atomic_load_explicit(&photo->wide_stage, memory_order_relaxed);
    const uint32_t wide_failed =
        atomic_load_explicit(&photo->wide_failed_stage, memory_order_relaxed);
    FxZ63DebugModule gyro_module;
    const int gyro_module_loaded = gyro_module_snapshot(state, &gyro_module);
    const FxZ63GyroSidecar *gyro = &state->gyro;
    uint32_t log_type = FX_Z63_LOG_NLOG;
    uint32_t file_type = 0u;
    uint32_t tone_key = 0u;
    uint32_t tone = 0u;
    uint32_t va_native = 0u;
    uint32_t lut_slot = FX_Z63_LUT3D_OFF;
    uint32_t lut_kind = FX_Z63_LUT3D_KIND_CREATIVE;
    uint32_t lut_route = FX_Z63_LUT3D_ROUTE_DEFAULT;
    FxZ63VideoColorView plugin_view;
    memset(&plugin_view, 0, sizeof(plugin_view));
    const uint32_t ui_view_present =
        z63_svc_video_color_ui_view(&plugin_view) &&
        plugin_view.sequence != 0u ? 1u : 0u;
    const uint32_t ui_view_active = ui_view_present &&
        (plugin_view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE) ? 1u : 0u;
    int log_selected = 0;
    if (ui_view_present) {
        log_type = plugin_view.log_type;
        log_selected = plugin_view.log_selected ? 1 : 0;
    } else {
        log_selected = fx_z63_item51_log_type(state, &log_type);
    }
    const int file_read_ok = fx_z63_color_read_setting(FX_Z63_LOG_FILE_TYPE_KEY,
                                                       &file_type) == 1u;
    if (file_read_ok)
        tone_key = fx_z63_log_tone_key(file_type);
    const int tone_read_ok = tone_key != 0u &&
        fx_z63_color_read_setting(tone_key, &tone) == 1u;
    const uint32_t wanted_tone = file_read_ok ?
        fx_z63_log_expected_tone(file_type, log_type) : UINT32_MAX;
    const uint32_t tone_write_ok = tone_read_ok &&
        wanted_tone != UINT32_MAX && tone == wanted_tone ? 1u : 0u;
    int32_t log_detect = -1;
    z63_assets_backend_t *backend = fx_z63_assets_backend((FxZ63PortState *)state);
    if (backend)
        log_detect = (int32_t)z63_log_type_detect_io(&backend->log);
    const uint32_t va_native_ok = fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY,
                                                          &va_native) == 1u ? 1u : 0u;
    (void)fx_z63_item51_lut3d_slot(state, &lut_slot);
    (void)fx_z63_item51_lut3d_route(state, &lut_route);
    (void)fx_z63_item51_lut3d_kind(state, &lut_kind);
    const uint32_t ui_log_type = plugin_view.log_type;
    const uint32_t ui_log_selected = plugin_view.log_selected;
    const uint32_t ui_file_type = plugin_view.format_type;
    const uint32_t ui_lut_selected = plugin_view.lut_selected;
    const uint32_t ui_lut_file_idx = plugin_view.lut_file_idx;
    const uint32_t ui_lut_size = plugin_view.lut_size;
    const uint32_t ui_lut_route = plugin_view.lut_route;
    const int32_t ui_lut_error = (int32_t)plugin_view.lut_error;
    const int32_t ui_log_error = (int32_t)plugin_view.log_error;
    const uint32_t ui_curve_type = plugin_view.curve_type;
    const uint32_t ui_curve_active = plugin_view.curve_active;
    const uint32_t ui_lut_active = plugin_view.lut_active;
    const uint32_t ui_va_active = plugin_view.va_active;
    if (ui_view_present) {
        log_type = plugin_view.log_type;
        log_selected = plugin_view.log_selected ? 1 : 0;
        lut_slot = plugin_view.lut_slot;
        lut_route = plugin_view.lut_route;
        lut_kind = ((plugin_view.lut_kind_mask >> (log_type & 3u)) & 1u) ?
            FX_Z63_LUT3D_KIND_PASSTHROUGH : FX_Z63_LUT3D_KIND_CREATIVE;
    }
    pos = diag_append_str(buf, cap, pos, "FENESTRA_DIAG v1\ndiag_step=");
    pos = diag_append_u32(buf, cap, pos, debug_diag_step);
    pos = diag_append_str(buf, cap, pos, " master=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " armed_mask=");
    pos = diag_append_u32(buf, cap, pos, (uint32_t)state->fenestra_armed_mask);
    pos = diag_append_str(buf, cap, pos, " preimage=");
    pos = diag_append_u32(buf, cap, pos, state->debug.preimage_ok);
    pos = diag_append_str(buf, cap, pos, " ptp_ready=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->ptp_ready, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " ptp_enabled=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->ptp.enabled, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " ptp_route=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->ptp_route, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " fn3_state=");
    pos = diag_append_hex32(buf, cap, pos,
                            atomic_load_explicit(&state->fn3_state, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " fn3_applied=");
    pos = diag_append_u32(buf, cap, pos, state->fn3_applied);
    pos = diag_append_str(buf, cap, pos, " fn3_cfg=");
    pos = diag_append_u32(buf, cap, pos, state->fn3_cfg_enabled ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " fn3_cfg_valid_mask=");
    pos = diag_append_u32(buf, cap, pos, state->fn3_cfg_valid_mask);
    pos = diag_append_str(buf, cap, pos, " fn3_save_count=");
    pos = diag_append_u32(buf, cap, pos, state->fn3_cfg_save_count);
    pos = diag_append_str(buf, cap, pos, " fn3_save_rc=");
    pos = diag_append_hex32(buf, cap, pos, state->fn3_cfg_save_rc);
    pos = diag_append_str(buf, cap, pos, " gyro_gate_enabled=");
    pos = diag_append_u32(buf, cap, pos,
                          fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_GYRO_GCSV) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " gyro_app_ready=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->app_ready, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_route_installed=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->route_installed, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_hook_armed=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_module_loaded=");
    pos = diag_append_u32(buf, cap, pos, gyro_module_loaded ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " gyro_module_phase=");
    pos = diag_append_u32(buf, cap, pos, gyro_module_loaded ? gyro_module.phase : 0u);
    pos = diag_append_str(buf, cap, pos, " gyro_module_entered=");
    pos = diag_append_u32(buf, cap, pos, gyro_module_loaded ? gyro_module.entered : 0u);
    pos = diag_append_str(buf, cap, pos, " gyro_video_start_events=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->video_start_events, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_video_end_events=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->video_end_events, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_samples=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->samples, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_ring_capacity=");
    pos = diag_append_u32(buf, cap, pos, FX_Z63_GYRO_RING_CAP);
    pos = diag_append_str(buf, cap, pos, " gyro_dropped=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->ring.dropped, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_clips_done=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->clips_done, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_rows=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->rows, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_recording=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->recording, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_open_rc=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->open_rc, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_write_rc=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->write_rc, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_close_rc=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->close_rc, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_commit_rc=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->commit_rc, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_write_after_stop=1");
    pos = diag_append_str(buf, cap, pos, " gyro_last_error=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->last_result, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " gyro_path_captured=");
    pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&gyro->path_captured, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " debug_loaded=");
    pos = diag_append_u32(buf, cap, pos, debug_loaded);
    pos = diag_append_str(buf, cap, pos, " debug_phase=");
    pos = diag_append_u32(buf, cap, pos, debug_phase);
    pos = diag_append_str(buf, cap, pos, " debug_entered=");
    pos = diag_append_u32(buf, cap, pos, debug_entered);
    pos = diag_append_str(buf, cap, pos, " debug_attached=");
    pos = diag_append_u32(buf, cap, pos, state->debug.attached);
    pos = diag_append_str(buf, cap, pos, " debug_enabled=");
    pos = diag_append_u32(buf, cap, pos, state->debug.enabled);
    pos = diag_append_str(buf, cap, pos, " fdbg_protocol=");
    pos = diag_append_u32(buf, cap, pos, FX_Z63_DEBUG_PROTOCOL_VERSION);
    pos = diag_append_str(buf, cap, pos, " fdbg_job_sequence=");
    pos = diag_append_u32(buf, cap, pos, state->debug.trigger_sequence);
    pos = diag_append_str(buf, cap, pos, " fdbg_job_pending=");
    pos = diag_append_u32(buf, cap, pos, state->debug.trigger_pending);
    pos = diag_append_str(buf, cap, pos, " fdbg_job_completed=");
    pos = diag_append_u32(buf, cap, pos, state->debug.trigger_completed);
    pos = diag_append_str(buf, cap, pos, " fdbg_job_result=");
    pos = diag_append_u32(buf, cap, pos, state->debug.trigger_result);
    pos = diag_append_str(buf, cap, pos, " fdbg_job_ready=");
    pos = diag_append_u32(buf, cap, pos,
                          state->debug.attached && state->debug.enabled &&
                          !state->debug.trigger_pending);
    pos = diag_append_str(buf, cap, pos, " journal_status=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->journal_status,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " abnormal_flag=");
    pos = diag_append_u32(buf, cap, pos, state->startup.abnormal_flag);
    pos = diag_append_str(buf, cap, pos, " worker_count=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->worker_count,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " logs=");
    pos = diag_append_u32(buf, cap, pos, state->debug.log_count);
    /* Safe Format: enabled bit, then hit/pass/intercept/error counters and the
     * last status. A real-camera format test reads these after formatting. */
    pos = diag_append_str(buf, cap, pos, " safe_format=");
    pos = diag_append_u32(buf, cap, pos,
                          fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_SAFE_FORMAT) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->safe_format.hits, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->safe_format.passes, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->safe_format.intercepts, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->safe_format.errors, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_hex32(buf, cap, pos,
                            atomic_load_explicit(&state->safe_format.last_status, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " r3d_state=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->r3d_state, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " r3d_written=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->r3d_written, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " r3d_pending=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->r3d_pending, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " r3d_last_result=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->r3d_last_result, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nmedia_removed=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->media_removed, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " media_epoch=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->media_epoch, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " card_io_rejected=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->card_io_rejected, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " first_media_error=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->media_first_error, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " workers=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->worker_count, memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\n");
    pos = diag_append_save(buf, cap, pos, "gate_save",
                           fx_z63_fenestra_gate_save_diag ?
                           fx_z63_fenestra_gate_save_diag() : 0);
    pos = diag_append_save(buf, cap, pos, " lut_save",
                           fx_z63_lut3d_save_diag ? fx_z63_lut3d_save_diag() : 0);
    pos = diag_append_save(buf, cap, pos, " fn3_save",
                           fx_z63_fn3_save_diag ? fx_z63_fn3_save_diag() : 0);
    pos = diag_append_str(buf, cap, pos, " menu_reason=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->menu_install_reason,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " menu_subfail=0x");
    pos = diag_append_hex32(buf, cap, pos,
                            atomic_load_explicit(&state->menu_install_subfail,
                                                 memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " app_ready=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->app_ready, memory_order_acquire));
    {
        extern uint32_t fx_z63_port_app_ready_src(void) __attribute__((weak));
        pos = diag_append_str(buf, cap, pos, " ar_src=");
        pos = diag_append_u32(buf, cap, pos,
                              fx_z63_port_app_ready_src ? fx_z63_port_app_ready_src() : 0u);
    }
    {
        extern void fx_z63_startup_diag(FxZ63StartupDiag *) __attribute__((weak));
        if (fx_z63_startup_diag) {
            FxZ63StartupDiag sd;
            fx_z63_startup_diag(&sd);
            pos = diag_append_str(buf, cap, pos, " start=");
            pos = diag_append_u32(buf, cap, pos, sd.window_rc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sd.catalog_rc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sd.arm_rc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sd.start_rc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sd.entered_count);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sd.failed_count);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sd.timed_out);
        }
    }
    pos = diag_append_str(buf, cap, pos, "\n");
    pos = diag_append_str(buf, cap, pos, "photo_preimage=");
    pos = diag_append_u32(buf, cap, pos,
                          fx_z63_photo_tools_sdr_preimage_ok() ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " sdr_wired=");
    pos = diag_append_u32(buf, cap, pos,
                          fx_z63_photo_tools_sdr_wired() ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " sdr_callbacks=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_sdr_callbacks,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " sdr_result=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_sdr_result,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " tone_set_rc=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_tone_set,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " tone_readback=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_tone_readback,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " sdr_heif=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->sdr_heif,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, " sdr_route_ready=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_route_ready,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " sdr_effective_mode=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_ctx_effective,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " photo_ctx_hook=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_ctx_callbacks,
                                               memory_order_relaxed) != 0u ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " ctx_callbacks=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_ctx_callbacks,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " ctx_combo=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_ctx_combo,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " ctx_mode=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->diag_last_ctx_mode,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, "\n");
    /* RAW pre-capture state.  release/quality/compression are the ordinary
     * setting keys; hsfc=0 means the Port is holding the stock JPEG-only
     * predicate open for this mode.  pc_admit/pc_keep/pc_fill/pc_refuse are
     * monotonic counters and pc_refuse_why is the DIAG code of the last
     * refused frame (1 frame, 2 strip address, 3 format pair, 4 dimensions,
     * 5 length, 6 payload). */
    pos = diag_append_str(buf, cap, pos, "raw_pc release=");
    pos = diag_append_u32(buf, cap, pos, fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE));
    pos = diag_append_str(buf, cap, pos, " quality=");
    pos = diag_append_u32(buf, cap, pos, fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY));
    pos = diag_append_str(buf, cap, pos, " compression=");
    pos = diag_append_u32(buf, cap, pos, fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION));
    pos = diag_append_str(buf, cap, pos, " hsfc=");
    pos = diag_append_u32(buf, cap, pos, fx_z63_pc_hsfc());
    pos = diag_append_str(buf, cap, pos, " ring_used=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.used);
    pos = diag_append_str(buf, cap, pos, " ring_rejected=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.rejected);
    pos = diag_append_str(buf, cap, pos, " pc_admit=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.admitted);
    pos = diag_append_str(buf, cap, pos, " pc_keep=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.kept);
    pos = diag_append_str(buf, cap, pos, " pc_fill=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.published);
    pos = diag_append_str(buf, cap, pos, " pc_refuse=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.refused);
    pos = diag_append_str(buf, cap, pos, " pc_refuse_why=");
    pos = diag_append_u32(buf, cap, pos, state->precapture.last_refused);
    {
        extern void fx_z63_pc_diag(const FxZ63PortState *, uint32_t *, uint32_t *, uint32_t *) __attribute__((weak));
        extern void fx_z63_pc_diag_ex(uint32_t out[9]) __attribute__((weak));
        uint32_t pv = 0u, fm = 3u, mc = 0u;
        if (fx_z63_pc_diag) fx_z63_pc_diag(state, &pv, &fm, &mc);
        pos = diag_append_str(buf, cap, pos, " plan_valid=");
        pos = diag_append_u32(buf, cap, pos, pv);
        pos = diag_append_str(buf, cap, pos, " frame_mode=");
        pos = diag_append_u32(buf, cap, pos, fm);
        pos = diag_append_str(buf, cap, pos, " pc_mark_calls=");
        pos = diag_append_u32(buf, cap, pos, mc);
        if (fx_z63_pc_diag_ex) {
            uint32_t ex[9] = {0};
            fx_z63_pc_diag_ex(ex);
            pos = diag_append_str(buf, cap, pos, " admit_calls=");
            pos = diag_append_u32(buf, cap, pos, ex[0]);
            pos = diag_append_str(buf, cap, pos, " admit_why=");
            pos = diag_append_u32(buf, cap, pos, ex[1]);
            pos = diag_append_str(buf, cap, pos, " last_rqc=");
            pos = diag_append_u32(buf, cap, pos, ex[2]);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, ex[3]);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, ex[4]);
            pos = diag_append_str(buf, cap, pos, " not_jpeg=");
            pos = diag_append_u32(buf, cap, pos, ex[5]);
            pos = diag_append_str(buf, cap, pos, " no_raw=");
            pos = diag_append_u32(buf, cap, pos, ex[6]);
            pos = diag_append_str(buf, cap, pos, " clr=");
            pos = diag_append_u32(buf, cap, pos, ex[7]);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, ex[8]);
        }
        {
            extern void fx_z63_pc_strip_diag(uint32_t out[4]) __attribute__((weak));
            if (fx_z63_pc_strip_diag) {
                uint32_t st[4] = {0};
                fx_z63_pc_strip_diag(st);
                pos = diag_append_str(buf, cap, pos, " strip=");
                pos = diag_append_hex32(buf, cap, pos, st[0]);
                pos = diag_append_str(buf, cap, pos, ":");
                pos = diag_append_hex32(buf, cap, pos, st[1]);
                pos = diag_append_str(buf, cap, pos, ":");
                pos = diag_append_hex32(buf, cap, pos, st[3]);
                pos = diag_append_hex32(buf, cap, pos, st[2]);
            }
        }
    }
    pos = diag_append_str(buf, cap, pos, "\n");
    {
        const uint32_t hst = atomic_load_explicit(&state->h265.state, memory_order_acquire);
        pos = diag_append_str(buf, cap, pos, "h265_diag bound=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265.bound, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " rev=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265.revision, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " tier=");
        pos = diag_append_u32(buf, cap, pos, hst & 7u);
        pos = diag_append_str(buf, cap, pos, " active=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265_hook.active, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " num=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265_hook.scale_numerator, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " den=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265_hook.scale_denominator, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " last_src=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265.last_source_bps, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, " last_tgt=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265.last_target_bps, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, " applied=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->h265.applied, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, "\n");
    }
    {
        pos = diag_append_str(buf, cap, pos, "nraw_diag bound=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw.bound, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " phase=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw.phase, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " tier=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw.tier, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " hook_valid=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw_hook.valid, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " hook_rev=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw_hook.revision, memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, " last_bytes=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw.last_bytes, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, " last_rc=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw.last_result, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, " capped=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->nraw.capped, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, "\n");
    }
    {
        extern void z63_menu2_reg_stats(uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *) __attribute__((weak));
        extern void fx_z63_menu_cat_stats(const FxZ63PortState *, uint32_t[4], uint32_t[4]) __attribute__((weak));
        uint32_t m_ok = 0u, m_fail = 0u, m_last = 0u, m_lfail = 0u, m_use = 0u;
        uint32_t cat[4] = {0}, decl[4] = {0};
        if (z63_menu2_reg_stats) z63_menu2_reg_stats(&m_ok, &m_fail, &m_last, &m_lfail, &m_use);
        if (fx_z63_menu_cat_stats) fx_z63_menu_cat_stats(state, cat, decl);
        pos = diag_append_str(buf, cap, pos, "menu2_diag rows=");
        pos = diag_append_u32(buf, cap, pos, m_use);
        pos = diag_append_str(buf, cap, pos, " reg=");
        pos = diag_append_u32(buf, cap, pos, m_ok);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, m_fail);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, m_last);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, m_lfail);
        pos = diag_append_str(buf, cap, pos, " cat=");
        for (uint32_t ci = 0u; ci < 4u; ++ci) {
            if (ci) pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, cat[ci]);
        }
        pos = diag_append_str(buf, cap, pos, " decl=");
        for (uint32_t ci = 0u; ci < 4u; ++ci) {
            if (ci) pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, decl[ci]);
        }
        pos = diag_append_str(buf, cap, pos, " ids=");
        uint32_t listed = 0u;
        for (uint32_t si = 0u; si < Z63_MENU2_ROWS && pos + 48u < cap; ++si) {
            const FxZ63Menu2Slot *sl = &state->menu2.slots[si];
            if (!sl->in_use) continue;
            if (listed++) pos = diag_append_str(buf, cap, pos, ",");
            pos = diag_append_str(buf, cap, pos, sl->id);
            pos = diag_append_str(buf, cap, pos, "@");
            pos = diag_append_u32(buf, cap, pos, sl->place);
            pos = diag_append_str(buf, cap, pos, "=");
            pos = diag_append_u32(buf, cap, pos, sl->value);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sl->visible);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, sl->enabled);
        }
        FxZ63Menu2Rej rej[16];
        uint32_t rn = z63_menu2_rej_copy(rej, 16u);
        pos = diag_append_str(buf, cap, pos, "\nmenu2_rej n=");
        pos = diag_append_u32(buf, cap, pos, rn);
        for (uint32_t ri = 0u; ri < rn && pos + 48u < cap; ++ri) {
            pos = diag_append_str(buf, cap, pos, " ");
            pos = diag_append_str(buf, cap, pos, rej[ri].id[0] ? rej[ri].id : "-");
            pos = diag_append_str(buf, cap, pos, "@");
            pos = diag_append_u32(buf, cap, pos, rej[ri].place);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_i32(buf, cap, pos, rej[ri].rc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_str(buf, cap, pos, rej[ri].reason);
        }
        {
            extern int z63_svc_video_color_diag(FxZ63VideoColorDiag *, uint32_t *,
                                                int32_t *, uint32_t *) __attribute__((weak));
            extern uint32_t z63_svc_video_color_ui_seq(void) __attribute__((weak));
            extern void z63_svc_video_color_ui_queue_stats(uint32_t *, uint32_t *) __attribute__((weak));
            FxZ63VideoColorDiag vd;
            memset(&vd, 0, sizeof(vd));
            uint32_t dseq = 0u, afails = 0u, qh = 0u, qt = 0u;
            int32_t arc = 0;
            if (z63_svc_video_color_diag)
                (void)z63_svc_video_color_diag(&vd, &dseq, &arc, &afails);
            if (z63_svc_video_color_ui_queue_stats)
                z63_svc_video_color_ui_queue_stats(&qh, &qt);
            const FxZ63Menu2Slot *tsl = 0;
            for (uint32_t si = 0u; si < Z63_MENU2_ROWS; ++si) {
                const FxZ63Menu2Slot *sl = &state->menu2.slots[si];
                if (sl->in_use && sl->visible &&
                    sl->place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) {
                    tsl = sl;
                    break;
                }
            }
            pos = diag_append_str(buf, cap, pos, "\nvcl_diag step=");
            pos = diag_append_u32(buf, cap, pos, vd.step);
            pos = diag_append_str(buf, cap, pos, " svc=");
            pos = diag_append_str(buf, cap, pos, vd.svc[0] ? vd.svc : "-");
            pos = diag_append_str(buf, cap, pos, " err=");
            pos = diag_append_i32(buf, cap, pos, (int32_t)vd.err);
            pos = diag_append_str(buf, cap, pos, " retry=");
            pos = diag_append_u32(buf, cap, pos, vd.retry);
            pos = diag_append_str(buf, cap, pos, " menu=");
            pos = diag_append_u32(buf, cap, pos, vd.menu_state);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_i32(buf, cap, pos, (int32_t)vd.menu_err);
            pos = diag_append_str(buf, cap, pos, " fmt=");
            pos = diag_append_u32(buf, cap, pos, vd.format_type);
            pos = diag_append_str(buf, cap, pos, " ready=");
            pos = diag_append_u32(buf, cap, pos, vd.ready);
            pos = diag_append_str(buf, cap, pos, " att=");
            pos = diag_append_i32(buf, cap, pos, arc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, afails);
            pos = diag_append_str(buf, cap, pos, " seq=");
            pos = diag_append_u32(buf, cap, pos,
                                  z63_svc_video_color_ui_seq ? z63_svc_video_color_ui_seq() : 0u);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, dseq);
            pos = diag_append_str(buf, cap, pos, " loops=");
            pos = diag_append_u32(buf, cap, pos, vd.loops);
            pos = diag_append_str(buf, cap, pos, " m2=");
            pos = diag_append_u32(buf, cap, pos, vd.m2_ev);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, vd.m2_polls);
            pos = diag_append_str(buf, cap, pos, " ui=");
            pos = diag_append_u32(buf, cap, pos, vd.ui_cmd);
            pos = diag_append_str(buf, cap, pos, " lcmd=0x");
            pos = diag_append_hex32(buf, cap, pos, vd.last_cmd);
            pos = diag_append_str(buf, cap, pos, " rej=");
            pos = diag_append_u32(buf, cap, pos, vd.rej);
            pos = diag_append_str(buf, cap, pos, " fl=0x");
            pos = diag_append_hex32(buf, cap, pos, vd.flags);
            pos = diag_append_str(buf, cap, pos, " q=");
            pos = diag_append_u32(buf, cap, pos, qh);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, qt);
            pos = diag_append_str(buf, cap, pos, " ev=");
            pos = diag_append_u32(buf, cap, pos, tsl ? tsl->event_head : 0u);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, tsl ? tsl->event_count : 0u);
        }
        pos = diag_append_str(buf, cap, pos, "\n");
    }
    pos = diag_append_str(buf, cap, pos, "wide_enabled=");
    pos = diag_append_u32(buf, cap, pos,
                          (atomic_load_explicit(&photo->selected_custom,
                                                memory_order_relaxed) == FX_Z63_PHOTO_AREA_239 ||
                           atomic_load_explicit(&photo->selected_custom,
                                                memory_order_relaxed) == FX_Z63_PHOTO_AREA_6524) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_area=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->selected_custom, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " wide_routeb_preimage=");
    pos = diag_append_u32(buf, cap, pos,
                          fx_z63_photo_tools_routeb_preimage_ok() ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_imageframe_set=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_imageframe_set,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " wide_imageframe_readback=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_imageframe_readback,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " wide_geometry_record=");
    pos = diag_append_u32(buf, cap, pos,
                          (wide_stage & FX_Z63_WIDE_STAGE_GEOMETRY_RECORD) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_shot_record=");
    pos = diag_append_u32(buf, cap, pos,
                          (wide_stage & FX_Z63_WIDE_STAGE_SHOT_RECORD) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_encoder_config=");
    pos = diag_append_u32(buf, cap, pos,
                          (wide_stage & FX_Z63_WIDE_STAGE_ENCODER_CONFIG) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_liveview=");
    pos = diag_append_u32(buf, cap, pos,
                          (wide_stage & FX_Z63_WIDE_STAGE_LIVEVIEW) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_af=");
    pos = diag_append_u32(buf, cap, pos,
                          (wide_stage & FX_Z63_WIDE_STAGE_AF) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_snor_descriptor=");
    pos = diag_append_u32(buf, cap, pos,
                          (wide_stage & FX_Z63_WIDE_STAGE_SNOR_DESCRIPTOR) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, " wide_failed_stage=");
    pos = diag_append_u32(buf, cap, pos, wide_failed);
    pos = diag_append_str(buf, cap, pos, " wide_rollback=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_rollback,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " wide_roi=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_roi_x, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ",");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_roi_y, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ",");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_roi_w, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ",");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&photo->wide_roi_h, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, "\n");
    {
        int dehaze_preimage = 0, dehaze_provider = 0, dehaze_error = 0;
        uint32_t dehaze_strength = 0u;
        const char *dehaze_route = "unknown";
        if (fx_z63_dehaze_diag)
            fx_z63_dehaze_diag(&dehaze_preimage, &dehaze_provider, &dehaze_error,
                               &dehaze_strength, &dehaze_route);
        pos = diag_append_str(buf, cap, pos, "dehaze=");
        pos = diag_append_str(buf, cap, pos,
                              fx_z63_fenestra_gate_feature_enabled(
                                  state, Z63_FEATURE_DEHAZE)
                                  ? "enabled" : "disabled");
        pos = diag_append_str(buf, cap, pos, " dehaze_preimage=");
        pos = diag_append_str(buf, cap, pos,
                              dehaze_preimage > 0 ? "pass" :
                              dehaze_preimage < 0 ? "fail" : "unknown");
        pos = diag_append_str(buf, cap, pos, " dehaze_provider=");
        pos = diag_append_str(buf, cap, pos, dehaze_provider ? "ready" : "none");
        pos = diag_append_str(buf, cap, pos, " dehaze_error=");
        pos = diag_append_str(buf, cap, pos,
                              dehaze_error == 0 ? "0" :
                              dehaze_error == (int)FX_CAPABILITY ? "capability" :
                              dehaze_error == (int)FX_INTEGRITY ? "integrity" :
                              dehaze_error == (int)FX_ARGUMENT ? "argument" : "error");
        pos = diag_append_str(buf, cap, pos, " dehaze_route=");
        pos = diag_append_str(buf, cap, pos, dehaze_route ? dehaze_route : "unknown");
        pos = diag_append_str(buf, cap, pos, " dehaze_strength=");
        pos = diag_append_u32(buf, cap, pos, dehaze_strength);
        pos = diag_append_str(buf, cap, pos, "\n");
    }
    {
        uint32_t curve_type = ui_view_active && ui_curve_active ?
            ui_curve_type : (log_detect > 0 ? (uint32_t)log_detect :
                                                  (uint32_t)FX_Z63_LOG_NLOG);
        uint32_t hits = curve_type < Z63_LOG_TYPE_COUNT ?
            fx_z63_log_curve_hits(curve_type) : 0u;
        uint32_t copies = curve_type < Z63_LOG_TYPE_COUNT ?
            fx_z63_log_curve_copies(curve_type) : 0u;
        uint32_t chain_ok = log_selected &&
            (log_type == FX_Z63_LOG_NLOG ? log_detect == 0 :
                (log_detect == (int32_t)(log_type == FX_Z63_LOG_SLOG3 ? 1 : 2) &&
                 tone_write_ok && ui_curve_active && curve_type == log_type &&
                 hits > 0u && copies > 0u)) ? 1u : 0u;
        pos = diag_append_str(buf, cap, pos, "log_type=");
        pos = diag_append_u32(buf, cap, pos, log_type);
        pos = diag_append_str(buf, cap, pos, "\nlog_selected=");
        pos = diag_append_u32(buf, cap, pos, log_selected ? 1u : 0u);
        pos = diag_append_str(buf, cap, pos, "\nlog_detect=");
        pos = diag_append_i32(buf, cap, pos, log_detect);
        pos = diag_append_str(buf, cap, pos, "\nlog_chain_ok=");
        pos = diag_append_u32(buf, cap, pos, chain_ok);
    }
    pos = diag_append_str(buf, cap, pos, "\nlog_last_error=");
    pos = diag_append_i32(buf, cap, pos,
        ui_view_present ? ui_log_error : fx_z63_item51_log_last_error());
    pos = diag_append_str(buf, cap, pos, "\nfile_type=");
    pos = diag_append_u32(buf, cap, pos, file_type);
    pos = diag_append_str(buf, cap, pos, "\ntone_key=");
    pos = diag_append_hex32(buf, cap, pos, tone_key);
    pos = diag_append_str(buf, cap, pos, "\ntone=");
    pos = diag_append_u32(buf, cap, pos, tone);
    pos = diag_append_str(buf, cap, pos, "\ntone_read_ok=");
    pos = diag_append_u32(buf, cap, pos, tone_read_ok ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, "\ntone_write_ok=");
    pos = diag_append_u32(buf, cap, pos, tone_write_ok);
    {
        uint32_t probe_type = ui_view_active && ui_curve_active ?
            ui_curve_type : (log_detect > 0 ? (uint32_t)log_detect :
                                                  (uint32_t)FX_Z63_LOG_NLOG);
        uint32_t hits = probe_type < Z63_LOG_TYPE_COUNT ?
            fx_z63_log_curve_hits(probe_type) : 0u;
        uint32_t copies = probe_type < Z63_LOG_TYPE_COUNT ?
            fx_z63_log_curve_copies(probe_type) : 0u;
        uint32_t colr_len = probe_type < Z63_LOG_TYPE_COUNT ?
            fx_z63_log_colr_len_hits(probe_type) : 0u;
        uint32_t colr_writes = probe_type < Z63_LOG_TYPE_COUNT ?
            fx_z63_log_colr_payload_writes(probe_type) : 0u;
        pos = diag_append_str(buf, cap, pos, "\ncurve_type_effective=");
        pos = diag_append_u32(buf, cap, pos, probe_type);
        pos = diag_append_str(buf, cap, pos, "\ncurve_active=");
        pos = diag_append_u32(buf, cap, pos,
            ui_view_present ? ui_curve_active :
                (log_detect > 0 ? 1u : 0u));
        pos = diag_append_str(buf, cap, pos, "\ncurve_hook_hits=");
        pos = diag_append_u32(buf, cap, pos, hits);
        pos = diag_append_str(buf, cap, pos, "\ncurve_hook_copies=");
        pos = diag_append_u32(buf, cap, pos, copies);
        pos = diag_append_str(buf, cap, pos, "\ncolr_hook_len_hits=");
        pos = diag_append_u32(buf, cap, pos, colr_len);
        pos = diag_append_str(buf, cap, pos, "\ncolr_hook_payload_writes=");
        pos = diag_append_u32(buf, cap, pos, colr_writes);
        FxZ63LogPipelineDiag pipe = {0};
        fx_z63_log_pipeline_diag(&pipe);
        pos = diag_append_str(buf, cap, pos, "\nlog_gamut=");
        pos = diag_append_u32(buf, cap, pos, pipe.gamut_id);
        pos = diag_append_str(buf, cap, pos, "\nlog_gamut_applied=");
        pos = diag_append_u32(buf, cap, pos, pipe.m1_applied ? 1u : 0u);
        pos = diag_append_str(buf, cap, pos, "\nfile_color_tag=");
        pos = diag_append_u32(buf, cap, pos,
            (pipe.nctg_tag_hits || pipe.nctg_name_hits || pipe.prores_copy_hits ||
             pipe.prores_kc_hits) ? pipe.active_type : (colr_writes ? 222u : 0u));
        pos = diag_append_str(buf, cap, pos, "\nlog_pipe m1=");
        pos = diag_append_u32(buf, cap, pos, pipe.m1_hits);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, pipe.m1_applied);
        pos = diag_append_str(buf, cap, pos, " prores=");
        pos = diag_append_u32(buf, cap, pos, pipe.prores_kc_hits);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, pipe.prores_copy_hits);
        pos = diag_append_str(buf, cap, pos, " nctg=");
        pos = diag_append_u32(buf, cap, pos, pipe.nctg_tag_hits);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, pipe.nctg_name_hits);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, pipe.nctg_installed);
        pos = diag_append_str(buf, cap, pos, " lbl=");
        pos = diag_append_u32(buf, cap, pos, pipe.label_hits);
        FxZ63LogTraceEntry tr[FX_Z63_LOG_TRACE_SLOTS];
        uint32_t tn = fx_z63_log_pipeline_trace_copy(tr);
        pos = diag_append_str(buf, cap, pos, "\nlog_trace n=");
        pos = diag_append_u32(buf, cap, pos, fx_z63_log_pipeline_trace_seq());
        for (uint32_t i = 0u; i < tn; ++i) {
            pos = diag_append_str(buf, cap, pos, i == 0u ? " " : ",");
            pos = diag_append_u32(buf, cap, pos, tr[i].op);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, tr[i].type);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_i32(buf, cap, pos, tr[i].rc);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_hex32(buf, cap, pos, tr[i].detail);
        }
    }
    pos = diag_append_str(buf, cap, pos, "\nlut_selected=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? ui_lut_selected :
            atomic_load_explicit(&state->item51.lut3d_selected,
                                 memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nlut_file_idx=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? ui_lut_file_idx : fx_z63_lut3d_file_selected(state));
    pos = diag_append_str(buf, cap, pos, "\nlut_slot=");
    pos = diag_append_u32(buf, cap, pos, lut_slot);
    pos = diag_append_str(buf, cap, pos, "\nlut_active=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? ui_lut_active : (fx_z63_lut3d_active() ? 1u : 0u));
    pos = diag_append_str(buf, cap, pos, "\nlut_size=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? ui_lut_size : fx_z63_lut3d_size());
    pos = diag_append_str(buf, cap, pos, "\nlut_generation=");
    pos = diag_append_u64(buf, cap, pos, fx_z63_lut3d_generation());
    pos = diag_append_str(buf, cap, pos, "\nlut_route=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? ui_lut_route : lut_route);
    pos = diag_append_str(buf, cap, pos, "\nlut_kind=");
    pos = diag_append_u32(buf, cap, pos, lut_kind);
    pos = diag_append_str(buf, cap, pos, "\nlut_error=");
    pos = diag_append_i32(buf, cap, pos,
        ui_view_present ? ui_lut_error : (int32_t)fx_z63_lut3d_error());
    pos = diag_append_str(buf, cap, pos, "\nlut_file=");
    pos = diag_append_str(buf, cap, pos,
        ui_view_present && plugin_view.file_name[0] ? plugin_view.file_name : "-");
    {
        extern void z63_svc_view_assist_diag(uint32_t *, uint32_t *, uint32_t *,
                                             uint32_t *, uint32_t *,
                                             uint32_t *, uint32_t *) __attribute__((weak));
        extern const uint8_t *z63_svc_video_color_view_assist_record(uint32_t *, uint32_t *) __attribute__((weak));
        extern void z63_svc_video_color_va_commit_diag(uint32_t *, uint32_t *, uint32_t *, int32_t[3]) __attribute__((weak));
        uint32_t ll_cnt = 0u, ll_seq = 0u;
        uint32_t ll_log = ui_view_present && ui_log_type < FX_Z63_LOG_COUNT
            ? ui_log_type : FX_Z63_LOG_NLOG;
        (void)z63_svc_video_color_lut_list(ll_log, &ll_cnt, &ll_seq, 0);
        uint32_t vp = 0u, vr = 0u, vrej = 0u, vc = 0u, vi = 0u, vgen = 0u;
        uint32_t vctx = UINT32_MAX, vms = UINT32_MAX;
        uint32_t vcm = 0u, vncm = 0u, ven = 0u;
        int32_t vm0[3] = {0, 0, 0};
        int vrec = 0;
        if (z63_svc_view_assist_diag)
            z63_svc_view_assist_diag(&vp, &vr, &vrej, &vc, &vi, &vctx, &vms);
        if (z63_svc_video_color_view_assist_record) {
            uint32_t vb = 0u;
            vrec = z63_svc_video_color_view_assist_record(&vb, &vgen) != 0;
        }
        if (z63_svc_video_color_va_commit_diag)
            z63_svc_video_color_va_commit_diag(&vcm, &vncm, &ven, vm0);
        pos = diag_append_str(buf, cap, pos, "\nlut_list=");
        pos = diag_append_u32(buf, cap, pos, ll_cnt);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, ll_log);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, ll_seq);
        pos = diag_append_str(buf, cap, pos, " va_diag=");
        pos = diag_append_u32(buf, cap, pos, vp);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vr);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vrej);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vc);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vi);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, (uint32_t)vrec);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vgen);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vctx);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vms);
        pos = diag_append_str(buf, cap, pos, " va_c=");
        pos = diag_append_u32(buf, cap, pos, vcm);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, vncm);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, ven);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_i32(buf, cap, pos, vm0[0]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_i32(buf, cap, pos, vm0[1]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_i32(buf, cap, pos, vm0[2]);
    }
    pos = diag_append_str(buf, cap, pos, "\nlut_photo_log=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? plugin_view.lut_photo_log : 0u);
    pos = diag_append_str(buf, cap, pos, "\nui_view_present=");
    pos = diag_append_u32(buf, cap, pos, ui_view_present);
    pos = diag_append_str(buf, cap, pos, "\nui_view_active=");
    pos = diag_append_u32(buf, cap, pos, ui_view_active);
    pos = diag_append_str(buf, cap, pos, "\nui_log_type=");
    pos = diag_append_u32(buf, cap, pos, ui_log_type);
    pos = diag_append_str(buf, cap, pos, "\nui_log_selected=");
    pos = diag_append_u32(buf, cap, pos, ui_log_selected);
    pos = diag_append_str(buf, cap, pos, "\nui_file_type=");
    pos = diag_append_u32(buf, cap, pos, ui_file_type);
    pos = diag_append_str(buf, cap, pos, "\nui_log_error=");
    pos = diag_append_i32(buf, cap, pos, ui_log_error);
    pos = diag_append_str(buf, cap, pos, "\nui_lut_error=");
    pos = diag_append_i32(buf, cap, pos, ui_lut_error);
    pos = diag_append_str(buf, cap, pos, "\nui_lut_active=");
    pos = diag_append_u32(buf, cap, pos, ui_lut_active);
    pos = diag_append_str(buf, cap, pos, "\nui_va_active=");
    pos = diag_append_u32(buf, cap, pos, ui_va_active);
    pos = diag_append_str(buf, cap, pos, "\nlut_empty_folder=");
    pos = diag_append_u32(buf, cap, pos,
        ((ui_view_present ? ui_lut_error : (int32_t)fx_z63_lut3d_error()) == -7 &&
         !(ui_view_present ? ui_lut_active : (fx_z63_lut3d_active() ? 1u : 0u))) ? 1u : 0u);
    pos = diag_append_str(buf, cap, pos, "\nva_mirror=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? plugin_view.va_mode :
            atomic_load_explicit(&state->item51.view_assist,
                                 memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nva_selected=");
    pos = diag_append_u32(buf, cap, pos,
        ui_view_present ? plugin_view.va_selected :
            atomic_load_explicit(&state->item51.view_assist_selected,
                                 memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nva_native=");
    pos = diag_append_u32(buf, cap, pos, va_native);
    pos = diag_append_str(buf, cap, pos, "\nva_native_ok=");
    pos = diag_append_u32(buf, cap, pos, va_native_ok);
    /* Open Gate: the latched plan, which file type it was raised for, whether
     * the plan mode is held, the menu rate, and how many ProRes rate rows /
     * sample descriptions were rewritten. */
    pos = diag_append_str(buf, cap, pos, "\nog_latch=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->item51.opengate_latch,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nog_latch_file=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->item51.opengate_file_type,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nog_plan_mode=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->item51.opengate_plan_mode,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nog_rate=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->item51.opengate_rate,
                                               memory_order_acquire));
    pos = diag_append_str(buf, cap, pos, "\nog_prores_rows=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->item51.prores_og_row_hits,
                                               memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, "\nog_prores_samples=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->item51.prores_og_container_hits,
                                               memory_order_relaxed));
    {
        extern void fx_z63_opengate_classify_diag(uint32_t out[5]) __attribute__((weak));
        uint32_t cls[5] = {0};
        if (fx_z63_opengate_classify_diag) fx_z63_opengate_classify_diag(cls);
        pos = diag_append_str(buf, cap, pos, "\nog_cls=");
        pos = diag_append_u32(buf, cap, pos, cls[0]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, cls[1]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, cls[2]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, cls[3]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, cls[4]);
    }
    {
        extern void fx_z63_prores_menu_stats(uint32_t out[2]) __attribute__((weak));
        uint32_t picks[2] = {0};
        if (fx_z63_prores_menu_stats) fx_z63_prores_menu_stats(picks);
        pos = diag_append_str(buf, cap, pos, "\npr=");
        pos = diag_append_u32(buf, cap, pos, state->prores_grade);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, state->prores_captured);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, state->prores_saved_type);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, state->prores_saved_tone);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, state->prores_pending);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, state->prores_writer_active);
        pos = diag_append_u32(buf, cap, pos, state->prores_writer_ready);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos,
                              atomic_load_explicit(&state->prores_hook.last_result,
                                                   memory_order_acquire));
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, picks[0]);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, picks[1]);
    }
    {
        extern uint32_t fx_z63_worker_heap_reserved(void) __attribute__((weak));
        uint32_t hres = fx_z63_worker_heap_reserved ? fx_z63_worker_heap_reserved() : 0u;
        pos = diag_append_str(buf, cap, pos, "\nheap_reserved=");
        pos = diag_append_u32(buf, cap, pos, hres);
        pos = diag_append_str(buf, cap, pos, "/");
        pos = diag_append_u32(buf, cap, pos, FX_Z63_PLUGIN_HEAP_BUDGET);
        pos = diag_append_str(buf, cap, pos, "\nfont_armed=");
        pos = diag_append_u32(buf, cap, pos, state->fenestra_adapter.font_armed ? 1u : 0u);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_i32(buf, cap, pos, state->fenestra_adapter.font_last_result);
        pos = diag_append_str(buf, cap, pos, " font_active=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->font_active, memory_order_acquire));
    }
    pos = diag_append_str(buf, cap, pos, "\nassets_log_cave_read=");
    pos = diag_append_u64(buf, cap, pos, state->assets_log_cave_read);
    pos = diag_append_str(buf, cap, pos, "\nassets_log_cave_write=");
    pos = diag_append_u64(buf, cap, pos, state->assets_log_cave_write);
    pos = diag_append_str(buf, cap, pos, "\ngamut_probe=");
    z63_log_gamut_probe_t probe;
    if (backend && z63_log_gamut_probe_io(&backend->log, &probe) == 0) {
        pos = diag_append_u32(buf, cap, pos, probe.hits);
        pos = diag_append_str(buf, cap, pos, " nlog=");
        pos = diag_append_u32(buf, cap, pos, probe.nlog_flag);
        pos = diag_append_str(buf, cap, pos, " idx=");
        pos = diag_append_u32(buf, cap, pos, probe.gamut_idx);
        pos = diag_append_str(buf, cap, pos, " cct_idx=");
        pos = diag_append_u32(buf, cap, pos, probe.cct_idx);
        pos = diag_append_str(buf, cap, pos, " cct_scale=");
        pos = diag_append_u32(buf, cap, pos, probe.cct_scale);
        pos = diag_append_str(buf, cap, pos, " gain_idx=");
        pos = diag_append_u32(buf, cap, pos, probe.gain_idx);
        pos = diag_append_str(buf, cap, pos, " cfg=");
        pos = diag_append_u64(buf, cap, pos, probe.cfg_va);
        for (uint32_t r = 0u; r < Z63_LOG_GAMUT_ROWS; r++) {
            pos = diag_append_str(buf, cap, pos, "\ngamut_row");
            pos = diag_append_u32(buf, cap, pos, r);
            pos = diag_append_str(buf, cap, pos, "=");
            for (uint32_t i = 0u; i < 9u; i++) {
                if (i) pos = diag_append_str(buf, cap, pos, ",");
                pos = diag_append_i32(buf, cap, pos, probe.gamut[r][i]);
            }
            pos = diag_append_str(buf, cap, pos, " rsum=");
            for (uint32_t i = 0u; i < 3u; i++) {
                if (i) pos = diag_append_str(buf, cap, pos, ",");
                pos = diag_append_i32(buf, cap, pos, probe.gamut_rsum[r][i]);
            }
            pos = diag_append_str(buf, cap, pos, " csum=");
            for (uint32_t i = 0u; i < 3u; i++) {
                if (i) pos = diag_append_str(buf, cap, pos, ",");
                pos = diag_append_i32(buf, cap, pos, probe.gamut_csum[r][i]);
            }
        }
        pos = diag_append_str(buf, cap, pos, "\ngamut_cct=");
        for (uint32_t i = 0u; i < 9u; i++) {
            if (i) pos = diag_append_str(buf, cap, pos, ",");
            pos = diag_append_i32(buf, cap, pos, probe.cct[i]);
        }
        pos = diag_append_str(buf, cap, pos, " rsum=");
        for (uint32_t i = 0u; i < 3u; i++) {
            if (i) pos = diag_append_str(buf, cap, pos, ",");
            pos = diag_append_i32(buf, cap, pos, probe.cct_rsum[i]);
        }
        pos = diag_append_str(buf, cap, pos, " csum=");
        for (uint32_t i = 0u; i < 3u; i++) {
            if (i) pos = diag_append_str(buf, cap, pos, ",");
            pos = diag_append_i32(buf, cap, pos, probe.cct_csum[i]);
        }
        pos = diag_append_str(buf, cap, pos, "\ngamut_gain=");
        for (uint32_t i = 0u; i < Z63_LOG_GAIN_ENTRIES; i++) {
            if (i) pos = diag_append_str(buf, cap, pos, ",");
            pos = diag_append_i32(buf, cap, pos, probe.gain[i]);
        }
    } else {
        pos = diag_append_str(buf, cap, pos, "none");
    }
    pos = diag_append_str(buf, cap, pos, "\n");
    /* Log lines come last and yield to the fixed fields and the colour probe:
     * a full ring must not push the dump over the buffer (that would drop the
     * whole file at diag_step=3). */
    for (uint32_t i = 0u; i < state->debug.log_count; ++i) {
        if (pos + 96u >= cap) {
            pos = diag_append_str(buf, cap, pos, "[log truncated]\n");
            break;
        }
        const FxZ63DebugLog *entry =
            &state->debug.logs[(state->debug.log_head + i) % FX_Z63_DEBUG_LOG_SLOTS];
        pos = diag_append_str(buf, cap, pos, "[");
        pos = diag_append_u32(buf, cap, pos, entry->sequence);
        pos = diag_append_str(buf, cap, pos, "] ");
        pos = diag_append_str(buf, cap, pos, entry->text);
        pos = diag_append_str(buf, cap, pos, "\n");
    }
    if (pos < cap) buf[pos] = 0;
    return pos;
}

static uint32_t diag_store_failed(FxZ63PortState *state, uint32_t step)
{
    /* One log line per new failure so the ring is not flooded by retries. */
    if (debug_diag_step != step) {
        static const char *const k_names[] = {
            "", "not_mounted", "no_rename", "build_overflow", "open", "write",
            "readback", "remove_old", "rename"
        };
        char line[32];
        uint32_t n = 0u;
        for (const char *p = "DIAG.TXT store "; *p && n < sizeof(line) - 1u; ++p)
            line[n++] = *p;
        const char *name = step < 9u ? k_names[step] : "?";
        for (; *name && n < sizeof(line) - 1u; ++name) line[n++] = *name;
        line[n] = 0;
        if (state) fx_z63_debug_log(&state->debug, FX_Z63_LOG_WARNING, now_ms(), line);
    }
    debug_diag_step = step;
    return FX_Z63_DEBUG_NOT_READY;
}

/* One-shot read-only dump of stock C2.01 229-point N-Log RAM tables after
 * APP_READY (never before APP_READY, never writes firmware RAM). */
uint32_t fx_z63_dump_nlog_table_once(FxZ63PortState *state)
{
    static uint32_t s_done;
    if (s_done || !state || fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return FX_Z63_DEBUG_NOT_READY;
    if (!atomic_load_explicit(&state->app_ready, memory_order_acquire))
        return FX_Z63_DEBUG_NOT_READY;
#if defined(__aarch64__)
    const uint64_t row0 = Z63_VA_LOG3G10_NLOG_ROW0;
    const uint64_t row1 = Z63_VA_LOG3G10_NLG_ROW1;
    if (!fx_card_boot_translation((uintptr_t)row0, 0u) ||
        !fx_card_boot_translation((uintptr_t)(row0 + 1373u), 0u) ||
        !fx_card_boot_translation((uintptr_t)row1, 0u) ||
        !fx_card_boot_translation((uintptr_t)(row1 + 457u), 0u)) {
        return FX_Z63_DEBUG_NOT_READY;
    }
    static uint8_t blob[8u + 1374u + 458u];
    memcpy(blob, "NLTB0001", 8u);
    memcpy(blob + 8u, (const void *)(uintptr_t)row0, 1374u);
    memcpy(blob + 8u + 1374u, (const void *)(uintptr_t)row1, 458u);
    const char *path = FX_Z63_CONFIG_DIR "\\NLOGTBL.BIN";
    (void)fx_z63_journal_native_remove(path);
    int32_t fd = fx_z63_journal_native_open(path, DEBUG_DIAG_OPEN_CREATE, 0u);
    if (fd < 0) return FX_Z63_DEBUG_NOT_READY;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, blob, (uint32_t)sizeof(blob), &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    if (rc != 0u || written != (uint32_t)sizeof(blob) || closed != 0u)
        return FX_Z63_DEBUG_NOT_READY;
    s_done = 1u;
    return FX_OK;
#else
    s_done = 1u;
    return FX_OK;
#endif
}

uint32_t fx_z63_diag_dump_now(FxZ63PortState *state)
{
    if (!state || fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return diag_store_failed(state, 1u);
    /* Static buffer avoids 4 KB+ stack pressure and keeps headroom for
     * menu2_diag + vcl_diag + the debug log ring on 23-plugin cards. */
    static char text[6144];
    const uint32_t len = diag_build(state, text, sizeof(text));
    if (len == 0u || len + 1u >= sizeof(text)) return diag_store_failed(state, 3u);
    /* Create and verify a fresh file before replacing the live diagnostic. */
    (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
    int32_t fd = fx_z63_journal_native_open(DEBUG_DIAG_TEMP_PATH, DEBUG_DIAG_OPEN_CREATE, 0u);
    if (fd < 0) return diag_store_failed(state, 4u);
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, len, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    if (rc != 0u || written != len || closed != 0u) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        return diag_store_failed(state, 5u);
    }
    fd = fx_card_boot_open(0, DEBUG_DIAG_TEMP_PATH, FX_TEXT_READ);
    if (fd < 0) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        return diag_store_failed(state, 6u);
    }
    char verify[64];
    uint32_t checked = 0u;
    int exact = 1;
    for (;;) {
        uint32_t got = 0u;
        rc = fx_card_boot_read_native(0, fd, verify, (uint32_t)sizeof(verify), &got);
        if (rc != 0u) { exact = 0; break; }
        if (got == 0u) break;
        if (got > sizeof(verify) || got > len - checked ||
            memcmp(verify, text + checked, got) != 0) {
            exact = 0;
            break;
        }
        checked += got;
    }
    closed = fx_card_boot_close(0, fd);
    if (rc != 0u || closed != 0u || !exact || checked != len) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        return diag_store_failed(state, 6u);
    }
    int old_exists = 0;
    fd = fx_card_boot_open(0, DEBUG_DIAG_PATH, FX_TEXT_READ);
    if (fd >= 0) {
        (void)fx_card_boot_close(0, fd);
        old_exists = 1;
    }
    if (old_exists && fx_z63_journal_native_remove(DEBUG_DIAG_PATH) != 0u) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        return diag_store_failed(state, 7u);
    }
    rc = fx_z63_pixel_card_rename(DEBUG_DIAG_TEMP_PATH, DEBUG_DIAG_PATH);
    if (rc != 0u) {
        if (fx_z63_pixel_card_rename(DEBUG_DIAG_TEMP_PATH, DEBUG_DIAG_PATH) != 0u)
            return diag_store_failed(state, 8u);
    }
    debug_diag_len = len;
    debug_diag_crc = fx_z63_debug_crc32_final(
        fx_z63_debug_crc32_update(UINT32_C(0xffffffff),
                                  (const uint8_t *)text, len));
    debug_diag_step = 0u;
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_diag_last_step(void)
{
    return debug_diag_step;
}

static uint32_t read_path_chunk(const char *path, uint64_t offset, uint32_t length,
                                uint8_t *out, uint32_t *actual, uint64_t *total_bytes,
                                uint32_t *crc_out, uint8_t sha_out[32]) {
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return FX_Z63_DEBUG_NOT_READY;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return FX_Z63_DEBUG_NOT_READY;
    uint8_t scratch[FX_Z63_DEBUG_FS_CHUNK];
    uint64_t pos = 0u;
    uint32_t copied = 0u;
    uint32_t crc = UINT32_C(0xffffffff);
    FxSha256 sha;
    if (sha_out) fx_sha256_init(&sha);
    for (;;) {
        uint32_t got = 0u;
        uint32_t rc = fx_card_boot_read_native(0, fd, scratch, sizeof(scratch), &got);
        if (rc != 0u || got == 0u) break;
        if (crc_out) crc = fx_z63_debug_crc32_update(crc, scratch, got);
        if (sha_out) (void)fx_sha256_update(&sha, scratch, got);
        if (out && copied < length && pos + got > offset) {
            uint64_t start = offset > pos ? offset - pos : 0u;
            uint32_t avail = got - (uint32_t)start;
            uint32_t take = length - copied;
            if (take > avail) take = avail;
            memcpy(out + copied, scratch + start, take);
            copied += take;
        }
        pos += got;
    }
    (void)fx_card_boot_close(0, fd);
    if (actual) *actual = copied;
    if (total_bytes) *total_bytes = pos;
    if (crc_out) *crc_out = fx_z63_debug_crc32_final(crc);
    if (sha_out) fx_sha256_final(&sha, sha_out);
    return FX_Z63_DEBUG_OK;
}

static int native_cards_path(const char *rel, char *out, uint32_t cap) {
    if (!out || cap < sizeof(DEBUG_CARD_PREFIX)) return 0;
    static const char prefix[] = DEBUG_CARD_PREFIX;
    const uint32_t pfx = (uint32_t)(sizeof(prefix) - 1u);
    uint32_t n = 0u;
    if (rel) while (rel[n]) ++n;
    if (pfx + n + 1u > cap) return 0;
    memcpy(out, prefix, pfx);
    for (uint32_t i = 0u; i < n; ++i) {
        const char ch = rel[i];
        if (ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' ||
            ch == '>' || ch == '|' || (unsigned char)ch <= 0x20u ||
            (unsigned char)ch >= 0x7fu)
            return 0;
        out[pfx + i] = ch == '/' ? '\\' : ch;
    }
    out[pfx + n] = 0;
    return 1;
}

static uint32_t read_u32_le_(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static uint64_t read_u64_le(const uint8_t *p) {
    return (uint64_t)read_u32_le_(p) | (uint64_t)read_u32_le_(p + 4) << 32;
}

static int native_dirent_name(const uint8_t *raw, char *name, uint32_t cap) {
    if (!raw || !name || cap < 2u) return 0;
    if (raw[14] || raw[15]) {
        for (uint32_t i = 0u; i + 1u < cap; ++i) {
            const uint32_t ch = (uint32_t)raw[14u + 2u * i] |
                                (uint32_t)raw[15u + 2u * i] << 8;
            if (!ch) { name[i] = 0; return i != 0u; }
            if (ch <= 0x20u || ch >= 0x7fu) return 0;
            name[i] = (char)ch;
        }
        return 0;
    }
    uint32_t n = 0u;
    for (; n < 12u && n + 1u < cap && raw[n]; ++n) {
        if (raw[n] <= 0x20u || raw[n] >= 0x7fu) return 0;
        name[n] = (char)raw[n];
    }
    while (n && name[n - 1u] == ' ') --n;
    name[n] = 0;
    return n != 0u;
}

static int native_stat(void *ctx, const char *rel, uint64_t *size) {
    (void)ctx;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return 1;
    uint64_t total = 0u;
    if (fx_z63_card_seek64) {
        if (!fx_z63_card_seek64(fd, 0, 2u, &total)) {
            (void)fx_card_boot_close(0, fd);
            return -1;
        }
    } else {
        uint8_t scratch[FX_Z63_DEBUG_FS_CHUNK];
        for (;;) {
            uint32_t got = 0u;
            if (fx_card_boot_read_native(0, fd, scratch, sizeof(scratch), &got) != 0u)
                break;
            if (!got) break;
            total += got;
        }
    }
    (void)fx_card_boot_close(0, fd);
    if (size) *size = total;
    return 0;
}

static int native_read_at(void *ctx, const char *rel, uint64_t offset, uint8_t *out,
                          uint32_t length, uint32_t *actual, uint64_t *total) {
    (void)ctx;
    if (!actual || !total) return -1;
    *actual = 0u;
    *total = 0u;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return 1;
    uint64_t size = 0u;
    uint32_t copied = 0u;
    int result = 0;
    if (fx_z63_card_seek64) {
        if (!fx_z63_card_seek64(fd, 0, 2u, &size)) { result = -1; }
        else if (length && offset < size) {
            uint64_t pos = 0u;
            if (offset > (uint64_t)INT64_MAX ||
                !fx_z63_card_seek64(fd, (int64_t)offset, 0u, &pos)) {
                result = -1;
            } else {
                while (copied < length) {
                    uint32_t got = 0u;
                    const uint32_t want = length - copied;
                    const uint32_t rc = fx_card_boot_read_native(
                        0, fd, out + copied, want, &got);
                    if (rc != 0u) { result = -1; break; }
                    if (!got || got > want) break;
                    copied += got;
                }
            }
        }
    } else {
        uint8_t scratch[FX_Z63_DEBUG_FS_CHUNK];
        uint64_t pos = 0u;
        for (;;) {
            uint32_t got = 0u;
            if (fx_card_boot_read_native(0, fd, scratch, sizeof(scratch), &got) != 0u) {
                result = -1;
                break;
            }
            if (!got) break;
            if (out && copied < length && pos + got > offset) {
                const uint64_t start = offset > pos ? offset - pos : 0u;
                const uint32_t avail = got - (uint32_t)start;
                uint32_t take = length - copied;
                if (take > avail) take = avail;
                memcpy(out + copied, scratch + start, take);
                copied += take;
            }
            pos += got;
        }
        size = pos;
    }
    (void)fx_card_boot_close(0, fd);
    if (result == 0) {
        *actual = copied;
        *total = size;
    }
    return result;
}

static int native_write_begin(void *ctx, const char *rel, uint64_t total) {
    (void)ctx;
    (void)total;
    native_list_cache_invalidate();
    if (debug_fs_write_fd >= 0) return 1;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return 1;
    /* Fresh 0x302 create: 0x301 over an existing entry can persist only in
     * the file-service cache on C2.01. Remove a stale temp from an aborted
     * transfer first, then create and commit on close. */
    (void)fx_z63_journal_native_remove(path);
    const int32_t fd = fx_z63_journal_native_open(path, DEBUG_FS_OPEN_CREATE, 0u);
    if (fd < 0) return 1;
    debug_fs_write_fd = fd;
    return 0;
}

static int native_write_chunk(void *ctx, const uint8_t *data, uint32_t length) {
    (void)ctx;
    if (debug_fs_write_fd < 0) return 1;
    uint32_t done = 0u;
    const uint32_t rc = fx_z63_journal_native_write(
        debug_fs_write_fd, data, length, &done, 0);
    return (rc == 0u && done == length) ? 0 : 2;
}

static int native_write_finish(void *ctx, const char *rel) {
    (void)ctx;
    (void)rel;
    native_list_cache_invalidate();
    if (debug_fs_write_fd < 0) return 1;
    const uint32_t closed = fx_card_boot_close(0, debug_fs_write_fd);
    debug_fs_write_fd = -1;
    return closed == 0u ? 0 : 1;
}

static int native_abort_write(void *ctx, const char *rel) {
    (void)ctx;
    native_list_cache_invalidate();
    if (debug_fs_write_fd >= 0) {
        (void)fx_card_boot_close(0, debug_fs_write_fd);
        debug_fs_write_fd = -1;
    }
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (native_cards_path(rel, path, sizeof(path)))
        (void)fx_z63_journal_native_remove(path);
    return 0;
}

static int native_rename_path(void *ctx, const char *from, const char *to) {
    (void)ctx;
    native_list_cache_invalidate();
    char src[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    char dst[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(from, src, sizeof(src)) ||
        !native_cards_path(to, dst, sizeof(dst)))
        return -1;
    return fx_z63_pixel_card_rename(src, dst) == 0u ? 0 : -1;
}

static int native_remove_path(void *ctx, const char *rel) {
    (void)ctx;
    native_list_cache_invalidate();
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    return fx_z63_journal_native_remove(path) == 0u ? 0 : -1;
}

static int native_ensure_dir(void *ctx, const char *rel) {
    (void)ctx;
    native_list_cache_invalidate();
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    if (fx_z63_directory_open && fx_z63_directory_close) {
        int32_t directory = -1;
        if (fx_z63_directory_open(path, &directory) == 0u && directory >= 0) {
            (void)fx_z63_directory_close(directory);
            return 0;
        }
    }
    if (fx_z63_card_mkdir) (void)fx_z63_card_mkdir(path);
    if (fx_z63_directory_open && fx_z63_directory_close) {
        int32_t directory = -1;
        if (fx_z63_directory_open(path, &directory) == 0u && directory >= 0) {
            (void)fx_z63_directory_close(directory);
            return 0;
        }
    }
    return -1;
}

enum { NATIVE_LIST_CACHE_CAP = 128u, NATIVE_LIST_BUDGET_MS = 2000u };
typedef struct {
    char name[64];
    uint64_t size;
    uint32_t is_dir;
} NativeListEntry;
static struct {
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    NativeListEntry entries[NATIVE_LIST_CACHE_CAP];
    uint32_t count;
    uint32_t valid;
} native_list_cache;

static void native_list_cache_invalidate(void) {
    native_list_cache.valid = 0u;
    native_list_cache.count = 0u;
}

static int native_list_dir(void *ctx, const char *dir, uint32_t index,
                           char *name, uint32_t name_capacity, uint64_t *size,
                           uint32_t *is_dir) {
    (void)ctx;
    if (!fx_z63_directory_open || !fx_z63_directory_next || !fx_z63_directory_close)
        return -1;
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        native_list_cache_invalidate();
        return -1;
    }
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(dir && dir[0] ? dir : "", path, sizeof(path))) return -1;
    if (!name || !name_capacity) return -1;
    if (!native_list_cache.valid || native_list_cache.path[0] == 0 ||
        text_len(native_list_cache.path) != text_len(path) ||
        memcmp(native_list_cache.path, path, text_len(path) + 1u) != 0) {
        native_list_cache_invalidate();
        int32_t directory = -1;
        const uint32_t opened = fx_z63_directory_open(path, &directory);
        if (opened != 0u || directory < 0) return 1;
        uint8_t raw[0x220] __attribute__((aligned(8)));
        const uint32_t started = now_ms();
        int result = 0;
        for (;;) {
            if ((uint32_t)(now_ms() - started) > NATIVE_LIST_BUDGET_MS) {
                result = -1;
                break;
            }
            memset(raw, 0, sizeof(raw));
            const uint32_t status = fx_z63_directory_next(directory, raw);
            if (status == UINT32_C(0x80000030)) break;
            if (status != 0u) { result = -1; break; }
            const uint8_t attr = raw[0x20e];
            if (attr & 0x08u) continue;
            char entry[64];
            if (!native_dirent_name(raw, entry, sizeof(entry))) continue;
            if ((entry[0] == '.' && entry[1] == 0) ||
                (entry[0] == '.' && entry[1] == '.' && entry[2] == 0))
                continue;
            if (native_list_cache.count >= NATIVE_LIST_CACHE_CAP) {
                result = -1;
                break;
            }
            NativeListEntry *slot = &native_list_cache.entries[native_list_cache.count++];
            memset(slot, 0, sizeof(*slot));
            const uint32_t len = text_len(entry);
            if (len >= sizeof(slot->name)) { result = -1; break; }
            memcpy(slot->name, entry, len + 1u);
            slot->size = read_u64_le(raw + 0x218);
            slot->is_dir = (attr & 0x10u) ? 1u : 0u;
        }
        (void)fx_z63_directory_close(directory);
        if (result != 0) {
            native_list_cache_invalidate();
            return result;
        }
        const uint32_t plen = text_len(path);
        if (plen >= sizeof(native_list_cache.path)) {
            native_list_cache_invalidate();
            return -1;
        }
        memcpy(native_list_cache.path, path, plen + 1u);
        native_list_cache.valid = 1u;
    }
    if (index >= native_list_cache.count) return 1;
    const NativeListEntry *entry = &native_list_cache.entries[index];
    const uint32_t len = text_len(entry->name);
    if (len + 1u > name_capacity) return -1;
    memcpy(name, entry->name, len + 1u);
    if (size) *size = entry->size;
    if (is_dir) *is_dir = entry->is_dir;
    return 0;
}

static int native_audit_append(void *ctx, const char *line, uint32_t length) {
    (void)ctx;
    if (!line || !length || length > 256u) return -1;
    const uint32_t cap = (uint32_t)sizeof(debug_fs_audit_buf);
    uint32_t have = 0u;
    const char audit_path[] = DEBUG_CARD_PREFIX "AUDIT.LOG";
    int32_t fd = fx_card_boot_open(0, audit_path, FX_TEXT_READ);
    if (fd >= 0) {
        while (have < cap) {
            uint32_t got = 0u;
            if (fx_card_boot_read_native(0, fd, debug_fs_audit_buf + have,
                                         cap - have, &got) != 0u || !got)
                break;
            have += got;
        }
        (void)fx_card_boot_close(0, fd);
    }
    if (have + length > cap) {
        uint32_t drop = have + length - cap;
        while (drop < have && debug_fs_audit_buf[drop] != '\n') ++drop;
        if (drop < have) ++drop;
        const uint32_t keep = have - drop;
        memmove(debug_fs_audit_buf, debug_fs_audit_buf + drop, keep);
        have = keep;
    }
    memcpy(debug_fs_audit_buf + have, line, length);
    have += length;
    fd = fx_z63_journal_native_open(audit_path, DEBUG_FS_OPEN_WRITE, FX_Z63_WRITE_ATTR);
    if (fd < 0) return -1;
    uint32_t written = 0u;
    const uint32_t rc = fx_z63_journal_native_write(
        fd, debug_fs_audit_buf, have, &written, 0);
    (void)fx_card_boot_close(0, fd);
    return (rc == 0u && written == have) ? 0 : -1;
}

static uint32_t native_now_ms(void *ctx) {
    (void)ctx;
    return now_ms();
}

static uint32_t native_mutation_gate(void *ctx) {
    FxZ63PortState *state = (FxZ63PortState *)ctx;
    if (!state || fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return FX_Z63_DEBUG_NOT_READY;
    if (fx_z63_item51_record_busy()) return FX_Z63_DEBUG_BUSY;
    if (fx_z63_card_write_power_ok && !fx_z63_card_write_power_ok())
        return FX_Z63_DEBUG_LOW_POWER;
    return FX_Z63_DEBUG_OK;
}

static uint32_t native_scan_total(const char *dir, uint32_t depth,
                                  uint64_t *sum, uint32_t *seen_entries) {
    const uint32_t started = now_ms();
    for (uint32_t index = 0u; ; ++index) {
        if ((uint32_t)(now_ms() - started) > NATIVE_LIST_BUDGET_MS)
            return FX_Z63_DEBUG_BUSY;
        char name[64];
        uint64_t size = 0u;
        uint32_t is_dir = 0u;
        const int rc = native_list_dir(0, dir, index, name, sizeof(name), &size, &is_dir);
        if (rc == 1) return FX_Z63_DEBUG_OK;
        if (rc < 0) return FX_Z63_DEBUG_NOT_READY;
        if (++*seen_entries > 512u) return FX_Z63_DEBUG_BOUNDS;
        if (is_dir) {
            if (depth >= 2u) continue;
            char child[FX_Z63_DEBUG_FS_PATH_MAX];
            uint32_t dlen = 0u;
            while (dir && dir[dlen]) ++dlen;
            uint32_t nlen = 0u;
            while (name[nlen]) ++nlen;
            if (dlen + 1u + nlen >= sizeof(child)) return FX_Z63_DEBUG_BOUNDS;
            if (dlen) {
                memcpy(child, dir, dlen);
                child[dlen] = '/';
                memcpy(child + dlen + 1u, name, nlen + 1u);
            } else {
                memcpy(child, name, nlen + 1u);
            }
            const uint32_t rc2 = native_scan_total(child, depth + 1u, sum, seen_entries);
            if (rc2 != FX_Z63_DEBUG_OK) return rc2;
        } else {
            if (size > FX_Z63_DEBUG_FS_MAX_TOTAL_BYTES ||
                *sum > FX_Z63_DEBUG_FS_MAX_TOTAL_BYTES - size)
                return FX_Z63_DEBUG_NO_SPACE;
            *sum += size;
        }
    }
}

static uint64_t native_total_bytes(void *ctx) {
    (void)ctx;
    uint64_t sum = 0u;
    uint32_t seen = 0u;
    if (native_scan_total("", 0u, &sum, &seen) != FX_Z63_DEBUG_OK)
        return UINT64_MAX; /* unknown/oversized fails closed as no space */
    return sum;
}

static FxZ63CardFsIo debug_cardfs_io(FxZ63PortState *state) {
    FxZ63CardFsIo io;
    io.ctx = state;
    io.stat = native_stat;
    io.read_at = native_read_at;
    io.write_begin = native_write_begin;
    io.write_chunk = native_write_chunk;
    io.write_finish = native_write_finish;
    io.abort_write = native_abort_write;
    io.rename_path = native_rename_path;
    io.remove_path = native_remove_path;
    io.ensure_dir = native_ensure_dir;
    io.list_dir = native_list_dir;
    io.audit_append = native_audit_append;
    io.now_ms = native_now_ms;
    io.mutation_gate = native_mutation_gate;
    io.total_bytes = native_total_bytes;
    return io;
}

static void debug_fs_abort_locked(FxZ63PortState *state) {
    if (!state || !state->debug.card_fs.active) return;
    FxZ63CardFsIo io = debug_cardfs_io(state);
    (void)fx_z63_cardfs_write_abort(&state->debug.card_fs, &io);
}

#ifdef FX_Z63_QEMU_CARD_FS_TEST
static char qtest_result[2048];
static uint32_t qtest_result_len;

static void qt_add(const char *text) {
    while (text && *text && qtest_result_len + 1u < sizeof(qtest_result))
        qtest_result[qtest_result_len++] = *text++;
    qtest_result[qtest_result_len] = 0;
}

static void qt_add_u32(uint32_t value) {
    char digits[10];
    uint32_t n = 0u;
    do { digits[n++] = (char)('0' + (value % 10u)); value /= 10u; } while (value && n < 10u);
    while (n && qtest_result_len + 1u < sizeof(qtest_result))
        qtest_result[qtest_result_len++] = digits[--n];
    qtest_result[qtest_result_len] = 0;
}

static void qt_add_hex(const uint8_t *bytes, uint32_t count) {
    static const char hex[] = "0123456789abcdef";
    for (uint32_t i = 0u; i < count && qtest_result_len + 3u < sizeof(qtest_result); ++i) {
        qtest_result[qtest_result_len++] = hex[(bytes[i] >> 4) & 0xfu];
        qtest_result[qtest_result_len++] = hex[bytes[i] & 0xfu];
    }
    qtest_result[qtest_result_len] = 0;
}

static uint32_t qt_write(FxZ63CardFsIo *io, FxZ63CardFs *fs, const char *rel,
                         const uint8_t *data, uint32_t length, FxZ63DebugFsStat *out) {
    const uint32_t crc = fx_z63_debug_crc32_final(
        fx_z63_debug_crc32_update(UINT32_C(0xffffffff), data, length));
    FxSha256 sha;
    uint8_t digest[32];
    fx_sha256_init(&sha);
    (void)fx_sha256_update(&sha, data, length);
    fx_sha256_final(&sha, digest);
    uint32_t rc = fx_z63_cardfs_write_begin(fs, io, rel, length);
    if (rc != FX_Z63_DEBUG_OK) return rc;
    rc = fx_z63_cardfs_write_chunk(fs, io, data, length);
    if (rc != FX_Z63_DEBUG_OK) return rc;
    return fx_z63_cardfs_write_commit(fs, io, crc,
        FX_Z63_DEBUG_FS_CHECK_CRC32 | FX_Z63_DEBUG_FS_CHECK_SHA256, digest, out);
}

static int qt_bytes_equal(const FxZ63CardFsIo *io, const char *rel,
                          const uint8_t *expected, uint32_t length) {
    uint8_t buf[64];
    uint32_t actual = 0u;
    uint64_t total = 0u;
    if (fx_z63_cardfs_read_chunk(io, rel, 0u, length, buf, &actual, &total)
        != FX_Z63_DEBUG_OK)
        return 0;
    return actual == length && total == length && memcmp(buf, expected, length) == 0;
}

static uint32_t qt_gate(void *ctx) {
    FxZ63PortState *state = (FxZ63PortState *)ctx;
    if (state && atomic_load_explicit(&state->record.phase, memory_order_acquire) !=
                     FX_Z63_RECORD_IDLE)
        return FX_Z63_DEBUG_BUSY;
    return FX_Z63_DEBUG_OK;
}

static uint32_t qt_read_dcim(FxZ63CardFsIo *io, char *out_hash, uint32_t cap,
                             uint32_t *count_out, uint32_t *bytes_out) {
    (void)io;
    if (!fx_z63_directory_open || !fx_z63_directory_next || !fx_z63_directory_close)
        return FX_Z63_DEBUG_UNSUPPORTED;
    const char dir_path[] = "A:\\DCIM\\100NCZ63";
    int32_t directory = -1;
    if (fx_z63_directory_open(dir_path, &directory) != 0u || directory < 0)
        return FX_Z63_DEBUG_NOT_READY;
    uint8_t raw[0x220] __attribute__((aligned(8)));
    uint32_t files = 0u;
    uint32_t total_bytes = 0u;
    uint32_t rc = FX_Z63_DEBUG_OK;
    for (;;) {
        memset(raw, 0, sizeof(raw));
        const uint32_t status = fx_z63_directory_next(directory, raw);
        if (status == UINT32_C(0x80000030)) break;
        if (status != 0u) { rc = FX_Z63_DEBUG_NOT_READY; break; }
        if (raw[0x20e] & 0x10u) continue;
        char name[48];
        if (!native_dirent_name(raw, name, sizeof(name))) continue;
        char path[96];
        uint32_t pos = 0u;
        while (dir_path[pos]) { path[pos] = dir_path[pos]; ++pos; }
        path[pos++] = '\\';
        uint32_t ni = 0u;
        while (name[ni] && pos + 1u < sizeof(path)) path[pos++] = name[ni++];
        path[pos] = 0;
        const int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
        if (fd < 0) { rc = FX_Z63_DEBUG_NOT_READY; break; }
        FxSha256 sha;
        fx_sha256_init(&sha);
        uint32_t size = 0u;
        for (;;) {
            uint8_t chunk[FX_Z63_DEBUG_FS_CHUNK];
            uint32_t got = 0u;
            if (fx_card_boot_read_native(0, fd, chunk, sizeof(chunk), &got) != 0u) {
                rc = FX_Z63_DEBUG_NOT_READY;
                break;
            }
            if (!got) break;
            (void)fx_sha256_update(&sha, chunk, got);
            size += got;
            if (size > FX_Z63_DEBUG_FS_MAX_FILE_BYTES) {
                rc = FX_Z63_DEBUG_BOUNDS;
                break;
            }
        }
        (void)fx_card_boot_close(0, fd);
        if (rc != FX_Z63_DEBUG_OK) break;
        uint8_t digest[32];
        fx_sha256_final(&sha, digest);
        qt_add("DCIM_FILE ");
        qt_add(name);
        qt_add(" ");
        qt_add_u32(size);
        qt_add(" ");
        qt_add_hex(digest, 32u);
        qt_add("\n");
        ++files;
        total_bytes += size;
        if (files > 16u) { rc = FX_Z63_DEBUG_BOUNDS; break; }
    }
    (void)fx_z63_directory_close(directory);
    if (out_hash && cap) out_hash[0] = 0;
    if (count_out) *count_out = files;
    if (bytes_out) *bytes_out = total_bytes;
    return rc;
}

static void fx_z63_qemu_card_fs_test(FxZ63PortState *state) {
    if (!state) return;
    FxZ63CardFsIo io = debug_cardfs_io(state);
    io.mutation_gate = qt_gate;
    if (native_stat(0, "ZQ_RESULT.TXT", 0) == 0) return;
    qtest_result_len = 0u;
    qtest_result[0] = 0;
    qt_add("QEMU_CARD_FS_TEST v1\n");
    uint32_t error = 0u;
    FxZ63CardFs fs;
    fx_z63_cardfs_reset(&fs);

    /* Read every FENESTRA file through the same cardfs path as FDBG. */
    char dirs[8][16];
    uint32_t dir_count = 1u;
    memset(dirs, 0, sizeof(dirs));
    uint32_t files_read = 0u;
    uint32_t list_total = 0u;
    for (uint32_t d = 0u; d < dir_count && !error; ++d) {
        uint32_t cursor = 0u;
        for (;;) {
            FxZ63DebugFsListEntry entries[FX_Z63_DEBUG_FS_LIST_PAGE];
            uint32_t count = 0u, total = 0u;
            const uint32_t rc = fx_z63_cardfs_list(
                &io, dirs[d], cursor, FX_Z63_DEBUG_FS_LIST_PAGE, entries, &count, &total);
            if (rc != FX_Z63_DEBUG_OK) { error = 0x101u; break; }
            if (cursor == 0u) list_total += total;
            for (uint32_t i = 0u; i < count; ++i) {
                if (entries[i].flags & 1u) {
                    if (dir_count < (uint32_t)(sizeof(dirs) / sizeof(dirs[0]))) {
                        uint32_t k = 0u;
                        while (entries[i].name[k] && k + 1u < sizeof(dirs[0])) {
                            dirs[dir_count][k] = entries[i].name[k];
                            ++k;
                        }
                        dirs[dir_count][k] = 0;
                        ++dir_count;
                    }
                    continue;
                }
                FxZ63DebugFsStat st;
                if (fx_z63_cardfs_stat(&io, entries[i].name, &st) != FX_Z63_DEBUG_OK ||
                    !st.exists) {
                    error = 0x102u;
                    break;
                }
                ++files_read;
            }
            if (error) break;
            cursor += count;
            if (!count || cursor >= total) break;
        }
    }
    qt_add("FENESTRA_LIST_TOTAL="); qt_add_u32(list_total); qt_add("\n");
    qt_add("FENESTRA_FILES_READ="); qt_add_u32(files_read); qt_add("\n");

    /* Read every file in DCIM through the native card API. */
    if (!error) {
        uint32_t dcim_count = 0u, dcim_bytes = 0u;
        const uint32_t rc = qt_read_dcim(&io, 0, 0u, &dcim_count, &dcim_bytes);
        if (rc != FX_Z63_DEBUG_OK || dcim_count == 0u) error = 0x200u;
        qt_add("DCIM_FILES_READ="); qt_add_u32(dcim_count); qt_add("\n");
        qt_add("DCIM_BYTES="); qt_add_u32(dcim_bytes); qt_add("\n");
    }

    /* Traversal/escape must be refused before creating any temp file. */
    if (!error) {
        const uint32_t rc = fx_z63_cardfs_write_begin(&fs, &io, "../ESCAPE.TXT", 4u);
        if (rc != FX_Z63_DEBUG_DENIED) error = 0x300u;
        qt_add("WHITELIST_ESCAPE_DENIED="); qt_add(error ? "0\n" : "1\n");
    }

    /* Replace, backup, verify and rollback TEST.TXT. */
    static const uint8_t old_test[] = "qtest-old-v1";
    static const uint8_t new_test[] = "qtest-new-v2";
    if (!error) {
        FxZ63DebugFsStat st;
        uint32_t rc = qt_write(&io, &fs, "TEST.TXT", new_test,
                               (uint32_t)(sizeof(new_test) - 1u), &st);
        if (rc != FX_Z63_DEBUG_OK ||
            !qt_bytes_equal(&io, "TEST.TXT", new_test,
                            (uint32_t)(sizeof(new_test) - 1u)))
            error = 0x401u;
        FxZ63DebugBackupRecord backups[8];
        uint32_t count = 0u, total = 0u;
        if (!error &&
            fx_z63_cardfs_backups(&io, "TEST.TXT", 0u, 8u, backups, &count, &total)
                != FX_Z63_DEBUG_OK)
            error = 0x402u;
        qt_add("BACKUPS_AFTER_REPLACE="); qt_add_u32(error ? 0u : total); qt_add("\n");
        if (!error) {
            rc = fx_z63_cardfs_rollback(&fs, &io, "TEST.TXT", &st);
            if (rc != FX_Z63_DEBUG_OK ||
                !qt_bytes_equal(&io, "TEST.TXT", old_test,
                                (uint32_t)(sizeof(old_test) - 1u)))
                error = 0x403u;
        }
        qt_add("WRITE_REPLACE_ROLLBACK="); qt_add(error ? "0\n" : "1\n");
    }

    /* Nested write, delete with backup, and rollback. */
    static const uint8_t nested[] = "qtest-nested-bytes";
    if (!error) {
        FxZ63DebugFsStat st;
        FxZ63DebugFlagResult del;
        uint32_t rc = qt_write(&io, &fs, "PORTS/QTEST.BIN", nested,
                               (uint32_t)(sizeof(nested) - 1u), &st);
        if (rc != FX_Z63_DEBUG_OK) error = 0x501u;
        if (!error && fx_z63_cardfs_delete(&fs, &io, "PORTS/QTEST.BIN", &del)
                != FX_Z63_DEBUG_OK)
            error = 0x502u;
        if (!error && native_stat(0, "PORTS/QTEST.BIN", 0) != 1) error = 0x503u;
        if (!error) {
            rc = fx_z63_cardfs_rollback(&fs, &io, "PORTS/QTEST.BIN", &st);
            if (rc != FX_Z63_DEBUG_OK ||
                !qt_bytes_equal(&io, "PORTS/QTEST.BIN", nested,
                                (uint32_t)(sizeof(nested) - 1u)))
                error = 0x504u;
        }
        qt_add("NESTED_DELETE_ROLLBACK="); qt_add(error ? "0\n" : "1\n");
    }

    /* Recording/busy gate is checked by the shared cardfs path. */
    if (!error) {
        FxZ63CardFsIo busy_io = io;
        busy_io.ctx = state;
        const uint32_t saved = state->record.phase;
        atomic_store_explicit(&state->record.phase, FX_Z63_RECORD_ACTIVE,
                              memory_order_release);
        const uint32_t rc = fx_z63_cardfs_write_begin(&fs, &busy_io, "BUSY.TXT", 4u);
        atomic_store_explicit(&state->record.phase, saved, memory_order_release);
        if (rc != FX_Z63_DEBUG_BUSY) error = 0x600u;
        qt_add("RECORDING_REFUSED="); qt_add(error ? "0\n" : "1\n");
    }

    /* Audit log surfaced through the same read path as FDBG FS_AUDIT. */
    if (!error) {
        uint8_t audit[256];
        uint32_t actual = 0u;
        uint64_t total = 0u;
        if (fx_z63_cardfs_audit_read(&io, 0u, sizeof(audit), audit, &actual, &total)
                != FX_Z63_DEBUG_OK || !actual)
            error = 0x700u;
        int saw_rollback = 0;
        for (uint32_t i = 0u; i + 8u <= actual; ++i) {
            if (memcmp(audit + i, "rollback", 8u) == 0) { saw_rollback = 1; break; }
        }
        if (!error && !saw_rollback) error = 0x701u;
        qt_add("AUDIT_BYTES="); qt_add_u32((uint32_t)total); qt_add("\n");
    }

    if (error) {
        qt_add("RESULT=FAIL:");
        qt_add_hex((const uint8_t *)&error, 4u);
        qt_add("\n");
    } else {
        qt_add("RESULT=OK\n");
    }
    FxZ63DebugFsStat result_stat;
    (void)qt_write(&io, &fs, "ZQ_RESULT.TXT",
                   (const uint8_t *)qtest_result, qtest_result_len, &result_stat);
}
#endif

static uint32_t probe_diag_dump(void *context, uint32_t flags, FxZ63DebugDiagInfo *out) {
    FxZ63PortState *state = context;
    (void)flags;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t result = fx_z63_diag_dump_now(state);
    if (result != FX_Z63_DEBUG_OK) return result;
    out->total_bytes = debug_diag_len;
    out->crc32 = debug_diag_crc;
    out->dumped = 1u;
    out->reserved = 0u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_diag_read(void *context, uint32_t offset, uint32_t length,
                                uint8_t *out, uint32_t *actual, uint32_t *total_bytes,
                                uint32_t *crc32) {
    (void)context;
    uint64_t total = 0u;
    uint32_t rc = read_path_chunk(DEBUG_DIAG_PATH, offset, length, out, actual, &total, crc32, 0);
    if (total_bytes) *total_bytes = (uint32_t)(total > UINT32_MAX ? UINT32_MAX : total);
    return rc;
}

static uint32_t probe_flag_clear(void *context, uint32_t flags, FxZ63DebugFlagResult *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return FX_Z63_DEBUG_NOT_READY;
    if (state->startup.owned) return FX_Z63_DEBUG_DENIED;
    int32_t fd = fx_card_boot_open(0, DEBUG_FLAG_PATH, FX_TEXT_READ);
    if (fd < 0) return FX_Z63_DEBUG_OK;
    out->existed = 1u;
    uint8_t buf[256];
    uint32_t got = 0u;
    (void)fx_card_boot_read_native(0, fd, buf, sizeof(buf), &got);
    (void)fx_card_boot_close(0, fd);
    if (flags & FX_Z63_DEBUG_FLAG_CLEAR_BACKUP) {
        int32_t bak = fx_z63_journal_native_open(DEBUG_FLAG_BAK_PATH, DEBUG_FS_OPEN_WRITE, FX_Z63_WRITE_ATTR);
        if (bak < 0) return FX_Z63_DEBUG_NOT_READY;
        uint32_t written = 0u;
        uint32_t wrc = fx_z63_journal_native_write(bak, buf, got, &written, 0);
        (void)fx_card_boot_close(0, bak);
        if (wrc != 0u || written != got) return FX_Z63_DEBUG_NOT_READY;
        out->backed_up = 1u;
    }
    if (fx_z63_journal_native_remove(DEBUG_FLAG_PATH) != 0u)
        return FX_Z63_DEBUG_NOT_READY;
    out->cleared = 1u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_fs_stat(void *context, const char *name, FxZ63DebugFsStat *out) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t len = (uint32_t)text_len(name);
    if (!fx_z63_debug_fs_valid_path(name, len, 0)) return FX_Z63_DEBUG_DENIED;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_stat(&io, name, out);
}

static uint32_t probe_fs_read_chunk(void *context, const char *name, uint64_t offset,
                                    uint32_t length, uint8_t *out, uint32_t *actual,
                                    uint64_t *total_bytes) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out || !actual || !total_bytes) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t len = (uint32_t)text_len(name);
    if (!fx_z63_debug_fs_valid_path(name, len, 0)) return FX_Z63_DEBUG_DENIED;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_read_chunk(
        &io, name, offset, length, out, actual, total_bytes);
}

static uint32_t probe_fs_write_begin(void *context, const char *name, uint64_t total_bytes) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_write_begin(
        &state->debug.card_fs, &io, name, total_bytes);
    unlock(state);
    return result;
}

static uint32_t probe_fs_write_chunk(void *context, const char *name, const uint8_t *data,
                                     uint32_t bytes) {
    (void)name;
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !data || !bytes) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_write_chunk(
        &state->debug.card_fs, &io, data, bytes);
    unlock(state);
    return result;
}

static uint32_t probe_fs_write_abort(void *context, const char *name) {
    (void)name;
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_write_abort(&state->debug.card_fs, &io);
    unlock(state);
    return result;
}

static uint32_t probe_fs_write_commit(void *context, const char *name, FxZ63DebugFsStat *out) {
    (void)name;
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const FxZ63DebugFsWriteState *ws = &state->debug.fs_write;
    const uint32_t result = fx_z63_cardfs_write_commit(
        &state->debug.card_fs, &io, ws->expected_crc32, ws->check_mode,
        ws->expected_sha256, out);
    unlock(state);
    return result;
}

static uint32_t probe_fs_list(void *context, const char *dir, uint32_t cursor,
                              uint32_t limit, FxZ63DebugFsListEntry *entries,
                              uint32_t *count, uint32_t *total) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !entries || !count || !total) return FX_Z63_DEBUG_ARGUMENT;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_list(&io, dir ? dir : "", cursor, limit,
                              entries, count, total);
}

static uint32_t probe_fs_delete(void *context, const char *name,
                                FxZ63DebugFlagResult *out) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_delete(
        &state->debug.card_fs, &io, name, out);
    unlock(state);
    return result;
}

static uint32_t probe_fs_backups(void *context, const char *filter, uint32_t cursor,
                                 uint32_t limit, FxZ63DebugBackupRecord *entries,
                                 uint32_t *count, uint32_t *total) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !entries || !count || !total) return FX_Z63_DEBUG_ARGUMENT;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_backups(&io, filter, cursor, limit,
                                 entries, count, total);
}

static uint32_t probe_fs_rollback(void *context, const char *name,
                                  FxZ63DebugFsStat *out) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_rollback(
        &state->debug.card_fs, &io, name, out);
    unlock(state);
    return result;
}

static uint32_t probe_fs_audit_read(void *context, uint64_t offset, uint32_t length,
                                    uint8_t *out, uint32_t *actual, uint64_t *total) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !out || !actual || !total) return FX_Z63_DEBUG_ARGUMENT;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_audit_read(
        &io, offset, length, out, actual, total);
}

static uint32_t probe_ui_tap(void *context, uint32_t norm_x, uint32_t norm_y,
                             uint32_t action, FxZ63DebugUiTap *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    /* C2.01 touch injection address is intentionally unconfirmed. Never call blindly. */
    if (!fx_z63_ui_tap_preimage_ok || !fx_z63_ui_tap_preimage_ok())
        return FX_Z63_DEBUG_UNSUPPORTED;
    if (!fx_z63_ui_tap_inject || !fx_z63_ui_tap_inject(norm_x, norm_y, action))
        return FX_Z63_DEBUG_INTEGRITY;
    out->norm_x = norm_x;
    out->norm_y = norm_y;
    out->action = action;
    out->injected = 1u;
    out->preimage_ok = 1u;
    return FX_Z63_DEBUG_OK;
}

static int page_allowed(uint32_t page_id) {
    return page_id == 690u || page_id == 0x7000u || page_id == 0x7004u ||
           page_id == 0x7005u || page_id == 0x7006u;
}

static uint32_t probe_ui_goto(void *context, uint32_t page_id, FxZ63DebugUiGoto *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!page_allowed(page_id)) return FX_Z63_DEBUG_DENIED;
    if (!state->debug.preimage_ok || !debug_runtime_words_ok())
        return FX_Z63_DEBUG_INTEGRITY;
    out->page_id = page_id;
    out->preimage_ok = 1u;
    if (!fx_z63_menu_navigate(page_id)) return FX_Z63_DEBUG_NOT_READY;
    out->accepted = 1u;
    debug_last_page_id = page_id;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_ui_state(void *context, FxZ63DebugUiState *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    FxZ63DebugMenu menu;
    const int has_menu = fx_z63_menu_snapshot(&menu);
    out->page_id = debug_last_page_id;
    out->selected_row = 0u;
    out->rows = has_menu ? menu.rows : 0u;
    out->master_on = atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) ? 1u : 0u;
    out->armed_mask = (uint32_t)state->fenestra_armed_mask;
    out->preimage_ok = state->debug.preimage_ok;
    out->flags = (has_menu && menu.installed ? FX_Z63_DEBUG_UI_FLAG_MENU_INSTALLED : 0u) |
                 ((fx_z63_ui_tap_preimage_ok && fx_z63_ui_tap_preimage_ok())
                      ? FX_Z63_DEBUG_UI_FLAG_TAP_CONFIRMED
                      : 0u) |
                 (state->debug.preimage_ok ? FX_Z63_DEBUG_UI_FLAG_GOTO_CONFIRMED : 0u) |
                 (state->debug.preimage_ok ? FX_Z63_DEBUG_UI_FLAG_KEY_CONFIRMED : 0u);
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_debug_port_request(FxZ63PortState *state, const uint8_t *input,
                                   uint32_t input_bytes, uint8_t *output,
                                   uint32_t *output_bytes) {
    if (!state || !output || !output_bytes) return FX_PTP_ARGUMENT;
    if (!master_allowed(state)) return FX_PTP_CLOSED;
    if (!debug_runtime_words_ok() || !fx_z63_ptp_ready()) {
        fx_ptp_enable(&state->ptp, 0);
        state->debug.enabled = 0u;
        state->debug.write_enabled = 0u;
        state->debug.preimage_ok = 0u;
        return FX_PTP_CLOSED;
    }
    const uint32_t capacity = *output_bytes;
    *output_bytes = 0u;
    native_list_cache_invalidate();
    FxZ63DebugBackend backend = {
        state, probe_time, probe_registers, probe_read_memory,
        probe_module_count, probe_module_get, probe_menu,
        probe_remote_key, probe_remote_toggle, probe_remote_test, probe_probe_allowed,
        probe_gate_get, probe_gate_set, probe_diag_dump, probe_diag_read, probe_flag_clear,
        probe_fs_stat, probe_fs_read_chunk,
        probe_fs_write_begin, probe_fs_write_chunk, probe_fs_write_commit, probe_fs_write_abort,
        probe_ui_tap, probe_ui_goto, probe_ui_state,
        probe_fs_list, probe_fs_delete, probe_fs_backups, probe_fs_rollback,
        probe_fs_audit_read,
        probe_plugin_result_count, probe_plugin_result_get,
        probe_stack_water,
    };
    FxZ63DebugMenu menu;
    state->debug.menu_ready =
        probe_menu(state, &menu) == FX_Z63_DEBUG_OK ? 1u : 0u;
    uint32_t produced = 0u;
    const uint32_t result = fx_z63_debug_request(&state->debug, &backend, input, input_bytes,
                                                 output, capacity, &produced);
    if (result != FX_Z63_DEBUG_OK) return FX_PTP_ARGUMENT;
    *output_bytes = produced;
    return FX_PTP_OK;
}

FxResult fx_z63_debug_resource(FxZ63PortState *state, uint32_t operation,
                               FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                               const FxServiceRequest *request, FxServiceReply *reply) {
    if (!state || !owner || !cookie || !request || !reply) return FX_ARGUMENT;
    /* BIND_POLL drains one queued PTP job inline. The job's card probes take
     * the state lock themselves, so the lock must not be held across the poll
     * or the only debug worker self-deadlocks on the first FS_LIST job. */
    if (operation == FX_RESOURCE_CALL &&
        request->arg[2] == (uint64_t)FX_Z63_DEBUG_BIND_POLL) {
        if (request->bytes || request->arg[3]) return FX_ARGUMENT;
        if (!lock(state)) return FX_BUSY;
        if (!state->debug.attached || !binding_match(state, owner, token)) {
            unlock(state);
            return FX_STALE;
        }
        if (!master_allowed(state)) {
            disable_locked(state, "Fenestra master switch OFF; poll denied");
            unlock(state);
            return FX_CAPABILITY;
        }
        const int enabled = state->debug.enabled != 0u;
        unlock(state);
        if (enabled) fx_z63_ptp_poll();
        if (!lock(state)) return FX_BUSY;
        FxResult polled = FX_OK;
        if (!state->debug.attached || !binding_match(state, owner, token))
            polled = FX_STALE;
        else
            polled = copy_status(state, reply);
        unlock(state);
        return polled;
    }
    if (!lock(state)) return FX_BUSY;
    FxResult result = FX_OK;
    if (operation == FX_RESOURCE_ATTACH) {
        if (!token) result = FX_ARGUMENT;
        else if (state->debug.attached) {
            if (binding_match(state, owner, token)) *cookie = token;
            else result = FX_BUSY;
        }
        else if (!master_allowed(state)) result = FX_CAPABILITY;
        else if (!fx_z63_ptp_ready()) result = FX_INTEGRITY;
        else if (!fx_z63_port_admits_modules()) result = FX_INTERRUPTED;
        else {
            const int enforced = atomic_load_explicit(
                &state->fenestra_gate_enforced, memory_order_acquire) != 0u;
            const int debug_feature = fx_z63_fenestra_gate_feature_enabled(
                state, Z63_FEATURE_DEBUG_BRIDGE) != 0;
            const int write_feature = fx_z63_fenestra_gate_feature_enabled(
                state, Z63_FEATURE_CARD_WRITE) != 0;
            const int bridge_ready = master_allowed(state) &&
                debug_runtime_words_ok() && fx_z63_ptp_ready() &&
                state->debug.preimage_ok;
            /* With the gate booted, its menu entries are the operator's
             * explicit consent; re-attaching must not discard them. Before
             * the gate boots, only an already-enabled bridge may be kept. */
            const int gate_consent = enforced ? debug_feature
                                              : state->debug.enabled != 0u;
            const int want_enabled = bridge_ready && gate_consent;
            state->debug_owner = (uintptr_t)owner;
            state->debug_token = token;
            state->debug.attached = 1u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            const int keep_enabled = want_enabled &&
                (state->debug.enabled != 0u || enable_locked(state));
            const int keep_write =
                keep_enabled && (enforced ? write_feature
                                          : state->debug.write_enabled != 0u);
            if (keep_enabled) {
                /* C2.01 has no module UI: the gate arm is the explicit enable.
                 * Card write stays tied to its own separate menu switch. */
                state->debug.enabled = 1u;
                state->debug.write_enabled = keep_write ? 1u : 0u;
                fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                 keep_write
                                     ? "module binding attached; gate-armed debug and card write kept"
                                     : "module binding attached; gate-armed debug bridge kept");
            } else {
                state->debug.write_enabled = 0u;
                disable_locked(state, "module binding attached; debug bridge disabled");
            }
            *cookie = token;
        }
    } else if (operation == FX_RESOURCE_DETACH || operation == FX_RESOURCE_PANIC) {
        if (!binding_match(state, owner, token)) {
            result = state->debug.attached ? FX_STALE : FX_OK;
        } else {
            fx_ptp_enable(&state->ptp, 0);
            state->debug.enabled = 0u;
            state->debug.write_enabled = 0u;
            state->debug.attached = 0u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            state->debug_owner = 0u;
            state->debug_token = 0u;
            debug_fs_abort_locked(state);
            resume_workers(state);
            if (operation == FX_RESOURCE_DETACH) *cookie = 0u;
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             operation == FX_RESOURCE_PANIC
                                 ? "module panic revoked debug bridge"
                                 : "module binding detached; bridge disabled");
        }
    } else if (operation != FX_RESOURCE_CALL) {
        result = FX_CAPABILITY;
    } else if (!state->debug.attached || !binding_match(state, owner, token)) {
        result = FX_STALE;
    } else {
        const uint32_t command = (uint32_t)request->arg[2];
        if (command == FX_Z63_DEBUG_BIND_STATUS) {
            result = copy_status(state, reply);
        } else if (command == FX_Z63_DEBUG_BIND_ENABLE) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else if (!master_allowed(state)) result = FX_CAPABILITY;
            else if (!fx_z63_ptp_ready() || fx_card_port_boot_aborted())
                result = FX_INTEGRITY;
            else
                result = enable_locked(state) ? copy_status(state, reply) : FX_STATE;
        } else if (command == FX_Z63_DEBUG_BIND_DISABLE) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else {
                fx_ptp_enable(&state->ptp, 0);
                state->debug.enabled = 0u;
                state->debug.write_enabled = 0u;
                state->debug.trigger_pending = 0u;
                state->debug.trigger_action = 0u;
                debug_fs_abort_locked(state);
                resume_workers(state);
                result = copy_status(state, reply);
                fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                 "USB debug disabled; session closed");
            }
        } else if (command == FX_Z63_DEBUG_BIND_ACK_TRIGGER) {
            if (request->bytes != sizeof(FxZ63DebugTriggerAck) || request->arg[3])
                result = FX_ARGUMENT;
            else {
                FxZ63DebugTriggerAck ack;
                memcpy(&ack, request->data, sizeof(ack));
                const uint32_t status = fx_z63_debug_ack_trigger(
                    &state->debug, ack.sequence, ack.result);
                result = status == FX_Z63_DEBUG_OK ? FX_OK :
                         status == FX_Z63_DEBUG_ARGUMENT ? FX_ARGUMENT :
                         status == FX_Z63_DEBUG_STALE ? FX_STALE : FX_STATE;
                if (result == FX_OK) {
                    result = copy_status(state, reply);
                    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                     ack.result ? "host trigger failed" : "host trigger complete");
                }
            }
        } else {
            result = FX_CAPABILITY;
        }
    }
    unlock(state);
    return result;
}
