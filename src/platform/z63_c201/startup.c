#include "storage_paths.h"
#include "port.h"
#include "task.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_startup_files.h"
#include "fenestra_memory.h"
#include "movie_trace_bridge.h"
#include "fenestra_gate.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"
#include "boot_timing.h"
#include "boot_package_cache.h"
#include "save_diag.h"

/* Present only in the ProRes-enabled Port build. */
extern void fx_z63_prores_service(FxZ63PortState *) __attribute__((weak));
extern void fx_z63_fn3_boot_if_attached(FxZ63PortState *) __attribute__((weak));
extern int fx_card_port_app_ready_seen(void) __attribute__((weak));
extern void fx_z63_port_run_app_ready_once(FxZ63PortState *, uint32_t) __attribute__((weak));
extern uint32_t fx_z63_port_take_late_app_ready(void) __attribute__((weak));
extern uint32_t fx_z63_port_app_ready_src(void) __attribute__((weak));
extern void fx_z63_port_menu_try_install(FxZ63PortState *) __attribute__((weak));
/* Stock Setup page and its published font/attribute roots: non-zero only once
 * the stock menu system is up. Checked, never written. */
extern int fx_z63_stock_menu_ready(void) __attribute__((weak));
extern int fx_z63_item51_record_busy(void) __attribute__((weak));
extern void fx_z63_boot_pkg_sync_notify(const FxZ63PortState *) __attribute__((weak));
extern void fx_z63_boot_pkg_sync_poll(FxZ63PortState *) __attribute__((weak));
extern void fx_z63_card_raw_probe_run(uint32_t, const char *) __attribute__((weak));
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_z63_port_shutdown_pending(void) __attribute__((weak));
extern uint32_t fx_z63_port_hot_resume_count(void) __attribute__((weak));
extern int fx_z63_port_take_pct_resume(void) __attribute__((weak));
extern void fx_z63_port_sysctrl_poll(FxZ63PortState *) __attribute__((weak));
extern void fx_z63_port_sysctrl_get(uint32_t *, uint32_t *, uint32_t *) __attribute__((weak));
extern void fx_card_port_pc_step(uint32_t step, uint32_t detail) __attribute__((weak));
extern uint32_t fx_card_port_pc_prev_events(uint32_t out[FX_BOOT_PC_EV_CAP]) __attribute__((weak));
extern uint32_t fx_z63_directory_open(const char *, int32_t *) __attribute__((weak));
extern uint32_t fx_z63_directory_next(int32_t, void *) __attribute__((weak));
extern uint32_t fx_z63_directory_close(int32_t) __attribute__((weak));
extern void fx_port_translate_module_dirent(uint8_t *raw) __attribute__((weak));
static FxResult fx_z63_pct_write(FxZ63PortState *state, const char *kind_override);

/* One lifetime-covered Port tick: runs from the persistent settings worker for
 * the whole attach, independent of module workers. */
__attribute__((weak)) uint32_t fx_z63_diag_dump_now(FxZ63PortState *state);
__attribute__((weak)) uint32_t fx_z63_diag_last_step(void);
__attribute__((weak)) void fx_z63_debug_orphan_poll(FxZ63PortState *);

/* LOADTIME/BOOTREC/DIAG and any deferred FXGT upgrade save are written here,
 * from the settings worker, never from the Sysc APP_READY dispatch: on the
 * camera a file write issued in that dispatch context returns 0 bytes, while
 * this worker's writes land. */
#if defined(__aarch64__)
static void fx_z63_raw_probe_l_task(void *ctx) {
    _Atomic uint32_t *done = (_Atomic uint32_t *)ctx;
    if (fx_z63_card_raw_probe_run && !fx_card_port_boot_aborted() && fx_card_port_card_mounted())
        fx_z63_card_raw_probe_run(0u, "A:\\FENESTRA\\BOOTPKG.BIN");
    if (done) atomic_store_explicit(done, 1u, memory_order_release);
}
#endif

static void write_boot_files(FxZ63PortState *state) {
    uint32_t pending = atomic_load_explicit(&state->boot_files_pending, memory_order_acquire);
    if (!pending) return;
    if (fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending()) return;
    /* Owner decision: defer all diagnostic writes until all plugins finish. */
    FxZ63StartupDiag sd_gate;
    fx_z63_startup_diag(&sd_gate);
    if (!sd_gate.bg_done) return;
    if (!atomic_compare_exchange_strong(&state->boot_files_pending, &pending, 0u)) return;
    uint32_t again = 0u;
    if (pending & 8u) {
        if (fx_z63_fenestra_gate_persist_pending(state) < 0) again |= 8u;
    }
    if (pending & 2u) {
        if (fx_z63_boot_record_write(state) != FX_OK) again |= 2u;
    }
    if ((pending & 4u) && fx_z63_diag_dump_now) {
        if (fx_z63_diag_dump_now(state) != FX_OK) again |= 4u;
    }
    if (pending & 1u) {
        uint32_t diag_step = fx_z63_diag_last_step ? fx_z63_diag_last_step() : 0u;
        uint32_t ar_src = fx_z63_port_app_ready_src ? fx_z63_port_app_ready_src() : 0u;
        uint32_t ar = atomic_load_explicit(&state->app_ready, memory_order_acquire);
        fx_z63_bootdiag_set_app_ready(ar, ar_src, state->boot_app_ready_ms, diag_step);
        if (fx_z63_bootdiag_write("menu_install") != FX_OK)
            again |= 1u;
        else {
#if defined(__aarch64__)
            if (fx_z63_card_raw_probe_run && !fx_card_port_boot_aborted() &&
                !(fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending()) &&
                fx_card_port_card_mounted()) {
                /* Run both read-only raw FS baselines strictly AFTER all plugins
                 * are active and menu_install is done: prio-33 (settings_worker)
                 * and a one-shot prio-20 task (matching Loader priority on CPU 1). */
                static _Atomic uint32_t s_rp_done;
                static _Alignas(16) uint8_t s_rp_stack[8192];
                fx_z63_card_raw_probe_run(1u, "A:\\FENESTRA\\BOOTPKG.BIN");
                if (!atomic_load_explicit(&s_rp_done, memory_order_acquire) &&
                    !(fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending())) {
                    FxZ63TaskScope task = {0};
                    if (fx_z63_task_create(&task, fx_z63_raw_probe_l_task, &s_rp_done,
                            s_rp_stack, (uint32_t)sizeof(s_rp_stack),
                            20u, 1u, UINT32_MAX) == FX_OK &&
                        fx_z63_task_resume(&task) == FX_OK) {
                        for (uint32_t w = 0u; w < 400u; ++w) {
                            if (atomic_load_explicit(&s_rp_done, memory_order_acquire)) break;
                            if (fx_card_port_boot_aborted() ||
                                (fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending()))
                                break;
                            if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
                        }
                    }
                }
            }
#endif
            if (fx_z63_timing_write(state->boot_worker_ms, state->boot_worker_count) != FX_OK)
                again |= 1u;
            /* Rotating power-cycle trace PCT00..PCT15: strictly after APP_READY
             * and bg_done, once per boot (plus once per hot resume below). */
            (void)fx_z63_pct_write(state, 0);
        }
    } else if (again & 4u) {
        uint32_t diag_step = fx_z63_diag_last_step ? fx_z63_diag_last_step() : 0u;
        uint32_t ar_src = fx_z63_port_app_ready_src ? fx_z63_port_app_ready_src() : 0u;
        uint32_t ar = atomic_load_explicit(&state->app_ready, memory_order_acquire);
        fx_z63_bootdiag_set_app_ready(ar, ar_src, state->boot_app_ready_ms, diag_step);
        again |= 1u;
    }
    /* The card may still be settling right after APP_READY: retry a failed
     * file on later ticks, but never forever. */
    if (again && atomic_fetch_add_explicit(&state->boot_files_retry, 1u, memory_order_relaxed) < 32u)
        atomic_fetch_or_explicit(&state->boot_files_pending, again, memory_order_release);
}

