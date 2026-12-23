#include "storage_paths.h"
#include "fenestra_weak.h"
#include "port.h"
#include "task.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_startup_files.h"
#include "fenestra_shutdown_epoch.h"
#include "fenestra_memory.h"
#include "movie_trace_bridge.h"
#include "fenestra_gate.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"
#include "boot_timing.h"
#include "boot_package_cache.h"
#include "save_diag.h"
#include "log_pipeline.h"
#include "burst_c40.h"
#include "fenestra_z63_sdk.h"
#ifdef FX_HOT_RESUME
#include "hot_resume.h"
#endif

/* Present only in the ProRes-enabled Port build. */
FX_WEAK_DECL(void, fx_z63_hot_tick, (FxZ63PortState *)); /* hot_load.c */
FX_WEAK_DECL(void, fx_z63_prores_service, (FxZ63PortState *));
FX_WEAK_DECL(void, fx_z63_fn3_boot_if_attached, (FxZ63PortState *));
FX_WEAK_DECL(int, fx_card_port_app_ready_seen, (void));
FX_WEAK_DECL(void, fx_z63_port_run_app_ready_once, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(uint32_t, fx_z63_port_take_late_app_ready, (void));
FX_WEAK_DECL(uint32_t, fx_z63_port_app_ready_src, (void));
FX_WEAK_DECL(void, fx_z63_port_menu_try_install, (FxZ63PortState *));
/* Stock Setup page and its published font/attribute roots: non-zero only once
 * the stock menu system is up. Checked, never written. */
FX_WEAK_DECL(int, fx_z63_stock_menu_ready, (void));
FX_WEAK_DECL(int, fx_z63_item51_record_busy, (void));
FX_WEAK_DECL(void, fx_z63_fenestra_gate_verify, (FxZ63PortState *));
FX_WEAK_DECL(void, fx_z63_boot_pkg_sync_notify, (const FxZ63PortState *));
FX_WEAK_DECL(void, fx_z63_boot_pkg_sync_poll, (FxZ63PortState *));
FX_WEAK_DECL(int, fx_z63_port_card_quiet, (const FxZ63PortState *));
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);

/* One lifetime-covered Port tick: runs from the persistent settings worker for
 * the whole attach, independent of module workers. */
#if FX_Z63_DEV_DIAG
FX_WEAK_DECL(uint32_t, fx_z63_diag_dump_now, (FxZ63PortState *state));
FX_WEAK_DECL(uint32_t, fx_z63_diag_last_step, (void));
#endif
FX_WEAK_DECL(void, fx_z63_debug_orphan_poll, (FxZ63PortState *));
FX_WEAK_DECL(void, fx_z63_burst_c40_tick, (FxZ63PortState *));

/* LOADTIME/BOOTREC/DIAG and any deferred FXGT upgrade save are written here,
 * from the settings worker, never from the Sysc APP_READY dispatch: on the
 * camera a file write issued in that dispatch context returns 0 bytes, while
 * this worker's writes land. */
static void write_boot_files(FxZ63PortState *state) {
    uint32_t pending = atomic_load_explicit(&state->boot_files_pending, memory_order_acquire);
    if (!pending) return;
#ifdef FX_HOT_RESUME
    /* A resumed session only refreshes BOOTREC (one result line) and a pending
     * gate save; the cold-boot timing and DIAG files stay as they are. */
    FxHotInfo hot;
    fx_hot_resume_info(&hot);
    if (hot.count && (pending & 5u)) {
        atomic_fetch_and_explicit(&state->boot_files_pending, ~5u, memory_order_acq_rel);
        pending &= ~5u;
        if (!pending) return;
    }
#endif
    /* Owner decision: defer all diagnostic writes until all plugins finish. */
    FxZ63StartupDiag sd_gate;
    fx_z63_startup_diag(&sd_gate);
    if (!sd_gate.bg_done) return;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_port_card_quiet) && fx_z63_port_card_quiet(state)) return;
    if (!atomic_compare_exchange_strong(&state->boot_files_pending, &pending, 0u)) return;
    uint32_t again = 0u;
    if (pending & 8u) {
        if (fx_z63_fenestra_gate_persist_pending(state) < 0) again |= 8u;
    }
    if (pending & 2u) {
        if (fx_z63_boot_record_write(state) != FX_OK) again |= 2u;
    }
