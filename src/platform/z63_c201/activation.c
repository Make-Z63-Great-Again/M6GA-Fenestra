#include "port.h"
#include "catalog.h"
#include "boot_timing.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_resident.h"
#include "fenestra_resources.h"
#include "sdk.h"

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern FxResult fx_card_port_claim_workers(void);
extern FxResult fx_card_port_close_start_window(void);
extern FxResult fx_card_port_confirm_workers(void);
extern int fx_card_port_can_start_workers(void);
extern int fx_card_port_workers_confirmed(void);
extern int fx_card_port_workers_can_run(void);
extern void fx_z63_nvm_on_latch(void) __attribute__((weak));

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
    uint32_t m=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    for(uint32_t i=0u;i<m;++i)fx_resident_request_stop(state->residents[i],0u);
}

/* C2.01 has no shared MMU-context bindings. Reuse the Port's verified RX path
 * for code and a Port-only XN data helper, leaving the boot loader untouched. */
static FxResult resident_protect(void *context,FxPlatformOwner *owner,uint8_t *memory,uint32_t bytes,
                                 uint32_t permissions) {
    (void)context;(void)owner;
    uintptr_t base=(uintptr_t)memory;
    if(!memory || (base&4095u) || !bytes || (bytes&4095u) || base>UINTPTR_MAX-bytes ||
       !(permissions&FX_READ) || (permissions&~7u) ||
       (permissions&(FX_WRITE|FX_EXECUTE))==(FX_WRITE|FX_EXECUTE))
        return FX_ARGUMENT;
    FxResult r=FX_OK;
    if(permissions&FX_EXECUTE) {
        for(uint32_t off=0u;r==FX_OK && off<bytes;) {
            uint32_t chunk=bytes-off>FX_CARD_PIE_MAX_BYTES?FX_CARD_PIE_MAX_BYTES:bytes-off;
            r=fx_card_boot_protect_rx(base+off,chunk,0u);
            off+=chunk;
        }
    } else {
        r=fx_z63_resident_protect_data(base,bytes,(permissions&FX_WRITE)?1u:0u);
    }
    if(r!=FX_OK)return r;
    for(uint32_t at=0u;at<bytes;at+=4096u) {
        if(fx_card_boot_translation(base+at,0u)&1u)return FX_CAPABILITY;
        uint32_t write_fault=(uint32_t)(fx_card_boot_translation(base+at,1u)&1u);
        if(write_fault!=((permissions&FX_WRITE)?0u:1u))return FX_CAPABILITY;
    }
    return FX_OK;
}

static FxResidentHost resident_host(void) {
    const FxIndexMemory memory={0,fx_card_boot_allocate,fx_card_boot_release};
    return (FxResidentHost){.memory=memory,.source_memory=memory,.protect=resident_protect};
}

void fx_z63_residents_tick(FxZ63PortState *state) {
    if(!state)return;
    uint32_t n=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    if(!n)return;
    uint64_t now=fx_card_boot_clock_ms(0);
    for(uint32_t i=0u;i<n;++i) {
        FxResident *r=state->residents[i];
        if(!r)continue;
        FxPlatformOwner *owner=fx_resident_owner(r);
        if(owner)fx_platform_pulse(owner,now);
        FxResult result=fx_resident_poll(r);
        if(result!=FX_OK && result!=FX_BUSY)fx_resident_request_stop(r,1u);
    }
}