static int port_ready(FxZ63PortState *state);


void fx_z63_startup_maintenance(FxZ63PortState *state) {
    if (state) atomic_fetch_add_explicit(&state->maintenance_ticks, 1u, memory_order_relaxed);
    if (state && fx_z63_port_sysctrl_poll) fx_z63_port_sysctrl_poll(state);
    if (state) fx_z63_startup_poll_workers(state);
    if (state && !atomic_load_explicit(&state->app_ready, memory_order_acquire) &&
        fx_z63_port_run_app_ready_once) {
        if (fx_card_port_app_ready_seen && fx_card_port_app_ready_seen())
            fx_z63_port_run_app_ready_once(state, 2u);
        else if (fx_z63_port_take_late_app_ready) {
            uint32_t req = fx_z63_port_take_late_app_ready();
            if (req) fx_z63_port_run_app_ready_once(state, req);
        }
        /* Last, so the stock event and the menu fallback keep precedence. */
        if (!atomic_load_explicit(&state->app_ready, memory_order_acquire) && port_ready(state))
            fx_z63_port_run_app_ready_once(state, 4u);
    }
    /* The stock menu roots can come up after APP_READY; the install verifies
     * them and is idempotent, so retry it from this worker instead of leaving
     * the user to open Setup. Bounded so a broken card never spins here. */
    if (state && atomic_load_explicit(&state->app_ready, memory_order_acquire) &&
        !atomic_load_explicit(&state->menu, memory_order_acquire) &&
        fx_z63_port_menu_try_install) {
        /* 256 ticks at 33 ms is ~8 s of retries, enough for the roots to
         * come up; after that the Setup page getter still retries on use. */
        if (atomic_fetch_add_explicit(&state->menu_retry_ticks, 1u, memory_order_relaxed) < 256u)
            fx_z63_port_menu_try_install(state);
    }
    if (state && atomic_load_explicit(&state->app_ready, memory_order_acquire)) {
        /* Refresh DIAG.TXT from the settings worker after menu install or a
         * burst/hook update (debounced >= 2s, never before APP_READY, never on
         * the UI thread). */
        extern void z63_menu2_reg_stats(uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *) __attribute__((weak));
        extern void fx_z63_pc_diag(const FxZ63PortState *, uint32_t *, uint32_t *, uint32_t *) __attribute__((weak));
        extern void fx_z63_pc_diag_ex(uint32_t out[9]) __attribute__((weak));
        static uint64_t s_last_diag_sig, s_last_diag_ms;
        uint32_t m_ok = 0u, m_fail = 0u, m_last = 0u, m_lfail = 0u, m_use = 0u;
        uint32_t pv = 0u, fm = 0u, mc = 0u;
        uint32_t pex[9] = {0};
        if (z63_menu2_reg_stats) z63_menu2_reg_stats(&m_ok, &m_fail, &m_last, &m_lfail, &m_use);
        if (fx_z63_pc_diag) fx_z63_pc_diag(state, &pv, &fm, &mc);
        if (fx_z63_pc_diag_ex) fx_z63_pc_diag_ex(pex);
        uint64_t sig = (uint64_t)atomic_load_explicit(&state->menu, memory_order_acquire) ^
            ((uint64_t)m_use << 1) ^ ((uint64_t)(m_ok + m_fail) << 7) ^
            ((uint64_t)mc << 17) ^ ((uint64_t)state->precapture.admitted << 29) ^
            ((uint64_t)state->precapture.kept << 37) ^
            ((uint64_t)state->precapture.refused << 45) ^
            ((uint64_t)state->precapture.published << 23) ^
            ((uint64_t)pex[0] << 11) ^ ((uint64_t)pex[1] << 3) ^
            ((uint64_t)pex[5] << 19) ^ ((uint64_t)pex[6] << 27) ^
            ((uint64_t)pex[7] << 33) ^
            ((uint64_t)atomic_load_explicit(&state->nraw.last_bytes, memory_order_relaxed) << 5) ^
            ((uint64_t)atomic_load_explicit(&state->nraw.last_index, memory_order_relaxed) << 41) ^
            ((uint64_t)atomic_load_explicit(&state->h265.applied, memory_order_relaxed) << 49) ^
            ((uint64_t)atomic_load_explicit(&state->h265.last_target_bps, memory_order_relaxed) << 9) ^
            ((uint64_t)atomic_load_explicit(&state->h265_hook.sequence, memory_order_acquire) << 53) ^
            ((uint64_t)atomic_load_explicit(&state->nraw_hook.revision, memory_order_acquire) << 59) ^
            ((uint64_t)(uint32_t)state->fenestra_adapter.font_armed << 15) ^
            ((uint64_t)atomic_load_explicit(&state->font_active, memory_order_acquire) << 21) ^
            ((uint64_t)(uint32_t)state->fenestra_adapter.font_last_result << 31);
        if (s_last_diag_sig && sig != s_last_diag_sig) {
            uint64_t now = fx_card_boot_clock_ms(0);
            if (now >= s_last_diag_ms + 2000u) {
                s_last_diag_sig = sig;
                s_last_diag_ms = now;
                atomic_fetch_or_explicit(&state->boot_files_pending, 4u, memory_order_release);
            }
        } else if (!s_last_diag_sig) {
            s_last_diag_sig = sig;
            s_last_diag_ms = fx_card_boot_clock_ms(0);
        }
    }
    if (state)
        write_boot_files(state);
    if (state && atomic_load_explicit(&state->app_ready, memory_order_acquire) &&
        !(fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending()) &&
        fx_z63_port_take_pct_resume && fx_z63_port_take_pct_resume()) {
        FxZ63StartupDiag sd_hr;
        fx_z63_startup_diag(&sd_hr);
        if (sd_hr.bg_done)
            (void)fx_z63_pct_write(state, "HOT_RESUME");
    }
    if (state && fx_z63_boot_pkg_sync_poll) fx_z63_boot_pkg_sync_poll(state);
    if (fx_z63_prores_service) fx_z63_prores_service(state);
    if (state) fx_z63_font_boot_if_attached(state);
    if (state && fx_z63_fn3_boot_if_attached) fx_z63_fn3_boot_if_attached(state);
    if (state) (void)fx_z63_fenestra_gate_r3d_retry(state);
    fx_z63_movie_trace_tick(state);
    if (fx_z63_debug_orphan_poll) fx_z63_debug_orphan_poll(state);
}

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_card_port_attachment_ready(void);

