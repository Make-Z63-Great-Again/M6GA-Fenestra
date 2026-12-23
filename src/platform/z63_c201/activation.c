#include "port.h"
#include "catalog.h"
#include "boot_timing.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_weak.h"
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern FxResult fx_card_port_claim_workers(void);
extern FxResult fx_card_port_close_start_window(void);
extern FxResult fx_card_port_confirm_workers(void);
extern int fx_card_port_can_start_workers(void);
extern int fx_card_port_workers_confirmed(void);
extern int fx_card_port_workers_can_run(void);
FX_WEAK_DECL(int, fx_z63_startup_wait_settings_idle, (uint32_t max_ms));

static _Atomic uint32_t s_stop_status;

/* Places kept free for plugins that are loaded while the camera runs. The
 * menu action table in module_worker.c holds 32 plugins. */
enum { HOT_SPARE_WORKERS = 8u, HOT_WORKER_LIMIT = 32u };
static uint32_t s_worker_capacity;

uint32_t fx_z63_startup_worker_capacity(void) { return s_worker_capacity; }

uint32_t fx_z63_startup_stop_status(void) {
    return atomic_load_explicit(&s_stop_status, memory_order_acquire);
}

#if !defined(__aarch64__)
FX_WEAK_DEF(FxResult, fx_z63_catalog_collect_pkg, (
    FxModuleInventory *inventory, FxZ63BootPkgHolder **pkg_out)) {
    if (pkg_out) *pkg_out = 0;
    return fx_z63_catalog_collect(inventory);
}
FX_WEAK_DEF(FxResult, fx_z63_worker_start_pkg, (
    const FxDiscoveredModule *entry, uint32_t owner, uint32_t generation,
    FxZ63BootPkgHolder *holder, const uint8_t *pkg_data, uint32_t pkg_bytes,
    const uint8_t pkg_sha256[32], FxZ63ModuleWorker **out, FxZ63PluginFail *fail)) {
    (void)holder; (void)pkg_data; (void)pkg_bytes; (void)pkg_sha256;
    return fx_z63_worker_start(entry, owner, generation, out, fail);
}
FX_WEAK_DEF(void, fx_z63_boot_pkg_retain, (FxZ63BootPkgHolder *holder)) { (void)holder; }
FX_WEAK_DEF(void, fx_z63_boot_pkg_release, (FxZ63BootPkgHolder *holder)) { (void)holder; }
FX_WEAK_DEF(uint64_t, fx_z63_worker_load_ms, (const FxZ63ModuleWorker *worker)) {
    (void)worker; return 0u;
}
#if FX_Z63_DEV_DIAG
FX_WEAK_DEF(void, fx_z63_card_io_mark_phase, (uint32_t phase)) { (void)phase; }
#endif
FX_WEAK_DEF(int, fx_z63_catalog_needs_dir_verify, (void)) { return 0; }
FX_WEAK_DEF(FxResult, fx_z63_catalog_verify_deferred, (
    FxZ63BootPkgHolder *holder, FxModuleInventory *fallback_out, int *matched_out)) {
    (void)holder; (void)fallback_out;
    if (matched_out) *matched_out = 1;
    return FX_OK;
}
#endif

static _Atomic uint32_t media_removed_early;
static _Atomic uint32_t media_epoch_early;
static _Atomic uint32_t card_io_rejected_early;
static _Atomic uint32_t media_first_error_early;
static _Atomic uint32_t media_stop_early;

int fx_z63_port_can_start_workers(void) {
    return fx_card_port_can_start_workers() && fx_card_port_card_mounted();
}

int fx_z63_port_admits_modules(void) {
    return fx_z63_data_service_guard_active() && fx_card_port_workers_can_run() && fx_card_port_card_mounted();
}

static int safe_mode_requested(void) {
    /* The dedicated DISP/BACK key is sampled by the stock early input path and
     * is not used by card mount. Platform-specific builds may override this. */
    FX_WEAK_DECL(int, fx_card_boot_safe_key_held, (void));
    return FX_WEAK_HOOK_PRESENT(fx_card_boot_safe_key_held) && fx_card_boot_safe_key_held();
}

static void signal_stop(FxZ63PortState *state) {
    uint32_t n=atomic_load_explicit(&state->worker_count,memory_order_acquire);
    if (!state->workers) return;
    for(uint32_t i=0u;i<n;++i)fx_z63_worker_request_stop(state->workers[i]);
}

void fx_z63_port_merge_early_media(FxZ63PortState *state) {
    if (!state) return;
    const uint32_t epoch = atomic_exchange_explicit(&media_epoch_early, 0u, memory_order_acq_rel);
    const uint32_t rejected = atomic_exchange_explicit(&card_io_rejected_early, 0u, memory_order_acq_rel);
    const uint32_t first_error = atomic_exchange_explicit(&media_first_error_early, 0u, memory_order_acq_rel);
    const uint32_t removed = atomic_exchange_explicit(&media_removed_early, 0u, memory_order_acq_rel);
    const uint32_t stop = atomic_exchange_explicit(&media_stop_early, 0u, memory_order_acq_rel);
    if (epoch) atomic_fetch_add_explicit(&state->media_epoch, epoch, memory_order_acq_rel);
    if (rejected) atomic_fetch_add_explicit(&state->card_io_rejected, rejected, memory_order_relaxed);
    if (first_error) {
        uint32_t empty = 0u;
        (void)atomic_compare_exchange_strong_explicit(&state->media_first_error, &empty, first_error,
                                                      memory_order_release, memory_order_relaxed);
        atomic_store_explicit(&state->media_error_observed, first_error, memory_order_release);
    }
    if (removed || stop) {
        atomic_store_explicit(&state->media_removed, 1u, memory_order_release);
        atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_acq_rel);
        signal_stop(state);
    }
}

