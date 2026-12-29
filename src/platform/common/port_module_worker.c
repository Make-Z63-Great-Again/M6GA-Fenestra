#include "port_worker.h"
#ifdef FX_Z63_SHUTDOWN_CLEANUP
#include "port_hal.h"
#include "port_media.h"
#endif
#include "../../internal/native_resources_internal.h"
#include "fenestra_memory.h"
#include "fenestra_platform.h"
#include "fenestra_platform_native.h"
#include "fenestra_native_ui_callbacks.h"
#include "fenestra_resources.h"
#include "fenestra_extensions.h"
#include "fenestra_worker_wait.h"
#include "fenestra_worker_pace.h"
#include "fenestra_native_scene.h"
#include "platform_port_profile.h"
#include "fenestra_port_card_shim.h"
#ifdef FX_CARD_PORT_INPUTS
#include "fenestra_core_port.h"
#endif
#include <stdatomic.h>
extern const uint8_t __fx_core_code_begin[],__fx_core_code_end[];
extern void fx_port_module_file_path(char *out,uint32_t cap,const char *file);
extern void *fx_port_allocate(uint32_t bytes);
extern void fx_port_release(void *memory);
#define MAGIC UINT32_C(0x46504d57)
struct FxPortModuleWorker {
    uint32_t magic;_Atomic uint32_t phase,error,shutdown,action;
    FxPortTaskScope task;FxPortModuleSession *session;FxPortSessionBuffers buffers;
    FxDiscoveredModule entry;FxServiceOwner service;
    char native_path[96],logical_path[96];uint64_t next_due,stop_deadline;
    int32_t module_result;
    uint32_t return_valid;
    FxWorkerWait wait;uint64_t tick_due;FxWorkerPace pace;
    uint32_t stop_notified,stop_steps;uint64_t stop_grace_deadline;
    FxWorkerWait *ready_wait;
    const uint8_t *pkg_data;
    uint32_t pkg_bytes;
    _Atomic uint32_t parked, responded;
    void *session_raw;
    uint32_t split_bytes,stop_timeout,sync_stop,quiet_returns;
};
const uint32_t fx_native_load_owner_metadata[]={0x46584c4fu,1u,offsetof(FxPortModuleWorker,session)};
static uint64_t clock_ms(void) {
    uint64_t n,hz;__asm__ volatile("mrs %0,cntpct_el0; mrs %1,cntfrq_el0":"=r"(n),"=r"(hz));
    return hz && hz<=UINT32_MAX?n/hz*1000u+n%hz*1000u/hz:UINT64_MAX;
}
static int native_ram(const void *p,uint32_t n) {
    uintptr_t a=(uintptr_t)p;
    return p && !(a&7u) && a>=FX_PORT_DDR_MIN && a<=FX_PORT_DDR_MAX-n;
}
static int overlap(const void *a,uint32_t an,const void *b,uint32_t bn) {
    return (uintptr_t)a<(uintptr_t)b+bn && (uintptr_t)b<(uintptr_t)a+an;
}
static int callback(uintptr_t a){
    if(a&3u)return 0;
#ifdef FX_CARD_PORT_INPUTS
    FxImageBounds b={0};
    fx_core_image_bounds(&b);
    return (a>=b.port_rx_begin && a<b.port_rx_end) || (a>=b.core_rx_begin && a<b.core_rx_end);
#else
    return a>=(uintptr_t)__fx_core_code_begin && a<(uintptr_t)__fx_core_code_end;
#endif
}
static void fault_worker(FxPortModuleWorker *w,FxResult result) {
    if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_PORT_WORKER_FAULT)return;
    if(result==FX_OK)result=FX_INTEGRITY;
    uint32_t zero=0u;atomic_compare_exchange_strong(&w->error,&zero,(uint32_t)result);
    atomic_store_explicit(&w->shutdown,1u,memory_order_release);
    /* The architecture gate has already restored original tables/context.
     * Close native hardware admission before recording the public phase. */
    fx_service_fault(&w->service);(void)fx_port_session_close(w->session);
    atomic_store_explicit(&w->phase,FX_PORT_WORKER_FAULT,memory_order_release);
    if(w->ready_wait)fx_worker_wait_signal(w->ready_wait);
}
static void park(FxPortModuleWorker *w,uint64_t ticket,uint32_t ticks) {
    uint32_t expired=0u;FxResult r=fx_worker_wait_step(&w->wait,ticket,ticks,&expired);
    if(r!=FX_OK)(void)fx_port_task_delay_ticks(ticks==UINT32_MAX?100u:ticks>1000u?1000u:ticks);
}
static uint32_t worker_period_ms(const FxPortModuleWorker *w,const FxPlatformOwner *owner) {
    uint32_t live=owner?atomic_load_explicit(&owner->period_ms,memory_order_acquire):0u;
    return live?live:(w->entry.period_ms?w->entry.period_ms:FX_MODULE_PERIOD_DEFAULT);
}
static uint32_t worker_budget_ms(const FxPortModuleWorker *w,const FxPlatformOwner *owner) {
    uint32_t live=owner?atomic_load_explicit(&owner->budget_ms,memory_order_acquire):0u;
    return live?live:(w->entry.budget_ms?w->entry.budget_ms:FX_MODULE_BUDGET_DEFAULT);
}
static int worker_init_session(FxPortModuleWorker *w,FxPlatformOwner *platform) {
    if(platform->accounting) {
        FxPortServices *services=w->service.backend.context;
        FxResult account=fx_port_session_account(w->session,&services->accounting.source);
        if(account!=FX_OK){fault_worker(w,account);return 0;}
    }
    (void)fx_worker_wait_profile(&w->wait,platform->platform);
    FxResult r=fx_worker_wait_bind(platform,&w->wait);
    if(r!=FX_OK){fault_worker(w,r);return 0;}
    r=fx_port_session_file_observer(w->session,fx_capacity_file_observer(platform->capacity));
    if(r!=FX_OK){fault_worker(w,r);return 0;}
    r=w->pkg_data
        ? fx_port_session_load_mem(w->session,w->native_path,w->logical_path,
                                   w->pkg_data,w->pkg_bytes,
                                   w->entry.preflight_only?NULL:w->entry.digest,w->service.capabilities)
        : fx_port_session_load(w->session,w->native_path,w->logical_path,w->entry.bytes,
                               w->entry.preflight_only?NULL:w->entry.digest,w->service.capabilities);
    w->pkg_data=0;w->pkg_bytes=0u;
    if(r==FX_OK && w->buffers.module->entry_abi!=FX_MODULE_ENTRY_SERVICES)r=FX_CAPABILITY;
    if(r==FX_OK)r=fx_platform_bind_module(platform,w->buffers.module,w->buffers.image,w->buffers.image_bytes);
    if(r!=FX_OK)fault_worker(w,r);
    else if(fx_service_event(&w->service,FX_EVENT_INIT,0u)!=FX_OK)fault_worker(w,FX_BUSY);
    else {
        w->next_due=clock_ms();w->tick_due=w->next_due;
        atomic_store_explicit(&w->phase,FX_PORT_WORKER_ACTIVE,memory_order_release);
        if(w->ready_wait)fx_worker_wait_signal(w->ready_wait);
    }
    return 1;
}
static int worker_stop_grace_step(FxPortModuleWorker *w,uint32_t cur_phase,uint64_t now) {
    /* SL-18 + R15-05: Deliver bounded priority FX_EVENT_STOP graceful shutdown
     * notice before closing services (retrying enqueue if ever non-OK). */
    if((cur_phase!=FX_PORT_WORKER_ACTIVE && cur_phase!=FX_PORT_WORKER_STOPPING) ||
       w->stop_notified>=2u || !w->service.active || w->service.fault)return 0;
    if(!w->stop_notified) {
        if(fx_service_event(&w->service,FX_EVENT_STOP,0u)!=FX_OK) {
            (void)fx_port_task_delay_ticks(1u);
            return 1;
        }
        w->stop_notified=1u;w->stop_steps=0u;w->stop_grace_deadline=now+(w->split_bytes?800u:200u);
        if(!w->split_bytes && !fx_port_session_pending(w->session) && w->buffers.exchange)
            memset(&((FxServiceExchange *)w->buffers.exchange)->reply,0,sizeof(FxServiceReply));
    }
    if(w->stop_steps>=(w->split_bytes?64u:16u) || now>=w->stop_grace_deadline){w->stop_timeout=1u;w->stop_notified=2u;return 0;}
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    if(!fx_port_session_pending(w->session)) {
        ++w->stop_steps;
        memset(api,0,sizeof(*api));api->base.abi=FX_ABI;api->base.bytes=sizeof(*api);
        api->service_abi=FX_SERVICE_ABI;api->owner=w->service.owner;
        api->generation=w->service.generation;api->capabilities=w->service.capabilities;
        api->time_ms=now;api->exchange=exchange;api->event=FX_EVENT_STOP;
    }
    uint32_t prev_seq=w->service.last_sequence;
    int stop_res=0;FxResult r=fx_port_session_invoke_grace(w->session,w->stop_grace_deadline,&stop_res);
    if(r==FX_OK) {
        if(stop_res){fault_worker(w,FX_INTEGRITY);return 1;}
        FxServiceRequest req;fx_ram_copy(&req,&exchange->request,sizeof(req));
        if(req.sequence && req.sequence!=prev_seq) {
            w->quiet_returns=0u;
            FxServiceReply rep;fx_ram_zero(&rep,sizeof(rep));
            w->service.time_ms=now;
            (void)fx_service_dispatch(&w->service,&req,&rep);
            fx_ram_copy(&exchange->reply,&rep,sizeof(rep));
            if((rep.result==FX_OK && req.operation==FX_S_LIFECYCLE && req.arg[0]==FX_LIFE_FINISH) ||
               (req.operation==FX_S_EVENT && rep.result==FX_EMPTY && w->service.events_count==0u))
                w->stop_notified=2u;
            if(w->service.fault){fault_worker(w,FX_INTEGRITY);return 1;}
        } else if((w->sync_stop || atomic_load(&w->shutdown)==2u) && w->stop_steps &&
                  !fx_port_session_pending(w->session) && ++w->quiet_returns>=2u) {
            /* Legacy extensions handle STOP directly in api->event. Only retire notifications. */
            uint32_t n=w->service.events_count;
            for(uint32_t i=0;i<n;++i) {
                uint32_t ev=w->service.events[(w->service.events_head+i)%FX_SERVICE_EVENTS][0];
                if(ev!=FX_EVENT_STOP && ev!=FX_EVENT_INIT && ev!=FX_EVENT_VIEW)return 1;
            }
            w->service.events_count=0u;w->stop_notified=2u;
        }
    } else if(r==FX_TIMEOUT){w->stop_timeout=1u;w->stop_notified=2u;}
    else if(r!=FX_INTERRUPTED){fault_worker(w,r);return 1;}
    if(w->stop_notified<2u){(void)fx_port_task_delay_ticks(1u);return 1;}
    return 0;
}
static void worker_step_shutdown(FxPortModuleWorker *w,FxPlatformOwner *owner) {
    w->wait.armed=0u;w->wait.resumed=0u;w->wait.timed_out=0u;
    uint32_t cur_phase=atomic_load_explicit(&w->phase,memory_order_acquire);
    atomic_store_explicit(&w->phase,FX_PORT_WORKER_STOPPING,memory_order_release);
    uint64_t now=clock_ms();
    if(now==UINT64_MAX || now>UINT64_MAX-2000u){fault_worker(w,FX_CAPABILITY);return;}
    if(!w->stop_deadline)w->stop_deadline=now+2000u;
    if(now>=w->stop_deadline){fault_worker(w,FX_TIMEOUT);return;}
    if(worker_stop_grace_step(w,cur_phase,now))return;
    FxResult r=fx_service_stop(&w->service);
    if(r==FX_OK) {
        if(fx_port_session_close(w->session)!=FX_OK){fault_worker(w,FX_BUSY);return;}
        atomic_store_explicit(&w->phase,FX_PORT_WORKER_QUIESCED,memory_order_release);
        if(w->ready_wait)fx_worker_wait_signal(w->ready_wait);
        for(;;) {
            uint64_t ticket=fx_worker_wait_ticket(&w->wait);
            if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_PORT_WORKER_LOADING)return;
            if(w->split_bytes)park(w,ticket,UINT32_MAX);
            else {
                fx_native_scene_poll(owner);
                park(w,ticket,fx_native_scene_needs_poll(owner)?1u:UINT32_MAX);
            }
        }
    }
    if(r!=FX_BUSY)fault_worker(w,r);
    else if(fx_port_task_delay_ticks(1u)!=FX_OK)fault_worker(w,FX_IO);
}
static uint32_t worker_step_invoke(FxPortModuleWorker *w,FxPlatformOwner *owner,uint64_t now,uint32_t period_ms,uint32_t budget_ms) {
    int pending=fx_port_session_pending(w->session);
    if(!pending && !w->wait.resumed && now<w->next_due)return FX_WORKER_POLL;
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    if(!pending) {
        w->wait.resumed=0u;
        uint32_t action=atomic_load_explicit(&w->action,memory_order_acquire);
        if(action && fx_service_event(&w->service,FX_EVENT_ACTION,action)==FX_OK)
            (void)atomic_compare_exchange_strong(&w->action,&action,0u);
        memset(api,0,sizeof(*api));api->base.abi=FX_ABI;api->base.bytes=sizeof(*api);
        if(now>=w->tick_due){fx_platform_pulse(owner,now);w->tick_due=now+period_ms;}
        api->service_abi=FX_SERVICE_ABI;api->owner=w->service.owner;
        api->generation=w->service.generation;api->capabilities=w->service.capabilities;
        api->time_ms=now;api->exchange=exchange;api->event=FX_EVENT_TICK;
    }
    w->module_result=INT32_MIN;w->return_valid=0u;
    int result=0;FxResult r=fx_port_session_invoke(w->session,budget_ms,&result);
    if(r==FX_OK) {
        w->module_result=result;w->return_valid=1u;
        if(result){fault_worker(w,FX_INTEGRITY);return FX_WORKER_CONTINUE;}
        /* Neither request pointers nor a native callback can be supplied by EL0.
         * Copy only after its complete return. */
        FxServiceRequest request;fx_ram_copy(&request,&exchange->request,sizeof(request));
        FxServiceReply reply;fx_ram_zero(&reply,sizeof(reply));
        w->service.time_ms=now;
        uint64_t previous=w->service.last_sequence;
        (void)fx_service_dispatch(&w->service,&request,&reply);
        uint32_t pacing=fx_worker_pace_reply(&w->pace,previous,request.sequence,&reply);
        fx_ram_copy(&exchange->reply,&reply,sizeof(reply));
        if(reply.result==FX_OK && request.operation==FX_S_LIFECYCLE && request.arg[0]==FX_LIFE_FINISH)
            atomic_store_explicit(&w->phase,FX_PORT_WORKER_FINISHED,memory_order_release);
        if(w->service.fault){fault_worker(w,FX_INTEGRITY);return FX_WORKER_CONTINUE;}
        if(!atomic_load_explicit(&w->responded,memory_order_relaxed) && request.sequence &&
           request.sequence!=previous && reply.result==FX_OK)atomic_store(&w->responded,1u);
        w->next_due=pacing==FX_WORKER_POLL?now+worker_period_ms(w,owner):now;
        return pacing;
    }
    if(r!=FX_INTERRUPTED){fault_worker(w,r);return FX_WORKER_CONTINUE;}
    return FX_WORKER_POLL;
}
static void run(void *context) {
    FxPortModuleWorker *w=context;
    FxPlatformOwner *platform=&((FxPortServices *)w->service.backend.context)->platform;
    if(!worker_init_session(w,platform))return;
    for(;;) {
        uint64_t loop_ticket=fx_worker_wait_ticket(&w->wait);
        if(atomic_load_explicit(&platform->extensions,memory_order_acquire))fx_extensions_pulse(platform,clock_ms());
        fx_service_fault_poll(&w->service);
        FxPlatformOwner *owner=&((FxPortServices *)w->service.backend.context)->platform;
        fx_native_scene_poll(owner);
        if(atomic_load_explicit(&owner->phase,memory_order_acquire)==FX_OWNER_FAULT && atomic_load(&w->phase)!=FX_PORT_WORKER_FAULT) {
            uint32_t err=atomic_load_explicit(&owner->first_error,memory_order_acquire);
            if(!err){(void)fx_port_task_delay_ticks(1u);err=atomic_load_explicit(&owner->first_error,memory_order_acquire);}
            fault_worker(w,err?(FxResult)err:FX_INTEGRITY);
        }
        if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_PORT_WORKER_FAULT) {
            w->wait.armed=0u;
            if(w->service.stop_state==FX_SERVICE_STOP_FAULT_PENDING)(void)fx_port_task_delay_ticks(100u);
            else park(w,loop_ticket,fx_native_scene_needs_poll(owner)?1u:UINT32_MAX);
            continue;
        }
        uint32_t stop=atomic_load_explicit(&w->shutdown,memory_order_acquire);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        if(stop==1u && atomic_load(&w->phase)==FX_PORT_WORKER_ACTIVE && !fx_port_media_removed()) {
            const FxPortFeatureHooks *hooks=fx_port_hal()->features;
            if(hooks && hooks->defer_worker_stop && hooks->defer_worker_stop(owner))stop=0u;
        }
#endif
        if(stop){
            worker_step_shutdown(w,owner);
            if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_PORT_WORKER_LOADING){
                platform=&((FxPortServices *)w->service.backend.context)->platform;
                if(!worker_init_session(w,platform))return;
            }
            continue;
        }
        /* A disconnected transport has no periodic work. Fault/STOP always take priority. */
        if(atomic_load(&w->parked) && !fx_port_session_pending(w->session)) {
            park(w,loop_ticket,UINT32_MAX);
            continue;
        }
        uint64_t now=clock_ms();
        uint32_t period_ms=worker_period_ms(w,owner);
        uint32_t budget_ms=worker_budget_ms(w,owner);
        if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_PORT_WORKER_FINISHED) {
            w->wait.armed=0u;park(w,loop_ticket,fx_native_scene_needs_poll(owner)?1u:UINT32_MAX);continue;
        }
        if(w->wait.armed) {
            uint32_t tick=atomic_load_explicit(&owner->tick_subscriptions,memory_order_acquire);
            if(tick && now>=w->tick_due){fx_platform_pulse(owner,now);w->tick_due=now+period_ms;}
            (void)fx_worker_wait_continue(&w->wait,tick || fx_native_scene_needs_poll(owner)?1u:0u,w->buffers.exchange?&((FxServiceExchange *)w->buffers.exchange)->reply:0,&w->service);
            continue;
        }
        if(now==UINT64_MAX || now>UINT64_MAX-period_ms){fault_worker(w,FX_CAPABILITY);continue;}
        uint32_t pacing=worker_step_invoke(w,owner,now,period_ms,budget_ms);
        if(w->wait.armed || atomic_load(&w->phase)==FX_PORT_WORKER_FINISHED || pacing==FX_WORKER_CONTINUE)continue;
        /* Preserve the legacy native-delay path; do not add flag create/clear/
         * wait calls to each tick of a periodic module such as an animation. */
        if(fx_port_task_delay_ticks(1u)!=FX_OK)fault_worker(w,FX_IO);
    }
}
uint32_t fx_port_worker_bytes(void){return (uint32_t)sizeof(FxPortModuleWorker);}
static void worker_paths(FxPortModuleWorker *w) {
    if (w->pkg_data) {
        /* In-memory modules have no loose file to locate in PLUGINS. */
        static const char root[] = "A:\\FENESTRA\\";
        _Static_assert(sizeof(root) - 1u + FX_MODULE_FILE_BYTES <= sizeof(w->native_path), "module path");
        memcpy(w->native_path, root, sizeof(root) - 1u);
        w->native_path[0] = fx_port_active_drive();
        memcpy(w->native_path + sizeof(root) - 1u, w->entry.file, FX_MODULE_FILE_BYTES);
    } else {
        fx_port_module_file_path(w->native_path, sizeof(w->native_path), w->entry.file);
    }
    for (uint32_t i=3u; i<sizeof(w->native_path); ++i) {
        char c=w->native_path[i];
        w->logical_path[i-3u]=c=='\\' ? '/' : c;
        if (!c) break;
    }
}
static int worker_entry_valid(const FxDiscoveredModule *entry,uint32_t capabilities);
/* Loader only. QUIESCED publishes the last access to the session. The task,
 * its native stack, wait object and service owner are never freed or replaced. */