#define INTERRUPTED UINT32_C(0x80000001)
#define FLAG_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".FLG"
#define CFG0_PATH FX_Z63_CONFIG_DIR "\\S_" FX_BOOT_FIRMWARE_TAG ".0"
#define CFG1_PATH FX_Z63_CONFIG_DIR "\\S_" FX_BOOT_FIRMWARE_TAG ".1"
#define JOURNAL_PATHS {FLAG_PATH, CFG0_PATH, CFG1_PATH}

/* FX_Z63_BOOT_GUARD=1 restores the crash guard: a left-over B_<TAG>.FLG from a
 * boot that never reached clean shutdown suppresses activation until Enable.
 * Without it the flag is a record only; swapping a battery mid-boot or a hang
 * must never keep the camera from starting its plugins. The DISP/BACK safe key
 * and removing the card stay available as the escape routes. */
#ifndef FX_Z63_BOOT_GUARD
#define FX_Z63_BOOT_GUARD 0
#endif

static int ready(void) {
    return !fx_card_port_boot_aborted() &&
           !(fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending()) &&
           fx_card_port_card_mounted();
}

/* 1 when the last boot did not reach clean shutdown (left-over or damaged flag). */
int fx_z63_startup_unclean(void) {
    FxZ63PortState *state = fx_z63_port_state();
    return state ? atomic_load_explicit(&state->stale_flag, memory_order_acquire) != 0u : 0;
}

#if FX_Z63_BOOT_GUARD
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
#endif

static uint32_t close_record(int32_t fd) { return fx_card_boot_close(0, fd); }

static uint32_t deny_write(int32_t fd, const void *bytes, uint32_t count, uint32_t *done, void *arg) {
    (void)fd; (void)bytes; (void)count; (void)arg;
    *done = 0u;
    return INTERRUPTED;
}

#if FX_Z63_BOOT_GUARD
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
#endif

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

#if FX_Z63_BOOT_GUARD
static int32_t inspect_open(const char *path, uint32_t flags, uint32_t attributes) {
    return open_record(path, flags, attributes);
}
#endif

FxResult fx_z63_startup_inspect(FxZ63PortState *state) {
#if !FX_Z63_BOOT_GUARD
    /* Default build (owner decision): no startup crash-guard journal at boot.
     * Leftover S_<TAG>.0/1 and B_<TAG>.FLG are never read, deleted, or allowed
     * to block plugins. Re-enable with -DFX_Z63_BOOT_GUARD=1. */
    if (!state) return FX_ARGUMENT;
    fx_startup_init_profile(&state->startup, 0, 630201u);
    state->startup.desired = FX_STARTUP_DEMO | FX_STARTUP_AUTO;
    state->startup.persisted_desired = FX_STARTUP_DEMO | FX_STARTUP_AUTO;
    state->startup.abnormal_flag = 0u;
    state->startup.owned = 0u;
    atomic_store_explicit(&state->stale_flag, 0u, memory_order_release);
    atomic_store_explicit(&state->journal_status, FX_Z63_JOURNAL_ON, memory_order_release);
    return FX_OK;
#else
    static const FxStartupFileProfile profile = {
        inspect_open, read_record, deny_write, close_record, deny_remove,
        JOURNAL_PATHS, UINT32_C(0x80000010),
    };
    const _Atomic uint32_t disabled = 0u;
    FxStartupFiles files = {.profile = &profile, .shutdown = &disabled, .cleanup_window = &disabled};
    FxStartupIO io;
    FxResult r = fx_startup_files(&io, &files);
    bootdiag("startup_files", r);
    if (r != FX_OK) return r;
    fx_startup_init_profile(&state->startup, 0, 630201u);
    r = fx_startup_inspect(&state->startup, &io);
    if (r != FX_CLOSE && (fx_card_port_boot_aborted() ||
        (fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending())))
        return FX_INTERRUPTED;
    atomic_store_explicit(&state->journal_status, journal_status(&state->startup, r), memory_order_release);
    return r;
#endif
}

