#include "storage_paths.h"
#include "fenestra_weak.h"
#include "module_worker.h"
#include "module_session.h"
#include "port.h"
#include "sdk.h"
#include "task.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_worker_pace.h"
#ifdef FX_HOT_RESUME
#include "hot_resume.h"
#endif
#include "fenestra_native_scene.h"

#if !defined(__aarch64__)
FX_WEAK_DEF(const uint8_t *, fx_z63_session_package_digest, (const FxZ63ModuleSession *session))
{
    (void)session;
    return 0;
}
FX_WEAK_DEF(FxResult, fx_z63_session_load_memory, (
    FxZ63ModuleSession *session, const uint8_t *package_data,
    uint32_t bytes, const uint8_t expected_sha256[32], uint64_t caps))
{
    (void)session; (void)package_data; (void)bytes; (void)expected_sha256; (void)caps;
    return FX_STATE;
}
FX_WEAK_DEF(void, fx_z63_boot_pkg_retain, (FxZ63BootPkgHolder *holder)) { (void)holder; }
FX_WEAK_DEF(void, fx_z63_boot_pkg_release, (FxZ63BootPkgHolder *holder)) { (void)holder; }
#if FX_Z63_DEV_DIAG
FX_WEAK_DEF(void, fx_z63_wt_note_create, (uint32_t t_ms)) { (void)t_ms; }
FX_WEAK_DEF(void, fx_z63_wt_note_run, (uint32_t t_create_ms, uint32_t t_run_ms)) { (void)t_create_ms; (void)t_run_ms; }
FX_WEAK_DEF(void, fx_z63_wt_note_load_done, (uint32_t t_ms)) { (void)t_ms; }
FX_WEAK_DEF(void, fx_z63_wt_note_enter, (uint32_t t_load_done_ms, uint32_t t_enter_ms)) { (void)t_load_done_ms; (void)t_enter_ms; }
#endif
#endif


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

/* Per-owner temporary boot-package slice and timing metadata live outside
 * FxZ63ModuleWorker so plugin heap_reserved stays identical to r7b (0 B growth). */
typedef struct {
    FxZ63BootPkgHolder *holder;
    const uint8_t *data;
    uint32_t bytes;
    _Atomic uint32_t released;
    uint32_t t_create_ms;
    _Atomic uint32_t stage_ms;
    uint8_t active;
} FxZ63WorkerAux;

enum { FX_Z63_WORKER_AUX_LIMIT = 64u };
static FxZ63WorkerAux s_worker_aux[FX_Z63_WORKER_AUX_LIMIT];

static FxZ63WorkerAux *worker_aux(const FxZ63ModuleWorker *w) {
    if (!w || !w->service.owner || w->service.owner > FX_Z63_WORKER_AUX_LIMIT) return 0;
    return &s_worker_aux[w->service.owner - 1u];
}

static void release_pkg(FxZ63ModuleWorker *w) {
    FxZ63WorkerAux *aux = worker_aux(w);
    if (!aux || !aux->holder) return;
    if (!atomic_exchange_explicit(&aux->released, 1u, memory_order_acq_rel)) {
        FxZ63BootPkgHolder *h = aux->holder;
        aux->holder = 0;
        aux->data = 0;
        aux->bytes = 0u;
        aux->active = 0u;
        fx_z63_boot_pkg_release(h);
    }
}

#ifdef FX_HOT_RESUME
/* Parked plugin threads and their scopes, reused by the next session. The RTOS
 * has no safe way to delete a parked task or take its stack back.
 *
 * A thread normally idles on the native stack inside its plugin's scope. Only
 * when the plugin is unloaded does it move to a small stack of its own (the
 * carrier), so that the scope can go back to the heap: PARKED -> MOVE -> EMPTY.
 * An EMPTY slot (thread and worker record, no scope) takes any later plugin. */
enum { HOT_FREE, HOT_CREATED, HOT_RUNNING, HOT_PARKED, HOT_GO, HOT_LOST, HOT_MOVE, HOT_EMPTY,
       HOT_WORKERS = 64u, HOT_CARRIER_BYTES = 8192u };
