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

int fx_z63_safe_mode_requested(void) {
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

static FxResult wait_for_entry(FxZ63ModuleWorker *worker) {
    /* 2000 x 1 ms keeps the 2 s ceiling while cutting the worst polling lag to 1 ms. */
    for(uint32_t i=0u;i<2000u;++i) {
        if(!fx_z63_port_can_start_workers())return FX_INTERRUPTED;
        uint32_t phase=fx_z63_worker_phase(worker);
        if(phase==FX_Z63_WORKER_FAULT || phase==FX_Z63_WORKER_STOPPED)return FX_IO;
        if(fx_z63_worker_entered(worker))return FX_OK;
        FxResult r=fx_card_boot_wait_ms(0,1u);
        if(r!=FX_OK)return r;
    }
    return FX_TIMEOUT;
}

/* On camera, let one task finish loading before allocating the next. */
static FxResult start_workers(FxZ63PortState *state,const FxModuleInventory *inventory,uint32_t *started) {
    FxResult r=FX_OK;
    for(uint32_t i=0u;r==FX_OK && i<inventory->count;++i) {
        const FxDiscoveredModule *entry=&inventory->entries[i];
        if(entry->entry_abi!=FX_MODULE_ENTRY_SERVICES)continue;
        r=fx_z63_worker_start(entry,*started+1u,1u,&state->workers[*started]);
        FxZ63ModuleWorker *worker=state->workers[*started];
#ifdef FX_Z63_EMBEDDED
        if (r != FX_OK) state->launch_error = (uint32_t)r;
        /* Only a clean, pre-task allocation failure is recoverable. */
        if (r == FX_BUDGET && !worker) {
            state->skipped_wlm |= fx_z63_module_bit(entry->id);
            r = FX_OK;
            continue;
        }
#endif
        if(worker)atomic_store_explicit(&state->worker_count,++*started,memory_order_release);
#ifdef FX_Z63_EMBEDDED
        if (r==FX_OK && worker) r=wait_for_entry(worker);
#endif
    }
    return r;
}

static FxResult wait_entries(FxZ63PortState *state,uint32_t started) {
    for(uint32_t i=0u;i<started;++i) {
        FxResult r=wait_for_entry(state->workers[i]);
        if(r!=FX_OK)return r;
    }
    return FX_OK;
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
    FxResult r=fx_z63_startup_arm(state);
    if(r!=FX_OK) {
        fx_card_boot_release(0,state->workers);
        state->workers=0;
        return r;
    }
    if (fx_z63_port_can_start_workers()) {
        /* Admit the first worker before run() checks module admission. */
        atomic_store_explicit(&state->nvm_guard_latched, 1u, memory_order_release);
    }
    uint32_t started=0u;
    r=start_workers(state,inventory,&started);
    if(r==FX_OK && !started)r=FX_EMPTY;
    if(r==FX_OK)r=wait_entries(state,started);
    if(r==FX_OK) {
        /* Publish the journal state before the gate can hand it to shutdown. */
        fx_startup_running(&state->startup);
        r=fx_card_port_confirm_workers();
    }
    if(r!=FX_OK && !started) {
        fx_card_boot_release(0,state->workers);
        state->workers=0;
    }
    return r;
}

void fx_z63_startup_activate(FxZ63PortState *state) {
    if (fx_z63_safe_mode_requested()) {
        atomic_store_explicit(&state->journal_status, FX_Z63_JOURNAL_OFF, memory_order_release);
        atomic_store_explicit(&state->maintenance_ticks, 0x0f0u, memory_order_release);
        return;
    }
    if(atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_ON)
        return;
    atomic_store_explicit(&state->maintenance_ticks, 0x110u, memory_order_release);
    fx_z63_timing_begin();
    FxResult window = wait_for_window();
    fx_z63_timing_end(FX_T_WAIT_WINDOW);
    atomic_store_explicit(&state->maintenance_ticks, 0x120u | (uint32_t)window, memory_order_release);
    if(window!=FX_OK)return;
    FxModuleInventory inventory={0};
    atomic_store_explicit(&state->maintenance_ticks, 0x130u, memory_order_release);
    fx_z63_timing_begin();
#ifdef FX_Z63_EMBEDDED
    inventory = state->boot_inventory;
    state->boot_inventory = (FxModuleInventory){0};
    FxResult r = FX_OK;
#else
    FxResult r=fx_z63_catalog_collect(&inventory);
#endif
    fx_z63_timing_end(FX_T_CATALOG);
    atomic_store_explicit(&state->maintenance_ticks, 0x140u | (uint32_t)r, memory_order_release);
    if(r==FX_OK) {
        atomic_store_explicit(&state->maintenance_ticks, 0x150u, memory_order_release);
        fx_z63_timing_begin();
        r=start_inventory(state,&inventory);
        fx_z63_timing_end(FX_T_WORKERS);
        atomic_store_explicit(&state->maintenance_ticks, 0x160u | (uint32_t)r, memory_order_release);
    }
#ifdef FX_Z63_EMBEDDED
    if (r == FX_OK) state->started_wlm = state->installed_wlm & ~(state->disabled_wlm | state->skipped_wlm);
#endif
    fx_modules_destroy(&inventory);
    if(r==FX_EMPTY)(void)fx_card_port_close_start_window();
    if(r==FX_CLOSE)atomic_store_explicit(&state->journal_status,FX_Z63_JOURNAL_CLOSE,memory_order_release);
    if(r!=FX_OK)signal_stop(state);
    atomic_store_explicit(&state->maintenance_ticks, 0x1ffu, memory_order_release);
}

void fx_z63_startup_stop(FxZ63PortState *state) {
    if(!state)return;
    atomic_fetch_or_explicit(&state->settings,FX_Z63_SETTINGS_STOP,memory_order_acq_rel);
    signal_stop(state);
}

/* Called by the settings task, not the system event dispatcher. Preserve
 * the abnormal flag if the card is gone or workers have not drained. */
void fx_z63_startup_finish(FxZ63PortState *state) {
    if (!state || !fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) return;
    if(atomic_exchange_explicit(&state->cleanup_claimed,1u,memory_order_acq_rel))return;
    if (!fx_card_port_workers_confirmed()) return;
    uint32_t count=atomic_load_explicit(&state->worker_count,memory_order_acquire);
    for(uint32_t i=0u;i<20u;++i) {
        if (!fx_card_port_card_mounted()) return;
        uint32_t stopped=0u;
        for(uint32_t j=0u;j<count;++j) {
            uint32_t phase=fx_z63_worker_phase(state->workers[j]);
            if(phase==FX_Z63_WORKER_FAULT)return;
            if(phase==FX_Z63_WORKER_STOPPED)++stopped;
        }
        if(stopped==count) {
            /* Own the card until shutdown completes, including flag removal. */
            uint32_t unlocked=0u;
            if(!atomic_compare_exchange_strong(&state->catalog_lock,&unlocked,1u)) {
                if(fx_card_boot_wait_ms(0,5u)!=FX_OK)return;
                continue;
            }
            if(atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_CLOSE)
                (void)fx_z63_startup_clean_shutdown(state);
            return;
        }
        if(fx_card_boot_wait_ms(0,5u)!=FX_OK)return;
    }
}