FxResult fx_z63_startup_arm(FxZ63PortState *state) {
#if !FX_Z63_BOOT_GUARD
    (void)state;
    return FX_OK;
#else
    static const FxStartupFileProfile profile={arm_open,read_record,arm_write,close_record,
        deny_remove,
        JOURNAL_PATHS,UINT32_C(0x80000010)};
    if (state->startup.abnormal_flag || !(state->startup.desired&FX_STARTUP_AUTO) || !fx_z63_port_can_start_workers())
        return FX_STATE;
    const _Atomic uint32_t disabled=0u;
    FxStartupFiles files={.profile=&profile,.shutdown=&disabled,.cleanup_window=&disabled};
    FxStartupIO io;
    FxResult r=fx_startup_files(&io,&files);
    if (r!=FX_OK) return r;
    uint64_t token=fx_card_boot_clock_ms(0);
    r=fx_startup_arm(&state->startup,&io,token?token:1u);
    return r;
#endif
}

FxResult fx_z63_startup_clean_shutdown(FxZ63PortState *state) {
    fx_z63_note_activity(state, FX_Z63_ACT_SHUTDOWN);
    static const FxStartupFileProfile profile={cleanup_open,cleanup_read,deny_write,close_record,cleanup_remove,
        JOURNAL_PATHS,UINT32_C(0x80000010)};
    const _Atomic uint32_t enabled=1u;
    FxStartupFiles files={.profile=&profile,.shutdown=&enabled,.cleanup_window=&enabled};
    FxStartupIO io;
    FxResult r=fx_startup_files(&io,&files);
    return r==FX_OK ? fx_startup_clean_shutdown(&state->startup,&io,1) : r;
}

static int settings_ready(void) {
    FxZ63PortState *state = fx_z63_port_state();
    return state && fx_card_port_attachment_ready() && ready() &&
        atomic_load_explicit(&state->settings, memory_order_acquire) == FX_Z63_SETTINGS_BUSY;
}

/* Port-judged APP_READY (ar_src=4). Fires without any user action once every
 * input the APP_READY handler needs is published: the card is mounted and
 * attached, activation has run to completion (plugins active, or there were
 * none to start), and the stock Setup descriptor plus font/attribute roots
 * are live. Each is a state the stock firmware sets, so this is a condition
 * and not a delay. Until it holds the card-I/O gate stays shut exactly as
 * before. */
static int port_ready(FxZ63PortState *state) {
    return (fx_z63_port_ready_mask(state) & 0x3fu) == 0x3fu;
}

uint32_t fx_z63_port_ready_mask(FxZ63PortState *state) {
    if (!state) return 0u;
    uint32_t mask = 0u;
    if (fx_card_port_attachment_ready()) mask |= 1u << 0;
    if (ready()) mask |= 1u << 1;
    if (!fx_z63_port_media_removed()) mask |= 1u << 2;
    FxZ63StartupDiag sd;
    fx_z63_startup_diag(&sd);
    if (sd.finished) mask |= 1u << 3;
    if (!fx_z63_stock_menu_ready || fx_z63_stock_menu_ready()) mask |= 1u << 4;
    if (!fx_z63_item51_record_busy || !fx_z63_item51_record_busy()) mask |= 1u << 5;
    if (atomic_load_explicit(&state->app_ready, memory_order_acquire)) mask |= 1u << 6;
    return mask;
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

static _Atomic uint32_t s_settings_running;

int fx_z63_startup_wait_settings_idle(uint32_t max_ms) {
    uint32_t ticks = (max_ms + 4u) / 5u;
    if (!atomic_load_explicit(&s_settings_running, memory_order_acquire)) return 1;
    for (uint32_t i = 0u; i < ticks; ++i) {
        if (!atomic_load_explicit(&s_settings_running, memory_order_acquire)) return 1;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
    }
    return !atomic_load_explicit(&s_settings_running, memory_order_acquire);
}

static void settings_worker(void *context) {
    FxZ63PortState *state = context;
    for (;;) {
        uint32_t command = atomic_load_explicit(&state->settings, memory_order_acquire);
        if (command & FX_Z63_SETTINGS_STOP) break;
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
    fx_z63_gyro_finish(state);
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_release);
    atomic_store_explicit(&s_settings_running, 0u, memory_order_release);
}

void fx_z63_startup_settings_start(FxZ63PortState *state) {
    enum { SETTINGS_STACK = 16384u };
    uint32_t status = atomic_load_explicit(&state->journal_status, memory_order_acquire);
    uint32_t empty = 0u;
    if ((!settings_command_allowed(status, FX_Z63_SETTINGS_TOGGLE) &&
         !settings_command_allowed(status, FX_Z63_SETTINGS_RESET)) || !ready() ||
        !atomic_compare_exchange_strong(&state->settings, &empty, FX_Z63_SETTINGS_STARTING)) return;
    void *allocation = fx_card_boot_allocate(0, SETTINGS_STACK + 15u);
    if (allocation) {
        FxZ63TaskScope task = {0};
        FxResult created = fx_z63_task_create(&task, settings_worker, state,
            (void *)(((uintptr_t)allocation + 15u) & ~(uintptr_t)15u),
            SETTINGS_STACK, 33u, 1u, UINT32_MAX);
        if (created != FX_OK) fx_card_boot_release(0, allocation);
        /* The RTOS can retain the stack after task creation. */
        if (created == FX_OK && ready()) {
            atomic_store_explicit(&s_settings_running, 1u, memory_order_release);
            if (fx_z63_task_resume(&task) == FX_OK) {
                uint32_t starting = FX_Z63_SETTINGS_STARTING;
                (void)atomic_compare_exchange_strong(&state->settings, &starting, FX_Z63_SETTINGS_IDLE);
                return;
            }
            atomic_store_explicit(&s_settings_running, 0u, memory_order_release);
        }
    }
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_release);
}

