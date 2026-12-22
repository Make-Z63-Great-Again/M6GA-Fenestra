#include "port.h"
#include "catalog.h"
#include "boot_timing.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern FxResult fx_card_port_claim_workers(void);
extern FxResult fx_card_port_close_start_window(void);
extern FxResult fx_card_port_confirm_workers(void);
extern int fx_card_port_can_start_workers(void);
extern int fx_card_port_workers_confirmed(void);
extern int fx_card_port_workers_can_run(void);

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
    extern int fx_card_boot_safe_key_held(void) __attribute__((weak));
    return fx_card_boot_safe_key_held && fx_card_boot_safe_key_held();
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
enum { ENTRY_WAIT_TICKS=5000u, ENTRY_WAIT_MS=5u };

static FxZ63StartupDiag s_startup_diag;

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

static uint32_t recorded(const FxZ63PortState *state,uint32_t index) {
    return state->plugin_results && atomic_load_explicit(&state->plugin_results[index].stage,memory_order_acquire);
}

/* The debug bridge is the only way to read a boot back, so it must not sit
 * behind another plugin's card reads. Moved to the front, order of the rest
 * kept. */
static void bridge_ahead(FxModuleInventory *inventory) {
    FxDiscoveredModule *entries=inventory->entries;
    if(!entries)return;
    for(uint32_t i=1u;i<inventory->count;++i) {
        /* id is a NUL-padded 32-byte name, so a sized compare is an exact match. */
        if(memcmp(entries[i].id,"debug_bridge",sizeof("debug_bridge")) &&
           memcmp(entries[i].id,"dbgbrdg",sizeof("dbgbrdg")))continue;
        FxDiscoveredModule bridge=entries[i];
        memmove(&entries[1u],&entries[0u],i*sizeof(*entries));
        entries[0u]=bridge;
        break;
    }
}

/* Each worker loads its package on its own task; starting them all before
 * waiting overlaps the per-module card reads instead of serialising them.
 * A failed create is recorded and the remaining plugins still start. */
static void start_workers(FxZ63PortState *state,const FxModuleInventory *inventory,uint32_t *started,uint64_t began) {
    for(uint32_t i=0u;i<inventory->count;++i) {
        const FxDiscoveredModule *entry=&inventory->entries[i];
        if(entry->entry_abi!=FX_MODULE_ENTRY_SERVICES)continue;
        uint32_t index=*started;
        FxZ63PluginFail fail={0};
        FxResult r=fx_z63_worker_start(entry,index+1u,1u,&state->workers[index],&fail);
        /* How many workers already existed when this one was refused. */
        uint32_t created=0u;
        for(uint32_t j=0u;j<index;++j)created+=state->workers[j]!=0;
        fail.created=created;
        if(state->workers[index])atomic_store_explicit(&state->worker_count,index+1u,memory_order_release);
        if(r!=FX_OK)record(state,index,entry->file,FX_Z63_PLUGIN_CREATE_FAILED,r,
                           fx_z63_worker_phase(state->workers[index]),began,&fail);
        ++*started;
    }
}

/* Waits for every started worker inside one shared budget. A worker that
 * faulted, stopped or did not enter in time is isolated on its own; the rest
 * keep running. Returns FX_OK when at least one plugin entered.
 *
 * Stop exactly the failing plugin. Its task may still be loading or parking:
 * the stack, buffers and session stay owned by the worker until reboot and
 * the worker's own finish() releases its service state, so nothing is freed
 * here and no lock is left held. */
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
    /* Keep already-entered healthy plugins running if only slow/late ones missed
     * the budget; tear down all only when boot was aborted or media removed. */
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

