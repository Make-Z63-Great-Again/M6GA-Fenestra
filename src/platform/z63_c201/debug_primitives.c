/* C2.01 controlled debug bridge. Flash/NVM/firmware writes stay outside this interface. */
#include "debug_bridge.h"
#include "fenestra_weak.h"
#include "boot_package_cache.h"
#include "boot_timing.h"
#include "fenestra_debug_control.h"
#include "port.h"
#include "ptp.h"
#include "module_worker.h"
#include "storage_paths.h"
#include "fenestra_gate.h"
#include "z63_feature_catalog.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_memory.h"
#include "fenestra_ptp.h"
#include "fenestra_services.h"
#include "fenestra_sha256.h"
#include "fenestra_resident.h"
#include "save_diag.h"
#include "z63_debug_card_fs.h"
#include "raw_precapture.h"
#include "z63_assets.h"
#include "h265_log3g10.h"
#include "item51_runtime.h"
#include "log_interlock.h"
#include "burst_c40.h"
#include "log_pipeline.h"
#include "view_assist_runtime.h"
#include "sdk_services/z63_video_color.h"
#include "sdk_services/z63_menu_declare.h"
#if defined(__aarch64__)
#include "z63_debug_profile.h"
#endif

extern int fx_card_port_card_mounted(void);
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_remove(const char *);
extern uint64_t fx_z63_menu_navigate(uint32_t page);
FX_WEAK_DECL(const FxZ63SaveDiag *, fx_z63_fenestra_gate_save_diag, (void));
FX_WEAK_DECL(const FxZ63SaveDiag *, fx_z63_lut3d_save_diag, (void));
FX_WEAK_DECL(const FxZ63SaveDiag *, fx_z63_fn3_save_diag, (void));
FX_WEAK_DECL(void, fx_z63_dehaze_diag, (int *preimage, int *provider, int *error,
                               uint32_t *strength, const char **route));
/* Unconfirmed C2.01 ABIs stay fail-closed behind weak/preimage-gated hooks. */
FX_WEAK_DECL(uint32_t, fx_z63_card_mkdir, (const char *));
FX_WEAK_DECL(uint32_t, fx_z63_directory_open, (const char *, int32_t *));
FX_WEAK_DECL(uint32_t, fx_z63_directory_next, (int32_t, void *));
FX_WEAK_DECL(uint32_t, fx_z63_directory_close, (int32_t));
FX_WEAK_DECL(int, fx_z63_card_write_power_ok, (void));
FX_WEAK_DECL(int, fx_z63_ui_tap_preimage_ok, (void));
FX_WEAK_DECL(int, fx_z63_ui_tap_inject, (uint32_t norm_x, uint32_t norm_y, uint32_t action));
FX_WEAK_DECL(uint32_t, fx_z63_nvm_metric, (uint32_t));
FX_WEAK_DECL(uint32_t, fx_z63_nvm_status, (int));

#define DEBUG_DIAG_PATH FX_Z63_CONFIG_DIR "\\DIAG.TXT"
/* 8.3 short name: the stock open path has no long-name alias on exFAT. */
#define DEBUG_DIAG_TEMP_PATH FX_Z63_CONFIG_DIR "\\DIAG.NEW"
#define DEBUG_FLAG_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".FLG"
#define DEBUG_FLAG_BAK_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".BAK"
#define DEBUG_CARD_PREFIX FX_Z63_CONFIG_DIR "\\"
/* 0x302 is the create/open-for-write mode every real-camera file write uses
 * (GATE.CFG, BOOTREC.TXT); 0x301 cannot create a new file, so uploads and
 * the audit/backup logs never appeared on the card. */
#define DEBUG_FS_OPEN_WRITE 0x302u
#define DEBUG_DIAG_OPEN_CREATE 0x302u

static int32_t debug_fs_write_fd = -1;
static char pending_abort[FX_Z63_DEBUG_FS_PATH_MAX];
#define FX_Z63_DEBUG_AUDIT_BUF_BYTES 4096u
#define FX_Z63_DIAG_TEXT_BYTES 6144u
static uint32_t debug_last_page_id = 690u;

/* Debug FS session resources. One session at a time owns the bridge, so a
 * single directory cache (allocated on demand and freed when Developer Mode
 * is off, detached, disconnected, shut down or idle) and one reusable read
 * handle are enough. Permanent Port BSS is zero when debug is inactive. */
#define FX_Z63_DEBUG_DIR_CACHE_MIN 256u /* first size; doubles when full */
#define FX_Z63_DEBUG_DIR_CACHE_MAX 4096u
#define FX_Z63_DEBUG_FS_SCAN_BUDGET_MS 15000u
typedef struct {
    char name[FX_Z63_DEBUG_FS_MAX_NAME];
    uint64_t size;
    uint32_t is_dir;
    uint32_t reserved;
} DebugFsDirEntry;
typedef struct {
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    uint32_t valid;
    uint32_t count;
    uint32_t capacity;
    uint32_t reserved;
    DebugFsDirEntry entries[];
} DebugFsDirCache;
static DebugFsDirCache *debug_fs_dir_cache;
static _Atomic uint32_t debug_fs_dir_release_pending = 0u;
static int32_t debug_fs_read_fd = -1;
static char debug_fs_read_path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
static uint64_t debug_fs_read_pos;
static uint32_t debug_fs_read_pos_valid;
static char debug_fs_size_path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
static uint64_t debug_fs_size_value;
static uint32_t debug_fs_size_valid;
static uint32_t debug_fs_size_at;
/* The Port itself rewrites card files (DIAG.TXT, GATE.CFG), so a transfer only
 * reuses a size measured this recently when it starts at offset zero. */
#define FX_Z63_DEBUG_FS_SIZE_FRESH_MS 10000u
static _Atomic uint32_t debug_fs_abort_epoch = 1u;
static _Atomic uint32_t debug_fs_abort_pending = 0u;

enum { FX_Z63_LOG_INFO = 1u, FX_Z63_LOG_WARNING = 2u, FX_Z63_LOG_ERROR = 3u };
static uint32_t now_ms(void) { return (uint32_t)fx_card_boot_clock_ms(0); }
static uint32_t text_len(const char *text) { uint32_t n = 0u; if (text) while (text[n]) ++n; return n; }
/* Card transactions serialize on debug_card_lock, never on debug_lock: the
 * CALL path already holds debug_lock and must not take it twice. Bounded so
 * a stuck card job cannot pin the worker forever; fails closed with BUSY. */