FxResult fx_z63_startup_settings_request(FxZ63PortState *state, uint32_t command) {
    if (!state || (command != FX_Z63_SETTINGS_TOGGLE && command != FX_Z63_SETTINGS_RESET) ||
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

/* Per-plugin boot record: A:\FENESTRA\BOOTREC.TXT, written once after
 * APP_READY from the same safe point as LOADTIME.TXT. It answers "which
 * plugin failed" from the card alone, so it never fails or delays the boot:
 * every card error just leaves the previous file in place. */
#define BOOTREC_PATH FX_Z63_CONFIG_DIR "\\BOOTREC.TXT"

/* Owned by module_worker.c: final FxResult and how long the plugin took from
 * task start to its last phase change. Weak so the record links before the
 * worker side publishes them. */
__attribute__((weak)) FxResult fx_z63_worker_result(const FxZ63ModuleWorker *worker)
{
    (void)worker;
    return FX_STATE;
}
__attribute__((weak)) uint32_t fx_z63_worker_stage_ms(const FxZ63ModuleWorker *worker)
{
    (void)worker;
    return 0u;
}

static const char *phase_name(uint32_t phase) {
    switch (phase) {
    case FX_Z63_WORKER_LOADING: return "loading";
    case FX_Z63_WORKER_ACTIVE: return "active";
    case FX_Z63_WORKER_FINISHED: return "finished";
    case FX_Z63_WORKER_STOPPED: return "stopped";
    default: return "fault";
    }
}

static uint32_t bootrec_u32(char *out, uint32_t pos, uint32_t cap, uint32_t value) {
    char digits[10];
    uint32_t n = 0u;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n && pos < cap) out[pos++] = digits[--n];
    return pos;
}

static uint32_t bootrec_str(char *out, uint32_t pos, uint32_t cap, const char *text) {
    for (; *text && pos < cap; ++text) out[pos++] = *text;
    return pos;
}

static uint32_t bootrec_build(FxZ63PortState *state, char *out, uint32_t cap) {
    uint32_t pos = bootrec_str(out, 0u, cap, "FENESTRA boot record\r\n");
    pos = bootrec_str(out, pos, cap, "unclean=");
    pos = bootrec_u32(out, pos, cap, fx_z63_startup_unclean() ? 1u : 0u);
    pos = bootrec_str(out, pos, cap, " journal=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->journal_status, memory_order_acquire));
    pos = bootrec_str(out, pos, cap, " flag_owned=");
    pos = bootrec_u32(out, pos, cap, state->startup.owned);
    pos = bootrec_str(out, pos, cap, "\r\nmedia_removed=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->media_removed, memory_order_acquire));
    pos = bootrec_str(out, pos, cap, " card_io_rejected=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->card_io_rejected, memory_order_relaxed));
    pos = bootrec_str(out, pos, cap, " media_first_error=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->media_first_error, memory_order_acquire));
    pos = bootrec_str(out, pos, cap, " app_ready=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->app_ready, memory_order_acquire));
    pos = bootrec_str(out, pos, cap, " ar_src=");
    pos = bootrec_u32(out, pos, cap, fx_z63_port_app_ready_src ? fx_z63_port_app_ready_src() : 0u);
    pos = bootrec_str(out, pos, cap, " menu_reason=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->menu_install_reason, memory_order_acquire));
    pos = bootrec_str(out, pos, cap, " menu_subfail=");
    pos = bootrec_u32(out, pos, cap, atomic_load_explicit(&state->menu_install_subfail, memory_order_acquire));
    {
        FxZ63StartupDiag sd;
        fx_z63_startup_diag(&sd);
        pos = bootrec_str(out, pos, cap, "\r\nstart_rc=");
        pos = bootrec_u32(out, pos, cap, sd.window_rc);
        pos = bootrec_str(out, pos, cap, ":");
        pos = bootrec_u32(out, pos, cap, sd.catalog_rc);
        pos = bootrec_str(out, pos, cap, ":");
        pos = bootrec_u32(out, pos, cap, sd.arm_rc);
        pos = bootrec_str(out, pos, cap, ":");
        pos = bootrec_u32(out, pos, cap, sd.start_rc);
        pos = bootrec_str(out, pos, cap, " entered=");
        pos = bootrec_u32(out, pos, cap, sd.entered_count);
        pos = bootrec_str(out, pos, cap, " failed=");
        pos = bootrec_u32(out, pos, cap, sd.failed_count);
        pos = bootrec_str(out, pos, cap, " timed_out=");
        pos = bootrec_u32(out, pos, cap, sd.timed_out);
    }
    pos = bootrec_str(out, pos, cap, "\r\nworkers=");
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    pos = bootrec_u32(out, pos, cap, count);
    {
        extern int fx_card_port_pc_record_get(FxBootPcRecord *) __attribute__((weak));
        if (fx_card_port_pc_record_get) {
            FxBootPcRecord rec;
            int valid = fx_card_port_pc_record_get(&rec);
            pos = bootrec_str(out, pos, cap, "\r\npc_rec=");
            pos = bootrec_u32(out, pos, cap, valid ? 1u : 0u);
            if (valid) {
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.boot_seq);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.verdict);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.prev_phase);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.prev_stage);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.prev_result);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.sd_flags);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.sd_not_restored);
                pos = bootrec_str(out, pos, cap, ":"); pos = bootrec_u32(out, pos, cap, rec.prev_verdict);
            }
            pos = bootrec_str(out, pos, cap, " pc_hr=");
            pos = bootrec_u32(out, pos, cap, fx_z63_port_hot_resume_count ? fx_z63_port_hot_resume_count() : 0u);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, fx_z63_port_shutdown_pending ? (uint32_t)fx_z63_port_shutdown_pending() : 0u);
            if (fx_z63_port_sysctrl_get) {
                uint32_t st = 0u, pd_p = 0u, pd_d = 0u;
                fx_z63_port_sysctrl_get(&st, &pd_p, &pd_d);
                pos = bootrec_str(out, pos, cap, " pc_sys=");
                pos = bootrec_u32(out, pos, cap, st);
                pos = bootrec_str(out, pos, cap, ":");
                pos = bootrec_u32(out, pos, cap, pd_p);
                pos = bootrec_str(out, pos, cap, ":");
                pos = bootrec_u32(out, pos, cap, pd_d);
            }
        }
    }
    pos = bootrec_str(out, pos, cap, "\r\n");
    const uint32_t rcount = fx_z63_plugin_result_count(state);
    for (uint32_t i = 0u; i < rcount && pos < cap; ++i) {
        FxZ63PluginResult pr;
        if (!fx_z63_plugin_result_get(state, i, &pr)) continue;
        pos = bootrec_str(out, pos, cap, pr.name[0] ? pr.name : "?");
        pos = bootrec_str(out, pos, cap, " stage=");
        pos = bootrec_u32(out, pos, cap, pr.stage);
        pos = bootrec_str(out, pos, cap, " rc=");
        pos = bootrec_u32(out, pos, cap, pr.result);
        pos = bootrec_str(out, pos, cap, " ph=");
        pos = bootrec_u32(out, pos, cap, pr.phase);
        pos = bootrec_str(out, pos, cap, " ms=");
        pos = bootrec_u32(out, pos, cap, pr.elapsed_ms);
        if (pr.fail.kind) {
            pos = bootrec_str(out, pos, cap, " fail=");
            pos = bootrec_u32(out, pos, cap, pr.fail.kind);
            pos = bootrec_str(out, pos, cap, " req=");
            pos = bootrec_u32(out, pos, cap, pr.fail.requested);
        }
        pos = bootrec_str(out, pos, cap, "\r\n");
    }
    for (uint32_t i = 0u; i < count && pos < cap; ++i) {
        FxZ63ModuleWorker *worker = state->workers[i];
        FxZ63DebugModule snapshot;
        if (!fx_z63_worker_snapshot(worker, &snapshot)) continue;
        pos = bootrec_str(out, pos, cap, snapshot.name[0] ? snapshot.name : "?");
        pos = bootrec_str(out, pos, cap, " phase=");
        pos = bootrec_str(out, pos, cap, phase_name(fx_z63_worker_phase(worker)));
        pos = bootrec_str(out, pos, cap, " result=");
        pos = bootrec_u32(out, pos, cap, (uint32_t)fx_z63_worker_result(worker));
        pos = bootrec_str(out, pos, cap, " entered=");
        pos = bootrec_u32(out, pos, cap, fx_z63_worker_entered(worker) ? 1u : 0u);
        pos = bootrec_str(out, pos, cap, " load_ms=");
        pos = bootrec_u32(out, pos, cap, (uint32_t)fx_z63_worker_load_ms(worker));
        pos = bootrec_str(out, pos, cap, " stage_ms=");
        pos = bootrec_u32(out, pos, cap, fx_z63_worker_stage_ms(worker));
        pos = bootrec_str(out, pos, cap, "\r\n");
    }
    return pos < cap ? pos : cap;
}

