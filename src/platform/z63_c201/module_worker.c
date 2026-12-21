#include "storage_paths.h"
#include "module_worker.h"
#include "module_session.h"
#include "port.h"
#include "sdk.h"
#include "task.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_worker_pace.h"

#if !defined(__aarch64__)
__attribute__((weak)) const uint8_t *fx_z63_session_package_digest(const FxZ63ModuleSession *session)
{
    (void)session;
    return 0;
}
#endif

/* Present only in the ProRes-enabled Port build. */
extern void fx_z63_prores_service(FxZ63PortState *) __attribute__((weak));

struct FxZ63ModuleWorker {
    _Atomic uint32_t phase,stop,entered,ui_puts,resume_uncertain,runtime_enabled;
    _Atomic uint32_t pending_action;
    FxResult result;
    FxZ63TaskScope task;
    _Atomic uint32_t load_ms;
    FxPlatformOwner platform;
    FxServiceOwner service;
    FxZ63ModuleSession *session;
    FxZ63SessionBuffers buffers;
    FxDiscoveredModule entry;
};

/* Fixed menu-action registry. Owner ids are assigned by fx_z63_worker_start,
 * which records owner -> worker here; z63.menu REGISTER then records which
 * catalog feature that owner owns. Both tables are static, so FxZ63PortState
 * keeps its layout. Lookups only read. */
enum { MENU_BINDINGS=16u };
static struct { _Atomic(uintptr_t) worker; uint32_t feature; } menu_bindings[MENU_BINDINGS];
static struct { _Atomic(uint32_t) owner; _Atomic(uintptr_t) worker; } owner_slots[MENU_BINDINGS];

static void owner_register(FxZ63ModuleWorker *w) {
    for(uint32_t i=0u;i<MENU_BINDINGS;++i) {
        uint32_t expected=0u;
        if(atomic_compare_exchange_strong_explicit(&owner_slots[i].owner,&expected,w->service.owner,
               memory_order_acq_rel,memory_order_acquire)) {
            atomic_store_explicit(&owner_slots[i].worker,(uintptr_t)w,memory_order_release);
            return;
        }
    }
}

static FxZ63ModuleWorker *worker_from_owner(uint32_t owner) {
    for(uint32_t i=0u;i<MENU_BINDINGS;++i)
        if(atomic_load_explicit(&owner_slots[i].owner,memory_order_acquire)==owner)
            return (FxZ63ModuleWorker *)(uintptr_t)
                atomic_load_explicit(&owner_slots[i].worker,memory_order_acquire);
    return 0;
}

int fx_z63_worker_bind_menu(uint32_t owner, uint32_t feature_id) {
    FxZ63ModuleWorker *w;
    if(!owner || !feature_id)return 0;
    w=worker_from_owner(owner);
    if(!w)return 0;
    for(uint32_t i=0u;i<MENU_BINDINGS;++i) {
        uintptr_t slot=atomic_load_explicit(&menu_bindings[i].worker,memory_order_acquire);
        if(slot==(uintptr_t)w && menu_bindings[i].feature==feature_id)return 1;
        if(!slot) {
            menu_bindings[i].feature=feature_id;
            atomic_store_explicit(&menu_bindings[i].worker,(uintptr_t)w,memory_order_release);
            return 1;
        }
    }
    return 0;
}

int fx_z63_worker_action_feature(uint32_t feature_id, uint32_t action) {
    int delivered=0;
    if(!feature_id || !action)return 0;
    for(uint32_t i=0u;i<MENU_BINDINGS;++i) {
        FxZ63ModuleWorker *w=(FxZ63ModuleWorker *)(uintptr_t)
            atomic_load_explicit(&menu_bindings[i].worker,memory_order_acquire);
        if(!w || menu_bindings[i].feature!=feature_id)continue;
        if(atomic_load_explicit(&w->stop,memory_order_acquire))continue;
        /* Last writer wins: a menu callback is a user action and the plugin
         * re-reads authoritative state before applying anything. */
        atomic_store_explicit(&w->pending_action,action,memory_order_release);
        delivered=1;
    }
    return delivered;
}