int fx_z63_port_media_removed(void) {
    FxZ63PortState *state = fx_z63_port_state();
    return state ? atomic_load_explicit(&state->media_removed, memory_order_acquire) != 0u :
        atomic_load_explicit(&media_removed_early, memory_order_acquire) != 0u;
}

void fx_z63_port_media_latch(FxZ63PortState *state, uint32_t error) {
    if (!state) state = fx_z63_port_state();
    if (!state) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&media_removed_early, &expected, 1u,
                                                   memory_order_acq_rel, memory_order_acquire)) {
            atomic_fetch_add_explicit(&media_epoch_early, 1u, memory_order_acq_rel);
            atomic_store_explicit(&media_first_error_early, error, memory_order_release);
        }
        atomic_store_explicit(&media_stop_early, 1u, memory_order_release);
        return;
    }
    uint32_t expected = 0u;
    if (atomic_compare_exchange_strong_explicit(&state->media_removed, &expected, 1u,
                                               memory_order_acq_rel,
                                               memory_order_acquire)) {
        atomic_fetch_add_explicit(&state->media_epoch, 1u, memory_order_acq_rel);
        atomic_store_explicit(&state->media_first_error, error, memory_order_release);
    }
    atomic_store_explicit(&state->media_error_observed, error, memory_order_release);
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_acq_rel);
    signal_stop(state);
}

void fx_z63_port_media_reinsert(FxZ63PortState *state) {
    if (!state) state = fx_z63_port_state();
    if (!state) {
        if (atomic_exchange_explicit(&media_removed_early, 0u, memory_order_acq_rel))
            atomic_fetch_add_explicit(&media_epoch_early, 1u, memory_order_acq_rel);
        atomic_store_explicit(&media_stop_early, 0u, memory_order_release);
        return;
    }
    if (atomic_exchange_explicit(&state->media_removed, 0u, memory_order_acq_rel))
        atomic_fetch_add_explicit(&state->media_epoch, 1u, memory_order_acq_rel);
    /* The stock error word may be sticky across a successful mount. Treat the
     * current first error as already observed so a stale value cannot relatch
     * the Port before a later CardRemove event arrives. */
    atomic_store_explicit(&state->media_error_observed,
                          atomic_load_explicit(&state->media_first_error, memory_order_acquire),
                          memory_order_release);
}

void fx_z63_port_card_io_rejected(void) {
    FxZ63PortState *state = fx_z63_port_state();
    if (state) atomic_fetch_add_explicit(&state->card_io_rejected, 1u, memory_order_relaxed);
    else atomic_fetch_add_explicit(&card_io_rejected_early, 1u, memory_order_relaxed);
}

static FxResult wait_for_window(void) {
    for(uint32_t i=0u;i<1000u;++i) {
        FxResult r=fx_card_port_claim_workers();
        if(r!=FX_STATE)return r;
        if(fx_card_port_boot_aborted())return FX_INTERRUPTED;
        r=fx_card_boot_wait_ms(0,5u);
        if(r!=FX_OK)return r;
    }
    return FX_TIMEOUT;
}

/* One shared budget for every entry: a late or stuck plugin never adds its
 * own timeout to the others, and at worst is isolated below. 25s matches
 * the loader stage deadline when 23 plugins contend on a slow real-card FS. */
enum { ENTRY_WAIT_TICKS=5000u, ENTRY_WAIT_MS=5u, BG_DEADLINE_MS=25000u, PRECAP_WAIT_TICKS=1000u };

static FxZ63StartupDiag s_startup_diag;
static _Atomic uint32_t s_bg_active;
static uint32_t s_bg_started;
static uint32_t s_bg_entered;
static uint32_t s_bg_done;
static uint32_t s_bg_timed_out;
static uint64_t s_bg_began;
#if FX_Z63_DEV_DIAG
static uint32_t s_precap_index;
static uint32_t s_has_precap;
static _Atomic uint32_t s_precap_recorded;
#endif
enum { DEFERRED_ID_CAP = 64u };
static _Atomic(FxZ63BootPkgHolder *) s_deferred_holder;
static uint32_t s_deferred_count;
/* Plugins are settled; the directory check and bg_done are still owed. */
static _Atomic uint32_t s_finish_due;
static char s_deferred_ids[DEFERRED_ID_CAP][FX_MODULE_ID_BYTES];

/* The settings worker and the power-off path both want this reference: one gets it. */
static FxZ63BootPkgHolder *take_deferred_holder(void) {
    return atomic_exchange_explicit(&s_deferred_holder, (FxZ63BootPkgHolder *)0, memory_order_acq_rel);
}

