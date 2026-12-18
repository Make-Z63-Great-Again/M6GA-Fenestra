#include "port.h"
#include "catalog.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_resident.h"
#include "sdk.h"
#include "fenestra_resources.h"
#include "fenestra_card_payload.h"
#include "module_api.h"

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern FxResult fx_card_port_claim_workers(void);
extern FxResult fx_card_port_close_start_window(void);
extern FxResult fx_card_port_confirm_workers(void);
extern int fx_card_port_can_start_workers(void);
extern int fx_card_port_workers_confirmed(void);
extern int fx_card_port_workers_can_run(void);

int fx_z63_port_can_start_workers(void) {
    return fx_card_port_can_start_workers() && fx_card_port_card_mounted();
}

int fx_z63_port_admits_modules(void) {
    return fx_z63_data_service_guard_active() && fx_card_port_workers_can_run() && fx_card_port_card_mounted();
}

static void signal_stop(FxZ63PortState *state) {
    uint32_t n=atomic_load_explicit(&state->worker_count,memory_order_acquire);
    for(uint32_t i=0u;i<n;++i)fx_z63_worker_request_stop(state->workers[i]);
    uint32_t m=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    for(uint32_t i=0u;i<m;++i)fx_resident_request_stop(state->residents[i],0u);
}

/* C2.01 native resident hosting. The Core's generic fx_native_resident_host()
 * needs MMU-context bindings this Port does not declare, so C2.01 reuses the
 * Loader's verified page-permission path (the one that maps this Port RX). */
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
        /* protect_rx() caps one call at FX_CARD_PIE_MAX_BYTES. */
        for(uint32_t off=0u;r==FX_OK && off<bytes;) {
            uint32_t chunk=bytes-off>FX_CARD_PIE_MAX_BYTES?FX_CARD_PIE_MAX_BYTES:bytes-off;
            r=fx_card_boot_protect_rx(base+off,chunk,0u);
            off+=chunk;
        }
    } else {
        r=fx_card_boot_protect_data(base,bytes,(permissions&FX_WRITE)?1u:0u);
    }
    if(r!=FX_OK)return r;
    /* Read back: every page readable; writable exactly when FX_WRITE. */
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

/* Periodic resident service, from the settings worker (every ~33 ms) like the
 * C2.02 management loop: runs pending stop/fault teardown and turns a resident
 * error into a panic stop. */
void fx_z63_residents_tick(FxZ63PortState *state) {
    if(!state)return;
    uint32_t n=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    if(!n)return;
    uint64_t now=fx_card_boot_clock_ms(0);
    for(uint32_t i=0u;i<n;++i) {
        FxResident *r=state->residents[i];
        if(!r)continue;
        fx_platform_pulse(fx_resident_owner(r),now);
        FxResult result=fx_resident_poll(r);
        if(result!=FX_OK && result!=FX_BUSY)fx_resident_request_stop(r,1u);
        /* A stopped or faulted module loses its rows and code patches. */
        uint32_t phase=fx_resident_phase(r);
        if(phase==FX_RESIDENT_STOPPED || phase==FX_RESIDENT_FAULT)
            fx_z63_module_release(fx_resident_owner(r)->owner);
    }
}

int fx_z63_resident_owner_live(uint32_t owner) {
    FxZ63PortState *state=fx_z63_port_state();
    if(!state || !owner)return 0;
    uint32_t n=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    for(uint32_t i=0u;i<n;++i) {
        FxResident *r=state->residents[i];
        if(!r || fx_resident_owner(r)->owner!=owner)continue;
        uint32_t phase=fx_resident_phase(r);
        return phase==FX_RESIDENT_LOADING || phase==FX_RESIDENT_RUNNING;
    }
    return 0;
}

/* Notify every resident of shutdown and drive teardown until fx_resident_poll()
 * stops reporting FX_BUSY (bounded ~0.5 s). A resident that already faulted
 * still gets its panic teardown here. Returns 1 when any resident did not stop
 * cleanly, so the boot is not marked clean. */
static int stop_residents(FxZ63PortState *state) {
    uint32_t n=atomic_load_explicit(&state->resident_count,memory_order_acquire);
    if(!n)return 0;
    for(uint32_t i=0u;i<n;++i)fx_resident_request_stop(state->residents[i],0u);
    uint32_t pending=0u;
    for(uint32_t tick=0u;tick<100u;++tick) {
        pending=0u;
        for(uint32_t i=0u;i<n;++i) {
            FxResident *r=state->residents[i];
            if(r && fx_resident_poll(r)==FX_BUSY)++pending;
        }
        if(!pending || fx_card_boot_wait_ms(0,5u)!=FX_OK)break;
    }
    for(uint32_t i=0u;i<n;++i)
        if(state->residents[i])fx_z63_module_release(fx_resident_owner(state->residents[i])->owner);
    if(pending)return 1;
    for(uint32_t i=0u;i<n;++i) {
        FxResident *r=state->residents[i];
        if(r && (fx_resident_phase(r)!=FX_RESIDENT_STOPPED || fx_resident_error(r)!=FX_OK))return 1;
    }
    return 0;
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
    for(uint32_t i=0u;i<400u;++i) {
        if(!fx_z63_port_can_start_workers())return FX_INTERRUPTED;
        uint32_t phase=fx_z63_worker_phase(worker);
        if(phase==FX_Z63_WORKER_FAULT || phase==FX_Z63_WORKER_STOPPED)return FX_IO;
        if(fx_z63_worker_entered(worker))return FX_OK;
        FxResult r=fx_card_boot_wait_ms(0,5u);
        if(r!=FX_OK)return r;
    }
    return FX_TIMEOUT;
}