typedef struct {
    FxZ63ModuleWorker *worker;
    uint8_t *scope;
    void *stack;
    uint32_t scope_bytes, package_bytes, image_bytes, stack_bytes;
    FxModuleStacks stacks;
    FxZ63TaskScope task;
    _Atomic uint32_t state;
    uint8_t *carrier; /* set for good once the thread has moved off its scope */
} HotWorker;
static FX_HOT_KEEP HotWorker hot_workers[HOT_WORKERS];
static FX_HOT_KEEP _Atomic uint32_t heap_reserved;
/* Cleared with the image: a slot serves one plugin per session. */
static uint8_t hot_used[HOT_WORKERS];

int fx_z63_worker_threads_parked(void) {
    for(uint32_t i=0u;i<HOT_WORKERS;++i) {
        const uint32_t state=atomic_load_explicit(&hot_workers[i].state,memory_order_acquire);
        if(state!=HOT_FREE && state!=HOT_PARKED && state!=HOT_CREATED && state!=HOT_EMPTY)return 0;
    }
    return 1;
}

static HotWorker *hot_find(const FxDiscoveredModule *entry,FxModuleStacks stacks,uint32_t scope_bytes) {
    for(uint32_t i=0u;i<HOT_WORKERS;++i) {
        HotWorker *slot=&hot_workers[i];
        const uint32_t state=atomic_load_explicit(&slot->state,memory_order_acquire);
        if((state==HOT_PARKED || state==HOT_CREATED) && slot->scope_bytes==scope_bytes &&
           slot->package_bytes==entry->bytes && slot->image_bytes==entry->image_bytes &&
           slot->stacks.native_bytes==stacks.native_bytes && slot->stacks.user_bytes==stacks.user_bytes &&
           !hot_used[i])return slot;
    }
    return 0;
}

/* EMPTY slots only: the thread no longer stands on the scope. */
static void hot_drop_scope(HotWorker *slot) {
    if(!slot->scope)return;
    fx_card_boot_release(0,slot->scope);
    atomic_fetch_sub_explicit(&heap_reserved,slot->scope_bytes,memory_order_release);
    slot->scope=0;
    slot->scope_bytes=0u;
}

static HotWorker *hot_of(const FxZ63ModuleWorker *w) {
    for(uint32_t i=0u;w && i<HOT_WORKERS;++i)
        if(hot_workers[i].worker==w)return &hot_workers[i];
    return 0;
}

static HotWorker *hot_free(void) {
    /* A thread that lost its plugin first: threads are never given back. */
    for(uint32_t i=0u;i<HOT_WORKERS;++i)
        if(atomic_load_explicit(&hot_workers[i].state,memory_order_acquire)==HOT_EMPTY)return &hot_workers[i];
    for(uint32_t i=0u;i<HOT_WORKERS;++i)
        if(atomic_load_explicit(&hot_workers[i].state,memory_order_acquire)==HOT_FREE)return &hot_workers[i];
    return 0;
}
#else
static _Atomic uint32_t heap_reserved;
#endif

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