static void run_deferred_dir_verify(FxZ63PortState *state) {
    FxZ63BootPkgHolder *holder = take_deferred_holder();
    if (!holder) return;
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        fx_z63_boot_pkg_release(holder);
        return;
    }
    FxModuleInventory fb = {0};
    int dir_matched = 1;
    FxResult vr = fx_z63_catalog_verify_deferred(holder, &fb, &dir_matched);
    if (vr == FX_OK && !dir_matched && state && state->workers) {
        /* Stop any worker whose module file disappeared or was disabled on disk;
         * pkg_status=6 is already recorded by catalog_verify_deferred for next boot. */
        uint32_t n = s_deferred_count;
        for (uint32_t i = 0u; i < n; ++i) {
            if (!state->workers[i] || !s_deferred_ids[i][0]) continue;
            int present = 0;
            for (uint32_t j = 0u; j < fb.count; ++j) {
                if (!memcmp(fb.entries[j].id, s_deferred_ids[i], FX_MODULE_ID_BYTES)) {
                    present = 1;
                    break;
                }
            }
            if (!present)
                fx_z63_worker_request_stop(state->workers[i]);
        }
        fx_modules_destroy(&fb);
    }
    fx_z63_boot_pkg_release(holder);
}

void fx_z63_startup_diag(FxZ63StartupDiag *out) {
    if (out) *out = s_startup_diag;
}

static void record(FxZ63PortState *state,uint32_t index,const char *name,uint32_t stage,FxResult result,
                   uint32_t phase,uint64_t began,const FxZ63PluginFail *fail) {
    if(!state->plugin_results)return;
    FxZ63PluginResult *out=&state->plugin_results[index];
    for(uint32_t i=0u;name[i] && i+1u<sizeof(out->name);++i)out->name[i]=name[i];
    out->result=(uint32_t)result;
    out->phase=phase;
    out->elapsed_ms=(uint32_t)(fx_card_boot_clock_ms(0)-began);
    if(fail)out->fail=*fail;
    /* Payload first, stage last: a reader that sees a non-zero stage sees a
     * complete record. */
    atomic_store_explicit(&out->stage,stage,memory_order_release);
}

void fx_z63_startup_record(FxZ63PortState *state,uint32_t index,const char *name,uint32_t stage,FxResult result,
                           uint32_t phase,uint64_t began,const FxZ63PluginFail *fail) {
    if(!state || !state->plugin_results || index>=s_worker_capacity)return;
    memset(&state->plugin_results[index],0,sizeof(state->plugin_results[index]));
    record(state,index,name,stage,result,phase,began,fail);
    if(atomic_load_explicit(&state->plugin_result_count,memory_order_acquire)<=index)
        atomic_store_explicit(&state->plugin_result_count,index+1u,memory_order_release);
}

static uint32_t recorded(const FxZ63PortState *state,uint32_t index) {
    return state->plugin_results && atomic_load_explicit(&state->plugin_results[index].stage,memory_order_acquire);
}

static int is_precap_id(const char id[FX_MODULE_ID_BYTES]) {
    return !memcmp(id, "rawprec", sizeof("rawprec")) ||
           !memcmp(id, "raw_precapture", sizeof("raw_precapture"));
}

static int is_cfgmenu_id(const char id[FX_MODULE_ID_BYTES]) {
    return !memcmp(id, "cfgmenu", sizeof("cfgmenu"));
}

static int is_bridge_id(const char id[FX_MODULE_ID_BYTES]) {
    return !memcmp(id, "debug_bridge", sizeof("debug_bridge")) ||
           !memcmp(id, "dbgbrdg", sizeof("dbgbrdg"));
}

static void move_ahead(FxModuleInventory *inventory, uint32_t dest, int (*pred)(const char[FX_MODULE_ID_BYTES])) {
    FxDiscoveredModule *entries = inventory->entries;
    if (!entries || dest >= inventory->count) return;
    for (uint32_t i = dest; i < inventory->count; ++i) {
        if (!pred(entries[i].id)) continue;
        if (i != dest) {
            FxDiscoveredModule pick = entries[i];
            memmove(&entries[dest + 1u], &entries[dest], (i - dest) * sizeof(*entries));
            entries[dest] = pick;
        }
        break;
    }
}

/* Shortest path for RAW pre-capture, then cfgmenu state, then debug bridge.
 * Order of the remaining modules is preserved. */
static void prioritize_inventory(FxModuleInventory *inventory) {
    if (!inventory || !inventory->entries || inventory->count < 2u) return;
    uint32_t dest = 0u;
    if (inventory->count > dest) {
        uint32_t prev_has = 0u;
        for (uint32_t i = 0u; i < inventory->count; ++i)
            if (is_precap_id(inventory->entries[i].id)) { prev_has = 1u; break; }
        if (prev_has) { move_ahead(inventory, dest, is_precap_id); ++dest; }
    }
    if (inventory->count > dest) {
        uint32_t has = 0u;
        for (uint32_t i = dest; i < inventory->count; ++i)
            if (is_cfgmenu_id(inventory->entries[i].id)) { has = 1u; break; }
        if (has) { move_ahead(inventory, dest, is_cfgmenu_id); ++dest; }
    }
    if (inventory->count > dest) {
        uint32_t has = 0u;
        for (uint32_t i = dest; i < inventory->count; ++i)
            if (is_bridge_id(inventory->entries[i].id)) { has = 1u; break; }
        if (has) { move_ahead(inventory, dest, is_bridge_id); }
    }
}

static void note_precap_entered(uint32_t index) {
#if FX_Z63_DEV_DIAG
    if (s_has_precap && index == s_precap_index) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&s_precap_recorded, &expected, 1u,
                                                    memory_order_acq_rel, memory_order_relaxed)) {
            fx_z63_timing_set(FX_T_PRECAP, (uint32_t)fx_card_boot_clock_ms(0));
            fx_z63_card_io_mark_phase(FX_Z63_IOP_PRECAP);
        }
    }
#else
    (void)index;
#endif
}