enum { FX_Z63_DEBUG_CARD_WAITS = 200u };
static int lock(FxZ63PortState *state) {
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_CARD_WAITS; ++i) {
        if (!atomic_exchange_explicit(&state->debug_card_lock, 1u, memory_order_acquire)) return 1;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) return 0;
    }
    return !atomic_exchange_explicit(&state->debug_card_lock, 1u, memory_order_acquire);
}
static void unlock(FxZ63PortState *state) {
    atomic_store_explicit(&state->debug_card_lock, 0u, memory_order_release);
}
static int debug_text_same(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
static void debug_text_copy(char *dst, uint32_t capacity, const char *src) {
    uint32_t i = 0u;
    if (!dst || !capacity) return;
    if (src) {
        while (src[i] && i + 1u < capacity) { dst[i] = src[i]; ++i; }
    }
    dst[i] = 0;
}
static void debug_fs_invalidate_dirs(void) {
    if (!debug_fs_dir_cache) return;
    debug_fs_dir_cache->valid = 0u;
    debug_fs_dir_cache->count = 0u;
    debug_fs_dir_cache->path[0] = 0;
}
static void debug_fs_dir_cache_free_locked(void) {
    if (debug_fs_dir_cache) {
        fx_card_boot_release(0, debug_fs_dir_cache);
        debug_fs_dir_cache = 0;
    }
    atomic_store_explicit(&debug_fs_dir_release_pending, 0u, memory_order_release);
}
void fx_z63_debug_dir_cache_release(FxZ63PortState *state) {
    if (!state) return;
    atomic_store_explicit(&debug_fs_dir_release_pending, 1u, memory_order_release);
    if (!debug_fs_dir_cache) {
        atomic_store_explicit(&debug_fs_dir_release_pending, 0u, memory_order_release);
        return;
    }
    if (atomic_exchange_explicit(&state->debug_card_lock, 1u, memory_order_acquire))
        return;
    debug_fs_dir_cache_free_locked();
    unlock(state);
}
static void debug_fs_read_close_locked(void) {
    if (debug_fs_read_fd >= 0) {
        (void)fx_card_boot_close(0, debug_fs_read_fd);
        debug_fs_read_fd = -1;
    }
    debug_fs_read_path[0] = 0;
    debug_fs_read_pos = 0u;
    debug_fs_read_pos_valid = 0u;
}
static void debug_fs_size_clear(void) {
    debug_fs_size_path[0] = 0;
    debug_fs_size_value = 0u;
    debug_fs_size_valid = 0u;
}
static void debug_fs_read_evict(const char *path) {
    if (debug_fs_read_fd >= 0 && debug_text_same(debug_fs_read_path, path))
        debug_fs_read_close_locked();
    if (debug_fs_size_valid && debug_text_same(debug_fs_size_path, path))
        debug_fs_size_clear();
}
static void debug_fs_drain_pending(FxZ63PortState *state);
static int lock_card(FxZ63PortState *state) {
    if (!lock(state)) return 0;
    debug_fs_drain_pending(state);
    return 1;
}
static void unlock_card(FxZ63PortState *state) {
    debug_fs_drain_pending(state);
    unlock(state);
}
extern int fx_card_port_boot_aborted(void);

/* Last DIAG.TXT store: 0 ok, 1 not mounted, 2 build overflow, 3 open,
 * 4 write/close, 5 readback, 6 remove old, 7 rename. Kept in RAM so the
 * next store (or the bridge log) shows why an earlier one was lost. */
static uint32_t debug_diag_step;

static uint32_t diag_store_failed(FxZ63PortState *state, uint32_t step) {
    /* One log line per new failure so the ring is not flooded by retries. */
    if (debug_diag_step != step) {
        static const char *const k_names[] = {
            "", "not_mounted", "build_overflow", "open", "write",
            "readback", "remove_old", "rename"
        };
        char line[32];
        uint32_t n = 0u;
        for (const char *p = "DIAG.TXT store "; *p && n < sizeof(line) - 1u; ++p)
            line[n++] = *p;
        const char *name = step < 8u ? k_names[step] : "?";
        for (; *name && n < sizeof(line) - 1u; ++name) line[n++] = *name;
        line[n] = 0;
        if (state) fx_z63_debug_log(&state->debug, FX_Z63_LOG_WARNING, now_ms(), line);
    }
    debug_diag_step = step;
    return FX_Z63_DEBUG_NOT_READY;
}

uint32_t fx_z63_diag_last_step(void) { return debug_diag_step; }

extern uint32_t fx_z63_color_read_setting(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);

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
    if (!state->debug.preimage_ok || !fx_z63_debug_runtime_words_ok())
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
    FX_WEAK_DECL(int, fx_z63_test_debug_key, (uint32_t mask));
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_test_debug_key) || !fx_z63_test_debug_key(selected))
        return FX_Z63_DEBUG_NOT_READY;
#endif
    return FX_Z63_DEBUG_OK;
}

