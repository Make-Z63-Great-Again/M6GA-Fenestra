#include "storage_paths.h"
#include "port.h"
#include "debug_bridge.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_startup_files.h"
#include "fenestra_memory.h"
#include "movie_trace.h"
#include "fenestra_gate.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"
#include "boot_timing.h"
#include "fn3.h"
#include "catalog.h"

/* Present only in the ProRes-enabled Port build. */
extern void fx_z63_prores_service(FxZ63PortState *) __attribute__((weak));
extern void fx_z63_nvm_poll(uint64_t, int) __attribute__((weak));
extern void fx_z63_nvm_on_app_ready(void) __attribute__((weak));
extern void fx_z63_nvm_shutdown(void) __attribute__((weak));
extern uint32_t fx_z63_diag_dump_now(void *) __attribute__((weak));
extern void fx_z63_photo_waveform_persist_poll(FxZ63PortState *) __attribute__((weak));

/* One lifetime-covered Port tick: runs from the persistent settings worker for
 * the whole attach, independent of module workers. */
void fx_z63_startup_maintenance(FxZ63PortState *state) {
    if (state) atomic_fetch_add_explicit(&state->maintenance_ticks, 1u, memory_order_relaxed);
    if (!state) return;
    fx_z63_residents_tick(state);
    const uint64_t active = state->started_wlm;
    if (active & z63_wlm_bit(Z63_FEATURE_GYRO_GCSV)) fx_z63_gyro_tick(state);
    if ((active & z63_wlm_bit(Z63_FEATURE_PRO_RES_CTRL)) && fx_z63_prores_service)
        fx_z63_prores_service(state);
    if (active & z63_wlm_bit(Z63_FEATURE_R3D_NE)) (void)fx_z63_fenestra_gate_r3d_retry(state);
    if (active & z63_wlm_bit(Z63_FEATURE_THERMAL_STOP)) fx_z63_movie_trace_tick(state);
    if (atomic_load_explicit(&state->app_ready, memory_order_acquire) && fx_z63_nvm_poll)
        fx_z63_nvm_poll(0u, 0);
    if (atomic_load_explicit(&state->app_ready, memory_order_acquire) && fx_z63_photo_waveform_persist_poll)
        fx_z63_photo_waveform_persist_poll(state);
}

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_card_port_attachment_ready(void);
extern int fx_card_port_app_ready(void) __attribute__((weak));
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
extern uint32_t fx_z63_journal_native_remove(const char *);

#define INTERRUPTED UINT32_C(0x80000001)
#define FLAG_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".FLG"
#define CFG0_PATH FX_Z63_CONFIG_DIR "\\S_" FX_BOOT_FIRMWARE_TAG ".0"
#define CFG1_PATH FX_Z63_CONFIG_DIR "\\S_" FX_BOOT_FIRMWARE_TAG ".1"
#define JOURNAL_PATHS {FLAG_PATH, CFG0_PATH, CFG1_PATH}
static int ready(void) { return !fx_card_port_boot_aborted() && fx_card_port_card_mounted(); }

static void bootdiag(const char *stage, FxResult result) {
    (void)result;
    fx_z63_bootdiag_write(stage);
}
static int32_t open_record(const char *path, uint32_t flags, uint32_t attributes) {
    if (flags || attributes || !ready()) return (int32_t)INTERRUPTED;
    return fx_card_boot_open(0, path, FX_TEXT_READ);
}

static uint32_t read_record(int32_t fd, void *buffer, uint32_t bytes, uint32_t *actual) {
    if (!ready()) return INTERRUPTED;
    return fx_card_boot_read_native(0, fd, buffer, bytes, actual);
}

static uint32_t close_record(int32_t fd) { return fx_card_boot_close(0, fd); }

static uint32_t deny_write(int32_t fd, const void *bytes, uint32_t count, uint32_t *done, void *arg) {
    (void)fd; (void)bytes; (void)count; (void)arg;
    *done = 0u;
    return INTERRUPTED;
}

static uint32_t deny_remove(const char *path) { (void)path; return INTERRUPTED; }

static int32_t arm_open(const char *path,uint32_t flags,uint32_t attributes) {
    if (memcmp(path, FLAG_PATH, sizeof(FLAG_PATH)) || attributes || !fx_z63_port_can_start_workers())
        return (int32_t)INTERRUPTED;
    if (!flags) return open_record(path,0u,0u);
    return flags==0x101u ? fx_z63_journal_native_open(path,flags,0u) : (int32_t)INTERRUPTED;
}