static FxResult start_inventory(FxZ63PortState *state,FxModuleInventory *inventory) {
    uint32_t count=0u;
    for(uint32_t i=0u;i<inventory->count;++i)
        if(inventory->entries[i].entry_abi==FX_MODULE_ENTRY_SERVICES)++count;
    if(!count)return FX_EMPTY;
    if(count>FX_MODULE_OWNER_LIMIT)return FX_BUDGET;
    uint32_t bytes=count*(uint32_t)sizeof(*state->workers);
    state->workers=fx_card_boot_allocate(0,bytes);
    if(!state->workers)return FX_BUDGET;
    memset(state->workers,0,bytes);
    /* Best effort: isolation works without the record table. */
    state->plugin_results=fx_card_boot_allocate(0,count*(uint32_t)sizeof(*state->plugin_results));
    if(state->plugin_results)memset(state->plugin_results,0,count*(uint32_t)sizeof(*state->plugin_results));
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
    uint32_t started=0u;
    uint64_t began=fx_card_boot_clock_ms(0);
    if(state->plugin_results)
        atomic_store_explicit(&state->plugin_result_count,count,memory_order_release);
    bridge_ahead(inventory);
    start_workers(state,inventory,&started,began);
    r=wait_entries(state,started,began);
    if(r==FX_OK) {
        /* Publish the journal state before the gate can hand it to shutdown. */
        fx_startup_running(&state->startup);
        r=fx_card_port_confirm_workers();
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
        return;
    }
    if(atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_ON)
    {
        s_startup_diag.finished = 1u;
        return;
    }
    atomic_store_explicit(&state->maintenance_ticks, 0x110u, memory_order_release);
    memset(&s_startup_diag, 0, sizeof(s_startup_diag));
    /* Measure locally: the shared begin/end pair in port.c is still open
     * around this call (FX_T_JOURNAL), so a nested fx_z63_timing_begin would
     * re-arm it and make journal_activate read as the tail of workers. */
    uint64_t phase_began = fx_card_boot_clock_ms(0);
    FxResult window = wait_for_window();
    fx_z63_timing_set(FX_T_WAIT_WINDOW, (uint32_t)(fx_card_boot_clock_ms(0) - phase_began));
    s_startup_diag.window_rc=(uint32_t)window;
    atomic_store_explicit(&state->maintenance_ticks, 0x120u | (uint32_t)window, memory_order_release);
    if(window!=FX_OK) { s_startup_diag.finished = 1u; return; }
    FxModuleInventory inventory={0};
    atomic_store_explicit(&state->maintenance_ticks, 0x130u, memory_order_release);
    phase_began = fx_card_boot_clock_ms(0);
    FxResult r=fx_z63_catalog_collect(&inventory);
    fx_z63_timing_set(FX_T_CATALOG, (uint32_t)(fx_card_boot_clock_ms(0) - phase_began));
    s_startup_diag.catalog_rc=(uint32_t)r;
    atomic_store_explicit(&state->maintenance_ticks, 0x140u | (uint32_t)r, memory_order_release);
    if(r==FX_OK) {
        atomic_store_explicit(&state->maintenance_ticks, 0x150u, memory_order_release);
        phase_began = fx_card_boot_clock_ms(0);
        r=start_inventory(state,&inventory);
        fx_z63_timing_set(FX_T_WORKERS, (uint32_t)(fx_card_boot_clock_ms(0) - phase_began));
        s_startup_diag.start_rc=(uint32_t)r;
        atomic_store_explicit(&state->maintenance_ticks, 0x160u | (uint32_t)r, memory_order_release);
    }
    fx_modules_destroy(&inventory);
    if(r==FX_EMPTY)(void)fx_card_port_close_start_window();
    if(r==FX_CLOSE)atomic_store_explicit(&state->journal_status,FX_Z63_JOURNAL_CLOSE,memory_order_release);
    if(r!=FX_OK)signal_stop(state);
    atomic_store_explicit(&state->maintenance_ticks, 0x1ffu, memory_order_release);
    s_startup_diag.finished = 1u;
}

void fx_z63_startup_stop(FxZ63PortState *state) {
    if(!state)return;
    atomic_fetch_or_explicit(&state->settings,FX_Z63_SETTINGS_STOP,memory_order_acq_rel);
    signal_stop(state);
    if(atomic_exchange_explicit(&state->cleanup_claimed,1u,memory_order_acq_rel))return;
    int confirmed=fx_card_port_workers_confirmed();
    uint32_t count=confirmed?atomic_load_explicit(&state->worker_count,memory_order_acquire):0u;
    /* Workers get up to 200 ms grace + up to 2000 ms service stop; wait ~2.5 s
     * so clean shutdown and route uninstall never race a still-running worker
     * or a settings-worker card write. */
    for(uint32_t i=0u;i<500u;++i) {
        uint32_t stopped=0u;
        for(uint32_t j=0u;j<count;++j) {
            uint32_t phase=fx_z63_worker_phase(state->workers[j]);
            /* A faulted plugin already ran finish() and only parks, so it cannot hold the shutdown flag hostage. */
            if(phase==FX_Z63_WORKER_FAULT || phase==FX_Z63_WORKER_STOPPED)++stopped;
        }
        if(stopped==count && fx_z63_startup_maintenance_idle()) {
            /* Own the card until shutdown completes, including flag removal. */
            uint32_t unlocked=0u;
            if(!atomic_compare_exchange_strong(&state->catalog_lock,&unlocked,1u)) {
                if(fx_card_boot_wait_ms(0,5u)!=FX_OK)return;
                continue;
            }
            fx_z63_gyro_finish(state);
            if(confirmed && atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_CLOSE)
                (void)fx_z63_startup_clean_shutdown(state);
            return;
        }
        if(fx_card_boot_wait_ms(0,5u)!=FX_OK)return;
    }
}