static int module_allowed(const char *name) {
    static const char *const allowed[] = {
        "ai_model_switch", "battery_guard", "cfgmenu", "compose", "debug_bridge",
        "false_color", "gyro_gcsv", "h265_quality", "nraw_tier",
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
            if (!enable) fx_z63_debug_disable_locked(state, "gate master turned OFF (volatile)");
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

static int gyro_module_name(const char *name)
{
    static const char id[] = "gyro_gcsv";
    uint32_t i = 0u;
    if (!name)
        return 0;
    while (id[i] && name[i] == id[i])
        ++i;
    return !id[i] && (!name[i] || (name[i] == '.' && name[i + 1u] == 'w' &&
                                   name[i + 2u] == 'l' && name[i + 3u] == 'm' &&
                                   !name[i + 4u]));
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
        /* FxZ63DebugModule.name is a 16-byte wire field, so the .wlm suffix
         * may be truncated. The stable debug_bridge stem is sufficient. */
        if (memcmp(module.name, "debug_bridge", 12u) != 0) continue;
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
    /* C40: requested:state:kept:skipped:stock:base index:last gap. */
    {
        FX_WEAK_DECL(void, fx_z63_burst_c40_status, (FxZ63BurstC40Status *));
        FxZ63BurstC40Status c40 = {0};
        if (FX_WEAK_HOOK_PRESENT(fx_z63_burst_c40_status)) fx_z63_burst_c40_status(&c40);
        const uint32_t c40_values[] = {c40.requested, c40.state, c40.kept, c40.skipped,
                                       c40.stock, c40.last_base_index, c40.last_gap};
        pos = diag_append_str(buf, cap, pos, " burst_c40=");
        for (uint32_t i = 0u; i < sizeof(c40_values) / sizeof(c40_values[0]); ++i) {
            if (i) pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, c40_values[i]);
        }
    }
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
                           FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_gate_save_diag) ?
                           fx_z63_fenestra_gate_save_diag() : 0);
    pos = diag_append_save(buf, cap, pos, " lut_save",
                           FX_WEAK_HOOK_PRESENT(fx_z63_lut3d_save_diag) ? fx_z63_lut3d_save_diag() : 0);
    pos = diag_append_save(buf, cap, pos, " fn3_save",
                           FX_WEAK_HOOK_PRESENT(fx_z63_fn3_save_diag) ? fx_z63_fn3_save_diag() : 0);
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
        FX_WEAK_DECL(uint32_t, fx_z63_port_app_ready_src, (void));
        pos = diag_append_str(buf, cap, pos, " ar_src=");
        pos = diag_append_u32(buf, cap, pos,
                              FX_WEAK_HOOK_PRESENT(fx_z63_port_app_ready_src) ? fx_z63_port_app_ready_src() : 0u);
    }
    /* Readiness evidence, so one DIAG read settles which source fired and
     * what the Port saw: APP_READY ms, Sysc event ids 0..127 as a mask, the
     * Sysc event count, and menu retries. */
    pos = diag_append_str(buf, cap, pos, " t_ready=");
    pos = diag_append_u32(buf, cap, pos, state->boot_app_ready_ms);
    {
        FX_WEAK_DECL(void, fx_z63_port_sysc_seen, (uint32_t[4]));
        FX_WEAK_DECL(uint32_t, fx_z63_port_sysc_event_count, (void));
        if (FX_WEAK_HOOK_PRESENT(fx_z63_port_sysc_seen)) {
            uint32_t seen[4] = {0};
            fx_z63_port_sysc_seen(seen);
            pos = diag_append_str(buf, cap, pos, " sysc=");
            pos = diag_append_hex32(buf, cap, pos, seen[3]);
            pos = diag_append_hex32(buf, cap, pos, seen[2]);
            pos = diag_append_hex32(buf, cap, pos, seen[1]);
            pos = diag_append_hex32(buf, cap, pos, seen[0]);
        }
        if (FX_WEAK_HOOK_PRESENT(fx_z63_port_sysc_event_count)) {
            pos = diag_append_str(buf, cap, pos, " sysc_n=");
            pos = diag_append_u32(buf, cap, pos, fx_z63_port_sysc_event_count());
        }
    }
    pos = diag_append_str(buf, cap, pos, " menu_tries=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->menu_retry_ticks, memory_order_relaxed));
    {
        FX_WEAK_DECL(void, fx_z63_startup_diag, (FxZ63StartupDiag *));
        if (FX_WEAK_HOOK_PRESENT(fx_z63_startup_diag)) {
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
    {
        FX_WEAK_DECL(int, fx_card_port_pc_record_get, (FxBootPcRecord *));
        if (FX_WEAK_HOOK_PRESENT(fx_card_port_pc_record_get)) {
            FxBootPcRecord rec;
            int valid = fx_card_port_pc_record_get(&rec);
            pos = diag_append_str(buf, cap, pos, " pc_rec=");
            pos = diag_append_u32(buf, cap, pos, valid ? 1u : 0u);
            if (valid) {
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.boot_seq);
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.verdict);
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.prev_phase);
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.prev_stage);
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.prev_result);
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.sd_flags);
                pos = diag_append_str(buf, cap, pos, ":"); pos = diag_append_u32(buf, cap, pos, rec.bad_route_idx);
                pos = diag_append_str(buf, cap, pos, ":0x"); pos = diag_append_hex32(buf, cap, pos, rec.bad_route_word);
            }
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
        FX_WEAK_DECL(void, fx_z63_pc_diag, (const FxZ63PortState *, uint32_t *, uint32_t *, uint32_t *));
        FX_WEAK_DECL(void, fx_z63_pc_diag_ex, (uint32_t out[9]));
        uint32_t pv = 0u, fm = 3u, mc = 0u;
        if (FX_WEAK_HOOK_PRESENT(fx_z63_pc_diag)) fx_z63_pc_diag(state, &pv, &fm, &mc);
        pos = diag_append_str(buf, cap, pos, " plan_valid=");
        pos = diag_append_u32(buf, cap, pos, pv);
        pos = diag_append_str(buf, cap, pos, " frame_mode=");
        pos = diag_append_u32(buf, cap, pos, fm);
        pos = diag_append_str(buf, cap, pos, " pc_mark_calls=");
        pos = diag_append_u32(buf, cap, pos, mc);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_pc_diag_ex)) {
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
            FX_WEAK_DECL(void, fx_z63_pc_strip_diag, (uint32_t out[4]));
            if (FX_WEAK_HOOK_PRESENT(fx_z63_pc_strip_diag)) {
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
        FX_WEAK_DECL(void, z63_menu2_reg_stats, (uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *));
        FX_WEAK_DECL(void, fx_z63_menu_cat_stats, (const FxZ63PortState *, uint32_t[4], uint32_t[4]));
        uint32_t m_ok = 0u, m_fail = 0u, m_last = 0u, m_lfail = 0u, m_use = 0u;
        uint32_t cat[4] = {0}, decl[4] = {0};
        if (FX_WEAK_HOOK_PRESENT(z63_menu2_reg_stats)) z63_menu2_reg_stats(&m_ok, &m_fail, &m_last, &m_lfail, &m_use);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_menu_cat_stats)) fx_z63_menu_cat_stats(state, cat, decl);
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
            FX_WEAK_DECL(int, z63_svc_video_color_diag, (FxZ63VideoColorDiag *, uint32_t *,
                                                int32_t *, uint32_t *));
            FX_WEAK_DECL(uint32_t, z63_svc_video_color_ui_seq, (void));
            FX_WEAK_DECL(void, z63_svc_video_color_ui_queue_stats, (uint32_t *, uint32_t *));
            FxZ63VideoColorDiag vd;
            memset(&vd, 0, sizeof(vd));
            uint32_t dseq = 0u, afails = 0u, qh = 0u, qt = 0u;
            int32_t arc = 0;
            if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_diag))
                (void)z63_svc_video_color_diag(&vd, &dseq, &arc, &afails);
            if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_ui_queue_stats))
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
                                  FX_WEAK_HOOK_PRESENT(z63_svc_video_color_ui_seq) ? z63_svc_video_color_ui_seq() : 0u);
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
        if (FX_WEAK_HOOK_PRESENT(fx_z63_dehaze_diag))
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
#if FX_Z63_DEV_DIAG
    {
        FX_WEAK_DECL(void, z63_svc_view_assist_diag, (uint32_t *, uint32_t *, uint32_t *,
                                             uint32_t *, uint32_t *,
                                             uint32_t *, uint32_t *));
        FX_WEAK_DECL(const uint8_t *, z63_svc_video_color_view_assist_record, (uint32_t *, uint32_t *));
        FX_WEAK_DECL(void, z63_svc_video_color_va_commit_diag, (uint32_t *, uint32_t *, uint32_t *, int32_t[3]));
        uint32_t ll_cnt = 0u, ll_sel = FX_Z63_MENU2_LIST_NO_SELECTION, ll_slots = 0u;
        for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
            FxZ63Menu2Slot *slot = (FxZ63Menu2Slot *)&state->menu2.slots[i];
            if (slot->in_use && slot->control == FX_Z63_MENU2_CONTROL_LIST) {
                uint32_t t = 0u, s = FX_Z63_MENU2_LIST_NO_SELECTION;
                if (z63_menu2_list_info((FxZ63PortState *)state, slot, &t, &s) &&
                    ll_slots == 0u) {
                    ll_cnt = t;
                    ll_sel = s;
                }
                ++ll_slots;
            }
        }
        uint32_t vp = 0u, vr = 0u, vrej = 0u, vc = 0u, vi = 0u, vgen = 0u;
        uint32_t vctx = UINT32_MAX, vms = UINT32_MAX;
        uint32_t vcm = 0u, vncm = 0u, ven = 0u;
        int32_t vm0[3] = {0, 0, 0};
        int vrec = 0;
        if (FX_WEAK_HOOK_PRESENT(z63_svc_view_assist_diag))
            z63_svc_view_assist_diag(&vp, &vr, &vrej, &vc, &vi, &vctx, &vms);
        if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_view_assist_record)) {
            uint32_t vb = 0u;
            vrec = z63_svc_video_color_view_assist_record(&vb, &vgen) != 0;
        }
        if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_va_commit_diag))
            z63_svc_video_color_va_commit_diag(&vcm, &vncm, &ven, vm0);
        pos = diag_append_str(buf, cap, pos, "\nlut_list=");
        pos = diag_append_u32(buf, cap, pos, ll_cnt);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, ll_sel);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_u32(buf, cap, pos, ll_slots);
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
#endif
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
        FX_WEAK_DECL(void, fx_z63_opengate_classify_diag, (uint32_t out[5]));
        uint32_t cls[5] = {0};
        if (FX_WEAK_HOOK_PRESENT(fx_z63_opengate_classify_diag)) fx_z63_opengate_classify_diag(cls);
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
        FX_WEAK_DECL(void, fx_z63_prores_menu_stats, (uint32_t out[2]));
        uint32_t picks[2] = {0};
        if (FX_WEAK_HOOK_PRESENT(fx_z63_prores_menu_stats)) fx_z63_prores_menu_stats(picks);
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
        FX_WEAK_DECL(uint32_t, fx_z63_worker_heap_reserved, (void));
        FX_WEAK_DECL(uint32_t, fx_z63_boot_pkg_status, (void));
        FX_WEAK_DECL(uint32_t, fx_z63_boot_pkg_bytes, (void));
        FX_WEAK_DECL(uint32_t, fx_z63_boot_pkg_peak_bytes, (void));
        FX_WEAK_DECL(void, fx_z63_boot_pkg_dirent_sample, (uint8_t out8[8]));
        FX_WEAK_DECL(void, fx_z63_card_io_stats, (FxZ63CardIoStats *out));
        FX_WEAK_DECL(void, fx_z63_wt_stats, (FxZ63WorkerTimingStats *out));
        FX_WEAK_DECL(uint32_t, fx_z63_timing_get, (uint32_t slot));
        FX_WEAK_DECL(uint32_t, fx_z63_port_ready_mask, (FxZ63PortState *));
        FX_WEAK_DECL(uint32_t, fx_z63_stock_menu_ready_mask, (void));
        uint32_t hres = FX_WEAK_HOOK_PRESENT(fx_z63_worker_heap_reserved) ? fx_z63_worker_heap_reserved() : 0u;
        pos = diag_append_str(buf, cap, pos, "\nheap_reserved=");
        pos = diag_append_u32(buf, cap, pos, hres);
        pos = diag_append_str(buf, cap, pos, "/");
        pos = diag_append_u32(buf, cap, pos, FX_Z63_PLUGIN_HEAP_BUDGET);
        {
            uint32_t ps = FX_WEAK_HOOK_PRESENT(fx_z63_boot_pkg_status) ? fx_z63_boot_pkg_status() : 0u;
            uint32_t pb = FX_WEAK_HOOK_PRESENT(fx_z63_boot_pkg_bytes) ? fx_z63_boot_pkg_bytes() : 0u;
            uint32_t pp = FX_WEAK_HOOK_PRESENT(fx_z63_boot_pkg_peak_bytes) ? fx_z63_boot_pkg_peak_bytes() : 0u;
            uint32_t tp = FX_WEAK_HOOK_PRESENT(fx_z63_timing_get) ? fx_z63_timing_get(FX_T_PRECAP) : 0u;
            FxZ63CardIoStats cio = {0};
            if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_stats)) fx_z63_card_io_stats(&cio);
            uint32_t prdy = FX_WEAK_HOOK_PRESENT(fx_z63_port_ready_mask) ? fx_z63_port_ready_mask((FxZ63PortState *)state) : 0u;
            uint32_t smr = FX_WEAK_HOOK_PRESENT(fx_z63_stock_menu_ready_mask) ? fx_z63_stock_menu_ready_mask() : 0u;
            uint8_t dt[8] = {0};
            if (FX_WEAK_HOOK_PRESENT(fx_z63_boot_pkg_dirent_sample)) fx_z63_boot_pkg_dirent_sample(dt);
            pos = diag_append_str(buf, cap, pos, "\npkg=");
            pos = diag_append_u32(buf, cap, pos, ps);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, pb);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, pp);
            pos = diag_append_str(buf, cap, pos, " pc=");
            pos = diag_append_u32(buf, cap, pos, tp);
            pos = diag_append_str(buf, cap, pos, " io=");
            pos = diag_append_u32(buf, cap, pos, cio.file_ops);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, cio.read_bytes);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, cio.dir_ops);
            pos = diag_append_str(buf, cap, pos, " pr=");
            pos = diag_append_u32(buf, cap, pos, prdy);
            pos = diag_append_str(buf, cap, pos, " sm=");
            pos = diag_append_u32(buf, cap, pos, smr);
            pos = diag_append_str(buf, cap, pos, " dt=");
            pos = diag_append_hex32(buf, cap, pos,
                (uint32_t)dt[4] | (uint32_t)dt[5] << 8 | (uint32_t)dt[6] << 16 | (uint32_t)dt[7] << 24);
            pos = diag_append_hex32(buf, cap, pos,
                (uint32_t)dt[0] | (uint32_t)dt[1] << 8 | (uint32_t)dt[2] << 16 | (uint32_t)dt[3] << 24);
            FxZ63WorkerTimingStats wt = {0};
            if (FX_WEAK_HOOK_PRESENT(fx_z63_wt_stats)) fx_z63_wt_stats(&wt);
            pos = diag_append_str(buf, cap, pos, " wt=");
            pos = diag_append_u32(buf, cap, pos, wt.run_delay_max_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.open_max_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.read_max_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.close_max_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.admit_max_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.first_run_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.first_load_done_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.last_load_done_ms);
            pos = diag_append_str(buf, cap, pos, ":");
            pos = diag_append_u32(buf, cap, pos, wt.last_enter_ms);
        }
        pos = diag_append_str(buf, cap, pos, "\nfont_armed=");
        pos = diag_append_u32(buf, cap, pos, state->fenestra_adapter.font_armed ? 1u : 0u);
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_i32(buf, cap, pos, state->fenestra_adapter.font_last_result);
        pos = diag_append_str(buf, cap, pos, " font_active=");
        pos = diag_append_u32(buf, cap, pos, atomic_load_explicit(&state->font_active, memory_order_acquire));
        {
            FX_WEAK_DECL(void, fx_z63_assets_font_open_diag, (uint32_t out[3]));
            if (FX_WEAK_HOOK_PRESENT(fx_z63_assets_font_open_diag)) {
                uint32_t fo[3] = {0};
                fx_z63_assets_font_open_diag(fo);
                pos = diag_append_str(buf, cap, pos, " font_open=");
                pos = diag_append_u32(buf, cap, pos, fo[0]);
                pos = diag_append_str(buf, cap, pos, ":");
                pos = diag_append_i32(buf, cap, pos, (int32_t)fo[1]);
                pos = diag_append_str(buf, cap, pos, ":");
                pos = diag_append_u32(buf, cap, pos, fo[2]);
            }
        }
        /* What GATE.CFG really delivered at boot vs. what the gate holds now:
         * separates "the card never had the bit" from "the Port dropped it". */
        pos = diag_append_str(buf, cap, pos, " gate_load=");
        pos = diag_append_i32(buf, cap, pos,
                              (int32_t)atomic_load_explicit(&state->gate_load_rc, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, ":");
        pos = diag_append_hex32(buf, cap, pos,
                                atomic_load_explicit(&state->gate_en_mask_seen, memory_order_relaxed));
        pos = diag_append_str(buf, cap, pos, " en_mask=");
        pos = diag_append_hex32(buf, cap, pos,
                                (uint32_t)state->fenestra_adapter.gate.enabled_mask);
    }
    pos = diag_append_str(buf, cap, pos, "\nassets_log_cave_read=");
    pos = diag_append_u64(buf, cap, pos, state->assets_log_cave_read);
    pos = diag_append_str(buf, cap, pos, "\nassets_log_cave_write=");
    pos = diag_append_u64(buf, cap, pos, state->assets_log_cave_write);
    /* Freeze trail: maintenance tick (33 ms each) and the last noted activity,
     * memory only. DIAG.TXT on the card is refreshed by the existing debounced
     * dump, so after a freeze it shows how long and where the camera ran. */
    pos = diag_append_str(buf, cap, pos, "\ntick=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->maintenance_ticks, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, " last_act=");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->last_act_code, memory_order_relaxed));
    pos = diag_append_str(buf, cap, pos, ":");
    pos = diag_append_u32(buf, cap, pos,
                          atomic_load_explicit(&state->last_act_tick, memory_order_relaxed));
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

static uint32_t read_path_chunk(const char *path, uint64_t offset, uint32_t length,
                                uint8_t *out, uint32_t *actual, uint64_t *total_bytes,
                                uint32_t *crc_out, uint8_t sha_out[32]) {
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return FX_Z63_DEBUG_NOT_READY;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return FX_Z63_DEBUG_NOT_READY;
    uint8_t stack_scratch[FX_Z63_DEBUG_FS_CHUNK];
    uint32_t scratch_cap = 0u;
    uint8_t *scratch = fx_z63_debug_io_scratch(&scratch_cap);
    if (!scratch || scratch_cap < FX_Z63_DEBUG_FS_CHUNK) {
        scratch = stack_scratch;
        scratch_cap = (uint32_t)sizeof(stack_scratch);
    }
    uint64_t pos = 0u;
    uint32_t copied = 0u;
    uint32_t crc = UINT32_C(0xffffffff);
    FxSha256 sha;
    if (sha_out) fx_sha256_init(&sha);
    for (;;) {
        uint32_t got = 0u;
        uint32_t rc = fx_card_boot_read_native(0, fd, scratch, scratch_cap, &got);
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

static int32_t debug_fs_open_read(const char *path) {
    if (debug_fs_read_fd >= 0) {
        if (debug_text_same(debug_fs_read_path, path)) return debug_fs_read_fd;
        debug_fs_read_close_locked();
    }
    const int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return -1;
    debug_fs_read_fd = fd;
    debug_text_copy(debug_fs_read_path, sizeof(debug_fs_read_path), path);
    debug_fs_read_pos = 0u;
    debug_fs_read_pos_valid = 1u;
    return fd;
}

/* Serial read fallback: the stock 64-bit seek ABI is not relied on, so a
 * cached handle is walked sequentially. Chunked devtools reads are strictly
 * increasing, so they keep one handle for the whole transfer. */
static int debug_fs_dir_lookup_size(const char *path, uint64_t *size_out) {
    if (!debug_fs_dir_cache || !debug_fs_dir_cache->valid || !path || !size_out) return 0;
    const uint32_t dir_len = text_len(debug_fs_dir_cache->path);
    const uint32_t path_len = text_len(path);
    if (!dir_len || path_len <= dir_len + 1u) return 0;
    if (memcmp(path, debug_fs_dir_cache->path, dir_len) != 0 || path[dir_len] != '\\') return 0;
    const char *base = path + dir_len + 1u;
    for (uint32_t i = 0u; i < debug_fs_dir_cache->count; ++i) {
        const DebugFsDirEntry *e = &debug_fs_dir_cache->entries[i];
        if (!e->is_dir && debug_text_same(e->name, base)) {
            *size_out = e->size;
            return 1;
        }
    }
    return 0;
}

static int debug_fs_read_scan_size(const char *path) {
    uint64_t cached_size = 0u;
    if (debug_fs_dir_lookup_size(path, &cached_size)) {
        debug_text_copy(debug_fs_size_path, sizeof(debug_fs_size_path), path);
        debug_fs_size_value = cached_size;
        debug_fs_size_at = now_ms();
        debug_fs_size_valid = 1u;
        return 0;
    }
    debug_fs_read_close_locked();
    const int32_t fd = debug_fs_open_read(path);
    if (fd < 0) return 1;
    uint64_t total = 0u;
    uint8_t stack_scratch[FX_Z63_DEBUG_FS_CHUNK];
    uint32_t scratch_cap = 0u;
    uint8_t *scratch = fx_z63_debug_io_scratch(&scratch_cap);
    if (!scratch || scratch_cap < FX_Z63_DEBUG_FS_CHUNK) {
        scratch = stack_scratch;
        scratch_cap = (uint32_t)sizeof(stack_scratch);
    }
    for (;;) {
        uint32_t got = 0u;
        if (fx_card_boot_read_native(0, fd, scratch, scratch_cap, &got) != 0u) {
            debug_fs_read_close_locked();
            return -1;
        }
        if (!got) break;
        total += got;
    }
    /* No idle handle: the next read reopens the file at its own offset. */
    debug_fs_read_close_locked();
    debug_text_copy(debug_fs_size_path, sizeof(debug_fs_size_path), path);
    debug_fs_size_value = total;
    debug_fs_size_at = now_ms();
    debug_fs_size_valid = 1u;
    return 0;
}

static int native_stat(void *ctx, const char *rel, uint64_t *size) {
    (void)ctx;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    if (!debug_fs_size_valid || !debug_text_same(debug_fs_size_path, path)) {
        const int rc = debug_fs_read_scan_size(path);
        if (rc < 0) return -1;
        if (rc == 1) return 1;
    }
    if (size) *size = debug_fs_size_value;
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
    if (!debug_fs_size_valid || !debug_text_same(debug_fs_size_path, path)) {
        uint64_t cached_size = 0u;
        if (debug_fs_dir_lookup_size(path, &cached_size)) {
            debug_text_copy(debug_fs_size_path, sizeof(debug_fs_size_path), path);
            debug_fs_size_value = cached_size;
            debug_fs_size_at = now_ms();
            debug_fs_size_valid = 1u;
        } else if (length >= FX_Z63_DEBUG_FS_CHUNK &&
                   (offset == 0u ||
                    (debug_fs_read_fd >= 0 && debug_fs_read_pos_valid &&
                     debug_fs_read_pos == offset &&
                     debug_text_same(debug_fs_read_path, path)))) {
            /* Stream directly without a separate full-file size-scan pass. */
            int32_t fd = debug_fs_open_read(path);
            if (fd < 0) return 1;
            uint32_t copied = 0u;
            while (copied < length) {
                uint32_t got = 0u;
                const uint32_t rc = fx_card_boot_read_native(0, fd, out + copied, length - copied, &got);
                if (rc != 0u) { debug_fs_read_close_locked(); return -1; }
                if (!got) break;
                if (got > length - copied) { debug_fs_read_close_locked(); return -1; }
                copied += got;
                debug_fs_read_pos += got;
            }
            if (copied < length) {
                const uint64_t final_size = debug_fs_read_pos;
                debug_fs_read_close_locked();
                debug_text_copy(debug_fs_size_path, sizeof(debug_fs_size_path), path);
                debug_fs_size_value = final_size;
                debug_fs_size_at = now_ms();
                debug_fs_size_valid = 1u;
                *total = final_size;
            } else {
                *total = 0u;
            }
            *actual = copied;
            return 0;
        } else {
            const int rc = debug_fs_read_scan_size(path);
            if (rc < 0) return -1;
            if (rc == 1) return 1;
        }
    }
    const uint64_t size = debug_fs_size_value;
    int32_t fd = debug_fs_open_read(path);
    if (fd < 0) return 1;
    if (!debug_fs_read_pos_valid || debug_fs_read_pos != offset) {
        /* Reopen and skip forward; a backward jump restarts at zero. */
        debug_fs_read_close_locked();
        fd = debug_fs_open_read(path);
        if (fd < 0) return 1;
        uint64_t skip = offset;
        uint8_t stack_discard[FX_Z63_DEBUG_FS_CHUNK];
        uint32_t discard_cap = 0u;
        uint8_t *discard = fx_z63_debug_io_scratch(&discard_cap);
        if (!discard || discard_cap < FX_Z63_DEBUG_FS_CHUNK) {
            discard = stack_discard;
            discard_cap = (uint32_t)sizeof(stack_discard);
        }
        while (skip) {
            uint32_t want = skip > discard_cap ? discard_cap : (uint32_t)skip;
            uint32_t got = 0u;
            if (fx_card_boot_read_native(0, fd, discard, want, &got) != 0u) {
                debug_fs_read_close_locked();
                return -1;
            }
            if (!got) break;
            if (got > want) { debug_fs_read_close_locked(); return -1; }
            skip -= got;
            debug_fs_read_pos += got;
        }
        if (debug_fs_read_pos != offset) {
            *actual = 0u;
            *total = size;
            return 0;
        }
    }
    uint32_t copied = 0u;
    while (copied < length && offset + copied < size) {
        uint32_t want = length - copied;
        const uint64_t remain = size - (offset + copied);
        if (want > remain) want = (uint32_t)remain;
        uint32_t got = 0u;
        const uint32_t rc = fx_card_boot_read_native(0, fd, out + copied, want, &got);
        if (rc != 0u) { debug_fs_read_close_locked(); return -1; }
        if (!got) break;
        if (got > want) { debug_fs_read_close_locked(); return -1; }
        copied += got;
        debug_fs_read_pos += got;
    }
    if (offset + copied >= size) debug_fs_read_close_locked();
    *actual = copied;
    *total = size;
    return 0;
}

static int native_write_begin(void *ctx, const char *rel, uint64_t total) {
    (void)ctx;
    (void)total;
    if (debug_fs_write_fd >= 0) return 1;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return 1;
    const int32_t fd = fx_z63_journal_native_open(path, DEBUG_FS_OPEN_WRITE, FX_Z63_WRITE_ATTR);
    if (fd < 0) return 1;
    debug_fs_write_fd = fd;
    debug_fs_invalidate_dirs();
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
    if (debug_fs_write_fd < 0) return 1;
    const uint32_t closed = fx_card_boot_close(0, debug_fs_write_fd);
    debug_fs_write_fd = -1;
    debug_fs_invalidate_dirs();
    return closed == 0u ? 0 : 1;
}

static int native_abort_write(void *ctx, const char *rel) {
    (void)ctx;
    if (debug_fs_write_fd >= 0) {
        (void)fx_card_boot_close(0, debug_fs_write_fd);
        debug_fs_write_fd = -1;
    }
    debug_fs_invalidate_dirs();
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (native_cards_path(rel, path, sizeof(path))) {
        debug_fs_read_evict(path);
        (void)fx_z63_journal_native_remove(path);
    }
    return 0;
}

static int native_rename_path(void *ctx, const char *from, const char *to) {
    (void)ctx;
    char src[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    char dst[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(from, src, sizeof(src)) ||
        !native_cards_path(to, dst, sizeof(dst)))
        return -1;
    debug_fs_invalidate_dirs();
    debug_fs_read_evict(src);
    debug_fs_read_evict(dst);
    return fx_z63_pixel_card_rename(src, dst) == 0u ? 0 : -1;
}

static int native_remove_path(void *ctx, const char *rel) {
    (void)ctx;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    debug_fs_invalidate_dirs();
    debug_fs_read_evict(path);
    return fx_z63_journal_native_remove(path) == 0u ? 0 : -1;
}

static int native_ensure_dir(void *ctx, const char *rel) {
    (void)ctx;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(rel, path, sizeof(path))) return -1;
    debug_fs_invalidate_dirs();
    if (FX_WEAK_HOOK_PRESENT(fx_z63_directory_open) && FX_WEAK_HOOK_PRESENT(fx_z63_directory_close)) {
        int32_t directory = -1;
        if (fx_z63_directory_open(path, &directory) == 0u && directory >= 0) {
            (void)fx_z63_directory_close(directory);
            return 0;
        }
    }
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_mkdir)) (void)fx_z63_card_mkdir(path);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_directory_open) && FX_WEAK_HOOK_PRESENT(fx_z63_directory_close)) {
        int32_t directory = -1;
        if (fx_z63_directory_open(path, &directory) == 0u && directory >= 0) {
            (void)fx_z63_directory_close(directory);
            return 0;
        }
    }
    return -1;
}