static int stop_residents(FxZ63PortState *state) {
    uint32_t n=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    if(!n)return 0;
    for(uint32_t i=0u;i<n;++i)
        if(state->residents[i])fx_resident_request_stop(state->residents[i],0u);
    uint32_t pending=0u;
    for(uint32_t tick=0u;tick<100u;++tick) {
        pending=0u;
        for(uint32_t i=0u;i<n;++i) {
            FxResident *r=state->residents[i];
            if(r && fx_resident_poll(r)==FX_BUSY)++pending;
        }
        if(!pending || fx_card_boot_wait_ms(0,5u)!=FX_OK)break;
    }
    for(uint32_t i=0u;i<n;++i) {
        FxResident *r=state->residents[i];
        if(r && (fx_resident_phase(r)!=FX_RESIDENT_STOPPED || fx_resident_error(r)!=FX_OK))return 1;
    }
    return pending?1:0;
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

/* Each worker loads its package on its own task; starting them all before
 * waiting overlaps the per-module card reads instead of serialising them. */
static int native_entry(const FxDiscoveredModule *entry) {
    return entry && entry->entry_abi==FX_MODULE_ENTRY_NATIVE && entry->enabled;
}

static int worker_entry(const FxDiscoveredModule *entry) {
    return entry && entry->entry_abi==FX_MODULE_ENTRY_SERVICES && entry->enabled &&
        !(entry->required&~(uint64_t)FX_Z63_SDK_CAPS);
}

static FxResult start_workers(FxZ63PortState *state,const FxModuleInventory *inventory,uint32_t *started) {
    FxResult r=FX_OK;
    for(uint32_t i=0u;r==FX_OK && i<inventory->count;++i) {
        const FxDiscoveredModule *entry=&inventory->entries[i];
        if(!worker_entry(entry))continue;
        r=fx_z63_worker_start(entry,i+1u,1u,&state->workers[*started]);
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
        /* On camera, let one task finish loading before allocating the next. */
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
    uint32_t count=0u,native=0u;
    for(uint32_t i=0u;i<inventory->count;++i) {
        if(worker_entry(&inventory->entries[i]))++count;
        else if(native_entry(&inventory->entries[i]))++native;
    }
    if(!count&&!native)return FX_EMPTY;
    if(count+native>FX_MODULE_OWNER_LIMIT)return FX_BUDGET;
    if(native) {
        uint32_t resident_bytes=native*(uint32_t)sizeof(*state->residents);
        state->residents=fx_card_boot_allocate(0,resident_bytes);
        if(!state->residents)return FX_BUDGET;
        memset(state->residents,0,resident_bytes);
    }
    if(count) {
        uint32_t worker_bytes=count*(uint32_t)sizeof(*state->workers);
        state->workers=fx_card_boot_allocate(0,worker_bytes);
        if(!state->workers) {
            if(state->residents)fx_card_boot_release(0,state->residents);
            state->residents=0;
            return FX_BUDGET;
        }
        memset(state->workers,0,worker_bytes);
    }
    FxResult r=fx_z63_startup_arm(state);
    if(r!=FX_OK) {
        if(state->workers)fx_card_boot_release(0,state->workers);
        state->workers=0;
        if(state->residents)fx_card_boot_release(0,state->residents);
        state->residents=0;
        return r;
    }
    if (fx_z63_port_can_start_workers()) {
        /* Admit the first worker before run() checks module admission. */
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&state->nvm_guard_latched, &expected, 1u,
                memory_order_acq_rel, memory_order_acquire) && fx_z63_nvm_on_latch)
            fx_z63_nvm_on_latch();
    }
    uint32_t started=0u;
    r=start_workers(state,inventory,&started);
    if(r==FX_OK)r=wait_entries(state,started);
    uint32_t residents=0u;
    for(uint32_t i=0u;r==FX_OK && i<inventory->count;++i) {
        const FxDiscoveredModule *entry=&inventory->entries[i];
        if(!native_entry(entry))continue;
        if(!fx_z63_port_can_start_workers()) {
            r=FX_INTERRUPTED;
            break;
        }
        FxResident *resident=0;
        FxResult nr=fx_z63_catalog_start_resident(&resident,entry,i+1u,resident_host());
        if(resident) {
            state->residents[residents]=resident;
            atomic_store_explicit(&state->resident_count,++residents,memory_order_release);
            if(nr!=FX_OK)fx_resident_request_stop(resident,1u);
        }
        if(nr!=FX_OK) {
            uint32_t none=0u;
            uint32_t detail=((uint32_t)nr&0xffffu)|((i+1u)<<16);
            (void)atomic_compare_exchange_strong_explicit(&state->resident_error,&none,detail,
                memory_order_release,memory_order_relaxed);
            if(nr==FX_CLOSE||nr==FX_INTERRUPTED) {
                r=nr;
                break;
            }
        }
    }
    if(r==FX_OK) {
        /* Publish the journal state before the gate can hand it to shutdown. */
        fx_startup_running(&state->startup);
        r=fx_card_port_confirm_workers();
    }
    if(r!=FX_OK && !started) {
        if(state->workers) { fx_card_boot_release(0,state->workers); state->workers=0; }
        if(state->residents && !atomic_load_explicit(&state->resident_count,memory_order_acquire)) {
            fx_card_boot_release(0,state->residents);
            state->residents=0;
        }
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
    int residents_pending=stop_residents(state);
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
            if(residents_pending)return;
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