/* Delete, then create: the stock FS does not rewrite an existing entry in
 * place (see fx_z63_cfg_store), so a plain create-open could leave the
 * previous boot's record on the card. */
FxResult fx_z63_boot_record_write(FxZ63PortState *state) {
    if (!state || !ready() || !fx_card_port_attachment_ready()) return FX_STATE;
    static char text[3072];
    const uint32_t len = bootrec_build(state, text, (uint32_t)sizeof(text) - 1u);
    text[len] = '\0';
    state->bootrec_rc[0] = fx_z63_journal_native_remove(BOOTREC_PATH);
    int32_t fd = fx_z63_journal_native_open(BOOTREC_PATH, 0x302u, FX_Z63_WRITE_ATTR);
    state->bootrec_rc[1] = (uint32_t)fd;
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, len, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    state->bootrec_rc[2] = rc;
    state->bootrec_rc[3] = closed;
    state->bootrec_rc[4] = written;
    return rc == 0u && written == len && closed == 0u ? FX_OK : FX_IO;
}

/* Rotating power-cycle trace: A:\FENESTRA\PCT00.TXT..PCT15.TXT.
 * Written strictly after APP_READY + bg_done (and once per hot resume).
 * Never overwrites the latest entry even across cold boots: first write in a
 * Port lifetime scans the directory for existing PCTdd.TXT files, reads each
 * header's seq=<u32>, and advances to (max_slot + 1) & 15. */
static uint32_t s_pct_inited;
static uint32_t s_pct_seq;
static uint32_t s_pct_slot;

static uint32_t bootrec_hex32(char *out, uint32_t pos, uint32_t cap, uint32_t v) {
    static const char hx[] = "0123456789abcdef";
    for (int s = 28; s >= 0 && pos < cap; s -= 4)
        out[pos++] = hx[(v >> (uint32_t)s) & 15u];
    return pos;
}

static void pct_path_for(uint32_t slot, char out[32]) {
    static const char pfx[] = FX_Z63_CONFIG_DIR "\\PCT";
    uint32_t n = 0u;
    for (; pfx[n]; ++n) out[n] = pfx[n];
    out[n++] = (char)('0' + ((slot / 10u) % 10u));
    out[n++] = (char)('0' + (slot % 10u));
    out[n++] = '.'; out[n++] = 'T'; out[n++] = 'X'; out[n++] = 'T';
    out[n] = '\0';
}

static int pct_parse_name_slot(const char *name, uint32_t *slot_out) {
    if (!name) return 0;
    /* Match case-insensitive "pctDD.txt" with DD in 00..15. */
    char c0 = name[0], c1 = name[1], c2 = name[2], c3 = name[3], c4 = name[4];
    char c5 = name[5], c6 = name[6], c7 = name[7], c8 = name[8], c9 = name[9];
    if (c0 >= 'A' && c0 <= 'Z') c0 = (char)(c0 + 32);
    if (c1 >= 'A' && c1 <= 'Z') c1 = (char)(c1 + 32);
    if (c2 >= 'A' && c2 <= 'Z') c2 = (char)(c2 + 32);
    if (c6 >= 'A' && c6 <= 'Z') c6 = (char)(c6 + 32);
    if (c7 >= 'A' && c7 <= 'Z') c7 = (char)(c7 + 32);
    if (c8 >= 'A' && c8 <= 'Z') c8 = (char)(c8 + 32);
    if (c0 != 'p' || c1 != 'c' || c2 != 't' || c5 != '.' ||
        c6 != 't' || c7 != 'x' || c8 != 't' || c9 != '\0')
        return 0;
    if (c3 < '0' || c3 > '9' || c4 < '0' || c4 > '9') return 0;
    uint32_t slot = (uint32_t)(c3 - '0') * 10u + (uint32_t)(c4 - '0');
    if (slot >= 16u) return 0;
    *slot_out = slot;
    return 1;
}