static FxResult start_one_worker(FxZ63PortState *state, const FxDiscoveredModule *entry,
                                 uint32_t index, FxZ63BootPkgHolder *holder, uint64_t began) {
    FxZ63PluginFail fail = {0};
    const uint8_t *slice = 0;
    uint32_t slice_bytes = 0u;
    const uint8_t *sha = 0;
    if (holder) {
        const FxBootPackageEntry *pe = fx_boot_package_find(&holder->pkg, entry->id);
        if (pe) {
            slice = fx_z63_boot_pkg_slice(holder, pe, &slice_bytes);
            sha = pe->sha256;
        }
    }
    FxResult r = fx_z63_worker_start_pkg(entry, index + 1u, 1u,
                                         slice ? holder : 0, slice, slice_bytes, sha,
                                         &state->workers[index], &fail);
    uint32_t created = 0u;
    for (uint32_t j = 0u; j < index; ++j) created += state->workers[j] != 0;
    fail.created = created;
    if (state->workers[index]) atomic_store_explicit(&state->worker_count, index + 1u, memory_order_release);
    if (r != FX_OK)
        record(state, index, entry->file, FX_Z63_PLUGIN_CREATE_FAILED, r,
               fx_z63_worker_phase(state->workers[index]), began, &fail);
    return r;
}

/* Waits for worker 0 (RAW precapture when present) to enter before spawning
 * background workers when loading from the in-memory boot package, so the
 * priority module never contends with the rest for CPU or memory. */
static int wait_priority_worker(FxZ63PortState *state, uint32_t index, uint64_t began) {
    if (recorded(state, index)) return 0;
    FxZ63ModuleWorker *worker = state->workers[index];
    if (!worker) return 0;
    for (uint32_t tick = 0u; tick < PRECAP_WAIT_TICKS; ++tick) {
        if (!fx_z63_port_can_start_workers()) return 0;
        uint32_t phase = fx_z63_worker_phase(worker);
        if (phase == FX_Z63_WORKER_FAULT || phase == FX_Z63_WORKER_STOPPED) {
            fx_z63_worker_request_stop(worker);
            record(state, index, fx_z63_worker_name(worker), FX_Z63_PLUGIN_ISOLATED,
                   fx_z63_worker_result(worker), phase, began, 0);
            return 0;
        }
        if (fx_z63_worker_entered(worker)) {
            record(state, index, fx_z63_worker_name(worker), FX_Z63_PLUGIN_ENTERED,
                   FX_OK, phase, began, 0);
            note_precap_entered(index);
            return 1;
        }
        if (fx_card_boot_wait_ms(0, ENTRY_WAIT_MS) != FX_OK) return 0;
    }
    return 0;
}

static void refresh_worker_ms(FxZ63PortState *state) {
#if FX_Z63_DEV_DIAG
    uint32_t workers = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    if (workers > 16u) workers = 16u;
    for (uint32_t i = 0u; i < workers; ++i)
        state->boot_worker_ms[i] = (uint32_t)fx_z63_worker_load_ms(state->workers[i]);
    state->boot_worker_count = workers;
#else
    (void)state;
#endif
}

/* Background completion poll: called every ~33 ms from the settings worker.
 * Records every remaining worker as it enters, faults, or misses the shared
 * 25 s deadline, then triggers a single refresh of LOADTIME/BOOTREC/DIAG. */
void fx_z63_startup_poll_workers(FxZ63PortState *state) {
    if (!state || !atomic_load_explicit(&s_bg_active, memory_order_acquire)) return;
    if (!state->workers) {
        atomic_store_explicit(&s_bg_active, 0u, memory_order_release);
        return;
    }
    uint64_t now = fx_card_boot_clock_ms(0);
    int expired = (now >= s_bg_began && (now - s_bg_began) >= BG_DEADLINE_MS) ||
                  !fx_z63_port_can_start_workers();
    uint32_t started = s_bg_started;
    uint32_t done = s_bg_done;
    uint32_t entered = s_bg_entered;
    uint32_t timed_out = s_bg_timed_out;
    for (uint32_t i = 0u; i < started; ++i) {
        if (recorded(state, i)) continue;
        FxZ63ModuleWorker *worker = state->workers[i];
        if (!worker) { ++done; continue; }
        uint32_t phase = fx_z63_worker_phase(worker);
        if (phase == FX_Z63_WORKER_FAULT || phase == FX_Z63_WORKER_STOPPED) {
            fx_z63_worker_request_stop(worker);
            record(state, i, fx_z63_worker_name(worker), FX_Z63_PLUGIN_ISOLATED,
                   fx_z63_worker_result(worker), phase, s_bg_began, 0);
            ++done;
        } else if (fx_z63_worker_entered(worker)) {
            record(state, i, fx_z63_worker_name(worker), FX_Z63_PLUGIN_ENTERED,
                   FX_OK, phase, s_bg_began, 0);
            note_precap_entered(i);
            ++done; ++entered;
        } else if (expired) {
            fx_z63_worker_request_stop(worker);
            record(state, i, fx_z63_worker_name(worker), FX_Z63_PLUGIN_ISOLATED,
                   fx_z63_port_can_start_workers() ? FX_TIMEOUT : FX_INTERRUPTED,
                   phase, s_bg_began, 0);
            ++done; ++timed_out;
        }
    }
    s_bg_done = done;
    s_bg_entered = entered;
    s_bg_timed_out = timed_out;
    s_startup_diag.entered_count = entered;
    s_startup_diag.failed_count = done >= entered ? done - entered : 0u;
    s_startup_diag.timed_out = timed_out;
    if (done >= started) {
#if FX_Z63_DEV_DIAG
        fx_z63_timing_set(FX_T_WORKERS_BG, (uint32_t)(fx_card_boot_clock_ms(0) - s_bg_began));
#endif
        refresh_worker_ms(state);
        atomic_store_explicit(&s_finish_due, 1u, memory_order_release);
        atomic_store_explicit(&s_bg_active, 0u, memory_order_release);
    }
}

