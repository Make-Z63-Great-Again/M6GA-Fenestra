#include "storage_paths.h"
#include "module_worker.h"
#include "module_session.h"
#include "port.h"
#include "sdk.h"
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
    _Atomic uint32_t action;
    FxResult result;
    int32_t task;
    _Atomic uint32_t load_ms;
    FxPlatformOwner platform;
    FxServiceOwner service;
    FxZ63ModuleSession *session;
    FxZ63SessionBuffers buffers;
    FxDiscoveredModule entry;
};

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

static int worker_stem_is(const FxZ63ModuleWorker *w,const char *stem) {
    if(!w || !stem || !stem[0]) return 0;
    uint32_t i=0u;
    while(stem[i] && i+5u<FX_MODULE_FILE_BYTES && w->entry.file[i]==stem[i]) ++i;
    if(stem[i] || i+5u>=FX_MODULE_FILE_BYTES) return 0;
    return w->entry.file[i]=='.' && w->entry.file[i+1u]=='w' &&
           w->entry.file[i+2u]=='l' && w->entry.file[i+3u]=='m' &&
           w->entry.file[i+4u]==0u;
}

static FxZ63ModuleWorker *worker_by_stem(const struct FxZ63PortState *port,const char *stem) {
    if(!port || !port->workers || !stem) return 0;
    uint32_t count=atomic_load_explicit(&port->worker_count,memory_order_acquire);
    for(uint32_t i=0u;i<count;++i) {
        FxZ63ModuleWorker *w=port->workers[i];
        if(worker_stem_is(w,stem)) return w;
    }
    return 0;
}

static FxResult dispatch_stop_request(FxZ63ModuleWorker *w,FxServiceExchange *exchange,
                                      uint64_t now) {
    FxServiceRequest q;
    fx_ram_copy(&q,&exchange->request,sizeof(q));
    if(!q.sequence || q.sequence==exchange->reply.sequence) return FX_OK;
    FxServiceReply a;
    w->service.time_ms=now;
    FxResult result=fx_service_dispatch(&w->service,&q,&a);
    fx_ram_copy(&exchange->reply,&a,sizeof(a));
    return result;
}

static void cancel_unanswered(FxServiceExchange *exchange) {
    if(!exchange || !exchange->request.sequence ||
       exchange->request.sequence==exchange->reply.sequence) return;
    FxServiceReply reply;
    memset(&reply,0,sizeof(reply));
    reply.sequence=exchange->request.sequence;
    reply.result=(uint32_t)FX_INTERRUPTED;
    fx_ram_copy(&exchange->reply,&reply,sizeof(reply));
}

/* Give active modules a bounded STOP drain. Each new request is still
 * dispatched on the original native tables; an unanswered pre-stop request
 * is cancelled instead of being applied after admission closed. */