#if FX_Z63_DEV_DIAG
    if ((pending & 4u) && FX_WEAK_HOOK_PRESENT(fx_z63_diag_dump_now)) {
        if (fx_z63_diag_dump_now(state) != FX_OK) again |= 4u;
    }
    if (pending & 1u) {
        uint32_t diag_step = FX_WEAK_HOOK_PRESENT(fx_z63_diag_last_step) ? fx_z63_diag_last_step() : 0u;
        uint32_t ar_src = FX_WEAK_HOOK_PRESENT(fx_z63_port_app_ready_src) ? fx_z63_port_app_ready_src() : 0u;
        uint32_t ar = atomic_load_explicit(&state->app_ready, memory_order_acquire);
        fx_z63_bootdiag_set_app_ready(ar, ar_src, state->boot_app_ready_ms, diag_step);
        if (fx_z63_bootdiag_write("menu_install") != FX_OK)
            again |= 1u;
        else {
            if (fx_z63_timing_write(state->boot_worker_ms, state->boot_worker_count) != FX_OK)
                again |= 1u;
        }
    } else if (again & 4u) {
        uint32_t diag_step = FX_WEAK_HOOK_PRESENT(fx_z63_diag_last_step) ? fx_z63_diag_last_step() : 0u;
        uint32_t ar_src = FX_WEAK_HOOK_PRESENT(fx_z63_port_app_ready_src) ? fx_z63_port_app_ready_src() : 0u;
        uint32_t ar = atomic_load_explicit(&state->app_ready, memory_order_acquire);
        fx_z63_bootdiag_set_app_ready(ar, ar_src, state->boot_app_ready_ms, diag_step);
        again |= 1u;
    }
#endif
    /* The card may still be settling right after APP_READY: retry a failed
     * file on later ticks, but never forever. */
    if (again && atomic_fetch_add_explicit(&state->boot_files_retry, 1u, memory_order_relaxed) < 32u)
        atomic_fetch_or_explicit(&state->boot_files_pending, again, memory_order_release);
}

static int port_ready(FxZ63PortState *state);

/* Shutdown serializes against a settings-worker maintenance tick so a card
 * write already in flight (BOOTREC/LOADTIME/DIAG/FXGT/gyro) completes before
 * the clean-shutdown flag is removed and routes are uninstalled. A tick that
 * races with STOP exits without touching the card. */
static _Atomic uint32_t s_maintenance_active;
int fx_z63_startup_maintenance_idle(void) {
    return atomic_load_explicit(&s_maintenance_active, memory_order_acquire) == 0u;
}

