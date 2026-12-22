#include "storage_paths.h"
#include "module_worker.h"
#include "module_session.h"
#include "port.h"
#include "sdk.h"
#include "task.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_worker_pace.h"
#include "fenestra_native_scene.h"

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

static _Atomic uint32_t heap_reserved;

/* Fixed menu-action registry. Owner ids are assigned by fx_z63_worker_start,
 * which records owner -> worker here; z63.menu REGISTER then records which
 * catalog feature that owner owns. Both tables are static, so FxZ63PortState
 * keeps its layout. Lookups only read. */
enum { MENU_BINDINGS=32u };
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

#if defined(__aarch64__)
_Static_assert(FX_MODULE_NATIVE_STACK_MIN<=32768u,"worker native stack minimum");
_Static_assert(FX_MODULE_USER_STACK_MIN<=16384u,"worker user stack minimum");
#endif
static FxModuleStacks worker_stacks(const FxDiscoveredModule *entry) {
    if(entry->explicit_stacks)return entry->stacks;
    /* Measured max across all 22 loaded plugins: native 7,276 B, user 2,680 B.
     * Keep native at the 32 KiB SDK floor and trim user to 8 KiB (3x headroom,
     * 2x FX_MODULE_USER_STACK_MIN) to save 184 KiB across 23 plugins without
     * lowering FX_Z63_PLUGIN_HEAP_BUDGET. */
    return (FxModuleStacks){32768u,8192u};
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

static FxResult owner_fault(FxZ63ModuleWorker *w) {
    if(atomic_load_explicit(&w->platform.phase,memory_order_acquire)!=FX_OWNER_FAULT)
        return FX_OK;
    uint32_t error=atomic_load_explicit(&w->platform.first_error,memory_order_acquire);
    return error?(FxResult)error:FX_INTEGRITY;
}

/* Normal stop loop: deliver FX_EVENT_STOP, allow a short bounded cooperative
 * grace window, then stop services. Local variables keep FxZ63ModuleWorker
 * (and therefore heap_reserved) unchanged from r7b. */
#define FX_Z63_STOP_NOTIFIED 16u
#define FX_Z63_STOP_GRACE_MS 200u
static FxResult graceful_stop(FxZ63ModuleWorker *w) {
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    uint64_t now=fx_card_boot_clock_ms(0);
    if(now==UINT64_MAX || now>UINT64_MAX-FX_Z63_STOP_GRACE_MS)return FX_CAPABILITY;
    uint64_t deadline=now+FX_Z63_STOP_GRACE_MS;
    (void)fx_service_event(&w->service,FX_EVENT_STOP,0u);
    if(!fx_z63_session_pending(w->session) && exchange)
        memset(&exchange->reply,0,sizeof(FxServiceReply));
    uint32_t steps=0u;
    int notified=0;
    FxResult r=FX_OK;
    while(steps<FX_Z63_STOP_NOTIFIED) {
        now=fx_card_boot_clock_ms(0);
        if(now==UINT64_MAX)return FX_CAPABILITY;
        if(now>=deadline)break;
        r=owner_fault(w);if(r!=FX_OK)return r;
        fx_native_scene_poll(&w->platform);
        int pending=fx_z63_session_pending(w->session);
        if(!pending) {
            ++steps;
            memset(api,0,sizeof(*api));
            api->base.abi=FX_ABI;api->base.bytes=sizeof(*api);
            api->service_abi=FX_SERVICE_ABI;api->owner=w->service.owner;
            api->generation=w->service.generation;api->capabilities=w->service.capabilities;
            api->time_ms=now;api->exchange=exchange;api->event=FX_EVENT_STOP;
        }
        uint32_t prev=w->service.last_sequence;
        int stop_result=0;
        r=fx_z63_session_invoke_grace(w->session,deadline,&stop_result);
        if(r==FX_OK) {
            if(stop_result)return FX_INTEGRITY;
            FxServiceRequest q;
            FxServiceReply a;
            fx_ram_copy(&q,&exchange->request,sizeof(q));
            if(q.sequence && q.sequence!=prev) {
                w->service.time_ms=now;
                (void)fx_service_dispatch(&w->service,&q,&a);
                fx_ram_copy(&exchange->reply,&a,sizeof(a));
                if((a.result==FX_OK && q.operation==FX_S_LIFECYCLE && q.arg[0]==FX_LIFE_FINISH) ||
                   (q.operation==FX_S_EVENT && a.result==FX_EMPTY && w->service.events_count==0u))
                    notified=1;
                if(w->service.fault)return FX_INTEGRITY;
            }
        } else if(r==FX_TIMEOUT) {
            /* Grace deadline expired (or was reached): clean stop, no panic. */
            notified=1;
        } else if(r!=FX_INTERRUPTED) {
            return r;
        }
        if(notified)break;
        if((r=fx_card_boot_wait_ms(0,1u))!=FX_OK)return r;
    }
    return FX_OK;
}

/* Most modules poll for a setting change every period, which costs an EL0 round
 * trip each. Once a module has settled, idle polling backs off so that a full
 * card of plugins does not compete with the stock UI. Successful work is still
 * continued at once; only the wait after an idle reply grows. */
#define FX_Z63_SETTLE_MS 3000u
#define FX_Z63_IDLE_POLL_MS 100u
static uint32_t idle_wait_ms(const FxZ63ModuleWorker *w,uint64_t active_at,uint64_t now) {
    if(w->entry.period_ms>=FX_Z63_IDLE_POLL_MS || now<active_at || now-active_at<FX_Z63_SETTLE_MS)
        return w->entry.period_ms;
    return FX_Z63_IDLE_POLL_MS;
}

static void park_on_target(FxZ63ModuleWorker *w) {
#if defined(__aarch64__) || defined(FX_Z63_TEST_PARK)
    for(;;) {
        fx_service_fault_poll(&w->service);
        fx_native_scene_poll(&w->platform);
        uint32_t wait=w->service.stop_state==FX_SERVICE_STOP_FAULT_PENDING?100u:
            fx_native_scene_needs_poll(&w->platform)?1u:100u;
        (void)fx_card_boot_wait_ms(0,wait);
    }
#endif
}

/* Match the C2.01 catalog and module_stage paths() limit, including NUL. */
enum { NAME_BYTES=32u };
_Static_assert(FX_Z63_NAME_OFFSET+NAME_BYTES<=64u && FX_Z63_FALLBACK_NAME_OFFSET+NAME_BYTES<=64u,
               "native plugin paths fit");
static void run(void *context) {
    FxZ63ModuleWorker *w=context;
    if(!running(w)){finish(w,FX_OK); park_on_target(w); return;}
    char native[64]=FX_Z63_PLUGIN_PREFIX,fallback[64]=FX_Z63_PLUGIN_FALLBACK_PREFIX,logical[9u+NAME_BYTES]="FENESTRA/";
    extern int fx_z63_catalog_uses_fallback(void) __attribute__((weak));
    int use_fb = fx_z63_catalog_uses_fallback ? fx_z63_catalog_uses_fallback() : 0;
    memcpy(logical+9u,w->entry.file,NAME_BYTES);
    memcpy(native+FX_Z63_NAME_OFFSET,w->entry.file,NAME_BYTES);
    memcpy(fallback+FX_Z63_FALLBACK_NAME_OFFSET,w->entry.file,NAME_BYTES);
    if(use_fb)memcpy(native,fallback,sizeof(fallback));
    uint64_t load_began=fx_card_boot_clock_ms(0);
    /* Preflighted entries carry no boot-time pin; the session verifies the
     * embedded body SHA-256 on the single pass that reads the package. */
    const uint8_t *pin=w->entry.preflight_only?NULL:w->entry.digest;
    FxResult r=fx_z63_session_load(w->session,native,logical,w->entry.bytes,pin,w->service.capabilities);
    /* The load itself is the only open. A package that cannot be read from the
     * main directory is looked up once in the fallback directory. */
    if(r==FX_IO && !use_fb && running(w) && fx_z63_session_retry_load(w->session)==FX_OK) {
        memcpy(native,fallback,sizeof(fallback));
        load_began=fx_card_boot_clock_ms(0);
        r=fx_z63_session_load(w->session,native,logical,w->entry.bytes,pin,w->service.capabilities);
    }
    /* Single automatic retry on transient FX_TIMEOUT before any module code
     * runs, reusing the worker's own session buffer (zero extra heap). */
    if(r==FX_TIMEOUT && running(w) && fx_z63_session_retry_load(w->session)==FX_OK) {
        load_began=fx_card_boot_clock_ms(0);
        r=fx_z63_session_load(w->session,native,logical,w->entry.bytes,pin,w->service.capabilities);
    }
    if(r==FX_OK) {
        const uint8_t *digest=fx_z63_session_package_digest(w->session);
        if(digest)memcpy(w->entry.digest,digest,sizeof(w->entry.digest));
        atomic_store_explicit(&w->load_ms,(uint32_t)(fx_card_boot_clock_ms(0)-load_began),memory_order_release);
    }
    if(r==FX_OK)r=fx_platform_bind_module(&w->platform,w->buffers.module,w->buffers.image,w->buffers.image_bytes);
    if(r==FX_OK)r=fx_service_event(&w->service,FX_EVENT_INIT,0u);
    if(r!=FX_OK){finish(w,r); park_on_target(w); return;}
    atomic_store_explicit(&w->phase,FX_Z63_WORKER_ACTIVE,memory_order_release);
    FxWorkerPace pace={0};
    const uint64_t active_at=fx_card_boot_clock_ms(0);
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    while(running(w)) {
        /* Deferred ProRes restores are handed off here when no service request
         * arrives after a lock timeout or a stop drain. */
        if (fx_z63_prores_service) fx_z63_prores_service(fx_z63_port_state());
        fx_service_fault_poll(&w->service);
        fx_native_scene_poll(&w->platform);
        r=owner_fault(w);if(r!=FX_OK)break;
        if(atomic_load_explicit(&w->phase,memory_order_acquire)==FX_Z63_WORKER_FINISHED) {
            uint32_t pause=fx_native_scene_needs_poll(&w->platform)?1u:w->entry.period_ms;
            if((r=fx_card_boot_wait_ms(0,pause))!=FX_OK)break;
            continue;
        }
        if(!atomic_load_explicit(&w->runtime_enabled,memory_order_acquire)) {
            uint32_t pause=fx_native_scene_needs_poll(&w->platform)?1u:w->entry.period_ms;
            if((r=fx_card_boot_wait_ms(0,pause))!=FX_OK)break;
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
        r=owner_fault(w);if(r!=FX_OK)break;
        if(a.result==FX_OK && prev!=w->service.last_sequence) {
            if(q.operation==FX_S_UI && q.arg[0]==FX_UI_PUT)atomic_fetch_add_explicit(&w->ui_puts,1u,memory_order_release);
            if(q.operation==FX_S_LIFECYCLE && q.arg[0]==FX_LIFE_FINISH)
                atomic_store_explicit(&w->phase,FX_Z63_WORKER_FINISHED,memory_order_release);
        }
        uint32_t pacing=fx_worker_pace_reply(&pace,prev,q.sequence,&a);
        if(pacing!=FX_WORKER_CONTINUE) {
            uint32_t pause=pacing==FX_WORKER_YIELD?1u:idle_wait_ms(w,active_at,now);
            if(fx_native_scene_needs_poll(&w->platform))pause=1u;
            if((r=fx_card_boot_wait_ms(0,pause))!=FX_OK)break;
        }
    }
    if(r==FX_OK && !running(w) &&
       atomic_load_explicit(&w->phase,memory_order_acquire)==FX_Z63_WORKER_ACTIVE &&
       w->session && w->service.active && !w->service.fault)
        r=graceful_stop(w);
    finish(w,r);
    park_on_target(w);
}

FxResult fx_z63_worker_start(const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,FxZ63ModuleWorker **out,
                             FxZ63PluginFail *fail) {
    FxZ63PluginFail local={0};
    if(!fail)fail=&local;
    *fail=(FxZ63PluginFail){.kind=FX_Z63_PLUGIN_FAIL_OTHER};
    if(!out || *out || !entry || !owner || owner>FX_MODULE_OWNER_LIMIT || !generation ||
       !entry->enabled || entry->entry_abi!=FX_MODULE_ENTRY_SERVICES || (entry->required&~FX_Z63_SDK_CAPS) ||
       !fx_service_name(entry->file,sizeof(entry->file),1) || entry->file[NAME_BYTES-1u] ||
       !entry->budget_ms || entry->budget_ms>100u ||
       entry->period_ms<10u || entry->period_ms>1000u)return FX_ARGUMENT;
    if(!fx_z63_port_can_start_workers())return FX_CAPABILITY;
    FxModuleStacks stacks=worker_stacks(entry);
    FxExecLayout layout;
    FxResult r=fx_z63_session_layout_stacks(entry->bytes,entry->image_bytes,stacks,&layout);
    if(r!=FX_OK)return r;
    const uint32_t scope_bytes=layout.bytes+4096u, worker_bytes=(uint32_t)sizeof(FxZ63ModuleWorker);
    /* Refuse before asking the stock allocator, so the heap is never drained
     * to the point where a stock task gets NULL. */
    uint32_t reserved=atomic_load_explicit(&heap_reserved,memory_order_acquire);
    if(reserved>FX_Z63_PLUGIN_HEAP_BUDGET || scope_bytes>FX_Z63_PLUGIN_HEAP_BUDGET-reserved ||
       worker_bytes>FX_Z63_PLUGIN_HEAP_BUDGET-reserved-scope_bytes) {
        fail->kind=FX_Z63_PLUGIN_FAIL_BUDGET;fail->requested=scope_bytes+worker_bytes;
        return FX_BUDGET;
    }
    /* Claim first: workers start in parallel with nothing else allocating on
     * this path, and a failed start below returns its claim. */
    atomic_store_explicit(&heap_reserved,reserved+scope_bytes+worker_bytes,memory_order_release);
    void *scope=fx_card_boot_allocate(0,scope_bytes);
    if(!scope) {
        fail->kind=FX_Z63_PLUGIN_FAIL_SCOPE_MEMORY;fail->requested=scope_bytes;
        r=FX_BUDGET;
    }
    FxZ63ModuleWorker *w=r==FX_OK?fx_card_boot_allocate(0,worker_bytes):0;
    if(r==FX_OK && !w) {
        fail->kind=FX_Z63_PLUGIN_FAIL_WORKER_MEMORY;fail->requested=worker_bytes;
        r=FX_BUDGET;
    }
    if(r==FX_OK) {
        memset(w,0,sizeof(*w));
        memset(scope,0,layout.bytes+4096u);
        w->entry=*entry;
        atomic_store_explicit(&w->runtime_enabled,1u,memory_order_release);
        uint32_t caps=(entry->required|entry->optional)&FX_Z63_SDK_CAPS;
        r=fx_platform_init(&w->platform,fx_z63_sdk_platform(),owner,generation,caps);
        if(r==FX_OK)r=fx_z63_session_init_stacks(scope,layout.bytes+4096u,entry->bytes,entry->image_bytes,
            stacks,&w->session,&w->buffers);
        if(r==FX_OK) {
            fx_service_init(&w->service,owner,generation,caps,(FxServiceBackend){&w->platform,dispatch,stop});
            owner_register(w);
            if(fx_z63_port_can_start_workers()) {
                /* 35 = strictly below the 39 stock priority-34 tasks (which
                 * include CARDSRV, CARDDTC, TEMPSRV, POSTSERV, TFTBACK and
                 * HDMIOBS) and below UI/FILESRV (28) and USB/STOMAIN (32), so
                 * 23 concurrent workers cannot FIFO-stall card swaps or card
                 * writes. Still strictly ahead of prio 36..40 (BTS/GENNORBK/
                 * WTDG/DBG), avoiding the ~1.7 s/call starvation of prio 100. */
                r=fx_z63_task_create(&w->task,run,w,w->buffers.kernel_stack,
                                     w->buffers.stack_bytes,35u,1u,UINT32_MAX);
                if(r==FX_OK) {
                    *out=w;
                    /* The worker owns both blocks from here; its claim stays
                     * until reboot along with the memory. */
                    if(!fx_z63_port_can_start_workers()) {
                        fx_z63_worker_request_stop(w);
                        atomic_store_explicit(&w->phase,FX_Z63_WORKER_STOPPED,memory_order_release);
                        return FX_INTERRUPTED;
                    }
                    if(fx_z63_task_resume(&w->task)==FX_OK)return FX_OK;
                    fail->kind=FX_Z63_PLUGIN_FAIL_TASK_RESUME;fail->native=w->task.native_error;
                    atomic_store_explicit(&w->resume_uncertain,1u,memory_order_release);
                    fx_z63_worker_request_stop(w);
                    return FX_IO;
                }
                fail->kind=FX_Z63_PLUGIN_FAIL_TASK_CREATE;fail->native=w->task.native_error;
                r=FX_IO;
            } else r=FX_INTERRUPTED;
        }
    }
    if(w)fx_card_boot_release(0,w);
    if(scope)fx_card_boot_release(0,scope);
    /* Nothing was created: give the claim back. *out set above keeps its claim. */
    if(!*out)atomic_fetch_sub_explicit(&heap_reserved,scope_bytes+worker_bytes,memory_order_release);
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

FxResult fx_z63_worker_result(const FxZ63ModuleWorker *w) {
    /* Valid once finish() published FAULT/STOPPED. */
    return w?w->result:FX_STATE;
}

const char *fx_z63_worker_name(const FxZ63ModuleWorker *w) {
    return w?w->entry.file:"";
}

uint32_t fx_z63_worker_ui_receipts(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->ui_puts,memory_order_acquire):0u;
}

uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->load_ms,memory_order_acquire):0u;
}

void fx_z63_worker_stack_water(const FxZ63ModuleWorker *w,uint32_t *native_used,uint32_t *user_used) {
    if(native_used)*native_used=0u;
    if(user_used)*user_used=0u;
    if(w)fx_z63_session_stack_water(w->session,native_used,user_used);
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

uint32_t fx_z63_worker_heap_reserved(void) {
    return atomic_load_explicit(&heap_reserved,memory_order_acquire);
}