static FxResult dispatch(void *context,const FxServiceRequest *q,FxServiceReply *a) {
    return fx_platform_dispatch(context,q,a);
}
static FxResult stop(void *context,uint32_t panic) { return fx_platform_stop(context,panic); }

static void finish(FxZ63ModuleWorker *w,FxResult result) {
    if(result==FX_OK) {
        result=FX_TIMEOUT;
        for(uint32_t i=0u;i<2000u;++i) {
            result=fx_service_stop(&w->service);
            if(result!=FX_BUSY)break;
            result=fx_card_boot_wait_ms(0,1u);
            if(result!=FX_OK)break;
            result=FX_TIMEOUT;
        }
    }
    if(result!=FX_OK)fx_service_fault(&w->service);
    if(w->session)(void)fx_z63_session_close(w->session);
    w->result=result;
    atomic_store_explicit(&w->phase,result==FX_OK?FX_Z63_WORKER_STOPPED:FX_Z63_WORKER_FAULT,memory_order_release);
}

static int running(FxZ63ModuleWorker *w) {
    return !atomic_load_explicit(&w->stop,memory_order_acquire) && fx_z63_port_admits_modules();
}

static void park_on_target(void) {
#if defined(__aarch64__) || defined(FX_Z63_TEST_PARK)
    for(;;) fx_card_boot_wait_ms(0, 100u);
#endif
}

/* Match the C2.01 catalog and module_stage paths() limit, including NUL. */
enum { NAME_BYTES=32u };
_Static_assert(FX_Z63_NAME_OFFSET+NAME_BYTES<=64u && FX_Z63_FALLBACK_NAME_OFFSET+NAME_BYTES<=64u,
               "native plugin paths fit");