FxResult fx_port_worker_reclaim(FxPortModuleWorker *w,uint32_t *released) {
    if(!released || fx_port_worker_phase(w)!=FX_PORT_WORKER_QUIESCED || !w->split_bytes || !w->session_raw)
        return FX_STATE;
    if(w->stop_timeout || w->stop_notified!=2u)return FX_TIMEOUT;
    FxPortServices *svc=w->service.backend.context;
    FxPlatformOwner *p=&svc->platform;
    const FxResState *res=p->native_resources;
    if(w->service.stop_state!=FX_SERVICE_STOP_DONE || w->service.events_count || w->service.fault ||
       p->phase!=FX_OWNER_QUIESCED || p->first_error || p->binding_count || p->bindings.active || p->binding_lock ||
       p->nor_auto_cookie || p->extensions || p->provider_contexts || p->capacity_watches || p->native_ui ||
       p->ui_documents || fx_native_scene_needs_poll(p) || !fx_port_session_releasable(w->session) ||
       (res && (res->revoked || res->buffer.used || res->file.used || res->event.used || res->mapping.used)))
        return FX_BUSY; /* Keep the owner metadata. Never free a session with retained resources. */
    void *raw=w->session_raw;
    p->module_image=0;p->module_bytes=p->module_segment_count=p->module_entry_abi=0u;
    w->session=0;w->session_raw=0;
    w->buffers=(FxPortSessionBuffers){.kernel_stack=w->buffers.kernel_stack,.stack_bytes=w->buffers.stack_bytes};
    memset(raw,0,w->split_bytes);
    fx_port_release(raw);
    *released=w->split_bytes;
    return fx_account_release(&svc->accounting.allocation,w->split_bytes,1u,1u);
}
FxResult fx_port_worker_restart(FxPortModuleWorker *w,const FxDiscoveredModule *entry,
                                uint32_t generation,const uint8_t *data) {
    if(w && w->split_bytes) {
        if(w->stop_timeout || w->service.generation==UINT32_MAX)return FX_STALE;
        if(generation<=w->service.generation)generation=w->service.generation+1u;
    }
    if(fx_port_worker_phase(w)!=FX_PORT_WORKER_QUIESCED || !worker_entry_valid(entry,w->service.capabilities) ||
       !generation || generation<=w->service.generation || entry->entry_abi!=w->entry.entry_abi ||
       ((!w->split_bytes || !data) && (entry->bytes!=w->entry.bytes || entry->image_bytes!=w->entry.image_bytes)) ||
       entry->required!=w->entry.required || entry->optional!=w->entry.optional ||
       memcmp(&entry->stacks,&w->entry.stacks,sizeof(entry->stacks)) ||
       memcmp(entry->file,w->entry.file,sizeof(entry->file)))return FX_STALE;
    FxServiceBackend backend=w->service.backend;
    FxPlatformOwner *p=&((FxPortServices *)backend.context)->platform;
    FxResult r;
    if(w->split_bytes) {
        if(w->session_raw) {
            uint32_t released=0u;
            r=fx_port_worker_reclaim(w,&released);
            if(r!=FX_OK)return r;
        }
        /* Only the task stack is retained. Size the private session for the new image. */
        FxExecLayout layout;
        r=fx_port_split_layout(entry->bytes,entry->image_bytes,entry->stacks,&layout);
        if(r!=FX_OK)return r;
        uint32_t bytes=layout.bytes+4096u;
        void *raw=fx_port_allocate(bytes);
        if(!raw)return FX_BUDGET;
        FxPortSessionBuffers bufs={0};FxPortModuleSession *sess=0;
        r=fx_port_split_init(raw,bytes,entry,w->buffers.kernel_stack,&sess,&bufs);
        if(r==FX_OK)r=fx_platform_reopen(p,generation);
        if(r!=FX_OK){fx_port_release(raw);return r;}
        FxPortServices *svc=backend.context;
        r=fx_account_acquire(&svc->accounting.allocation,bytes,1u,1u);
        if(r!=FX_OK){(void)fx_platform_stop(p,0u);fx_port_release(raw);return r;}
        w->split_bytes=bytes;w->session_raw=raw;w->session=sess;w->buffers=bufs;
    } else {
        r=fx_platform_reopen(p,generation);
        if(r!=FX_OK)return r;
        r=fx_port_session_reopen(w->session,&w->buffers);
        if(r!=FX_OK){(void)fx_platform_stop(p,0u);return r;}
    }
    if(p->accounting)p->accounting->generation=generation;
    w->entry=*entry;w->pkg_data=data;w->pkg_bytes=data?entry->bytes:0u;
    worker_paths(w);
    w->stop_timeout=0u;w->pace=(FxWorkerPace){0};
    w->stop_deadline=w->stop_grace_deadline=0u;w->stop_notified=w->stop_steps=w->quiet_returns=0u;
    w->wait.period_ms=entry->period_ms;w->return_valid=0u;w->module_result=INT32_MIN;
    atomic_store(&w->parked,0u);
    atomic_store(&w->responded,0u);
    atomic_store(&w->action,0u);atomic_store(&w->shutdown,0u);
    fx_service_init(&w->service,p->owner,generation,p->capabilities,backend);
    w->service.wake_context=&w->wait;w->service.wake_callback=fx_worker_wait_signal;
    atomic_store_explicit(&w->phase,FX_PORT_WORKER_LOADING,memory_order_release);
    fx_worker_wait_signal(&w->wait);
    return FX_OK;
}
static int worker_entry_valid(const FxDiscoveredModule *entry,uint32_t capabilities) {
    if(!entry || !entry->enabled || !fx_module_stacks_valid(entry->stacks) ||
       entry->bytes<=128u || entry->bytes>FX_NATIVE_MODULE_PACKAGE_LIMIT ||
       !entry->image_bytes || entry->image_bytes>FX_NATIVE_MODULE_IMAGE_LIMIT)return 0;
    if(entry->period_ms<FX_MODULE_PERIOD_MIN || entry->period_ms>FX_MODULE_PERIOD_MAX ||
       !entry->budget_ms || entry->budget_ms>FX_MODULE_BUDGET_MAX ||
       (entry->required&~capabilities) || !fx_service_name(entry->file,sizeof(entry->file),1))return 0;
    return 1;
}
static int worker_args_valid(void *allocation,uint32_t bytes,void *session_allocation,uint32_t session_bytes,
                             const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,
                             FxServiceBackend backend,FxWorkerWait *ready_wait,FxPortModuleWorker **out) {
    if(!out || *out || !owner || owner>65535u || !generation || !backend.call || !backend.stop ||
       !callback((uintptr_t)backend.call) || !callback((uintptr_t)backend.stop))return 0;
    if(!native_ram(allocation,bytes) || bytes<sizeof(FxPortModuleWorker) ||
       !native_ram(session_allocation,session_bytes) ||
       overlap(allocation,bytes,session_allocation,session_bytes))return 0;
    if(overlap(allocation,bytes,entry,sizeof(*entry)) || overlap(session_allocation,session_bytes,entry,sizeof(*entry)) ||
       overlap(allocation,bytes,out,sizeof(*out)) || overlap(session_allocation,session_bytes,out,sizeof(*out)))return 0;
    if(ready_wait && (overlap(allocation,bytes,ready_wait,sizeof(*ready_wait)) ||
                      overlap(session_allocation,session_bytes,ready_wait,sizeof(*ready_wait))))return 0;
    return 1;
}
static FxResult worker_start_impl(void *allocation,uint32_t bytes,void *session_allocation,uint32_t session_bytes,
                                  const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,uint32_t capabilities,
                                  FxServiceBackend backend,FxWorkerWait *ready_wait,
                                  const uint8_t *pkg_data,uint32_t pkg_bytes,void *stack,int sync_stop,FxPortModuleWorker **out) {
    if(!worker_entry_valid(entry,capabilities) ||
       !worker_args_valid(allocation,bytes,session_allocation,session_bytes,entry,owner,generation,backend,ready_wait,out))
        return FX_ARGUMENT;
    if(pkg_data && (pkg_bytes!=entry->bytes ||
                    overlap(allocation,bytes,pkg_data,pkg_bytes) ||
                    overlap(session_allocation,session_bytes,pkg_data,pkg_bytes)))
        return FX_ARGUMENT;
    uint32_t n=0;while(n<sizeof(entry->file) && entry->file[n])++n;
    if(n<5u || n>=sizeof(entry->file) || memcmp(entry->file+n-4u,".wlm",4u))return FX_ARGUMENT;
    FxPortModuleWorker *w=allocation;
    if(w->magic==MAGIC)return FX_BUSY;
    memset(w,0,sizeof(*w));w->magic=MAGIC;w->entry=*entry;w->module_result=INT32_MIN;w->ready_wait=ready_wait;
    w->pkg_data=pkg_data;w->pkg_bytes=pkg_bytes;w->sync_stop=(uint32_t)sync_stop;
    worker_paths(w);
    (void)fx_worker_wait_init(&w->wait,0,entry->period_ms);
    fx_service_init(&w->service,owner,generation,capabilities,backend);
    w->service.wake_context=&w->wait;w->service.wake_callback=fx_worker_wait_signal;
    FxResult r;
    if(stack) {
        if((uintptr_t)stack<(uintptr_t)allocation+sizeof(*w)+4096u ||
           (uintptr_t)stack+entry->stacks.native_bytes>(uintptr_t)allocation+bytes)return FX_ARGUMENT;
        w->split_bytes=session_bytes;w->session_raw=session_allocation;
        r=fx_port_split_init(session_allocation,session_bytes,entry,stack,&w->session,&w->buffers);
    } else r=fx_port_session_init_stacks(session_allocation,session_bytes,entry->bytes,entry->image_bytes,entry->stacks,&w->session,&w->buffers);
    if(r!=FX_OK){fault_worker(w,r);return r;}
    atomic_store_explicit(&w->phase,FX_PORT_WORKER_LOADING,memory_order_release);*out=w;
    r=fx_port_task_start(&w->task,run,w,w->buffers.kernel_stack,w->buffers.stack_bytes);
    if(r!=FX_OK)fault_worker(w,r);
    return r;
}
FxResult fx_port_worker_start_wait(void *allocation,uint32_t bytes,void *session_allocation,uint32_t session_bytes,
                                   const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,uint32_t capabilities,
                                   FxServiceBackend backend,FxWorkerWait *ready_wait,FxPortModuleWorker **out) {
    return worker_start_impl(allocation,bytes,session_allocation,session_bytes,entry,owner,generation,capabilities,backend,ready_wait,0,0u,0,0,out);
}
FxResult fx_port_worker_start_wait_mem(void *allocation,uint32_t bytes,void *session_allocation,uint32_t session_bytes,
                                       const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,uint32_t capabilities,
                                       FxServiceBackend backend,FxWorkerWait *ready_wait,
                                       const uint8_t *pkg_data,uint32_t pkg_bytes,void *stack,int sync_stop,FxPortModuleWorker **out) {
    if(!pkg_data || !pkg_bytes)return FX_ARGUMENT;
    return worker_start_impl(allocation,bytes,session_allocation,session_bytes,entry,owner,generation,capabilities,backend,ready_wait,pkg_data,pkg_bytes,stack,sync_stop,out);
}
FxResult fx_port_worker_start(void *allocation,uint32_t bytes,void *session_allocation,uint32_t session_bytes,
                              const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,uint32_t capabilities,
                              FxServiceBackend backend,FxPortModuleWorker **out) {
    return fx_port_worker_start_wait(allocation,bytes,session_allocation,session_bytes,entry,owner,generation,capabilities,backend,0,out);
}
FxResult fx_port_worker_action(FxPortModuleWorker *w,uint32_t action) {
    if(!w || w->magic!=MAGIC || !action)return FX_ARGUMENT;
    if(atomic_load_explicit(&w->phase,memory_order_acquire)!=FX_PORT_WORKER_ACTIVE ||
       atomic_load_explicit(&w->shutdown,memory_order_acquire))return FX_STATE;
    uint32_t zero=0u;
    if(!atomic_compare_exchange_strong_explicit(&w->action,&zero,action,memory_order_release,memory_order_relaxed))return FX_BUSY;
    fx_worker_wait_signal(&w->wait);return FX_OK;
}
void fx_port_worker_park(FxPortModuleWorker *w,int paused) {
    if(!w || w->magic!=MAGIC || fx_port_worker_phase(w)!=FX_PORT_WORKER_ACTIVE)return;
    uint32_t next=paused?1u:0u;
    if(atomic_load(&w->parked)!=next) {
        atomic_store(&w->parked,next);
        if(!next)fx_worker_wait_signal(&w->wait);
    }
}
void fx_port_worker_unload(FxPortModuleWorker *w) {
    uint32_t idle=0u;
    if(w && w->magic==MAGIC && w->split_bytes && atomic_compare_exchange_strong(&w->shutdown,&idle,2u))
        fx_worker_wait_signal(&w->wait);
}
void fx_port_worker_shutdown(FxPortModuleWorker *w){if(w && w->magic==MAGIC){if(!atomic_exchange_explicit(&w->shutdown,1u,memory_order_acq_rel))fx_worker_wait_signal(&w->wait);}}
int fx_port_worker_quiesced(const FxPortModuleWorker *w) {
    if(!w || w->magic!=MAGIC)return 1;
    uint32_t phase=atomic_load_explicit(&w->phase,memory_order_acquire);
    if(phase==FX_PORT_WORKER_QUIESCED)return 1;
    return phase==FX_PORT_WORKER_FAULT && w->service.stop_state!=FX_SERVICE_STOP_FAULT_PENDING;
}
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w){return w && w->magic==MAGIC?atomic_load_explicit(&w->phase,memory_order_acquire):FX_PORT_WORKER_EMPTY;}
int fx_port_worker_responded(const FxPortModuleWorker *w){return w && w->magic==MAGIC && atomic_load(&w->responded);}
uint32_t fx_port_worker_error(const FxPortModuleWorker *w){return w && w->magic==MAGIC?atomic_load_explicit(&w->error,memory_order_acquire):FX_ARGUMENT;}
const char *fx_port_worker_identity(const FxPortModuleWorker *w){return w && w->magic==MAGIC?w->entry.id:0;}