void fx_z63_startup_maintenance(FxZ63PortState *state) {
    if (state) atomic_fetch_add_explicit(&s_maintenance_active, 1u, memory_order_acq_rel);
    if (state && (atomic_load_explicit(&state->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP)) {
        atomic_fetch_sub_explicit(&s_maintenance_active, 1u, memory_order_release);
        return;
    }
    if (state) atomic_fetch_add_explicit(&state->maintenance_ticks, 1u, memory_order_relaxed);
    if (state) fx_z63_startup_poll_workers(state);
    if (state && !atomic_load_explicit(&state->app_ready, memory_order_acquire) &&
        FX_WEAK_HOOK_PRESENT(fx_z63_port_run_app_ready_once)) {
        if (FX_WEAK_HOOK_PRESENT(fx_card_port_app_ready_seen) && fx_card_port_app_ready_seen())
            fx_z63_port_run_app_ready_once(state, 2u);
        else if (FX_WEAK_HOOK_PRESENT(fx_z63_port_take_late_app_ready)) {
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
        FX_WEAK_HOOK_PRESENT(fx_z63_port_menu_try_install)) {
        /* 256 ticks at 33 ms is ~8 s of retries, enough for the roots to
         * come up; after that the Setup page getter still retries on use. */
        if (atomic_fetch_add_explicit(&state->menu_retry_ticks, 1u, memory_order_relaxed) < 256u)
            fx_z63_port_menu_try_install(state);
    }
#if FX_Z63_DEV_DIAG
    if (state && atomic_load_explicit(&state->app_ready, memory_order_acquire)) {
        /* Refresh DIAG.TXT from the settings worker after menu install or a
         * burst/hook update (debounced >= 2s, never before APP_READY, never on
         * the UI thread). */
        FX_WEAK_DECL(void, z63_menu2_reg_stats, (uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *));
        FX_WEAK_DECL(void, fx_z63_pc_diag, (const FxZ63PortState *, uint32_t *, uint32_t *, uint32_t *));
        FX_WEAK_DECL(void, fx_z63_pc_diag_ex, (uint32_t out[9]));
        FX_WEAK_DECL(int, z63_svc_video_color_diag, (FxZ63VideoColorDiag *, uint32_t *, int32_t *, uint32_t *));
        FX_WEAK_DECL(uint32_t, z63_svc_video_color_ui_seq, (void));
        FX_WEAK_DECL(uint32_t, fx_z63_log_curve_hits, (uint32_t));
        FX_WEAK_DECL(void, fx_z63_log_pipeline_diag, (FxZ63LogPipelineDiag *));
        FX_WEAK_DECL(void, fx_z63_burst_c40_status, (FxZ63BurstC40Status *));
        FxZ63BurstC40Status c40 = {0};
        if (FX_WEAK_HOOK_PRESENT(fx_z63_burst_c40_status)) fx_z63_burst_c40_status(&c40);
        static uint64_t s_last_diag_sig, s_last_diag_ms;
        static uint32_t s_diag_30s_done;
        uint32_t m_ok = 0u, m_fail = 0u, m_last = 0u, m_lfail = 0u, m_use = 0u;
        uint32_t pv = 0u, fm = 0u, mc = 0u, vd_seq = 0u, vd_af = 0u, ui_seq = 0u;
        uint32_t lc_hits = 0u;
        FxZ63LogPipelineDiag lp = {0};
        int32_t vd_arc = 0;
        uint32_t pex[9] = {0};
        if (FX_WEAK_HOOK_PRESENT(z63_menu2_reg_stats)) z63_menu2_reg_stats(&m_ok, &m_fail, &m_last, &m_lfail, &m_use);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_pc_diag)) fx_z63_pc_diag(state, &pv, &fm, &mc);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_pc_diag_ex)) fx_z63_pc_diag_ex(pex);
        if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_diag)) (void)z63_svc_video_color_diag(0, &vd_seq, &vd_arc, &vd_af);
        if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_ui_seq)) ui_seq = z63_svc_video_color_ui_seq();
        if (FX_WEAK_HOOK_PRESENT(fx_z63_log_curve_hits)) lc_hits = fx_z63_log_curve_hits(1u) + fx_z63_log_curve_hits(2u);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_log_pipeline_diag)) fx_z63_log_pipeline_diag(&lp);
        uint64_t now = fx_card_boot_clock_ms(0);
        uint64_t sig = (uint64_t)atomic_load_explicit(&state->menu, memory_order_acquire) ^
            ((uint64_t)m_use << 1) ^ ((uint64_t)(m_ok + m_fail) << 7) ^
            ((uint64_t)mc << 17) ^ ((uint64_t)state->precapture.admitted << 29) ^
            ((uint64_t)state->precapture.kept << 37) ^
            ((uint64_t)state->precapture.refused << 45) ^
            ((uint64_t)state->precapture.published << 23) ^
            ((uint64_t)pex[0] << 11) ^ ((uint64_t)pex[1] << 3) ^
            ((uint64_t)pex[5] << 19) ^ ((uint64_t)pex[6] << 27) ^
            ((uint64_t)pex[7] << 33) ^
            ((uint64_t)ui_seq << 31) ^ ((uint64_t)vd_seq << 43) ^
            ((uint64_t)vd_af << 51) ^
            ((uint64_t)lc_hits << 13) ^
            ((uint64_t)c40.state << 47) ^ ((uint64_t)(c40.last_base_index & 15u) << 35) ^
            ((uint64_t)(c40.last_gap & 15u) << 25) ^
            ((uint64_t)(lp.m1_applied + lp.nctg_name_hits + lp.prores_copy_hits + lp.prores_kc_hits) << 39) ^
            ((uint64_t)atomic_load_explicit(&state->nraw.last_bytes, memory_order_relaxed) << 5) ^
            ((uint64_t)atomic_load_explicit(&state->nraw.last_index, memory_order_relaxed) << 41) ^
            ((uint64_t)atomic_load_explicit(&state->h265.applied, memory_order_relaxed) << 49) ^
            ((uint64_t)atomic_load_explicit(&state->h265.last_target_bps, memory_order_relaxed) << 9) ^
            ((uint64_t)atomic_load_explicit(&state->h265_hook.sequence, memory_order_acquire) << 53) ^
            ((uint64_t)atomic_load_explicit(&state->nraw_hook.revision, memory_order_acquire) << 59) ^
            ((uint64_t)(uint32_t)state->fenestra_adapter.font_armed << 15) ^
            ((uint64_t)atomic_load_explicit(&state->font_active, memory_order_acquire) << 21) ^
            ((uint64_t)(uint32_t)state->fenestra_adapter.font_last_result << 31);
        if (!s_diag_30s_done && state->boot_app_ready_ms &&
            now >= (uint64_t)state->boot_app_ready_ms + 30000u) {
            s_diag_30s_done = 1u;
            s_last_diag_sig = sig;
            s_last_diag_ms = now;
            atomic_fetch_or_explicit(&state->boot_files_pending, 4u, memory_order_release);
        } else if (s_last_diag_sig && sig != s_last_diag_sig) {
            if (now >= s_last_diag_ms + 2000u) {
                s_last_diag_sig = sig;
                s_last_diag_ms = now;
                atomic_fetch_or_explicit(&state->boot_files_pending, 4u, memory_order_release);
            }
        } else if (!s_last_diag_sig) {
            s_last_diag_sig = sig;
            s_last_diag_ms = now;
        }
    }