/* Fill the single-entry directory cache with one open and one forward pass.
 * cardfs calls list_dir with increasing indices for one page/list; the cache
 * turns that (and every BACKUP scan) into memory lookups. */
static uint32_t dir_cache_bytes(uint32_t capacity) {
    return (uint32_t)(sizeof(DebugFsDirCache) + capacity * sizeof(DebugFsDirEntry));
}
static int dir_cache_grow(uint32_t count) {
    const uint32_t capacity = debug_fs_dir_cache->capacity * 2u;
    if (capacity > FX_Z63_DEBUG_DIR_CACHE_MAX) return 0;
    DebugFsDirCache *larger = fx_card_boot_allocate(0, dir_cache_bytes(capacity));
    if (!larger) return 0;
    memcpy(larger, debug_fs_dir_cache, dir_cache_bytes(count));
    larger->capacity = capacity;
    fx_card_boot_release(0, debug_fs_dir_cache);
    debug_fs_dir_cache = larger;
    return 1;
}
static int native_dir_cache_load(const char *path) {
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_directory_open) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_next) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_close))
        return -1;
    if (!debug_fs_dir_cache) {
        debug_fs_dir_cache = fx_card_boot_allocate(0, dir_cache_bytes(FX_Z63_DEBUG_DIR_CACHE_MIN));
        if (!debug_fs_dir_cache) return -1;
        memset(debug_fs_dir_cache, 0, sizeof(*debug_fs_dir_cache));
        debug_fs_dir_cache->capacity = FX_Z63_DEBUG_DIR_CACHE_MIN;
    }
    int32_t directory = -1;
    const uint32_t opened = fx_z63_directory_open(path, &directory);
    if (opened != 0u || directory < 0) return 1;
    uint32_t count = 0u;
    int result = 0;
    uint8_t raw[0x220] __attribute__((aligned(8)));
    for (;;) {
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
        const uint32_t nlen = text_len(entry);
        if (!nlen || nlen >= FX_Z63_DEBUG_FS_MAX_NAME) continue;
        if (count >= debug_fs_dir_cache->capacity && !dir_cache_grow(count)) { result = -1; break; }
        DebugFsDirEntry *slot = &debug_fs_dir_cache->entries[count++];
        memset(slot, 0, sizeof(*slot));
        memcpy(slot->name, entry, nlen + 1u);
        slot->size = read_u64_le(raw + 0x218);
        slot->is_dir = (attr & 0x10u) ? 1u : 0u;
    }
    (void)fx_z63_directory_close(directory);
    if (result != 0) {
        debug_fs_invalidate_dirs();
        return result;
    }
    debug_text_copy(debug_fs_dir_cache->path, sizeof(debug_fs_dir_cache->path), path);
    debug_fs_dir_cache->count = count;
    debug_fs_dir_cache->valid = 1u;
    return 0;
}