static uint32_t arm_write(int32_t fd,const void *data,uint32_t bytes,uint32_t *done,void *arg) {
    if (!fx_z63_port_can_start_workers() || bytes!=FX_STARTUP_RECORD) return INTERRUPTED;
    return fx_z63_journal_native_write(fd,data,bytes,done,arg);
}

static int32_t cleanup_open(const char *path,uint32_t flags,uint32_t attributes) {
    if (flags || attributes || memcmp(path,FLAG_PATH,sizeof(FLAG_PATH)) || !fx_card_port_card_mounted())
        return (int32_t)INTERRUPTED;
    return fx_card_boot_open(0,path,FX_TEXT_READ);
}

static uint32_t cleanup_read(int32_t fd,void *data,uint32_t bytes,uint32_t *done) {
    return fx_card_port_card_mounted() ? fx_card_boot_read_native(0,fd,data,bytes,done) : INTERRUPTED;
}

static uint32_t cleanup_remove(const char *path) {
    if (memcmp(path,FLAG_PATH,sizeof(FLAG_PATH)) || !fx_card_port_card_mounted()) return INTERRUPTED;
    return fx_z63_journal_native_remove(path);
}

static uint32_t journal_status(const FxStartup *journal, FxResult result) {
    if (result == FX_CLOSE) return FX_Z63_JOURNAL_CLOSE;
    if (result == FX_INTEGRITY) return FX_Z63_JOURNAL_INVALID;
    if (result != FX_OK) return FX_Z63_JOURNAL_IO;
    if (journal->abnormal_flag) return FX_Z63_JOURNAL_ABNORMAL;
    return journal->desired & FX_STARTUP_AUTO ? FX_Z63_JOURNAL_ON : FX_Z63_JOURNAL_OFF;
}