static uint32_t pct_read_file_seq(uint32_t slot) {
    char path[32];
    pct_path_for(slot, path);
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return 0u;
    char hdr[64];
    uint32_t got = 0u;
    uint32_t rc = fx_card_boot_read_native(0, fd, hdr, sizeof(hdr) - 1u, &got);
    (void)fx_card_boot_close(0, fd);
    if (rc != 0u || got < 5u) return 0u;
    hdr[got] = '\0';
    for (uint32_t i = 0u; i + 4u < got; ++i) {
        if (hdr[i] == 's' && hdr[i + 1u] == 'e' && hdr[i + 2u] == 'q' && hdr[i + 3u] == '=') {
            uint32_t val = 0u;
            uint32_t j = i + 4u;
            if (j >= got || hdr[j] < '0' || hdr[j] > '9') return 0u;
            while (j < got && hdr[j] >= '0' && hdr[j] <= '9') {
                val = val * 10u + (uint32_t)(hdr[j] - '0');
                ++j;
            }
            return val;
        }
    }
    return 0u;
}

static void pct_discover_next_slot(void) {
    if (s_pct_inited) return;
    s_pct_inited = 1u;
    uint32_t present_mask = 0u;
    if (fx_z63_directory_open && fx_z63_directory_next && fx_z63_directory_close) {
        int32_t dfd = -1;
        if (fx_z63_directory_open(FX_Z63_CONFIG_DIR, &dfd) == 0u && dfd >= 0) {
            for (uint32_t attempt = 0u; attempt < 512u; ++attempt) {
                uint8_t raw[0x220] __attribute__((aligned(8))) = {0};
                uint32_t st = fx_z63_directory_next(dfd, raw);
                if (st == UINT32_C(0x80000030) || st != 0u) break;
                if (fx_port_translate_module_dirent) fx_port_translate_module_dirent(raw);
                if (raw[0x20e] & 0x18u) continue;
                char name[32] = {0};
                int long_name = raw[14] || raw[15];
                uint32_t limit = long_name ? 31u : 13u;
                uint32_t n = 0u;
                for (uint32_t i = 0u; i < limit && n < 31u; ++i) {
                    uint32_t ch = long_name ? ((uint32_t)raw[14u + 2u * i] | ((uint32_t)raw[15u + 2u * i] << 8)) : raw[i];
                    if (!ch) break;
                    if (ch > 127u) { n = 0u; break; }
                    name[n++] = (char)ch;
                }
                uint32_t slot = 0u;
                if (n && pct_parse_name_slot(name, &slot))
                    present_mask |= (UINT32_C(1) << slot);
            }
            (void)fx_z63_directory_close(dfd);
        }
    }
    uint32_t best_seq = 0u;
    uint32_t best_slot = 0u;
    int found = 0;
    for (uint32_t s = 0u; s < 16u; ++s) {
        if (!(present_mask & (UINT32_C(1) << s))) continue;
        uint32_t seq = pct_read_file_seq(s);
        if (!found || seq > best_seq || (seq == best_seq && s > best_slot)) {
            best_seq = seq;
            best_slot = s;
            found = 1;
        }
    }
    if (found) {
        s_pct_seq = best_seq + 1u;
        s_pct_slot = (best_slot + 1u) & 15u;
    } else {
        s_pct_seq = 1u;
        s_pct_slot = 0u;
    }
}

static const char *pct_verdict_name(uint32_t v) {
    switch (v) {
    case FX_PC_VERDICT_COLD: return "COLD";
    case FX_PC_VERDICT_WARM_CLEAN: return "WARM_CLEAN";
    case FX_PC_VERDICT_WARM_UNCLEAN: return "WARM_UNCLEAN";
    case FX_PC_VERDICT_STALE_ABORT: return "STALE_ABORT";
    case FX_PC_VERDICT_STALE_ROUTE: return "STALE_ROUTE";
    case FX_PC_VERDICT_INSTALL_FAIL: return "INSTALL_FAIL";
    default: return "UNKNOWN";
    }
}