static int native_entry(const FxDiscoveredModule *entry) {
    return entry->entry_abi==FX_MODULE_ENTRY_NATIVE && entry->enabled;
}

static int worker_entry(const FxDiscoveredModule *entry) {
    /* EL0 workers never receive FX_SDK_NATIVE on C2.01. */
    return entry->entry_abi==FX_MODULE_ENTRY_SERVICES && !(entry->required&~(uint64_t)FX_Z63_SDK_CAPS);
}

static FxResult start_inventory(FxZ63PortState *state,FxModuleInventory *inventory) {
    uint32_t count=0u,native=0u;
    for(uint32_t i=0u;i<inventory->count;++i) {
        if(worker_entry(&inventory->entries[i]))++count;
        else if(native_entry(&inventory->entries[i]))++native;
    }
    if(!count && !native)return FX_EMPTY;
    if(count+native>FX_MODULE_OWNER_LIMIT)return FX_BUDGET;
    if(native) {
        uint32_t resident_bytes=native*(uint32_t)sizeof(*state->residents);
        state->residents=fx_card_boot_allocate(0,resident_bytes);
        if(!state->residents)return FX_BUDGET;
        memset(state->residents,0,resident_bytes);
    }
    uint32_t bytes=(count?count:1u)*(uint32_t)sizeof(*state->workers);
    state->workers=fx_card_boot_allocate(0,bytes);
    if(!state->workers)return FX_BUDGET;
    memset(state->workers,0,bytes);
    FxResult r=fx_z63_startup_arm(state);
    if (r == FX_OK && fx_z63_port_can_start_workers()) {
        /* Keep the protection latched through shutdown after a module can run. */
        atomic_store_explicit(&state->nvm_guard_latched, 1u, memory_order_release);
    }
    uint32_t started=0u,residents=0u;
    for(uint32_t i=0u;r==FX_OK && i<inventory->count;++i) {
        const FxDiscoveredModule *entry=&inventory->entries[i];
        if(native_entry(entry)) {
            /* The entry runs synchronously on this task. A failing native
             * module is isolated: it is asked to stop and the rest continue. */
            if(!fx_z63_port_can_start_workers()){r=FX_INTERRUPTED;break;}
            FxResult nr=fx_z63_catalog_start_resident(&state->residents[residents],entry,
                                                      count+residents+1u,resident_host());
            if(state->residents[residents]) {
                FxResident *resident=state->residents[residents];
                atomic_store_explicit(&state->resident_count,++residents,memory_order_release);
                if(nr!=FX_OK)fx_resident_request_stop(resident,1u);
            }
            if(nr!=FX_OK) {
                uint32_t none=0u;
                (void)atomic_compare_exchange_strong(&state->resident_error,&none,
                    ((uint32_t)nr&0xffu)|((i+1u)<<8));
            }
            /* Card state unknown or boot aborting: stop starting modules. */
            if(nr==FX_CLOSE || nr==FX_INTERRUPTED){r=nr;break;}
            continue;
        }
        if(!worker_entry(entry))continue;
        r=fx_z63_worker_start(entry,started+1u,1u,&state->workers[started]);
        FxZ63ModuleWorker *worker=state->workers[started];
        if(worker)atomic_store_explicit(&state->worker_count,++started,memory_order_release);
        if(r==FX_OK)r=wait_for_entry(worker);
    }
    if(r==FX_OK) {
        /* Publish the journal state before the gate can hand it to shutdown. */
        fx_startup_running(&state->startup);
        r=fx_card_port_confirm_workers();
    }
    if(r!=FX_OK && !started) {
        fx_card_boot_release(0,state->workers);
        state->workers=0;
    }
    /* state->residents stays allocated once a resident was published. */
    return r;
}

void fx_z63_startup_activate(FxZ63PortState *state) {
    if(atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_ON)
        return;
    atomic_store_explicit(&state->maintenance_ticks, 0x110u, memory_order_release);
    FxResult window = wait_for_window();
    atomic_store_explicit(&state->maintenance_ticks, 0x120u | (uint32_t)window, memory_order_release);
    if(window!=FX_OK)return;
    FxModuleInventory inventory={0};
    atomic_store_explicit(&state->maintenance_ticks, 0x130u, memory_order_release);
    FxResult r=fx_z63_catalog_collect(&inventory);
    atomic_store_explicit(&state->maintenance_ticks, 0x140u | (uint32_t)r, memory_order_release);
    if(r==FX_OK) {
        atomic_store_explicit(&state->maintenance_ticks, 0x150u, memory_order_release);
        r=start_inventory(state,&inventory);
        atomic_store_explicit(&state->maintenance_ticks, 0x160u | (uint32_t)r, memory_order_release);
    }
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
    if(atomic_exchange_explicit(&state->cleanup_claimed,1u,memory_order_acq_rel))return;
    /* A faulted native module keeps the startup flag, so the next boot
     * reports an abnormal shutdown and does not auto-start modules. */
    if(stop_residents(state))return;
    int confirmed=fx_card_port_workers_confirmed();
    uint32_t count=confirmed?atomic_load_explicit(&state->worker_count,memory_order_acquire):0u;
    for(uint32_t i=0u;i<100u;++i) {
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
            if(confirmed && atomic_load_explicit(&state->journal_status,memory_order_acquire)!=FX_Z63_JOURNAL_CLOSE)
                (void)fx_z63_startup_clean_shutdown(state);
            return;
        }
        if(fx_card_boot_wait_ms(0,5u)!=FX_OK)return;
    }
}