/* The directory check costs about a second of card I/O on this same worker, so
 * it waits for the menu install. It still runs without a menu: master switch
 * off, install retries used up, or MENU_WAIT_MS after the plugins started.
 * bg_done stays 0 until then, which holds back the boot files and the package
 * sync that depend on the check's result. */
enum { MENU_WAIT_MS = 15000u };
void fx_z63_startup_poll_deferred(FxZ63PortState *state) {
    if (!state || !atomic_load_explicit(&s_finish_due, memory_order_acquire)) return;
    int app = atomic_load_explicit(&state->app_ready, memory_order_acquire) != 0u;
    int settled = atomic_load_explicit(&state->menu, memory_order_acquire) != 0 ||
        (app && !atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire)) ||
        atomic_load_explicit(&state->menu_retry_ticks, memory_order_relaxed) >= 256u ||
        fx_card_boot_clock_ms(0) - s_bg_began >= MENU_WAIT_MS ||
        !fx_z63_port_can_start_workers();
    if (!settled) return;
    atomic_store_explicit(&s_finish_due, 0u, memory_order_release);
    run_deferred_dir_verify(state);
    s_startup_diag.bg_done = 1u;
    if (app) atomic_fetch_or_explicit(&state->boot_files_pending, 7u, memory_order_release);
}

/* Waits for every started worker inside one shared budget (used on per-file
 * fallback when no boot package is active and no early handoff occurs). */
static FxResult wait_entries(FxZ63PortState *state,uint32_t started,uint64_t began) {
    uint32_t entered=0u,done=0u,timed_out=0u,interrupted=0u;
    for(uint32_t i=0u;i<started;++i)if(recorded(state,i))++done;
    for(uint32_t tick=0u;tick<ENTRY_WAIT_TICKS && done<started;++tick) {
        if(!fx_z63_port_can_start_workers()) {
            interrupted=1u;
            break;
        }
        for(uint32_t i=0u;i<started;++i) {
            if(recorded(state,i))continue;
            FxZ63ModuleWorker *worker=state->workers[i];
            uint32_t phase=fx_z63_worker_phase(worker);
            if(phase==FX_Z63_WORKER_FAULT || phase==FX_Z63_WORKER_STOPPED) {
                fx_z63_worker_request_stop(worker);
                record(state,i,fx_z63_worker_name(worker),FX_Z63_PLUGIN_ISOLATED,fx_z63_worker_result(worker),phase,began,0);
                ++done;
            } else if(fx_z63_worker_entered(worker)) {
                record(state,i,fx_z63_worker_name(worker),FX_Z63_PLUGIN_ENTERED,FX_OK,phase,began,0);
                note_precap_entered(i);
                ++done;++entered;
            }
        }
        FxResult r=fx_card_boot_wait_ms(0,ENTRY_WAIT_MS);
        if(r!=FX_OK) { interrupted=1u; break; }
    }
    for(uint32_t i=0u;i<started;++i) {
        if(recorded(state,i))continue;
        ++timed_out;
        fx_z63_worker_request_stop(state->workers[i]);
        record(state,i,fx_z63_worker_name(state->workers[i]),FX_Z63_PLUGIN_ISOLATED,
               interrupted?FX_INTERRUPTED:FX_TIMEOUT,
               fx_z63_worker_phase(state->workers[i]),began,0);
    }
    s_startup_diag.entered_count=entered;
    s_startup_diag.failed_count=started>=entered?started-entered:0u;
    s_startup_diag.timed_out=timed_out;
    s_startup_diag.bg_done=1u;
#if FX_Z63_DEV_DIAG
    fx_z63_timing_set(FX_T_WORKERS_BG, (uint32_t)(fx_card_boot_clock_ms(0) - began));
#endif
    if(interrupted && (fx_card_port_boot_aborted() || fx_z63_port_media_removed()))
        return FX_INTERRUPTED;
    return entered?FX_OK:(interrupted?FX_INTERRUPTED:FX_IO);
}

uint32_t fx_z63_plugin_result_count(const FxZ63PortState *state) {
    return state?atomic_load_explicit(&state->plugin_result_count,memory_order_acquire):0u;
}

int fx_z63_plugin_result_get(const FxZ63PortState *state,uint32_t index,FxZ63PluginResult *out) {
    if(!out || index>=fx_z63_plugin_result_count(state) || !state->plugin_results ||
       !atomic_load_explicit(&state->plugin_results[index].stage,memory_order_acquire))return 0;
    const FxZ63PluginResult *in=&state->plugin_results[index];
    memset(out,0,sizeof(*out));
    for(uint32_t i=0u;in->name[i];++i)out->name[i]=in->name[i];
    out->stage=atomic_load_explicit(&in->stage,memory_order_relaxed);
    out->result=in->result;
    out->phase=in->phase;
    out->elapsed_ms=in->elapsed_ms;
    out->fail=in->fail;
    return 1;
}

/* Only the offline probe calls this; the debug backend keeps the reference so
 * --gc-sections retains it without changing section retain semantics. */