static void run(void *context) {
    FxZ63ModuleWorker *w=context;
    if(!running(w)){finish(w,FX_OK); park_on_target(); return;}
    char native[64]=FX_Z63_PLUGIN_PREFIX,logical[9u+NAME_BYTES]="FENESTRA/";
    memcpy(native+FX_Z63_NAME_OFFSET,w->entry.file,NAME_BYTES);
    memcpy(logical+9u,w->entry.file,NAME_BYTES);
    int32_t probe_fd=fx_card_boot_open(0,native,FX_TEXT_READ);
    if(probe_fd>=0) {
        (void)fx_card_boot_close(0,probe_fd);
    } else {
        char fallback[64]=FX_Z63_PLUGIN_FALLBACK_PREFIX;
        memcpy(fallback+FX_Z63_FALLBACK_NAME_OFFSET,w->entry.file,NAME_BYTES);
        memcpy(native,fallback,sizeof(fallback));
    }
    uint64_t load_began=fx_card_boot_clock_ms(0);
    /* Preflighted entries carry no boot-time pin; the session verifies the
     * embedded body SHA-256 on the single pass that reads the package. */
    const uint8_t *pin=w->entry.preflight_only?NULL:w->entry.digest;
    FxResult r=fx_z63_session_load(w->session,native,logical,w->entry.bytes,pin,w->service.capabilities);
    if(r==FX_OK) {
        const uint8_t *digest=fx_z63_session_package_digest(w->session);
        if(digest)memcpy(w->entry.digest,digest,sizeof(w->entry.digest));
        atomic_store_explicit(&w->load_ms,(uint32_t)(fx_card_boot_clock_ms(0)-load_began),memory_order_release);
    }
    if(r==FX_OK)r=fx_platform_bind_module(&w->platform,w->buffers.module,w->buffers.image,w->buffers.image_bytes);
    if(r==FX_OK)r=fx_service_event(&w->service,FX_EVENT_INIT,0u);
    if(r!=FX_OK){finish(w,r); park_on_target(); return;}
    atomic_store_explicit(&w->phase,FX_Z63_WORKER_ACTIVE,memory_order_release);
    FxWorkerPace pace={0};
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    while(running(w)) {
        /* Deferred ProRes restores are handed off here when no service request
         * arrives after a lock timeout or a stop drain. */
        if (fx_z63_prores_service) fx_z63_prores_service(fx_z63_port_state());
        if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_Z63_WORKER_FINISHED) {
            if((r=fx_card_boot_wait_ms(0,w->entry.period_ms))!=FX_OK)break;
            continue;
        }
        if(!atomic_load_explicit(&w->runtime_enabled,memory_order_acquire)) {
            if((r=fx_card_boot_wait_ms(0,w->entry.period_ms))!=FX_OK)break;
            continue;
        }
        uint64_t now=fx_card_boot_clock_ms(0);
        if(!fx_z63_session_pending(w->session)) {
            uint32_t action=atomic_exchange_explicit(&w->pending_action,0u,memory_order_acq_rel);
            *api=(FxServiceModule){.base={.abi=FX_ABI,.bytes=sizeof(*api)},.service_abi=FX_SERVICE_ABI,
                .owner=w->service.owner,.generation=w->service.generation,.capabilities=w->service.capabilities,
                .time_ms=now,.exchange=exchange,
                .event=action?FX_EVENT_ACTION:0u,.event_value=action};
        }
        int module_result=0;
        r=fx_z63_session_invoke(w->session,w->entry.budget_ms,&module_result);
        if(r==FX_INTERRUPTED) {
            if((r=fx_card_boot_wait_ms(0,1u))!=FX_OK)break;
            continue;
        }
        if(r!=FX_OK)break;
        if(module_result || w->service.fault){r=FX_INTEGRITY;break;}
        if(!running(w))break;
        atomic_store_explicit(&w->entered,1u,memory_order_release);
        FxServiceRequest q;
        FxServiceReply a;
        fx_ram_copy(&q,&exchange->request,sizeof(q));
        w->service.time_ms=now;
        uint32_t prev=w->service.last_sequence;
        (void)fx_service_dispatch(&w->service,&q,&a);
        fx_ram_copy(&exchange->reply,&a,sizeof(a));
        if(w->service.fault){r=FX_INTEGRITY;break;}
        if(a.result==FX_OK && prev!=w->service.last_sequence) {
            if(q.operation==FX_S_UI && q.arg[0]==FX_UI_PUT)atomic_fetch_add_explicit(&w->ui_puts,1u,memory_order_release);
            if(q.operation==FX_S_LIFECYCLE && q.arg[0]==FX_LIFE_FINISH)
                atomic_store_explicit(&w->phase,FX_Z63_WORKER_FINISHED,memory_order_release);
        }
        uint32_t pacing=fx_worker_pace_reply(&pace,prev,q.sequence,&a);
        if(pacing!=FX_WORKER_CONTINUE && (r=fx_card_boot_wait_ms(0,pacing==FX_WORKER_YIELD?1u:w->entry.period_ms))!=FX_OK)break;
    }
    finish(w,r);
    park_on_target();
}