FxResult fx_z63_startup_inspect(FxZ63PortState *state) {
    static const FxStartupFileProfile profile = {
        open_record, read_record, deny_write, close_record, deny_remove,
        JOURNAL_PATHS, UINT32_C(0x80000010),
    };
    const _Atomic uint32_t disabled = 0u;
    FxStartupFiles files = {.profile = &profile, .shutdown = &disabled, .cleanup_window = &disabled};
    FxStartupIO io;
    FxResult r = fx_startup_files(&io, &files);
    bootdiag("startup_files", r);
    if (r != FX_OK) return r;
    /* No saved preference: discover card modules. Explicit OFF, boot.flag
     * and invalid records still take precedence. */
#ifdef FX_Z63_EMBEDDED
    fx_startup_init_profile(&state->startup, 1, 630201u);
#else
    fx_startup_init_profile(&state->startup, 0, 630201u);
#endif
    r = fx_startup_inspect(&state->startup, &io);
    if (r != FX_CLOSE && fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    atomic_store_explicit(&state->journal_status, journal_status(&state->startup, r), memory_order_release);
    return r;
}

FxResult fx_z63_startup_arm(FxZ63PortState *state) {
    static const FxStartupFileProfile profile={arm_open,read_record,arm_write,close_record,deny_remove,
        JOURNAL_PATHS,UINT32_C(0x80000010)};
    if (state->startup.abnormal_flag || !(state->startup.desired&FX_STARTUP_AUTO) || !fx_z63_port_can_start_workers())
        return FX_STATE;
    const _Atomic uint32_t disabled=0u;
    FxStartupFiles files={.profile=&profile,.shutdown=&disabled,.cleanup_window=&disabled};
    FxStartupIO io;
    FxResult r=fx_startup_files(&io,&files);
    if (r!=FX_OK) return r;
    uint64_t token=fx_card_boot_clock_ms(0);
    return fx_startup_arm(&state->startup,&io,token?token:1u);
}

FxResult fx_z63_startup_clean_shutdown(FxZ63PortState *state) {
    static const FxStartupFileProfile profile={cleanup_open,cleanup_read,deny_write,close_record,cleanup_remove,
        JOURNAL_PATHS,UINT32_C(0x80000010)};
    const _Atomic uint32_t enabled=1u;
    FxStartupFiles files={.profile=&profile,.shutdown=&enabled,.cleanup_window=&enabled};
    FxStartupIO io;
    FxResult r=fx_startup_files(&io,&files);
    return r==FX_OK ? fx_startup_clean_shutdown(&state->startup,&io,1) : r;
}

FxResult fx_z63_startup_after_app_ready(FxZ63PortState *state) {
    if (!state || fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    uint32_t claimed = 0u;
    if (!atomic_compare_exchange_strong_explicit(&state->app_ready_claimed, &claimed, 1u,
                                                 memory_order_acq_rel, memory_order_acquire))
        return FX_OK;
    atomic_store_explicit(&state->activation_pending, 1u, memory_order_release);
    atomic_store_explicit(&state->app_ready, 1u, memory_order_release);
    return FX_OK;
}

FxResult fx_z63_startup_run_pending(FxZ63PortState *state) {
    if (!state || !atomic_load_explicit(&state->activation_pending, memory_order_acquire))
        return FX_OK;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    fx_z63_bootdiag_enable();
    fx_z63_bootdiag_write("app_ready");
    if (fx_z63_nvm_on_app_ready) fx_z63_nvm_on_app_ready();
    const uint64_t app_began = fx_card_boot_clock_ms(0);
    fx_z63_bootdiag_write("port_attach");
    fx_z63_timing_begin();
    (void)fx_z63_fenestra_gate_boot(state);
    fx_z63_timing_end(FX_T_GATE_BOOT);
    fx_z63_timing_begin();
#ifdef FX_Z63_EMBEDDED
    if (!state->no_hif) (void)fx_z63_assets_font_boot(state);
    const struct z63_font_ops *font = state->fenestra_adapter.font;
    if (font && z63_font_is_active(font) == 1) {
        atomic_store(&state->hif_sizes, *font->sizes_slot);
        atomic_store(&state->hif_ptrs, *font->ptrs_slot);
        if (fx_card_port_boot_aborted()) fx_z63_power_detach(state);
    }
#else
    (void)fx_z63_assets_font_boot(state);
#endif
    fx_z63_timing_end(FX_T_FONT_BOOT);
    fx_z63_timing_begin();
    /* The Loader already runs on a card worker. Keep Setup available if the
     * startup journal is corrupt or unreadable. */
#ifdef FX_Z63_EMBEDDED
    /* Discovery precedes gate initialization. Apply catalog defaults and the saved allowlist
     * before launching workers. Disabled packages keep their enable switch,
     * but no worker. Never treat an unreadable policy as a first boot. */
    FxModuleInventory *inv = &state->boot_inventory;
    uint32_t keep = 0;
    if (atomic_load(&state->fenestra_booted) && atomic_load(&state->fenestra_config_loaded) != 2u) {
        for (uint32_t i = 0; i < inv->count; ++i) {
            const FxDiscoveredModule *e = &inv->entries[i];
            if (!e->enabled) continue;
            if (e->entry_abi == FX_MODULE_ENTRY_NATIVE) {
                if (atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire))
                    inv->entries[keep++] = *e;
                continue;
            }
            if (e->entry_abi != FX_MODULE_ENTRY_SERVICES) continue;
            uint64_t bit = fx_z63_module_bit(e->id);
            if (!bit) continue;
            if (!fx_z63_fenestra_gate_feature_enabled(state, 1u + (uint32_t)__builtin_ctzll(bit))) {
                state->disabled_wlm |= bit;
                continue;
            }
            inv->entries[keep++] = *e;
        }
    }
    inv->count = keep;
    void *reserve = keep ? fx_z63_menu_reserve() : 0;
    if (keep && !reserve) {
        state->launch_error = FX_BUDGET;
        state->skipped_wlm = state->installed_wlm & ~state->disabled_wlm;
    }
    if (reserve) {
        fx_z63_startup_activate(state);
        fx_card_boot_release(0, reserve);
    }
    fx_modules_destroy(&state->boot_inventory);
#else
    if (fx_z63_startup_inspect(state) == FX_OK && !fx_card_port_boot_aborted())
        fx_z63_startup_activate(state);
#endif
    fx_z63_timing_end(FX_T_JOURNAL);
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) {
#ifdef FX_Z63_EMBEDDED
        fx_z63_power_stop(state);
#endif
        return FX_TIMEOUT;
    }
    fx_z63_timing_begin();
    /* Start last so shutdown cannot race a later publication/probe. */
    fx_z63_startup_settings_start(state);
#ifdef FX_Z63_EMBEDDED
    if (atomic_load(&state->settings) & FX_Z63_SETTINGS_STOP) {
        fx_z63_power_stop(state);
        return FX_INTERRUPTED;
    }
#endif
    fx_z63_timing_end(FX_T_SETTINGS);
    fx_z63_timing_begin();
#if defined(__aarch64__)
    fx_z63_gyro_mark_app_ready(state);
    if (fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_GYRO_GCSV)) {
        fx_z63_gyro_set_enabled(state, 1);
        if (fx_z63_gyro_route_set(state, 1) < 0) {
            fx_z63_gyro_set_enabled(state, 0);
            (void)fx_z63_fenestra_gate_set_feature(state, Z63_FEATURE_GYRO_GCSV, 0);
        }
    }