static FxResult fx_z63_pct_write(FxZ63PortState *state, const char *kind_override) {
    if (!state || !ready() || !fx_card_port_attachment_ready()) return FX_STATE;
    if (fx_z63_port_shutdown_pending && fx_z63_port_shutdown_pending()) return FX_BUSY;
    pct_discover_next_slot();
    extern int fx_card_port_pc_record_get(FxBootPcRecord *) __attribute__((weak));
    FxBootPcRecord rec;
    memset(&rec, 0, sizeof(rec));
    int have = fx_card_port_pc_record_get ? fx_card_port_pc_record_get(&rec) : 0;
    const uint32_t slot = s_pct_slot;
    const uint32_t seq = s_pct_seq;
    static char text[1536];
    const uint32_t cap = (uint32_t)sizeof(text) - 1u;
    uint32_t p = 0u;
    p = bootrec_str(text, p, cap, "PCT seq=");
    p = bootrec_u32(text, p, cap, seq);
    p = bootrec_str(text, p, cap, " slot=");
    p = bootrec_u32(text, p, cap, slot);
    p = bootrec_str(text, p, cap, " kind=");
    p = bootrec_str(text, p, cap, kind_override ? kind_override : pct_verdict_name(rec.verdict));
    p = bootrec_str(text, p, cap, " boot_seq=");
    p = bootrec_u32(text, p, cap, rec.boot_seq);
    p = bootrec_str(text, p, cap, " hot_resume=");
    p = bootrec_u32(text, p, cap, rec.hot_resume_count);
    p = bootrec_str(text, p, cap, "\r\nentry=");
    p = bootrec_u32(text, p, cap, rec.entry_phase);
    p = bootrec_str(text, p, cap, ":0x"); p = bootrec_hex32(text, p, cap, rec.entry_gate);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.entry_stage);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.entry_result);
    p = bootrec_str(text, p, cap, "\r\nprev=");
    p = bootrec_u32(text, p, cap, rec.prev_phase);
    p = bootrec_str(text, p, cap, ":0x"); p = bootrec_hex32(text, p, cap, rec.prev_gate);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.prev_stage);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.prev_result);
    p = bootrec_str(text, p, cap, ":0x"); p = bootrec_hex32(text, p, cap, rec.sd_flags);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.sd_not_restored);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.prev_verdict);
    p = bootrec_str(text, p, cap, ":0x"); p = bootrec_hex32(text, p, cap, rec.menu_restore_mask);
    p = bootrec_str(text, p, cap, "\r\nsys=");
    {
        uint32_t st = rec.sysctrl_state, pd_p = rec.sysctrl_pending, pd_d = rec.sysctrl_pd_done;
        if (fx_z63_port_sysctrl_get) fx_z63_port_sysctrl_get(&st, &pd_p, &pd_d);
        p = bootrec_u32(text, p, cap, st);
        p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, pd_p);
        p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, pd_d);
    }
    p = bootrec_str(text, p, cap, " bad_route=");
    p = bootrec_u32(text, p, cap, rec.bad_route_idx);
    p = bootrec_str(text, p, cap, ":0x"); p = bootrec_hex32(text, p, cap, rec.bad_route_word);
    p = bootrec_str(text, p, cap, ":"); p = bootrec_u32(text, p, cap, rec.bad_route_count);
    p = bootrec_str(text, p, cap, " fxpc_ok=");
    p = bootrec_u32(text, p, cap, have ? 1u : 0u);
    p = bootrec_str(text, p, cap, "\r\nsteps=");
    p = bootrec_u32(text, p, cap, rec.step_count);
    p = bootrec_str(text, p, cap, " ");
    uint32_t nsteps = rec.step_count < FX_BOOT_PC_STEP_CAP ? rec.step_count : FX_BOOT_PC_STEP_CAP;
    for (uint32_t i = 0u; i < nsteps && p + 12u < cap; ++i) {
        if (i) text[p++] = ',';
        p = bootrec_u32(text, p, cap, rec.steps[i] >> 24u);
        text[p++] = ':';
        p = bootrec_u32(text, p, cap, rec.steps[i] & UINT32_C(0x00ffffff));
    }
    if (fx_card_port_pc_prev_events) {
        uint32_t pev[FX_BOOT_PC_EV_CAP];
        uint32_t pcnt = fx_card_port_pc_prev_events(pev);
        p = bootrec_str(text, p, cap, "\r\nprev_ev=");
        p = bootrec_u32(text, p, cap, pcnt);
        p = bootrec_str(text, p, cap, " ");
        uint32_t pn = pcnt < FX_BOOT_PC_EV_CAP ? pcnt : FX_BOOT_PC_EV_CAP;
        for (uint32_t i = 0u; i < pn && p + 16u < cap; ++i) {
            uint32_t e = pev[i];
            if (i) text[p++] = ',';
            p = bootrec_u32(text, p, cap, e >> 24u);
            text[p++] = ':';
            p = bootrec_u32(text, p, cap, (e >> 16u) & 0xffu);
            text[p++] = ':';
            p = bootrec_hex32(text, p, cap, e & 0xffffu);
        }
    }
    p = bootrec_str(text, p, cap, "\r\nev=");
    p = bootrec_u32(text, p, cap, rec.ev_count);
    p = bootrec_str(text, p, cap, " ");
    uint32_t nev = rec.ev_count < FX_BOOT_PC_EV_CAP ? rec.ev_count : FX_BOOT_PC_EV_CAP;
    for (uint32_t i = 0u; i < nev && p + 16u < cap; ++i) {
        uint32_t e = rec.ev_ring[i];
        if (i) text[p++] = ',';
        p = bootrec_u32(text, p, cap, e >> 24u);
        text[p++] = ':';
        p = bootrec_u32(text, p, cap, (e >> 16u) & 0xffu);
        text[p++] = ':';
        p = bootrec_hex32(text, p, cap, e & 0xffffu);
    }
    p = bootrec_str(text, p, cap, "\r\nrt=ar:");
    p = bootrec_u32(text, p, cap, atomic_load_explicit(&state->app_ready, memory_order_acquire));
    p = bootrec_str(text, p, cap, " src:");
    p = bootrec_u32(text, p, cap, fx_z63_port_app_ready_src ? fx_z63_port_app_ready_src() : 0u);
    p = bootrec_str(text, p, cap, " t:");
    p = bootrec_u32(text, p, cap, state->boot_app_ready_ms);
    p = bootrec_str(text, p, cap, " w:");
    p = bootrec_u32(text, p, cap, atomic_load_explicit(&state->worker_count, memory_order_acquire));
    p = bootrec_str(text, p, cap, " mr:");
    p = bootrec_u32(text, p, cap, atomic_load_explicit(&state->menu_install_reason, memory_order_acquire));
    p = bootrec_str(text, p, cap, " rm:");
    p = bootrec_u32(text, p, cap, atomic_load_explicit(&state->media_removed, memory_order_acquire));
    p = bootrec_str(text, p, cap, "\r\n");
    text[p] = '\0';
    char path[32];
    pct_path_for(slot, path);
    (void)fx_z63_journal_native_remove(path);
    int32_t fd = fx_z63_journal_native_open(path, 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, p, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    if (rc == 0u && written == p && closed == 0u) {
        s_pct_seq = seq + 1u;
        s_pct_slot = (slot + 1u) & 15u;
        if (fx_card_port_pc_step) fx_card_port_pc_step(FX_PC_STEP_PCT_FLUSH, slot);
        return FX_OK;
    }
    return FX_IO;
}