/* An unloaded plugin's owner number and menu action route go to its successor. */
static void owner_unregister(const FxZ63ModuleWorker *w) {
    for(uint32_t i=0u;i<MENU_BINDINGS;++i) {
        uintptr_t mine=(uintptr_t)w;
        (void)atomic_compare_exchange_strong_explicit(&menu_bindings[i].worker,&mine,0u,
            memory_order_acq_rel,memory_order_relaxed);
        if(atomic_load_explicit(&owner_slots[i].worker,memory_order_acquire)!=(uintptr_t)w)continue;
        atomic_store_explicit(&owner_slots[i].worker,0u,memory_order_release);
        atomic_store_explicit(&owner_slots[i].owner,0u,memory_order_release);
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
    release_pkg(w);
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
/* Time to stop. Every request that is served starts it again, up to the total: a
 * module that closes and names a file waits for the card at each step. */
#define FX_Z63_STOP_GRACE_MS 200u
#define FX_Z63_STOP_TOTAL_MS 500u
static FxResult graceful_stop(FxZ63ModuleWorker *w) {
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    uint64_t now=fx_card_boot_clock_ms(0);
    if(now==UINT64_MAX || now>UINT64_MAX-2u*FX_Z63_STOP_TOTAL_MS)return FX_CAPABILITY;
    uint64_t deadline=now+FX_Z63_STOP_GRACE_MS;
    const uint64_t last=now+FX_Z63_STOP_TOTAL_MS;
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
                if(a.result==FX_OK && (now=fx_card_boot_clock_ms(0))<last) {
                    deadline=now+FX_Z63_STOP_GRACE_MS;
                    if(deadline>last)deadline=last;
                }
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
#define FX_Z63_COMPUTE_SLICE_MS 10u
FX_WEAK_DECL(int, fx_z63_debug_busy_poll, (void));
static int is_debug_bridge_worker(const FxZ63ModuleWorker *w) {
    if (!w) return 0;
    const char *id = w->entry.id;
    const char *file = w->entry.file;
    if (id[0] == 'd' && !memcmp(id, "debug_bridge", 12u)) return 1;
    if (file[0] == 'd' && (!memcmp(file, "dbgbrdg", 7u) || !memcmp(file, "debugbri", 8u) ||
                           !memcmp(file, "debug_bridge", 12u)))
        return 1;
    return 0;
}
static uint32_t idle_wait_ms(const FxZ63ModuleWorker *w,uint64_t active_at,uint64_t now) {
    if(is_debug_bridge_worker(w) && FX_WEAK_HOOK_PRESENT(fx_z63_debug_busy_poll) && fx_z63_debug_busy_poll())
        return 2u;
    if(w->entry.period_ms>=FX_Z63_IDLE_POLL_MS || now<active_at || now-active_at<FX_Z63_SETTLE_MS)
        return w->entry.period_ms;
    return FX_Z63_IDLE_POLL_MS;
}

/* Leave only when nothing of this plugin is pending any more: a deferred fault
 * notice or an open drawing scene still needs this thread. */
static void park_on_target(FxZ63ModuleWorker *w) {
#if defined(FX_HOT_RESUME) || defined(__aarch64__) || defined(FX_Z63_TEST_PARK)
    for(;;) {
        fx_service_fault_poll(&w->service);
        fx_native_scene_poll(&w->platform);
        const int pending=w->service.stop_state==FX_SERVICE_STOP_FAULT_PENDING;
        const int scene=fx_native_scene_needs_poll(&w->platform)!=0;
#ifdef FX_HOT_RESUME
        if(!pending && !scene)return; /* worker_entry parks */
#endif
        (void)fx_card_boot_wait_ms(0,!pending && scene?1u:100u);
    }
#endif
}

/* Match the C2.01 catalog and module_stage paths() limit, including NUL. */
enum { NAME_BYTES=32u };
_Static_assert(FX_Z63_NAME_OFFSET+NAME_BYTES<=64u && FX_Z63_FALLBACK_NAME_OFFSET+NAME_BYTES<=64u,
               "native plugin paths fit");
static void run(void *context) {
    FxZ63ModuleWorker *w=context;
    FxZ63WorkerAux *aux=worker_aux(w);
    const uint32_t t_run=(uint32_t)fx_card_boot_clock_ms(0);
    const uint32_t t_create=aux?aux->t_create_ms:0u;
#if FX_Z63_DEV_DIAG
    uint32_t t_load_done=0u;
    fx_z63_wt_note_run(t_create,t_run);
#endif
    if(!running(w)){finish(w,FX_OK); park_on_target(w); return;}
    uint64_t load_began=fx_card_boot_clock_ms(0);
    FxResult r;
    if(aux && aux->active && aux->data) {
        r=fx_z63_session_load_memory(w->session,aux->data,aux->bytes,
                                     w->entry.digest,w->service.capabilities);
        release_pkg(w);
    } else {
        /* The load itself is the only open. While the plugin folder is not known
         * yet, a package that cannot be read from the main directory is looked
         * up once in the fallback directory. */
        char native[64]=FX_Z63_PLUGIN_PREFIX,fallback[64]=FX_Z63_PLUGIN_FALLBACK_PREFIX,logical[9u+NAME_BYTES]="FENESTRA/";
        FX_WEAK_DECL(int, fx_z63_catalog_uses_fallback, (void));
        FX_WEAK_DECL(int, fx_z63_catalog_known, (void));
        const int dir_known = FX_WEAK_HOOK_PRESENT(fx_z63_catalog_known) ? fx_z63_catalog_known() : 0;
        const int use_fb = FX_WEAK_HOOK_PRESENT(fx_z63_catalog_uses_fallback) ? fx_z63_catalog_uses_fallback() : 0;
        memcpy(logical+9u,w->entry.file,NAME_BYTES);
        memcpy(native+FX_Z63_NAME_OFFSET,w->entry.file,NAME_BYTES);
        memcpy(fallback+FX_Z63_FALLBACK_NAME_OFFSET,w->entry.file,NAME_BYTES);
        if(use_fb)memcpy(native,fallback,sizeof(fallback));
        load_began=fx_card_boot_clock_ms(0);
        /* Preflighted entries carry no boot-time pin; the session verifies the
         * embedded body SHA-256 on the single pass that reads the package. */
        const uint8_t *pin=w->entry.preflight_only?NULL:w->entry.digest;
        r=fx_z63_session_load(w->session,native,logical,w->entry.bytes,pin,w->service.capabilities);
        if(r==FX_IO && !use_fb && !dir_known && running(w) && fx_z63_session_retry_load(w->session)==FX_OK) {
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
    }
    if(r==FX_OK) {
        const uint8_t *digest=fx_z63_session_package_digest(w->session);
        if(digest)memcpy(w->entry.digest,digest,sizeof(w->entry.digest));
        const uint64_t done_now=fx_card_boot_clock_ms(0);
        atomic_store_explicit(&w->load_ms,(uint32_t)(done_now-load_began),memory_order_release);
#if FX_Z63_DEV_DIAG
        t_load_done=(uint32_t)done_now;
        fx_z63_wt_note_load_done(t_load_done);
#endif
    }
    if(r==FX_OK)r=fx_platform_bind_module(&w->platform,w->buffers.module,w->buffers.image,w->buffers.image_bytes);
    if(r==FX_OK)r=fx_service_event(&w->service,FX_EVENT_INIT,0u);
    if(r!=FX_OK){finish(w,r); park_on_target(w); return;}
    atomic_store_explicit(&w->phase,FX_Z63_WORKER_ACTIVE,memory_order_release);
    FxWorkerPace pace={0};
    const uint64_t active_at=fx_card_boot_clock_ms(0);
    uint64_t slept_at=active_at;
    FxServiceModule *api=w->buffers.api;
    FxServiceExchange *exchange=w->buffers.exchange;
    while(running(w)) {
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
            /* Any interrupt ends the EL0 slice, the system tick too. Stock tasks
             * of a higher priority have run by now; sleeping every time would
             * cost a computing module half of its time. The sleep is for the
             * few stock tasks below this priority. */
            const uint64_t after=fx_card_boot_clock_ms(0);
            if(after<slept_at || after-slept_at>=FX_Z63_COMPUTE_SLICE_MS) {
                if((r=fx_card_boot_wait_ms(0,1u))!=FX_OK)break;
                slept_at=fx_card_boot_clock_ms(0);
            }
            continue;
        }
        if(r!=FX_OK)break;
        if(module_result || w->service.fault){r=FX_INTEGRITY;break;}
        if(!running(w))break;
        if(!atomic_exchange_explicit(&w->entered,1u,memory_order_acq_rel)) {
            const uint32_t enter_now=(uint32_t)fx_card_boot_clock_ms(0);
            const uint32_t base=t_run?t_run:t_create;
            if(aux)atomic_store_explicit(&aux->stage_ms,enter_now>=base?enter_now-base:0u,memory_order_release);
#if FX_Z63_DEV_DIAG
            fx_z63_wt_note_enter(t_load_done,enter_now);
#endif
        }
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

#ifdef FX_HOT_RESUME
static void worker_loop(HotWorker *slot,int moved);

#if defined(__aarch64__)
/* x0 = argument, x1 = stack top, x2 = function. The caller's frame stays on its
 * own stack; when this returns nothing is left on the other one. */
__attribute__((naked)) static void call_on_stack(void *argument,void *top,void (*fn)(void *)) {
    __asm__ volatile(
        "stp x29, x30, [sp, #-32]!\n"
        "str x19, [sp, #16]\n"
        "mov x29, sp\n"
        "mov x19, sp\n"
        "mov sp, x1\n"
        "blr x2\n"
        "mov sp, x19\n"
        "ldr x19, [sp, #16]\n"
        "ldp x29, x30, [sp], #32\n"
        "ret");
}
#else
static void call_on_stack(void *argument,void *top,void (*fn)(void *)) { (void)top; fn(argument); }
#endif

static void carrier_entry(void *context) {
    HotWorker *slot=context;
    atomic_store_explicit(&slot->state,HOT_EMPTY,memory_order_release);
    worker_loop(slot,1);
}

/* moved: this thread idles on its carrier instead of the plugin's scope. */
static void worker_loop(HotWorker *slot,int moved) {
    for(;;) {
        uint32_t go=HOT_GO;
        if(atomic_compare_exchange_strong_explicit(&slot->state,&go,HOT_RUNNING,
               memory_order_acq_rel,memory_order_relaxed)) {
            if(moved)call_on_stack(slot->worker,(uint8_t *)slot->stack+slot->stack_bytes,run);
            else run(slot->worker);
            atomic_store_explicit(&slot->state,HOT_PARKED,memory_order_release);
        } else if(atomic_load_explicit(&slot->state,memory_order_acquire)==HOT_MOVE) {
            if(moved)atomic_store_explicit(&slot->state,HOT_EMPTY,memory_order_release);
            else call_on_stack(slot,slot->carrier+HOT_CARRIER_BYTES,carrier_entry); /* no return */
        }
        (void)fx_card_boot_wait_ms(0,100u);
    }
}

static void worker_entry(void *context) { worker_loop(context,0); }

/* Every hook and device lease given back, or answered by its provider when the
 * plugin faulted. Anything else keeps the plugin's memory until a restart. */
static int leases_released(FxZ63ModuleWorker *w) {
    FxBindingStore *store=&w->platform.bindings;
    if(fx_z63_worker_phase(w)==FX_Z63_WORKER_STOPPED)return !store->active;
    if(atomic_load_explicit(&w->platform.phase,memory_order_acquire)!=FX_OWNER_FAULT)return 0;
    for(uint32_t i=0u;i<store->lease_capacity;++i) {
        FxBindingLease *l=fx_binding_store_lease_at(store,i);
        if(!l || !l->token)continue;
        const FxNamedBinding *b=fx_platform_binding(&w->platform,l->index);
        if(!b || ((b->kind==FX_BIND_HOOK || b->kind==FX_BIND_DEVICE) && l->panic_status!=(uint32_t)FX_OK+1u))
            return 0;
        if(fx_binding_store_release(store,l)!=FX_OK)return 0;
    }
    return 1;
}

FxResult fx_z63_worker_unload_prepare(FxZ63ModuleWorker *w) {
    HotWorker *slot=hot_of(w);
    const uint32_t state=slot?atomic_load_explicit(&slot->state,memory_order_acquire):HOT_LOST;
    if(state==HOT_LOST || state==HOT_CREATED)return FX_STATE; /* its thread never ran */
    if(slot->carrier)return FX_OK;
    uint8_t *carrier=fx_card_boot_allocate(0,HOT_CARRIER_BYTES+16u);
    if(!carrier)return FX_BUDGET;
    fx_hot_heap_forget(carrier); /* the thread keeps it for good */
    slot->carrier=(uint8_t *)(((uintptr_t)carrier+15u)&~(uintptr_t)15u);
    atomic_fetch_add_explicit(&heap_reserved,HOT_CARRIER_BYTES+16u,memory_order_release);
    return FX_OK;
}

FxResult fx_z63_worker_unload(FxZ63ModuleWorker *w) {
    HotWorker *slot=hot_of(w);
    if(!slot)return FX_ARGUMENT;
    const uint32_t phase=fx_z63_worker_phase(w);
    if(phase!=FX_Z63_WORKER_STOPPED && phase!=FX_Z63_WORKER_FAULT)return FX_BUSY;
    const uint32_t state=atomic_load_explicit(&slot->state,memory_order_acquire);
    if(state==HOT_RUNNING || state==HOT_GO || state==HOT_MOVE)return FX_BUSY;
    if(state==HOT_PARKED) {
        if(!leases_released(w))return FX_STATE;
        const FxResult ready=fx_z63_worker_unload_prepare(w);
        if(ready!=FX_OK)return ready;
        atomic_store_explicit(&slot->state,HOT_MOVE,memory_order_release);
        return FX_BUSY;
    }
    if(state!=HOT_EMPTY)return FX_STATE; /* never started, or lost to the RTOS */
    owner_unregister(w);
    if(w->platform.bindings.bucket_count)(void)fx_binding_store_destroy(&w->platform.bindings);
    hot_drop_scope(slot);
    hot_used[slot-hot_workers]=0u;
    return FX_OK;
}

static FxResult worker_launch(HotWorker *slot,FxZ63ModuleWorker *w) {
    const uint32_t before=atomic_exchange_explicit(&slot->state,HOT_GO,memory_order_acq_rel);
    if(before==HOT_PARKED || before==HOT_EMPTY)return FX_OK;
    const FxResult r=fx_z63_task_resume(&w->task);
    slot->task=w->task;
    /* It may or may not run later: nothing may reuse its memory. */
    if(r!=FX_OK)atomic_store_explicit(&slot->state,HOT_LOST,memory_order_release);
    return r;
}
#endif

FxResult fx_z63_worker_start_pkg(const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,
                                 FxZ63BootPkgHolder *holder,const uint8_t *pkg_data,
                                 uint32_t pkg_bytes,const uint8_t pkg_sha256[32],
                                 FxZ63ModuleWorker **out,FxZ63PluginFail *fail) {
    FxZ63PluginFail local={0};
    if(!fail)fail=&local;
    *fail=(FxZ63PluginFail){.kind=FX_Z63_PLUGIN_FAIL_OTHER};
    if(!out || *out || !entry || !owner || owner>FX_MODULE_OWNER_LIMIT || !generation ||
       !entry->enabled || entry->entry_abi!=FX_MODULE_ENTRY_SERVICES || (entry->required&~FX_Z63_SDK_CAPS) ||
       !fx_service_name(entry->file,sizeof(entry->file),1) || entry->file[NAME_BYTES-1u] ||
       !entry->budget_ms || entry->budget_ms>100u ||
       entry->period_ms<10u || entry->period_ms>1000u ||
       (holder && (!pkg_data || !pkg_bytes || pkg_bytes!=entry->bytes)))return FX_ARGUMENT;
    if(!fx_z63_port_can_start_workers())return FX_CAPABILITY;
    FxModuleStacks stacks=worker_stacks(entry);
    FxExecLayout layout;
    FxResult r=fx_z63_session_layout_stacks(entry->bytes,entry->image_bytes,stacks,&layout);
    if(r!=FX_OK)return r;
    const uint32_t scope_bytes=layout.bytes+4096u, worker_bytes=(uint32_t)sizeof(FxZ63ModuleWorker);
#ifdef FX_HOT_RESUME
    HotWorker *slot=hot_find(entry,stacks,scope_bytes);
    const int reused=slot!=0;
    if(!slot)slot=hot_free();
    if(!slot) {
        fail->kind=FX_Z63_PLUGIN_FAIL_BUDGET;
        return FX_BUDGET;
    }
    if(reused)hot_used[slot-hot_workers]=1u;
    /* An unloaded slot keeps its thread and record; it only needs a scope. */
    const int threaded=!reused && atomic_load_explicit(&slot->state,memory_order_acquire)==HOT_EMPTY;
    if(threaded)hot_drop_scope(slot);
#else
    enum { reused=0,threaded=0 };
#endif
    const uint32_t claim=reused?0u:scope_bytes+(threaded?0u:worker_bytes);
    /* Refuse before asking the stock allocator, so the heap is never drained
     * to the point where a stock task gets NULL. */
    uint32_t reserved=atomic_load_explicit(&heap_reserved,memory_order_acquire);
    if(!reused && (reserved>FX_Z63_PLUGIN_HEAP_BUDGET || claim>FX_Z63_PLUGIN_HEAP_BUDGET-reserved)) {
        fail->kind=FX_Z63_PLUGIN_FAIL_BUDGET;fail->requested=claim;
        return FX_BUDGET;
    }
    /* Claim first: workers start in parallel with nothing else allocating on
     * this path, and a failed start below returns its claim. */
    atomic_store_explicit(&heap_reserved,reserved+claim,memory_order_release);
#ifdef FX_HOT_RESUME
    void *scope=reused?slot->scope:fx_card_boot_allocate(0,scope_bytes);
#else
    void *scope=fx_card_boot_allocate(0,scope_bytes);
#endif
    if(!scope) {
        fail->kind=FX_Z63_PLUGIN_FAIL_SCOPE_MEMORY;fail->requested=scope_bytes;
        r=FX_BUDGET;
    }
#ifdef FX_HOT_RESUME
    FxZ63ModuleWorker *w=reused || threaded?slot->worker:r==FX_OK?fx_card_boot_allocate(0,worker_bytes):0;
#else
    FxZ63ModuleWorker *w=r==FX_OK?fx_card_boot_allocate(0,worker_bytes):0;
#endif
    if(r==FX_OK && !w) {
        fail->kind=FX_Z63_PLUGIN_FAIL_WORKER_MEMORY;fail->requested=worker_bytes;
        r=FX_BUDGET;
    }
    if(r==FX_OK && !reused) {
        void *left=fx_card_boot_allocate(0,FX_Z63_STOCK_HEAP_RESERVE);
        if(left)fx_card_boot_release(0,left);
        else {
            fail->kind=FX_Z63_PLUGIN_FAIL_BUDGET;fail->requested=scope_bytes+worker_bytes;
            r=FX_BUDGET;
        }
    }
    if(r==FX_OK) {
        memset(w,0,sizeof(*w));
#ifdef FX_HOT_RESUME
        if(reused) {
            /* Everything but the stack the parked thread is standing on. */
            const uint32_t below=(uint32_t)((uint8_t *)slot->stack-slot->scope);
            memset(scope,0,below);
            memset((uint8_t *)slot->stack+slot->stack_bytes,0,scope_bytes-below-slot->stack_bytes);
        } else
#endif
        memset(scope,0,layout.bytes+4096u);
        w->entry=*entry;
        w->service.owner=owner;
        if(pkg_sha256)memcpy(w->entry.digest,pkg_sha256,sizeof(w->entry.digest));
        FxZ63WorkerAux *aux=owner<=FX_Z63_WORKER_AUX_LIMIT?&s_worker_aux[owner-1u]:0;
        if(aux) {
            memset(aux,0,sizeof(*aux));
            aux->t_create_ms=(uint32_t)fx_card_boot_clock_ms(0);
#if FX_Z63_DEV_DIAG
            fx_z63_wt_note_create(aux->t_create_ms);
#endif
            if(holder) {
                fx_z63_boot_pkg_retain(holder);
                aux->holder=holder;
                aux->data=pkg_data;
                aux->bytes=pkg_bytes;
                atomic_init(&aux->released,0u);
                aux->active=1u;
            }
        }
        atomic_store_explicit(&w->runtime_enabled,1u,memory_order_release);
        uint32_t caps=(entry->required|entry->optional)&FX_Z63_SDK_CAPS;
        r=fx_platform_init(&w->platform,fx_z63_sdk_platform(),owner,generation,caps);
        if(r==FX_OK)r=fx_z63_session_init_stacks(scope,layout.bytes+4096u,entry->bytes,entry->image_bytes,
            stacks,&w->session,&w->buffers);
#ifdef FX_HOT_RESUME
        if(r==FX_OK && reused && (w->buffers.kernel_stack!=slot->stack ||
               w->buffers.stack_bytes!=slot->stack_bytes))r=FX_INTEGRITY;
#endif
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
#ifdef FX_HOT_RESUME
                if(reused || threaded)w->task=slot->task;
                else r=fx_z63_task_create(&w->task,worker_entry,slot,w->buffers.kernel_stack,
                                          w->buffers.stack_bytes,35u,1u,UINT32_MAX);
                if(r==FX_OK && !reused) {
                    /* The task owns both blocks until the plugin is unloaded. */
                    fx_hot_heap_forget(scope);
                    fx_hot_heap_forget(w);
                    slot->worker=w;
                    slot->scope=scope;
                    slot->scope_bytes=scope_bytes;
                    slot->package_bytes=entry->bytes;
                    slot->image_bytes=entry->image_bytes;
                    slot->stacks=stacks;
                    slot->stack=w->buffers.kernel_stack;
                    slot->stack_bytes=(uint32_t)w->buffers.stack_bytes;
                    slot->task=w->task;
                    hot_used[slot-hot_workers]=1u;
                    if(!threaded)atomic_store_explicit(&slot->state,HOT_CREATED,memory_order_release);
                }
#else
                r=fx_z63_task_create(&w->task,run,w,w->buffers.kernel_stack,
                                     w->buffers.stack_bytes,35u,1u,UINT32_MAX);
#endif
                if(r==FX_OK) {
                    *out=w;
                    /* The worker owns both blocks from here; its claim stays
                     * until reboot along with the memory. */
                    if(!fx_z63_port_can_start_workers()) {
                        release_pkg(w);
                        fx_z63_worker_request_stop(w);
                        atomic_store_explicit(&w->phase,FX_Z63_WORKER_STOPPED,memory_order_release);
                        return FX_INTERRUPTED;
                    }
#ifdef FX_HOT_RESUME
                    if(worker_launch(slot,w)==FX_OK)return FX_OK;
#else
                    if(fx_z63_task_resume(&w->task)==FX_OK)return FX_OK;
#endif
                    release_pkg(w);
                    fail->kind=FX_Z63_PLUGIN_FAIL_TASK_RESUME;fail->native=w->task.native_error;
                    atomic_store_explicit(&w->resume_uncertain,1u,memory_order_release);
                    fx_z63_worker_request_stop(w);
                    return FX_IO;
                }
                fail->kind=FX_Z63_PLUGIN_FAIL_TASK_CREATE;fail->native=w->task.native_error;
                r=FX_IO;
            } else r=FX_INTERRUPTED;
        }
        release_pkg(w);
    }
    if(w && !*out)owner_unregister(w);
    if(w && !reused && !threaded)fx_card_boot_release(0,w);
    if(scope && !reused)fx_card_boot_release(0,scope);
    /* Nothing was created: give the claim back. *out set above keeps its claim. */
    if(!*out)atomic_fetch_sub_explicit(&heap_reserved,claim,memory_order_release);
    return r;
}

FxResult fx_z63_worker_start(const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,FxZ63ModuleWorker **out,
                             FxZ63PluginFail *fail) {
    return fx_z63_worker_start_pkg(entry,owner,generation,0,0,0u,0,out,fail);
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
const char *fx_z63_worker_owner_id(const FxPlatformOwner *owner) {
    const FxZ63PortState *state = fx_z63_port_state();
    const uint32_t count = state && state->workers ? atomic_load_explicit(&state->worker_count, memory_order_acquire) : 0u;
    for (uint32_t i = 0u; owner && i < count; ++i)
        if (state->workers[i] && &state->workers[i]->platform == owner) return state->workers[i]->entry.id;
    return 0;
}

FxResult fx_z63_worker_lend(FxPlatformOwner *owner,uintptr_t address,uint32_t bytes,int add) {
    const FxZ63PortState *state=fx_z63_port_state();
    const uint32_t count=state && state->workers?atomic_load_explicit(&state->worker_count,memory_order_acquire):0u;
    for(uint32_t i=0u;owner && i<count;++i)
        if(state->workers[i] && &state->workers[i]->platform==owner)
            return state->workers[i]->session?fx_z63_session_lend(state->workers[i]->session,address,bytes,add):FX_STATE;
    return FX_STALE;
}

uint32_t fx_z63_worker_ui_receipts(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->ui_puts,memory_order_acquire):0u;
}

uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *w) {
    return w?atomic_load_explicit(&w->load_ms,memory_order_acquire):0u;
}

uint32_t fx_z63_worker_stage_ms(const FxZ63ModuleWorker *w) {
    const FxZ63WorkerAux *aux=worker_aux(w);
    return aux?atomic_load_explicit(&aux->stage_ms,memory_order_acquire):0u;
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

const FxDiscoveredModule *fx_z63_worker_entry(const FxZ63ModuleWorker *w) { return &w->entry; }