#endif
    if (fx_z63_photo_enhance_menu_allowed(state))
        fx_z63_photo_enhance_arm(state);
    (void)fx_z63_fenestra_gate_r3d_retry(state);
    fx_z63_timing_end(FX_T_APP_GATE);
    fx_z63_timing_begin();
    if (atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire))
        fx_z63_menu_install(state);
    fx_z63_bootdiag_write("menu_install");
#ifdef FX_Z63_EMBEDDED
    if (state->started_wlm && !fx_card_port_boot_aborted()) fx_z63_fn3_boot(state);
#endif
    if (fx_z63_diag_dump_now) (void)fx_z63_diag_dump_now(state);
    fx_z63_timing_end(FX_T_MENU_INSTALL);
    fx_z63_timing_set(FX_T_APP_TOTAL, (uint32_t)(fx_card_boot_clock_ms(0) - app_began));
    uint32_t worker_ms[16] = {0};
    uint32_t workers = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    if (workers > 16u) workers = 16u;
    for (uint32_t i = 0u; i < workers; ++i)
        worker_ms[i] = (uint32_t)fx_z63_worker_load_ms(state->workers[i]);
    fx_z63_timing_write(worker_ms, workers);
    if (fx_z63_diag_dump_now) (void)fx_z63_diag_dump_now(state);
#ifdef FX_Z63_EMBEDDED
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        fx_z63_power_stop(state);
        return FX_INTERRUPTED;
    }
    fx_z63_trace_attach(state);
#endif
    atomic_store_explicit(&state->activation_pending, 0u, memory_order_release);
    return FX_OK;
}

static int settings_ready(void) {
    FxZ63PortState *state = fx_z63_port_state();
    return state && fx_card_port_attachment_ready() && ready() &&
        atomic_load_explicit(&state->settings, memory_order_acquire) == FX_Z63_SETTINGS_BUSY;
}

static int32_t settings_open(const char *path, uint32_t flags, uint32_t attributes) {
    if (attributes || !settings_ready()) return (int32_t)INTERRUPTED;
    if (!flags) return fx_card_boot_open(0, path, FX_TEXT_READ);
    if (flags != 0x101u || (memcmp(path, CFG0_PATH, sizeof(CFG0_PATH)) &&
                            memcmp(path, CFG1_PATH, sizeof(CFG1_PATH)))) return (int32_t)INTERRUPTED;
    return fx_z63_journal_native_open(path, flags, 0u);
}

static uint32_t settings_read(int32_t fd, void *data, uint32_t bytes, uint32_t *done) {
    return settings_ready() ? fx_card_boot_read_native(0, fd, data, bytes, done) : INTERRUPTED;
}

static uint32_t settings_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg) {
    if (bytes != FX_STARTUP_RECORD || !settings_ready()) return INTERRUPTED;
    return fx_z63_journal_native_write(fd, data, bytes, done, arg);
}

static uint32_t settings_remove(const char *path) {
    return settings_ready() ? fx_z63_journal_native_remove(path) : INTERRUPTED;
}

static int settings_command_allowed(uint32_t status, uint32_t command) {
    if (command == FX_Z63_SETTINGS_RESET) return status == FX_Z63_JOURNAL_INVALID;
    return status == FX_Z63_JOURNAL_OFF ||
        status == FX_Z63_JOURNAL_ON || status == FX_Z63_JOURNAL_ABNORMAL ||
        status == FX_Z63_JOURNAL_NEXT_OFF || status == FX_Z63_JOURNAL_NEXT_ON;
}