static FxResult deliver_stop(FxZ63ModuleWorker *w) {
    if(!w || !w->service.active || w->service.fault || fx_z63_port_media_removed())
        return FX_OK;
    uint64_t now=fx_card_boot_clock_ms(0);
    if(now==UINT64_MAX) return FX_CAPABILITY;
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    cancel_unanswered(exchange);
    uint64_t deadline=now+200u;
    uint32_t quiet=0u;
    for(uint32_t step=0u;step<16u && now<deadline && !w->service.fault;++step) {
        if(!fx_z63_session_pending(w->session)) {
            *api=(FxServiceModule){.base={.abi=FX_ABI,.bytes=sizeof(*api)},
                .service_abi=FX_SERVICE_ABI,.owner=w->service.owner,
                .generation=w->service.generation,.capabilities=w->service.capabilities,
                .time_ms=now,.exchange=exchange,.event=FX_EVENT_STOP};
        }
        uint32_t before=exchange->request.sequence;
        int module_result=0;
        FxResult r=fx_z63_session_invoke(w->session,w->entry.budget_ms,&module_result);
        if(r!=FX_OK) return r;
        if(module_result) return FX_INTEGRITY;
        if(exchange->request.sequence!=before) {
            (void)dispatch_stop_request(w,exchange,now);
            quiet=0u;
        } else if(exchange->request.sequence==exchange->reply.sequence) {
            if(++quiet>=3u) break;
        } else {
            quiet=0u;
        }
        if(w->service.fault) return FX_INTEGRITY;
        if(fx_card_boot_wait_ms(0,1u)!=FX_OK) break;
        now=fx_card_boot_clock_ms(0);
    }
    return FX_OK;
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
        uint32_t action=0u;
        if(!fx_z63_session_pending(w->session)) {
            action=atomic_exchange_explicit(&w->action,0u,memory_order_acq_rel);
            *api=(FxServiceModule){.base={.abi=FX_ABI,.bytes=sizeof(*api)},.service_abi=FX_SERVICE_ABI,
                .owner=w->service.owner,.generation=w->service.generation,.capabilities=w->service.capabilities,
                .time_ms=now,.exchange=exchange,.event=action?FX_EVENT_ACTION:0u,
                .event_value=action};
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
    if(r==FX_OK && atomic_load_explicit(&w->stop,memory_order_acquire)) {
        uint32_t phase=atomic_load_explicit(&w->phase,memory_order_acquire);
        if(phase==FX_Z63_WORKER_ACTIVE || phase==FX_Z63_WORKER_FINISHED)
            r=deliver_stop(w);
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
            FxZ63NativeTask task={.context=(uintptr_t)w,.entry=(uintptr_t)run,.priority=100u,
                .stack_bytes=w->buffers.stack_bytes,.stack=(uintptr_t)w->buffers.kernel_stack,.processor=1u,.affinity=UINT32_MAX};
            if(fx_z63_port_can_start_workers()) {
                w->task=fx_z63_native_task_create(&task);
                if(w->task>0) {
                    *out=w;
                    if(!fx_z63_port_can_start_workers()) {
                        fx_z63_worker_request_stop(w);
                        atomic_store_explicit(&w->phase,FX_Z63_WORKER_STOPPED,memory_order_release);
                        return FX_INTERRUPTED;
                    }
                    if(fx_z63_native_task_resume(w->task)==0)return FX_OK;
                    atomic_store_explicit(&w->resume_uncertain,1u,memory_order_release);
                    fx_z63_worker_request_stop(w);
                    return FX_IO;
                }
                r=FX_IO;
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

int fx_z63_worker_present(const struct FxZ63PortState *port,const char *stem) {
    FxZ63ModuleWorker *w=worker_by_stem(port,stem);
    if(!w || atomic_load_explicit(&w->stop,memory_order_acquire)) return 0;
    uint32_t phase=atomic_load_explicit(&w->phase,memory_order_acquire);
    return phase==FX_Z63_WORKER_LOADING || phase==FX_Z63_WORKER_ACTIVE ||
           phase==FX_Z63_WORKER_FINISHED;
}

FxResult fx_z63_worker_ui_route(struct FxZ63PortState *port,const char *stem,
                                uint32_t id,uint32_t event,uint32_t value) {
    FxZ63ModuleWorker *w=worker_by_stem(port,stem);
    if(!w) return FX_EMPTY;
    if(atomic_load_explicit(&w->phase,memory_order_acquire)!=FX_Z63_WORKER_ACTIVE ||
       !atomic_load_explicit(&w->entered,memory_order_acquire) ||
       atomic_load_explicit(&w->stop,memory_order_acquire)) return FX_STATE;
    return fx_ui_route(&w->platform,id,event,value);
}

int fx_z63_worker_action(struct FxZ63PortState *port,const char *stem,uint32_t value) {
    FxZ63ModuleWorker *w=worker_by_stem(port,stem);
    if(!w || !value ||
       atomic_load_explicit(&w->phase,memory_order_acquire)!=FX_Z63_WORKER_ACTIVE ||
       !atomic_load_explicit(&w->entered,memory_order_acquire) ||
       atomic_load_explicit(&w->stop,memory_order_acquire) ||
       atomic_load_explicit(&w->resume_uncertain,memory_order_acquire)) return 0;
    atomic_store_explicit(&w->action,value,memory_order_release);
    return 1;
}