static int native_list_dir(void *ctx, const char *dir, uint32_t index,
                           char *name, uint32_t name_capacity, uint64_t *size,
                           uint32_t *is_dir) {
    (void)ctx;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_directory_open) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_next) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_close))
        return -1;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(dir && dir[0] ? dir : "", path, sizeof(path))) return -1;
    if (!debug_fs_dir_cache || !debug_fs_dir_cache->valid ||
        !debug_text_same(debug_fs_dir_cache->path, path)) {
        const int loaded = native_dir_cache_load(path);
        if (loaded != 0) return loaded;
    }
    if (index >= debug_fs_dir_cache->count) return 1;
    const DebugFsDirEntry *entry = &debug_fs_dir_cache->entries[index];
    const uint32_t nlen = text_len(entry->name);
    if (!name || nlen + 1u > name_capacity) return 1;
    memcpy(name, entry->name, nlen + 1u);
    if (size) *size = entry->size;
    if (is_dir) *is_dir = entry->is_dir;
    return 0;
}

static int native_audit_append(void *ctx, const char *line, uint32_t length) {
    (void)ctx;
    if (!line || !length || length > 256u) return -1;
    const uint32_t cap = FX_Z63_DEBUG_AUDIT_BUF_BYTES;
    uint32_t scratch_cap = 0u;
    uint8_t *buf = fx_z63_debug_io_scratch(&scratch_cap);
    int owned = 0;
    if (!buf || scratch_cap < cap) {
        buf = fx_card_boot_allocate(0, cap);
        if (!buf) return -1;
        owned = 1;
    }
    uint32_t have = 0u;
    const char audit_path[] = DEBUG_CARD_PREFIX "AUDIT.LOG";
    int32_t fd = fx_card_boot_open(0, audit_path, FX_TEXT_READ);
    if (fd >= 0) {
        while (have < cap) {
            uint32_t got = 0u;
            if (fx_card_boot_read_native(0, fd, buf + have,
                                         cap - have, &got) != 0u || !got)
                break;
            have += got;
        }
        (void)fx_card_boot_close(0, fd);
    }
    if (have + length > cap) {
        uint32_t drop = have + length - cap;
        while (drop < have && buf[drop] != '\n') ++drop;
        if (drop < have) ++drop;
        const uint32_t keep = have - drop;
        memmove(buf, buf + drop, keep);
        have = keep;
    }
    memcpy(buf + have, line, length);
    have += length;
    fd = fx_z63_journal_native_open(audit_path, DEBUG_FS_OPEN_WRITE, FX_Z63_WRITE_ATTR);
    if (fd < 0) {
        if (owned) fx_card_boot_release(0, buf);
        return -1;
    }
    uint32_t written = 0u;
    const uint32_t rc = fx_z63_journal_native_write(
        fd, buf, have, &written, 0);
    (void)fx_card_boot_close(0, fd);
    if (owned) fx_card_boot_release(0, buf);
    debug_fs_invalidate_dirs();
    debug_fs_read_evict(audit_path);
    return (rc == 0u && written == have) ? 0 : -1;
}