#endif
    if (state && FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_gate_verify)) fx_z63_fenestra_gate_verify(state);
    if (state) fx_z63_startup_poll_deferred(state);
    if (state)
        write_boot_files(state);
    if (state && FX_WEAK_HOOK_PRESENT(fx_z63_boot_pkg_sync_poll) &&
        !(FX_WEAK_HOOK_PRESENT(fx_z63_port_card_quiet) && fx_z63_port_card_quiet(state))) fx_z63_boot_pkg_sync_poll(state);
    if (state && FX_WEAK_HOOK_PRESENT(fx_z63_hot_tick)) fx_z63_hot_tick(state);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_prores_service)) fx_z63_prores_service(state);
    if (state) fx_z63_font_boot_if_attached(state);
    if (state && FX_WEAK_HOOK_PRESENT(fx_z63_fn3_boot_if_attached)) fx_z63_fn3_boot_if_attached(state);
    if (state) (void)fx_z63_fenestra_gate_r3d_retry(state);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_burst_c40_tick)) fx_z63_burst_c40_tick(state);
    fx_z63_movie_trace_tick(state);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_debug_orphan_poll)) fx_z63_debug_orphan_poll(state);
    if (state) atomic_fetch_sub_explicit(&s_maintenance_active, 1u, memory_order_release);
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
#if FX_Z63_DEV_DIAG
    fx_z63_bootdiag_write(stage);
#else
    (void)stage;
#endif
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
    FxStartupFiles files = {.profile = &profile, .shutdown_epoch = &disabled};
    FxStartupIO io;
    FxResult r = fx_startup_files(&io, &files);
    bootdiag("startup_files", r);
    if (r != FX_OK) return r;
    fx_startup_init_profile(&state->startup, 0, 630201u);
    r = fx_startup_inspect(&state->startup, &io);
    if (r != FX_CLOSE && fx_card_port_boot_aborted()) return FX_INTERRUPTED;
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
    FxStartupFiles files={.profile=&profile,.shutdown_epoch=&disabled};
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
    /* Shutdown active with its cleanup window open: only the owned flag may go. */
    const _Atomic uint32_t enabled=FX_SD_STEP|FX_SD_ACTIVE|FX_SD_CLEANUP;
    FxStartupFiles files={.profile=&profile,.shutdown_epoch=&enabled};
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
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_stock_menu_ready) || fx_z63_stock_menu_ready()) mask |= 1u << 4;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_item51_record_busy) || !fx_z63_item51_record_busy()) mask |= 1u << 5;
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
    FxStartupFiles files = {.profile = &profile, .shutdown_epoch = &disabled};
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
#ifdef FX_HOT_RESUME
    /* Created early in the attach: idle until the attach has finished. */
    while (atomic_load_explicit(&state->settings, memory_order_acquire) == FX_Z63_SETTINGS_STARTING)
        if (fx_card_boot_wait_ms(0, 33u) != FX_OK) break;
#endif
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

#ifdef FX_HOT_RESUME
void fx_z63_startup_adopt_settings(void) {
    atomic_store_explicit(&s_settings_running, 1u, memory_order_release);
}

void fx_z63_startup_settings_ended(void) {
    atomic_store_explicit(&s_settings_running, 0u, memory_order_release);
}

/* One thread for the life of the Port: the settings worker of each session,
 * and between sessions the watcher that brings the next one up. */