int fx_z63_plugin_stack_water(const FxZ63PortState *state,uint32_t index,
                              uint32_t *native_used,uint32_t *user_used) {
    if(native_used)*native_used=0u;
    if(user_used)*user_used=0u;
    if(!state || !state->workers || index>=atomic_load_explicit(&state->worker_count,memory_order_acquire))return 0;
    fx_z63_worker_stack_water(state->workers[index],native_used,user_used);
    return state->workers[index]!=0;
}

static FxResult start_inventory(FxZ63PortState *state,FxModuleInventory *inventory,
                                FxZ63BootPkgHolder *holder) {
    uint32_t count=0u;
    for(uint32_t i=0u;i<inventory->count;++i)
        if(inventory->entries[i].entry_abi==FX_MODULE_ENTRY_SERVICES)++count;
    if(!count)return FX_EMPTY;
    if(count>FX_MODULE_OWNER_LIMIT)return FX_BUDGET;
    uint32_t capacity=count+HOT_SPARE_WORKERS;
    if(capacity>HOT_WORKER_LIMIT)capacity=count>HOT_WORKER_LIMIT?count:HOT_WORKER_LIMIT;
    uint32_t bytes=capacity*(uint32_t)sizeof(*state->workers);
    state->workers=fx_card_boot_allocate(0,bytes);
    if(!state->workers)return FX_BUDGET;
    memset(state->workers,0,bytes);
    /* Best effort: isolation works without the record table. */
    state->plugin_results=fx_card_boot_allocate(0,capacity*(uint32_t)sizeof(*state->plugin_results));
    if(state->plugin_results)memset(state->plugin_results,0,capacity*(uint32_t)sizeof(*state->plugin_results));
    s_worker_capacity=capacity;
    FxResult r=fx_z63_startup_arm(state);
    s_startup_diag.arm_rc=(uint32_t)r;
    if(r!=FX_OK) {
        fx_card_boot_release(0,state->workers);
        state->workers=0;
        if(state->plugin_results)fx_card_boot_release(0,state->plugin_results);
        state->plugin_results=0;
        return r;
    }
    if (fx_z63_port_can_start_workers()) {
        /* Admit the first worker before run() checks module admission. */
        atomic_store_explicit(&state->nvm_guard_latched, 1u, memory_order_release);
    }
    uint64_t began=fx_card_boot_clock_ms(0);
    if(state->plugin_results)
        atomic_store_explicit(&state->plugin_result_count,count,memory_order_release);
    prioritize_inventory(inventory);
#if FX_Z63_DEV_DIAG
    s_has_precap = 0u;
    s_precap_index = 0u;
    atomic_store_explicit(&s_precap_recorded, 0u, memory_order_release);
#endif
    uint32_t started = 0u;
    if (holder) {
        /* Boot-package fast path: run worker 0 (rawprec when present) uncontended
         * in memory first, then spawn the rest in the background and confirm. */
        uint32_t first_idx = UINT32_MAX;
        for (uint32_t i = 0u; i < inventory->count; ++i) {
            const FxDiscoveredModule *entry = &inventory->entries[i];
            if (entry->entry_abi != FX_MODULE_ENTRY_SERVICES) continue;
            uint32_t index = started++;
            if (is_precap_id(entry->id)) {
#if FX_Z63_DEV_DIAG
                s_has_precap = 1u; s_precap_index = index;
#endif
            }
            (void)start_one_worker(state, entry, index, holder, began);
            if (first_idx == UINT32_MAX) {
                first_idx = index;
                break;
            }
        }
        int first_entered = (first_idx != UINT32_MAX) ? wait_priority_worker(state, first_idx, began) : 0;
        /* Owner priority: spawn ALL remaining plugins straight from RAM before
         * running any directory enumeration/staleness check (~870 ms on camera). */
        s_deferred_count = 0u;
        if (first_idx != UINT32_MAX) {
            for (uint32_t i = 0u; i < inventory->count; ++i) {
                if (inventory->entries[i].entry_abi == FX_MODULE_ENTRY_SERVICES) {
                    memcpy(s_deferred_ids[first_idx], inventory->entries[i].id, FX_MODULE_ID_BYTES);
                    break;
                }
            }
        }
        uint32_t seen_svc = 0u;
        for (uint32_t i = 0u; i < inventory->count; ++i) {
            if (!fx_z63_port_can_start_workers()) break;
            const FxDiscoveredModule *entry = &inventory->entries[i];
            if (entry->entry_abi != FX_MODULE_ENTRY_SERVICES) continue;
            if (seen_svc++ < started) continue;
            uint32_t index = started++;
            if (index < DEFERRED_ID_CAP)
                memcpy(s_deferred_ids[index], entry->id, FX_MODULE_ID_BYTES);
            if (is_precap_id(entry->id)) {
#if FX_Z63_DEV_DIAG
                s_has_precap = 1u; s_precap_index = index;
#endif
            }
            (void)start_one_worker(state, entry, index, holder, began);
        }
        s_deferred_count = started < DEFERRED_ID_CAP ? started : DEFERRED_ID_CAP;
        if (fx_z63_port_can_start_workers() && fx_z63_catalog_needs_dir_verify()) {
            fx_z63_boot_pkg_retain(holder);
            atomic_store_explicit(&s_deferred_holder, holder, memory_order_release);
            /* A power-off since the check above has already looked for it. */
            if (!fx_z63_port_can_start_workers()) fx_z63_boot_pkg_release(take_deferred_holder());
        }
        uint32_t done = 0u;
        for (uint32_t i = 0u; i < started; ++i) if (recorded(state, i)) ++done;
        s_bg_started = started;
        s_bg_entered = first_entered ? 1u : 0u;
        s_bg_done = done;
        s_bg_timed_out = 0u;
        s_bg_began = began;
        s_startup_diag.entered_count = s_bg_entered;
        s_startup_diag.failed_count = 0u;
        s_startup_diag.timed_out = 0u;
        if (done < started) {
            s_startup_diag.bg_done = 0u;
            atomic_store_explicit(&s_bg_active, 1u, memory_order_release);
        } else {
            s_startup_diag.bg_done = 0u;
#if FX_Z63_DEV_DIAG
            fx_z63_timing_set(FX_T_WORKERS_BG, (uint32_t)(fx_card_boot_clock_ms(0) - began));
#endif
            atomic_store_explicit(&s_finish_due, 1u, memory_order_release);
        }
        if (first_entered) {
            fx_startup_running(&state->startup);
            r = fx_card_port_confirm_workers();
        } else if (done >= started) {
            r = FX_IO;
        } else {
            /* Priority worker didn't enter yet; wait briefly in background path
             * by confirming only once at least one worker enters. */
            r = wait_entries(state, started, began);
            atomic_store_explicit(&s_bg_active, 0u, memory_order_release);
            /* The directory check is still owed here as well. */
            s_startup_diag.bg_done = 0u;
            atomic_store_explicit(&s_finish_due, 1u, memory_order_release);
            if (r == FX_OK) {
                fx_startup_running(&state->startup);
                r = fx_card_port_confirm_workers();
            }
        }
    } else {
        for (uint32_t i = 0u; i < inventory->count; ++i) {
            const FxDiscoveredModule *entry = &inventory->entries[i];
            if (entry->entry_abi != FX_MODULE_ENTRY_SERVICES) continue;
            uint32_t index = started++;
            if (is_precap_id(entry->id)) {
#if FX_Z63_DEV_DIAG
                s_has_precap = 1u; s_precap_index = index;
#endif
            }
            (void)start_one_worker(state, entry, index, 0, began);
        }
        r = wait_entries(state, started, began);
        if (r == FX_OK) {
            fx_startup_running(&state->startup);
            r = fx_card_port_confirm_workers();
        }
    }
    uint32_t live=0u;
    for(uint32_t i=0u;i<started;++i)live+=state->workers[i]!=0;
    if(r!=FX_OK && !live) {
        fx_card_boot_release(0,state->workers);
        state->workers=0;
        if(state->plugin_results)fx_card_boot_release(0,state->plugin_results);
        state->plugin_results=0;
    }
    return r;
}