static uint32_t save_settings(FxZ63PortState *state, uint32_t command) {
    static const FxStartupFileProfile profile = {
        settings_open, settings_read, settings_write, close_record, settings_remove,
        JOURNAL_PATHS, UINT32_C(0x80000010),
    };
    const _Atomic uint32_t disabled = 0u;
    FxStartupFiles files = {.profile = &profile, .shutdown = &disabled, .cleanup_window = &disabled};
    FxStartupIO io;
    FxResult result = fx_startup_files(&io, &files);
    if (result != FX_OK) return FX_Z63_JOURNAL_SAVE_ERROR;
    FxStartup journal;
    fx_startup_init_profile(&journal, 0, state->startup.record_identity);
    result = fx_startup_inspect(&journal, &io);
    uint32_t status = journal_status(&journal, result);
    if (!settings_command_allowed(status, command)) return status;
    if (state->startup.owned) {
        /* Settings must preserve the flag owned by this boot. */
        uint8_t record[FX_STARTUP_RECORD+1u];
        uint32_t bytes = 0u;
        result = io.read(io.context, FX_STARTUP_FLAG, record, sizeof(record), &bytes);
        if (result != FX_OK || bytes != FX_STARTUP_RECORD ||
            memcmp(record, state->startup.owned_record, FX_STARTUP_RECORD))
            return result == FX_CLOSE ? FX_Z63_JOURNAL_CLOSE : FX_Z63_JOURNAL_SAVE_ERROR;
        journal.owned = 1u;
        journal.desired = journal.persisted_desired;
        journal.abnormal_flag = 0u;
    }
    if (command == FX_Z63_SETTINGS_RESET) {
        if (state->startup.owned) return FX_Z63_JOURNAL_INVALID;
        result = fx_startup_reset(&journal, &io, FX_STARTUP_DEMO);
    } else {
        uint32_t desired = (journal.desired & ~FX_STARTUP_AUTO) |
            (command == FX_Z63_SETTINGS_NEXT_ON ? FX_STARTUP_AUTO : 0u);
        result = fx_startup_configure(&journal, &io, desired);
    }
    if (result == FX_CLOSE) return FX_Z63_JOURNAL_CLOSE;
    if (result != FX_OK) return FX_Z63_JOURNAL_SAVE_ERROR;
    if (journal.abnormal_flag) return FX_Z63_JOURNAL_ABNORMAL;
    if (command == FX_Z63_SETTINGS_RESET) return FX_Z63_JOURNAL_OFF;
    return journal.desired & FX_STARTUP_AUTO ? FX_Z63_JOURNAL_NEXT_ON : FX_Z63_JOURNAL_NEXT_OFF;
}