static void settings_thread(void *context) {
    FxZ63PortState *state = context;
    do {
        if (state) settings_worker(state);
        else fx_z63_startup_settings_ended();
    } while (fx_hot_resume_wait() && ((state = fx_z63_port_state()), 1));
}

void fx_z63_startup_watch_start(FxZ63PortState *state) {
    /* The reinstall runs on this thread, so it needs the Loader worker's stack. */
    enum { SETTINGS_STACK = 32768u };
    uint32_t empty = 0u;
    (void)atomic_compare_exchange_strong(&state->settings, &empty, FX_Z63_SETTINGS_STARTING);
    if (atomic_load_explicit(&s_settings_running, memory_order_acquire)) return;
    void *allocation = fx_card_boot_allocate(0, SETTINGS_STACK + 15u);
    if (allocation) {
        FxZ63TaskScope task = {0};
        FxResult created = fx_z63_task_create(&task, settings_thread, state,
            (void *)(((uintptr_t)allocation + 15u) & ~(uintptr_t)15u),
            SETTINGS_STACK, 33u, 1u, UINT32_MAX);
        if (created != FX_OK) fx_card_boot_release(0, allocation);
        else {
            fx_hot_heap_forget(allocation); /* the thread keeps it for good */
            fx_z63_startup_adopt_settings();
            if (fx_z63_task_resume(&task) == FX_OK) return;
            fx_z63_startup_settings_ended();
        }
    }
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_release);
}

void fx_z63_startup_settings_start(FxZ63PortState *state) {
    const uint32_t status = atomic_load_explicit(&state->journal_status, memory_order_acquire);
    uint32_t starting = FX_Z63_SETTINGS_STARTING;
    if ((settings_command_allowed(status, FX_Z63_SETTINGS_TOGGLE) ||
         settings_command_allowed(status, FX_Z63_SETTINGS_RESET)) && ready())
        (void)atomic_compare_exchange_strong(&state->settings, &starting, FX_Z63_SETTINGS_IDLE);
    else
        atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_release);
}
#else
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
#endif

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

#if FX_Z63_DEV_DIAG
/* Owned by module_worker.c: final FxResult and how long the plugin took from
 * task start to its last phase change. Weak so the record links before the
 * worker side publishes them. */
FX_WEAK_DEF(FxResult, fx_z63_worker_result, (const FxZ63ModuleWorker *worker))
{
    (void)worker;
    return FX_STATE;
}
FX_WEAK_DEF(uint32_t, fx_z63_worker_stage_ms, (const FxZ63ModuleWorker *worker))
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
#endif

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
#if !FX_Z63_DEV_DIAG
    /* Release minimal error record: previous boot stop step + failed plugins. */
    uint32_t pos = 0u;
    FX_WEAK_DECL(int, fx_card_port_pc_record_get, (FxBootPcRecord *));
    if (FX_WEAK_HOOK_PRESENT(fx_card_port_pc_record_get)) {
        FxBootPcRecord rec;
        if (fx_card_port_pc_record_get(&rec)) {
            pos = bootrec_str(out, pos, cap, "prev=");
            pos = bootrec_u32(out, pos, cap, rec.boot_seq);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, rec.verdict);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, rec.prev_phase);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, rec.prev_stage);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, rec.prev_result);
            /* Last power-off: shutdown flags (1 = clean) : hooks left in place. */
            pos = bootrec_str(out, pos, cap, "\r\noff=");
            pos = bootrec_u32(out, pos, cap, rec.sd_flags);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, rec.sd_not_restored);
            pos = bootrec_str(out, pos, cap, "\r\n");
        }
    }
#ifdef FX_HOT_RESUME
    /* Times resumed since the cold start : reason (1 = resumed). */
    FxHotInfo hot;
    fx_hot_resume_info(&hot);
    if (hot.count) {
        pos = bootrec_str(out, pos, cap, "hot=");
        pos = bootrec_u32(out, pos, cap, hot.count);
        pos = bootrec_str(out, pos, cap, ":");
        pos = bootrec_u32(out, pos, cap, hot.reason);
        pos = bootrec_str(out, pos, cap, "\r\n");
    }