void fx_z63_startup_activate(FxZ63PortState *state) {
    if (safe_mode_requested()) {
        atomic_store_explicit(&state->journal_status, FX_Z63_JOURNAL_OFF, memory_order_release);
        atomic_store_explicit(&state->maintenance_ticks, 0x0f0u, memory_order_release);
        s_startup_diag.finished = 1u;
        s_startup_diag.bg_done = 1u;
        return;
    }
    if(atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_ON)
    {
        s_startup_diag.finished = 1u;
        s_startup_diag.bg_done = 1u;
        return;
    }
    atomic_store_explicit(&state->maintenance_ticks, 0x110u, memory_order_release);
    memset(&s_startup_diag, 0, sizeof(s_startup_diag));
    /* Measure locally: the shared begin/end pair in port.c is still open
     * around this call (FX_T_JOURNAL), so a nested fx_z63_timing_begin would
     * re-arm it and make journal_activate read as the tail of workers. */
#if FX_Z63_DEV_DIAG
    uint64_t phase_began = fx_card_boot_clock_ms(0);
#endif
    FxResult window = wait_for_window();
#if FX_Z63_DEV_DIAG
    fx_z63_timing_set(FX_T_WAIT_WINDOW, (uint32_t)(fx_card_boot_clock_ms(0) - phase_began));
#endif
    s_startup_diag.window_rc=(uint32_t)window;
    atomic_store_explicit(&state->maintenance_ticks, 0x120u | (uint32_t)window, memory_order_release);
    if(window!=FX_OK) { s_startup_diag.finished = 1u; s_startup_diag.bg_done = 1u; return; }
    FxModuleInventory inventory={0};
    FxZ63BootPkgHolder *pkg_holder = 0;
    atomic_store_explicit(&state->maintenance_ticks, 0x130u, memory_order_release);
#if FX_Z63_DEV_DIAG
    phase_began = fx_card_boot_clock_ms(0);
#endif
    FxResult r=fx_z63_catalog_collect_pkg(&inventory, &pkg_holder);
#if FX_Z63_DEV_DIAG
    fx_z63_timing_set(FX_T_CATALOG, (uint32_t)(fx_card_boot_clock_ms(0) - phase_began));
#endif
    s_startup_diag.catalog_rc=(uint32_t)r;
    atomic_store_explicit(&state->maintenance_ticks, 0x140u | (uint32_t)r, memory_order_release);
    if(r==FX_OK) {
        atomic_store_explicit(&state->maintenance_ticks, 0x150u, memory_order_release);
#if FX_Z63_DEV_DIAG
        phase_began = fx_card_boot_clock_ms(0);
#endif
        r=start_inventory(state,&inventory,pkg_holder);
#if FX_Z63_DEV_DIAG
        fx_z63_timing_set(FX_T_WORKERS, (uint32_t)(fx_card_boot_clock_ms(0) - phase_began));
#endif
        s_startup_diag.start_rc=(uint32_t)r;
        atomic_store_explicit(&state->maintenance_ticks, 0x160u | (uint32_t)r, memory_order_release);
    }
    if (pkg_holder) fx_z63_boot_pkg_release(pkg_holder);
    fx_modules_destroy(&inventory);
    if(r==FX_EMPTY)(void)fx_card_port_close_start_window();
    if(r==FX_CLOSE)atomic_store_explicit(&state->journal_status,FX_Z63_JOURNAL_CLOSE,memory_order_release);
    if(r!=FX_OK)signal_stop(state);
    atomic_store_explicit(&state->maintenance_ticks, 0x1ffu, memory_order_release);
    /* Nothing was started and nobody will report later: no plugins, no memory,
     * an unreadable card. The settings and the package still have to be saved. */
    if (!atomic_load_explicit(&s_bg_active, memory_order_acquire) &&
        !atomic_load_explicit(&s_finish_due, memory_order_acquire))
        s_startup_diag.bg_done = 1u;
    s_startup_diag.finished = 1u;
}