static void settings_worker(void *context) {
    FxZ63PortState *state = context;
#ifdef FX_Z63_GCSV
    int gyro_started = 0;
#endif
    for (;;) {
        uint32_t command = atomic_load_explicit(&state->settings, memory_order_acquire);
        if (command & FX_Z63_SETTINGS_STOP) break;
#ifdef FX_Z63_EMBEDDED
        /* Same read-only C2.01 power signals as Z63RT, sampled on our
         * own task. No dependency on receiving Sysc event 8. */
        if (*(volatile const uint32_t *)0xa035cef28ULL == 2u ||
            *(volatile const uint32_t *)0xa035cef40ULL ||
            *(volatile const uint8_t *)0xa035cef35ULL ||
            fx_card_port_boot_aborted()) break;
#endif
        if (atomic_load_explicit(&state->activation_pending, memory_order_acquire)) {
            if (fx_z63_startup_run_pending(state) == FX_INTERRUPTED) break;
            if (fx_card_boot_wait_ms(0, 33u) != FX_OK) break;
            continue;
        }
        if (!atomic_load_explicit(&state->app_ready, memory_order_acquire)) {
#ifdef FX_Z63_EMBEDDED
            if (state->deferred_boot && fx_card_port_app_ready && fx_card_port_app_ready() &&
                !fx_card_port_boot_aborted())
                (void)fx_z63_startup_after_app_ready(state);
#endif
            if (fx_card_boot_wait_ms(0, 33u) != FX_OK) break;
            continue;
        }
#ifdef FX_Z63_GCSV
        if (!gyro_started) {
            gyro_started = 1;
            if (fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_GYRO_GCSV))
                fx_z63_gyro_enable(state);
        }
#endif
        if (command == FX_Z63_SETTINGS_NEXT_ON || command == FX_Z63_SETTINGS_NEXT_OFF ||
            command == FX_Z63_SETTINGS_RESET) {
            uint32_t unlocked = 0u;
            if (atomic_compare_exchange_strong(&state->catalog_lock, &unlocked, 1u)) {
                if (atomic_compare_exchange_strong(&state->settings, &command, FX_Z63_SETTINGS_BUSY)) {
                    uint32_t status = atomic_load_explicit(&state->journal_status, memory_order_acquire);
                    if (settings_command_allowed(status, command)) {
                        status = save_settings(state, command);
                        atomic_store_explicit(&state->journal_status, status, memory_order_release);
                    }
                    uint32_t busy = FX_Z63_SETTINGS_BUSY;
                    if (!atomic_compare_exchange_strong(&state->settings, &busy, FX_Z63_SETTINGS_IDLE))
                        atomic_fetch_and_explicit(&state->settings, ~((uint32_t)FX_Z63_SETTINGS_BUSY), memory_order_release);
                }
                atomic_store_explicit(&state->catalog_lock, 0u, memory_order_release);
            }
        }
        if (atomic_load_explicit(&state->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP) break;
        fx_z63_startup_maintenance(state);
        if (fx_card_boot_wait_ms(0, 33u) != FX_OK) break;
    }
    if (fx_z63_nvm_shutdown) fx_z63_nvm_shutdown();
#ifdef FX_Z63_EMBEDDED
    fx_z63_power_stop(state);
#endif
    if (fx_card_port_boot_aborted()) {
        fx_z63_debug_shutdown(state);
        fx_z63_startup_finish(state);
    }
    fx_z63_gyro_finish(state);
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_release);
}

void fx_z63_startup_settings_start(FxZ63PortState *state) {
    enum { SETTINGS_STACK = 16384u };
    /* Even a menu-only boot needs a power observer. Settings commands
     * remain independently checked against the journal on both ends. */
    uint32_t empty = 0u;
    if (!state || !ready() ||
        !atomic_compare_exchange_strong(&state->settings, &empty, FX_Z63_SETTINGS_STARTING)) return;
    void *allocation = fx_card_boot_allocate(0, SETTINGS_STACK + 15u);
    if (allocation) {
        FxZ63NativeTask task = {.context = (uintptr_t)state, .entry = (uintptr_t)settings_worker, .priority = 33u,
            .stack_bytes = SETTINGS_STACK, .stack = ((uintptr_t)allocation + 15u) & ~(uintptr_t)15u,
            .processor = 1u, .affinity = UINT32_MAX};
        int32_t id = fx_z63_native_task_create(&task);
        if (id < 1) fx_card_boot_release(0, allocation);
        /* The RTOS can retain the stack after task creation. The worker only
         * sleeps until APP_READY, so it does no card I/O or maintenance early. */
        if (id > 0 && ready() && fx_z63_native_task_resume(id) == 0) {
            uint32_t starting = FX_Z63_SETTINGS_STARTING;
            (void)atomic_compare_exchange_strong(&state->settings, &starting, FX_Z63_SETTINGS_IDLE);
            return;
        }
    }
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_release);
}

FxResult fx_z63_startup_settings_request(FxZ63PortState *state, uint32_t command) {
    if (!state || (command != FX_Z63_SETTINGS_TOGGLE && command != FX_Z63_SETTINGS_RESET) ||
        !atomic_load_explicit(&state->app_ready, memory_order_acquire) ||
        !fx_card_port_attachment_ready() || !ready())
        return FX_STATE;
    uint32_t status = atomic_load_explicit(&state->journal_status, memory_order_acquire);
    if (!settings_command_allowed(status, command)) return FX_STATE;
    if (command == FX_Z63_SETTINGS_TOGGLE)
        command = status == FX_Z63_JOURNAL_ON || status == FX_Z63_JOURNAL_NEXT_ON ?
            FX_Z63_SETTINGS_NEXT_OFF : FX_Z63_SETTINGS_NEXT_ON;
    uint32_t idle = FX_Z63_SETTINGS_IDLE;
    return atomic_compare_exchange_strong(&state->settings, &idle, command) ? FX_OK : FX_BUSY;
}