#endif
    FxZ63StartupDiag sd;
    fx_z63_startup_diag(&sd);
    pos = bootrec_str(out, pos, cap, "rc=");
    pos = bootrec_u32(out, pos, cap, sd.window_rc);
    pos = bootrec_str(out, pos, cap, ":");
    pos = bootrec_u32(out, pos, cap, sd.catalog_rc);
    pos = bootrec_str(out, pos, cap, ":");
    pos = bootrec_u32(out, pos, cap, sd.arm_rc);
    pos = bootrec_str(out, pos, cap, ":");
    pos = bootrec_u32(out, pos, cap, sd.start_rc);
    pos = bootrec_str(out, pos, cap, " failed=");
    pos = bootrec_u32(out, pos, cap, sd.failed_count);
    pos = bootrec_str(out, pos, cap, " to=");
    pos = bootrec_u32(out, pos, cap, sd.timed_out);
    pos = bootrec_str(out, pos, cap, "\r\n");
    const uint32_t rcount = fx_z63_plugin_result_count(state);
    for (uint32_t i = 0u; i < rcount && pos < cap; ++i) {
        FxZ63PluginResult pr;
        if (!fx_z63_plugin_result_get(state, i, &pr)) continue;
        if (pr.stage == FX_Z63_PLUGIN_ENTERED && pr.result == FX_OK) continue;
        pos = bootrec_str(out, pos, cap, pr.name[0] ? pr.name : "?");
        pos = bootrec_str(out, pos, cap, " st=");
        pos = bootrec_u32(out, pos, cap, pr.stage);
        pos = bootrec_str(out, pos, cap, " rc=");
        pos = bootrec_u32(out, pos, cap, pr.result);
        pos = bootrec_str(out, pos, cap, "\r\n");
    }
    return pos < cap ? pos : cap;
#else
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
    pos = bootrec_u32(out, pos, cap, FX_WEAK_HOOK_PRESENT(fx_z63_port_app_ready_src) ? fx_z63_port_app_ready_src() : 0u);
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
#ifdef FX_HOT_RESUME
        /* Times resumed since the cold start : ms until ready : plugins in :
         * reason (1 = resumed). */
        FxHotInfo hot;
        fx_hot_resume_info(&hot);
        if (hot.count) {
            pos = bootrec_str(out, pos, cap, "\r\nhot_resume=");
            pos = bootrec_u32(out, pos, cap, hot.count);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, state->boot_app_ready_ms - hot.began_ms);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, sd.entered_count);
            pos = bootrec_str(out, pos, cap, ":");
            pos = bootrec_u32(out, pos, cap, hot.reason);
            /* Where the time went: package status, then ms for package, plugin
             * start, all plugins in, settings, ready work; then card opens. */
            FxZ63CardIoStats io;
            fx_z63_card_io_stats(&io);
            const uint32_t parts[] = {fx_z63_boot_pkg_status(), fx_z63_timing_get(FX_T_CATALOG),
                fx_z63_timing_get(FX_T_WORKERS), fx_z63_timing_get(FX_T_WORKERS_BG),
                fx_z63_timing_get(FX_T_APP_GATE), fx_z63_timing_get(FX_T_APP_TOTAL),
                io.open_ops, io.open_ms, io.dir_ops, io.dir_ms};
            pos = bootrec_str(out, pos, cap, "\r\nhot_parts=");
            for (uint32_t i = 0u; i < sizeof(parts) / sizeof(parts[0]); ++i) {
                if (i) pos = bootrec_str(out, pos, cap, ":");
                pos = bootrec_u32(out, pos, cap, parts[i]);
            }
        }
#endif
    }
    pos = bootrec_str(out, pos, cap, "\r\nworkers=");
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    pos = bootrec_u32(out, pos, cap, count);
    {
        FX_WEAK_DECL(int, fx_card_port_pc_record_get, (FxBootPcRecord *));
        if (FX_WEAK_HOOK_PRESENT(fx_card_port_pc_record_get)) {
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
#endif
}

/* Delete, then create: the stock FS does not rewrite an existing entry in
 * place (see fx_z63_cfg_store), so a plain create-open could leave the
 * previous boot's record on the card. */
FxResult fx_z63_boot_record_write(FxZ63PortState *state) {
    if (!state || !ready() || !fx_card_port_attachment_ready()) return FX_STATE;
#if FX_Z63_DEV_DIAG
    static char text[3072];
#else
    char text[512];
#endif
    const uint32_t len = bootrec_build(state, text, (uint32_t)sizeof(text) - 1u);
    text[len] = '\0';
#if FX_Z63_DEV_DIAG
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
#else
    (void)fx_z63_journal_native_remove(BOOTREC_PATH);
    int32_t fd = fx_z63_journal_native_open(BOOTREC_PATH, 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, len, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    return rc == 0u && written == len && closed == 0u ? FX_OK : FX_IO;
#endif
}