static uint32_t native_now_ms(void *ctx) {
    (void)ctx;
    return now_ms();
}

static uint32_t native_mutation_gate(void *ctx) {
    FxZ63PortState *state = (FxZ63PortState *)ctx;
    if (!state || fx_card_port_boot_aborted() || !fx_card_port_card_mounted() ||
        !atomic_load_explicit(&state->app_ready, memory_order_acquire))
        return FX_Z63_DEBUG_NOT_READY;
    if (fx_z63_item51_record_busy()) return FX_Z63_DEBUG_BUSY;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_write_power_ok) && !fx_z63_card_write_power_ok())
        return FX_Z63_DEBUG_LOW_POWER;
    return FX_Z63_DEBUG_OK;
}

static int native_scan_timed_out(uint32_t started) {
    return (uint32_t)(now_ms() - started) > FX_Z63_DEBUG_FS_SCAN_BUDGET_MS;
}

/* One open and one forward pass per directory, with a wall-clock budget so a
 * slow/failing media subsystem cannot pin the worker in an unbounded scan. */
static uint32_t native_scan_total(const char *dir, uint32_t depth,
                                  uint64_t *sum, uint32_t *seen_entries,
                                  uint32_t started) {
    if (native_scan_timed_out(started)) return FX_Z63_DEBUG_TIMEOUT;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_directory_open) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_next) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_close))
        return FX_Z63_DEBUG_UNSUPPORTED;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    if (!native_cards_path(dir && dir[0] ? dir : "", path, sizeof(path)))
        return FX_Z63_DEBUG_BOUNDS;
    int32_t directory = -1;
    const uint32_t opened = fx_z63_directory_open(path, &directory);
    if (opened != 0u || directory < 0) return FX_Z63_DEBUG_NOT_READY;
    uint8_t raw[0x220] __attribute__((aligned(8)));
    uint32_t result = FX_Z63_DEBUG_OK;
    for (;;) {
        if (native_scan_timed_out(started)) { result = FX_Z63_DEBUG_TIMEOUT; break; }
        memset(raw, 0, sizeof(raw));
        const uint32_t status = fx_z63_directory_next(directory, raw);
        if (status == UINT32_C(0x80000030)) break;
        if (status != 0u) { result = FX_Z63_DEBUG_NOT_READY; break; }
        const uint8_t attr = raw[0x20e];
        if (attr & 0x08u) continue;
        char name[64];
        if (!native_dirent_name(raw, name, sizeof(name))) continue;
        if ((name[0] == '.' && name[1] == 0) ||
            (name[0] == '.' && name[1] == '.' && name[2] == 0))
            continue;
        if (++*seen_entries > 16384u) { result = FX_Z63_DEBUG_BOUNDS; break; }
        if (attr & 0x10u) {
            if (depth >= 4u) continue;
            char child[FX_Z63_DEBUG_FS_PATH_MAX];
            uint32_t dlen = 0u;
            while (dir && dir[dlen]) ++dlen;
            uint32_t nlen = 0u;
            while (name[nlen]) ++nlen;
            if (dlen + 1u + nlen >= sizeof(child)) { result = FX_Z63_DEBUG_BOUNDS; break; }
            if (dlen) {
                memcpy(child, dir, dlen);
                child[dlen] = '/';
                memcpy(child + dlen + 1u, name, nlen + 1u);
            } else {
                memcpy(child, name, nlen + 1u);
            }
            const uint32_t child_rc = native_scan_total(child, depth + 1u, sum,
                                                        seen_entries, started);
            if (child_rc != FX_Z63_DEBUG_OK) { result = child_rc; break; }
        } else {
            const uint64_t size = read_u64_le(raw + 0x218);
            if (*sum > UINT64_MAX - size) {
                result = FX_Z63_DEBUG_NO_SPACE;
                break;
            }
            *sum += size;
        }
    }
    (void)fx_z63_directory_close(directory);
    return result;
}

static uint32_t native_total_bytes_ex(void *ctx, uint64_t *used) {
    (void)ctx;
    if (!used) return FX_Z63_DEBUG_ARGUMENT;
    uint64_t sum = 0u;
    uint32_t seen = 0u;
    const uint32_t started = now_ms();
    const uint32_t rc = native_scan_total("", 0u, &sum, &seen, started);
    if (rc != FX_Z63_DEBUG_OK) return rc;
    *used = sum;
    return FX_Z63_DEBUG_OK;
}