#ifdef FX_HOT_RESUME
/* A power-off that hit a reinstall can time out on the reinstalling thread.
 * That thread then repeats the stop itself, when nothing is running any more. */
void fx_z63_startup_stop_again(FxZ63PortState *state) {
    if (state) atomic_store_explicit(&state->cleanup_claimed, 0u, memory_order_release);
    atomic_store_explicit(&s_stop_status, 0u, memory_order_release);
}

/* The caller has seen every plugin thread parked and is the settings thread
 * itself: what timed out before is over. The card is not touched again, the
 * camera may have unmounted it by now. */
void fx_z63_startup_stop_settled(FxZ63PortState *state) {
    if (state) atomic_store_explicit(&state->cleanup_claimed, 1u, memory_order_release);
    atomic_store_explicit(&s_stop_status, 0u, memory_order_release);
}
#endif

static int stop_late_workers(FxZ63PortState *state) {
    signal_stop(state);
    for (uint32_t i = 0u; i < 100u; ++i) {
        const uint32_t count = state->workers ? atomic_load_explicit(&state->worker_count, memory_order_acquire) : 0u;
        uint32_t running = 0u;
        for (uint32_t j = 0u; j < count; ++j) {
            const uint32_t phase = fx_z63_worker_phase(state->workers[j]);
            running += phase != FX_Z63_WORKER_FAULT && phase != FX_Z63_WORKER_STOPPED;
        }
        if (!running) return 1;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
    }
    return 0;
}

void fx_z63_startup_stop(FxZ63PortState *state) {
    if(!state)return;
    atomic_fetch_or_explicit(&state->settings,FX_Z63_SETTINGS_STOP,memory_order_acq_rel);
    atomic_store_explicit(&s_bg_active, 0u, memory_order_release);
    atomic_store_explicit(&s_finish_due, 0u, memory_order_release);
    fx_z63_boot_pkg_release(take_deferred_holder());
    signal_stop(state);
    if(atomic_exchange_explicit(&state->cleanup_claimed,1u,memory_order_acq_rel))return;
    uint32_t status_bits = 0u;
    int confirmed=fx_card_port_workers_confirmed();
    /* Wait for ALL spawned workers even if workers_confirmed is still 0
     * (e.g. BOOTPKG.BIN spawned workers before confirm_workers()). */
    uint32_t count=state->workers?atomic_load_explicit(&state->worker_count,memory_order_acquire):0u;
    int workers_done = 0;
    /* Workers get 200 ms grace, 500 ms while they finish a file, + up to 2000 ms service stop; wait ~2.5 s
     * so clean shutdown and route uninstall never race a still-running worker
     * or a settings-worker card write. */
    for(uint32_t i=0u;i<500u;++i) {
        uint32_t stopped=0u;
        for(uint32_t j=0u;j<count;++j) {
            if(!state->workers[j]) { ++stopped; continue; }
            uint32_t phase=fx_z63_worker_phase(state->workers[j]);
            /* A faulted plugin already ran finish() and only parks, so it cannot hold the shutdown flag hostage. */
            if(phase==FX_Z63_WORKER_FAULT || phase==FX_Z63_WORKER_STOPPED)++stopped;
        }
        if(stopped==count && fx_z63_startup_maintenance_idle()) {
            workers_done = 1;
            /* Own the card until shutdown completes, including flag removal. */
            uint32_t unlocked=0u;
            if(!atomic_compare_exchange_strong(&state->catalog_lock,&unlocked,1u)) {
                if(fx_card_boot_wait_ms(0,5u)!=FX_OK)break;
                continue;
            }
            fx_z63_gyro_finish(state);
            if(confirmed && atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_CLOSE)
                (void)fx_z63_startup_clean_shutdown(state);
            break;
        }
        if(fx_card_boot_wait_ms(0,5u)!=FX_OK)break;
    }
    if (!workers_done) status_bits |= FX_PC_FLAG_WORKERS_TIMEOUT;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_startup_wait_settings_idle) && !fx_z63_startup_wait_settings_idle(250u))
        status_bits |= FX_PC_FLAG_SETTINGS_TIMEOUT;
    /* The settings worker can have started one more plugin while the loop above
     * ran. It is idle now, so this list is final. */
    if (!stop_late_workers(state)) status_bits |= FX_PC_FLAG_WORKERS_TIMEOUT;
    atomic_fetch_or_explicit(&s_stop_status, status_bits, memory_order_release);
}