FxResult fx_z63_worker_start(const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,FxZ63ModuleWorker **out) {
    if(!out || *out || !entry || !owner || owner>FX_MODULE_OWNER_LIMIT || !generation ||
       !entry->enabled || entry->entry_abi!=FX_MODULE_ENTRY_SERVICES || (entry->required&~FX_Z63_SDK_CAPS) ||
       !fx_service_name(entry->file,sizeof(entry->file),1) || entry->file[NAME_BYTES-1u] ||
       !entry->budget_ms || entry->budget_ms>100u ||
       entry->period_ms<10u || entry->period_ms>1000u)return FX_ARGUMENT;
    if(!fx_z63_port_can_start_workers())return FX_CAPABILITY;
    FxExecLayout layout;
    FxResult r=fx_z63_session_layout_stacks(entry->bytes,entry->image_bytes,entry->stacks,&layout);
    if(r!=FX_OK)return r;
    void *scope=fx_card_boot_allocate(0,layout.bytes+4096u);
    FxZ63ModuleWorker *w=fx_card_boot_allocate(0,(uint32_t)sizeof(*w));
    if(!scope || !w)r=FX_BUDGET;
    if(r==FX_OK) {
        memset(w,0,sizeof(*w));
        memset(scope,0,layout.bytes+4096u);
        w->entry=*entry;
        atomic_store_explicit(&w->runtime_enabled,1u,memory_order_release);
        uint32_t caps=(entry->required|entry->optional)&FX_Z63_SDK_CAPS;
        r=fx_platform_init(&w->platform,fx_z63_sdk_platform(),owner,generation,caps);
        if(r==FX_OK)r=fx_z63_session_init_stacks(scope,layout.bytes+4096u,entry->bytes,entry->image_bytes,
            entry->stacks,&w->session,&w->buffers);
        if(r==FX_OK) {
            fx_service_init(&w->service,owner,generation,caps,(FxServiceBackend){&w->platform,dispatch,stop});
            owner_register(w);
            if(fx_z63_port_can_start_workers()) {
                r=fx_z63_task_create(&w->task,run,w,w->buffers.kernel_stack,
                                     w->buffers.stack_bytes,100u,1u,UINT32_MAX);
                if(r==FX_OK) {
                    *out=w;
                    if(!fx_z63_port_can_start_workers()) {
                        fx_z63_worker_request_stop(w);
                        atomic_store_explicit(&w->phase,FX_Z63_WORKER_STOPPED,memory_order_release);
                        return FX_INTERRUPTED;
                    }
                    if(fx_z63_task_resume(&w->task)==FX_OK)return FX_OK;
                    atomic_store_explicit(&w->resume_uncertain,1u,memory_order_release);
                    fx_z63_worker_request_stop(w);
                    return FX_IO;
                }
            } else r=FX_INTERRUPTED;
        }
    }
    if(w)fx_card_boot_release(0,w);
    if(scope)fx_card_boot_release(0,scope);
    return r;
}

void fx_z63_worker_request_stop(FxZ63ModuleWorker *w) {
    if(w)atomic_store_explicit(&w->stop,1u,memory_order_release);
}

uint32_t fx_z63_worker_phase(const FxZ63ModuleWorker *w) {
    if(!w)return FX_Z63_WORKER_STOPPED;
    if(atomic_load_explicit(&w->resume_uncertain,memory_order_acquire))return FX_Z63_WORKER_FAULT;
    return atomic_load_explicit(&w->phase,memory_order_acquire);
}

uint32_t fx_z63_worker_ui_receipts(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->ui_puts,memory_order_acquire):0u;
}

uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->load_ms,memory_order_acquire):0u;
}

int fx_z63_worker_entered(const FxZ63ModuleWorker *w) {
    return w && atomic_load_explicit(&w->entered,memory_order_acquire);
}

int fx_z63_worker_snapshot(const FxZ63ModuleWorker *w, FxZ63DebugModule *out) {
    if (!w || !out) return 0;
    memset(out, 0, sizeof(*out));
    for (uint32_t i = 0u; i + 1u < sizeof(out->name) && w->entry.file[i]; ++i)
        out->name[i] = w->entry.file[i];
    memcpy(out->digest, w->entry.digest, sizeof(out->digest));
    out->phase = atomic_load_explicit(&w->phase, memory_order_acquire);
    out->entered = atomic_load_explicit(&w->entered, memory_order_acquire);
    out->ui_puts = atomic_load_explicit(&w->ui_puts, memory_order_acquire);
    out->bytes = w->entry.bytes;
    return 1;
}

int fx_z63_worker_set_runtime_enabled(FxZ63ModuleWorker *w, uint32_t enabled) {
    if (!w || atomic_load_explicit(&w->stop,memory_order_acquire) ||
        atomic_load_explicit(&w->resume_uncertain,memory_order_acquire))
        return 0;
    atomic_store_explicit(&w->runtime_enabled,enabled?1u:0u,memory_order_release);
    return 1;
}

uint32_t fx_z63_worker_runtime_enabled(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->runtime_enabled,memory_order_acquire):0u;
}