static uint64_t native_total_bytes(void *ctx) {
    uint64_t used = 0u;
    return native_total_bytes_ex(ctx, &used) == FX_Z63_DEBUG_OK ? used : UINT64_MAX;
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
    io.total_bytes_ex = native_total_bytes_ex;
    return io;
}

/* Exported so the control/bridge layer can keep card transactions under
 * debug_card_lock and let background revokes ask them to yield via epoch. */
int fx_z63_debug_card_lock(FxZ63PortState *state) {
    return state ? lock_card(state) : 0;
}
void fx_z63_debug_card_unlock(FxZ63PortState *state) {
    if (state) unlock_card(state);
}
uint32_t fx_z63_debug_fs_epoch(void) {
    return atomic_load_explicit(&debug_fs_abort_epoch, memory_order_acquire);
}

/* Called with debug_lock held from revoke/disable/session-change/shutdown.
 * Never sleeps on the card: it bumps the epoch (so an in-flight operation is
 * discarded on return), records a pending cleanup and tries the card lock
 * once without waiting. A later card-lock user finishes the TMP removal and
 * closes any cached handle; shutdown is never held up by slow media. */
void fx_z63_debug_fs_abort(FxZ63PortState *state) {
    if (!state) return;
    atomic_fetch_add_explicit(&debug_fs_abort_epoch, 1u, memory_order_acq_rel);
    atomic_store_explicit(&debug_fs_abort_pending, 1u, memory_order_release);
}

/* Try the card lock once without waiting; an active card owner drains the
 * pending abort at unlock_card. Never sleeps, safe outside debug_lock. */
void fx_z63_debug_fs_drain(FxZ63PortState *state) {
    if (!state) return;
    if (!atomic_load_explicit(&debug_fs_abort_pending, memory_order_acquire) &&
        !pending_abort[0])
        return;
    if (atomic_exchange_explicit(&state->debug_card_lock, 1u, memory_order_acquire))
        return;
    debug_fs_drain_pending(state);
    unlock(state);
}

/* Called with debug_card_lock held: drop a TMP an earlier abort could not. */
static void drain_pending_abort(FxZ63PortState *state) {
    if (!pending_abort[0]) return;
    FxZ63CardFsIo io = debug_cardfs_io(state);
    if (io.abort_write) (void)io.abort_write(io.ctx, pending_abort);
    pending_abort[0] = 0;
}

/* Called with debug_card_lock held: retire every session-scoped handle/cache
 * and finish any upload abort a revoke could not wait for. */
static void debug_fs_drain_pending(FxZ63PortState *state) {
    if (atomic_load_explicit(&debug_fs_dir_release_pending, memory_order_acquire))
        debug_fs_dir_cache_free_locked();
    const int had_pending =
        atomic_load_explicit(&debug_fs_abort_pending, memory_order_acquire) != 0u;
    if (!had_pending && !pending_abort[0]) return;
    atomic_store_explicit(&debug_fs_abort_pending, 0u, memory_order_release);
    debug_fs_dir_cache_free_locked();
    debug_fs_read_close_locked();
    debug_fs_size_clear();
    if (debug_fs_write_fd >= 0) {
        (void)fx_card_boot_close(0, debug_fs_write_fd);
        debug_fs_write_fd = -1;
    }
    if (!state) {
        pending_abort[0] = 0;
        return;
    }
    drain_pending_abort(state);
    if (state->debug.card_fs.active) {
        FxZ63CardFsIo io = debug_cardfs_io(state);
        (void)fx_z63_cardfs_write_abort(&state->debug.card_fs, &io);
    }
    memset(&state->debug.fs_write, 0, sizeof(state->debug.fs_write));
}

static uint32_t probe_diag_dump(void *context, uint32_t flags, FxZ63DebugDiagInfo *out) {
    FxZ63PortState *state = context;
    (void)flags;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted() ||
        !atomic_load_explicit(&state->app_ready, memory_order_acquire))
        return diag_store_failed(state, 1u);
    /* Transient allocation avoids keeping 6 KiB of permanent BSS in Port RAM
     * when DIAG.TXT is not actively being written. */
    char *text = fx_card_boot_allocate(0, FX_Z63_DIAG_TEXT_BYTES);
    if (!text) return diag_store_failed(state, 2u);
    const uint32_t len = diag_build(state, text, FX_Z63_DIAG_TEXT_BYTES);
    if (len == 0u || len + 1u >= FX_Z63_DIAG_TEXT_BYTES) {
        fx_card_boot_release(0, text);
        return diag_store_failed(state, 2u);
    }
    /* Stock never rewrites DIAG.TXT in place: create a fresh .NEW entry so the
     * create-commit path flushes on close, verify it from the card and only
     * then replace the live diagnostic with a rename. A failure leaves the
     * previous DIAG.TXT untouched. */
    (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
    int32_t fd = fx_z63_journal_native_open(DEBUG_DIAG_TEMP_PATH, DEBUG_DIAG_OPEN_CREATE, 0u);
    if (fd < 0) {
        fx_card_boot_release(0, text);
        return diag_store_failed(state, 3u);
    }
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, len, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    if (rc != 0u || written != len || closed != 0u) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        fx_card_boot_release(0, text);
        return diag_store_failed(state, 4u);
    }
    fd = fx_card_boot_open(0, DEBUG_DIAG_TEMP_PATH, FX_TEXT_READ);
    if (fd < 0) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        fx_card_boot_release(0, text);
        return FX_Z63_DEBUG_NOT_READY;
    }
    char verify[1024];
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
        fx_card_boot_release(0, text);
        return diag_store_failed(state, 5u);
    }
    int old_exists = 0;
    fd = fx_card_boot_open(0, DEBUG_DIAG_PATH, FX_TEXT_READ);
    if (fd >= 0) {
        (void)fx_card_boot_close(0, fd);
        old_exists = 1;
    }
    if (old_exists && fx_z63_journal_native_remove(DEBUG_DIAG_PATH) != 0u) {
        (void)fx_z63_journal_native_remove(DEBUG_DIAG_TEMP_PATH);
        fx_card_boot_release(0, text);
        return diag_store_failed(state, 6u);
    }
    rc = fx_z63_pixel_card_rename(DEBUG_DIAG_TEMP_PATH, DEBUG_DIAG_PATH);
    if (rc != 0u) {
        /* The live name is free; put the verified temp back under its name. */
        if (fx_z63_pixel_card_rename(DEBUG_DIAG_TEMP_PATH, DEBUG_DIAG_PATH) != 0u) {
            fx_card_boot_release(0, text);
            return diag_store_failed(state, 7u);
        }
    }
    debug_diag_step = 0u;
    out->total_bytes = len;
    out->crc32 = fx_z63_debug_crc32_final(
        fx_z63_debug_crc32_update(UINT32_C(0xffffffff), (const uint8_t *)text, len));
    out->dumped = 1u;
    out->reserved = 0u;
    fx_card_boot_release(0, text);
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_diag_dump_now(FxZ63PortState *context) {
    FxZ63DebugDiagInfo out;
    memset(&out, 0, sizeof(out));
    return probe_diag_dump(context, 0u, &out);
}

static uint32_t probe_diag_read(void *context, uint32_t offset, uint32_t length,
                                uint8_t *out, uint32_t *actual, uint32_t *total_bytes,
                                uint32_t *crc32) {
    FxZ63PortState *state = context;
    if (!state || fx_card_port_boot_aborted() || !fx_card_port_card_mounted() ||
        !atomic_load_explicit(&state->app_ready, memory_order_acquire))
        return FX_Z63_DEBUG_NOT_READY;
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
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    debug_fs_size_clear();
    const uint32_t result = fx_z63_cardfs_stat(&io, name, out);
    if (result == FX_Z63_DEBUG_OK && out->exists) {
        char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
        if (native_cards_path(name, path, sizeof(path))) {
            debug_text_copy(debug_fs_size_path, sizeof(debug_fs_size_path), path);
            debug_fs_size_value = out->size;
            debug_fs_size_at = now_ms();
            debug_fs_size_valid = 1u;
        }
    }
    unlock_card(state);
    return result;
}

static uint32_t probe_fs_read_chunk(void *context, const char *name, uint64_t offset,
                                    uint32_t length, uint8_t *out, uint32_t *actual,
                                    uint64_t *total_bytes) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out || !actual || !total_bytes) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t len = (uint32_t)text_len(name);
    if (!fx_z63_debug_fs_valid_path(name, len, 0)) return FX_Z63_DEBUG_DENIED;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    if (!offset && (uint32_t)(now_ms() - debug_fs_size_at) > FX_Z63_DEBUG_FS_SIZE_FRESH_MS)
        debug_fs_size_clear();
    const uint32_t result = fx_z63_cardfs_read_chunk(
        &io, name, offset, length, out, actual, total_bytes);
    unlock_card(state);
    return result;
}

static uint32_t probe_fs_write_begin(void *context, const char *name, uint64_t total_bytes) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name) return FX_Z63_DEBUG_ARGUMENT;
    /* debug_card_lock is held by fx_z63_debug_control_call for FS_WRITE_*. */
    drain_pending_abort(state);
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_write_begin(
        &state->debug.card_fs, &io, name, total_bytes);
}

static uint32_t probe_fs_write_chunk(void *context, const char *name, const uint8_t *data,
                                     uint32_t bytes) {
    (void)name;
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !data || !bytes) return FX_Z63_DEBUG_ARGUMENT;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_write_chunk(
        &state->debug.card_fs, &io, data, bytes);
}

static uint32_t probe_fs_write_abort(void *context, const char *name) {
    (void)name;
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state) return FX_Z63_DEBUG_ARGUMENT;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    return fx_z63_cardfs_write_abort(&state->debug.card_fs, &io);
}

static uint32_t probe_fs_write_commit(void *context, const char *name, FxZ63DebugFsStat *out) {
    (void)name;
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const FxZ63DebugFsWriteState *ws = &state->debug.fs_write;
    return fx_z63_cardfs_write_commit(
        &state->debug.card_fs, &io, ws->expected_crc32, ws->check_mode,
        ws->expected_sha256, out);
}

uint32_t fx_z63_debug_raw_dir_page(FxZ63PortState *state, const char *dir, uint32_t cursor,
                                   uint32_t limit, FxZ63DebugFsListEntry *entries,
                                   uint32_t *count, uint32_t *total) {
    if (!state || !entries || !count || !total) return FX_Z63_DEBUG_ARGUMENT;
    *count = 0u;
    *total = 0u;
    const uint32_t dlen = dir ? text_len(dir) : 0u;
    if (!fx_z63_debug_fs_valid_dir(dir ? dir : "", dlen, 0))
        return FX_Z63_DEBUG_DENIED;
    if (!limit || limit > FX_Z63_DEBUG_RAW_DIR_PAGE) return FX_Z63_DEBUG_ARGUMENT;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_directory_open) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_next) || !FX_WEAK_HOOK_PRESENT(fx_z63_directory_close))
        return FX_Z63_DEBUG_UNSUPPORTED;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    char path[FX_Z63_DEBUG_FS_PATH_MAX + 16u];
    uint32_t result = FX_Z63_DEBUG_OK;
    if (!native_cards_path(dlen ? dir : "", path, sizeof(path))) {
        result = FX_Z63_DEBUG_DENIED;
    } else {
        if (!cursor) debug_fs_invalidate_dirs();
        if (!debug_fs_dir_cache || !debug_fs_dir_cache->valid ||
            !debug_text_same(debug_fs_dir_cache->path, path)) {
            const int loaded = native_dir_cache_load(path);
            if (loaded < 0) result = FX_Z63_DEBUG_NOT_READY;
            else if (loaded > 0) {
                /* Directory does not exist: return empty page cleanly. */
                unlock_card(state);
                return FX_Z63_DEBUG_OK;
            }
        }
        if (result == FX_Z63_DEBUG_OK && debug_fs_dir_cache && debug_fs_dir_cache->valid) {
            *total = debug_fs_dir_cache->count;
            uint32_t n = 0u;
            for (uint32_t i = cursor; i < debug_fs_dir_cache->count && n < limit; ++i) {
                const DebugFsDirEntry *src = &debug_fs_dir_cache->entries[i];
                FxZ63DebugFsListEntry *dst = &entries[n++];
                memset(dst, 0, sizeof(*dst));
                debug_text_copy(dst->name, sizeof(dst->name), src->name);
                dst->size = src->size;
                dst->flags = src->is_dir ? 1u : 0u;
            }
            *count = n;
        }
    }
    unlock_card(state);
    return result;
}

#if !defined(FX_Z63_PORT_SLIM_DEBUG)
static uint32_t probe_fs_list(void *context, const char *dir, uint32_t cursor,
                              uint32_t limit, FxZ63DebugFsListEntry *entries,
                              uint32_t *count, uint32_t *total) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !entries || !count || !total) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    if (!cursor) debug_fs_invalidate_dirs(); /* page zero always sees the card */
    const uint32_t result = fx_z63_cardfs_list(&io, dir ? dir : "", cursor, limit,
                                               entries, count, total);
    unlock_card(state);
    return result;
}
#endif

static uint32_t probe_fs_delete(void *context, const char *name,
                                FxZ63DebugFlagResult *out) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_delete(
        &state->debug.card_fs, &io, name, out);
    unlock_card(state);
    return result;
}

#if !defined(FX_Z63_PORT_SLIM_DEBUG)
static uint32_t probe_fs_backups(void *context, const char *filter, uint32_t cursor,
                                 uint32_t limit, FxZ63DebugBackupRecord *entries,
                                 uint32_t *count, uint32_t *total) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !entries || !count || !total) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    if (!cursor) debug_fs_invalidate_dirs();
    const uint32_t result = fx_z63_cardfs_backups(&io, filter, cursor, limit,
                                                  entries, count, total);
    unlock_card(state);
    return result;
}
#endif

static uint32_t probe_fs_rollback(void *context, const char *name,
                                  FxZ63DebugFsStat *out) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !name || !out) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_rollback(
        &state->debug.card_fs, &io, name, out);
    unlock_card(state);
    return result;
}

static uint32_t probe_fs_audit_read(void *context, uint64_t offset, uint32_t length,
                                    uint8_t *out, uint32_t *actual, uint64_t *total) {
    FxZ63PortState *state = (FxZ63PortState *)context;
    if (!state || !out || !actual || !total) return FX_Z63_DEBUG_ARGUMENT;
    if (!lock_card(state)) return FX_Z63_DEBUG_BUSY;
    const FxZ63CardFsIo io = debug_cardfs_io(state);
    const uint32_t result = fx_z63_cardfs_audit_read(
        &io, offset, length, out, actual, total);
    unlock_card(state);
    return result;
}

static uint32_t probe_ui_tap(void *context, uint32_t norm_x, uint32_t norm_y,
                             uint32_t action, FxZ63DebugUiTap *out) {
    FxZ63PortState *state = context;
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    /* C2.01 touch injection address is intentionally unconfirmed. Never call blindly. */
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_ui_tap_preimage_ok) || !fx_z63_ui_tap_preimage_ok())
        return FX_Z63_DEBUG_UNSUPPORTED;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_ui_tap_inject) || !fx_z63_ui_tap_inject(norm_x, norm_y, action))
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
    if (!state->debug.preimage_ok || !fx_z63_debug_runtime_words_ok())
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
                 ((FX_WEAK_HOOK_PRESENT(fx_z63_ui_tap_preimage_ok) && fx_z63_ui_tap_preimage_ok())
                      ? FX_Z63_DEBUG_UI_FLAG_TAP_CONFIRMED
                      : 0u) |
                 (state->debug.preimage_ok ? FX_Z63_DEBUG_UI_FLAG_GOTO_CONFIRMED : 0u) |
                 (state->debug.preimage_ok ? FX_Z63_DEBUG_UI_FLAG_KEY_CONFIRMED : 0u);
    return FX_Z63_DEBUG_OK;
}


void fx_z63_debug_fill_backend(FxZ63PortState *state, FxZ63DebugBackend *backend) {
    if (!backend) return;
    FxZ63DebugBackend b = {
        state, probe_time, probe_registers, probe_read_memory,
        probe_module_count, probe_module_get, probe_menu,
        probe_remote_key, probe_remote_toggle, probe_remote_test, probe_probe_allowed,
        probe_gate_get, probe_gate_set, probe_diag_dump, probe_diag_read, probe_flag_clear,
        probe_fs_stat, probe_fs_read_chunk,
        probe_fs_write_begin, probe_fs_write_chunk, probe_fs_write_commit, probe_fs_write_abort,
        probe_ui_tap, probe_ui_goto, probe_ui_state,
#if !defined(FX_Z63_PORT_SLIM_DEBUG)
        probe_fs_list,
#else
        0,
#endif
        probe_fs_delete,
#if !defined(FX_Z63_PORT_SLIM_DEBUG)
        probe_fs_backups,
#else
        0,
#endif
        probe_fs_rollback,
        probe_fs_audit_read,
        probe_plugin_result_count, probe_plugin_result_get,
        probe_stack_water,
    };
    *backend = b;
}
