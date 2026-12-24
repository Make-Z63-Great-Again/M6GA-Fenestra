#define _CRT_SECURE_NO_WARNINGS
#include "module_session.h"
#include "module_worker.h"
#include "port.h"
#include "sdk.h"
#include "storage_paths.h"
#include "task.h"
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

static uint8_t task[56];
static jmp_buf parked;
static FxServiceExchange exchange;
static void *allocated[400];
static uint32_t allocations,releases,creates,resumes,invocations,stops;
static uint32_t delays,delayed_ticks;
static uint32_t requested_bytes;
static int admitted,create_failure,resume_failure,close_on_create,primary,load_failed;
static FxModuleStacks layout_stacks,init_stacks;
static uint32_t grace_calls,last_grace_event;
static int grace_timeout,grace_empty_event;
static uint32_t last_event,last_event_value,action_events;
static FxServiceModule *api_slot;
static FxZ63ModuleWorker *stop_on_action;

FxZ63PortState *fx_z63_port_state(void) { return 0; }

int fx_z63_port_admits_modules(void) { return admitted; }
int fx_z63_port_can_start_workers(void) { return admitted; }
/* The look whether enough is left for the stock tasks: not counted as an
 * allocation, only taken and given back at once. */
static uint32_t heap_low,reserve_looks;
static uint8_t reserve_block;
void *fx_card_boot_allocate(void *ctx,uint32_t n) {
    (void)ctx;
    if(n==FX_Z63_STOCK_HEAP_RESERVE) {
        ++reserve_looks;
        return heap_low?0:&reserve_block;
    }
    assert(allocations<sizeof(allocated)/sizeof(*allocated));
    requested_bytes+=n;
    return allocated[allocations++]=malloc(n);
}
void fx_card_boot_release(void *ctx,void *p) {
    (void)ctx;
    if(p==&reserve_block)return;
    for(uint32_t i=0u;i<allocations;++i)if(allocated[i]==p)allocated[i]=0;
    ++releases;
    free(p);
}
static uint64_t clock_ms=1u;
static uint32_t grace_steps_ms,grace_refused;
/* EL0 slices that a system tick ends, 1 ms each, and the 1 ms sleeps after them. */
static uint32_t computing_ms,short_waits;
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return clock_ms; }
FxResult fx_card_boot_wait_ms(void *ctx,uint32_t n) {
    (void)ctx;
    if(n==100u)longjmp(parked,1);
    if(n==1u)++short_waits;
    return FX_OK;
}
static void run_until_park(void) {
    uintptr_t entry,context;
    memcpy(&context,task+8,sizeof(context));
    memcpy(&entry,task+16,sizeof(entry));
    if(setjmp(parked)==0) {
        ((void (*)(void *))entry)((void *)context);
        assert(0 && "native worker returned instead of parking");
    }
}
int32_t fx_card_boot_open(void *ctx,const char *path,uint32_t mode) {
    (void)ctx; (void)path; (void)mode;
    assert(0 && "the worker opens its package only through the session load");
    return -1;
}
uint32_t fx_card_boot_close(void *ctx,int32_t fd) { (void)ctx; (void)fd; return 0u; }
int32_t fx_z63_native_task_create(const void *args) {
    ++creates;memcpy(task,args,sizeof(task));
    uintptr_t context,entry,stack;
    uint64_t stack_bytes;
    memcpy(&context,task+8,sizeof(context));
    memcpy(&entry,task+16,sizeof(entry));
    memcpy(&stack_bytes,task+32,sizeof(stack_bytes));
    memcpy(&stack,task+40,sizeof(stack));
    assert(context && entry && stack && stack_bytes==layout_stacks.native_bytes);
    if(close_on_create)admitted=0;
    return create_failure?-1:7;
}
int32_t fx_z63_native_task_resume(int32_t id) { assert(id==7); ++resumes; return resume_failure; }
int32_t fx_z63_native_task_delay(uint32_t ticks) {
    assert(ticks && ticks<=1000u);++delays;delayed_ticks+=ticks;return 0;
}
const FxPlatform *fx_z63_sdk_platform(void) { static const FxPlatform p={0}; return &p; }
int fx_service_name(const char *s,uint32_t bytes,int dot) { (void)dot; return strlen(s)<bytes; }
FxResult fx_platform_dispatch(FxPlatformOwner *o,const FxServiceRequest *q,FxServiceReply *a) {
    (void)o; (void)q; (void)a; return FX_OK;
}
FxResult fx_platform_stop(FxPlatformOwner *o,uint32_t panic) { (void)o; (void)panic; return FX_OK; }
FxResult fx_platform_init(FxPlatformOwner *o,const FxPlatform *p,uint32_t owner,uint32_t generation,uint32_t caps) {
    (void)o; (void)p; (void)owner; (void)generation; (void)caps; return FX_OK;
}
FxResult fx_platform_bind_module(FxPlatformOwner *o,const FxModule *m,void *p,uint32_t n) {
    (void)o; (void)m; (void)p; (void)n; return FX_OK;
}
void fx_service_fault(FxServiceOwner *s) { s->fault=1u; }
void fx_service_init(FxServiceOwner *s,uint32_t owner,uint32_t generation,uint32_t caps,FxServiceBackend b) {
    memset(s,0,sizeof(*s));
    s->owner=owner;s->generation=generation;s->capabilities=caps;s->backend=b;s->active=1u;
}
FxResult fx_service_event(FxServiceOwner *s,uint32_t event,uint32_t value) {
    (void)s; (void)event; (void)value; return FX_OK;
}
FxResult fx_service_dispatch(FxServiceOwner *s,const FxServiceRequest *q,FxServiceReply *a) {
    s->last_sequence=q->sequence;
    if(grace_steps_ms && grace_calls) { /* a card step that takes a while */
        clock_ms+=grace_steps_ms;
        if(grace_refused) { *a=(FxServiceReply){.sequence=q->sequence,.result=FX_IO}; return FX_IO; }
    }
    if(q->operation==FX_S_EVENT) {
        *a=(FxServiceReply){.sequence=q->sequence,.result=FX_EMPTY};
        return FX_EMPTY;
    }
    *a=(FxServiceReply){.sequence=q->sequence,.result=FX_OK};
    return FX_OK;
}
FxResult fx_service_stop(FxServiceOwner *s) { (void)s; ++stops; return FX_OK; }
void fx_service_fault_poll(FxServiceOwner *s) { (void)s; }
void fx_native_scene_poll(FxPlatformOwner *owner) { (void)owner; }
int fx_native_scene_needs_poll(FxPlatformOwner *owner) { (void)owner; return 0; }
FxResult fx_z63_session_layout_stacks(uint32_t package,uint32_t image,FxModuleStacks stacks,FxExecLayout *l) {
    (void)package; (void)image; layout_stacks=stacks; l->bytes=65536u; return FX_OK;
}
FxResult fx_z63_session_init_stacks(void *p,uint32_t bytes,uint32_t package,uint32_t image,FxModuleStacks stacks,
                                   FxZ63ModuleSession **s,FxZ63SessionBuffers *b) {
    (void)bytes; (void)package; (void)image; init_stacks=stacks;
    static FxServiceModule api;
    api_slot=&api;
    *s=(FxZ63ModuleSession *)p;
    *b=(FxZ63SessionBuffers){.api=&api,.exchange=&exchange,.kernel_stack=p,.stack_bytes=layout_stacks.native_bytes};
    return FX_OK;
}
FxResult fx_z63_session_load(FxZ63ModuleSession *s,const char *native,const char *logical,uint32_t bytes,
                            const uint8_t digest[32],uint64_t caps) {
    (void)s; (void)bytes; (void)digest; (void)caps;
    assert(!strcmp(native,load_failed?FX_Z63_PLUGIN_FALLBACK_PREFIX "compose.wlm":FX_Z63_PLUGIN_PREFIX "compose.wlm"));
    assert(!strcmp(logical,"FENESTRA/compose.wlm"));
    if(!primary && !load_failed) { load_failed=1; return FX_IO; }
    load_failed=0;
    return FX_OK;
}
/* Only a package missing from the main directory is loaded a second time. */
FxResult fx_z63_session_retry_load(FxZ63ModuleSession *s) { (void)s; assert(load_failed); return FX_OK; }
FxResult fx_z63_session_invoke(FxZ63ModuleSession *s,uint32_t budget,int *result) {
    (void)s; (void)budget; (void)result;
    if(computing_ms) {--computing_ms;++clock_ms;return FX_INTERRUPTED;}
    if(++invocations==4u)return FX_TIMEOUT;
    /* The worker rebuilds *api from its own state before every invocation. */
    if(api_slot && api_slot->event==FX_EVENT_ACTION) {
        last_event=api_slot->event;
        last_event_value=api_slot->event_value;
        ++action_events;
        if(stop_on_action)fx_z63_worker_request_stop(stop_on_action);
    }
    exchange.request=(FxServiceRequest){.sequence=invocations,.operation=FX_S_UI,.arg={FX_UI_PUT}};
    return FX_OK;
}
int fx_z63_session_pending(const FxZ63ModuleSession *s) { (void)s; return 0; }
FxResult fx_z63_session_close(FxZ63ModuleSession *s) { assert(s); return FX_OK; }
FxResult fx_z63_session_lend(FxZ63ModuleSession *s,uintptr_t at,uint32_t n,int add) { (void)s;(void)at;(void)n;(void)add; return FX_OK; }
FxResult fx_z63_session_invoke_grace(FxZ63ModuleSession *s,uint64_t deadline,int *result) {
    (void)s; (void)deadline;
    *result=0;
    ++grace_calls;
    if(api_slot) last_grace_event=api_slot->event;
    if(grace_timeout)return FX_TIMEOUT;
    if(grace_steps_ms)exchange.request=(FxServiceRequest){.sequence=invocations+grace_calls,.operation=FX_S_PLATFORM};
    if(grace_empty_event) {
        /* Draining FX_S_EVENT with an empty queue acknowledges STOP. */
        exchange.request=(FxServiceRequest){.sequence=invocations,.operation=FX_S_EVENT};
    }
    return FX_OK;
}
void fx_z63_session_stack_water(const FxZ63ModuleSession *s,uint32_t *native_used,uint32_t *user_used) {
    assert(s); *native_used=1234u; *user_used=5678u;
}

/* stack_bytes sits at offset 32 of the FxZ63NativeTask the worker hands to
 * fx_z63_native_task_create (see the create stub below). */
static uint64_t created_stack_bytes(void) {
    uint64_t bytes=0;memcpy(&bytes,task+32,sizeof(bytes));return bytes;
}

static void reset(void) {
    for(uint32_t i=0u;i<allocations;++i)free(allocated[i]);
    memset(allocated,0,sizeof(allocated));
    allocations=releases=creates=resumes=invocations=stops=0u;
    delays=delayed_ticks=0u;
    requested_bytes=0u;
    grace_calls=last_grace_event=0u;
    grace_timeout=grace_empty_event=0;
    clock_ms=1u;grace_steps_ms=grace_refused=0u;
    computing_ms=short_waits=0u;
    admitted=create_failure=resume_failure=close_on_create=0;
}

#ifdef FX_HOT_RESUME
/* Unload and load again: the thread and the record stay, everything else goes
 * back to the heap, and it does so every time. */
int fx_z63_worker_threads_parked(void); /* as port.c declares it */
const FxNamedBinding *fx_platform_binding(const FxPlatformOwner *o,uint32_t i) { (void)o; (void)i; return 0; }
void fx_hot_heap_forget(void *p) { (void)p; }
static uint32_t live(void) {
    uint32_t n=0u;
    for(uint32_t i=0u;i<allocations;++i)n+=allocated[i]!=0;
    return n;
}
static void unload(FxZ63ModuleWorker *w) {
    assert(fx_z63_worker_unload(w)==FX_BUSY);   /* still running */
    assert(fx_z63_worker_unload_prepare(w)==FX_OK);
    fx_z63_worker_request_stop(w);
    run_until_park();
    assert(fx_z63_worker_unload(w)==FX_BUSY);   /* its thread has to step off the scope first */
    assert(!fx_z63_worker_threads_parked());
    run_until_park();
    assert(fx_z63_worker_unload(w)==FX_OK && fx_z63_worker_threads_parked());
}
int main(void) {
    FxDiscoveredModule entry={.file="sample.wlm",.bytes=512u,.image_bytes=4096u,.required=FX_Z63_SDK_CAPS,
        .enabled=1u,.period_ms=33u,.budget_ms=100u,.entry_abi=FX_MODULE_ENTRY_SERVICES,
        .stacks={FX_MODULE_STACK_DEFAULT,FX_MODULE_STACK_DEFAULT}};
    FxZ63ModuleWorker *worker=0,*first=0,*other=0;
    admitted=1;
    assert(fx_z63_worker_unload(0)==FX_ARGUMENT && fx_z63_worker_unload_prepare(0)==FX_STATE);
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,0)==FX_OK);
    first=worker;
    const uint32_t loaded=fx_z63_worker_heap_reserved(), blocks=live();
    unload(worker);
    /* What stays: the worker record and the small stack the thread idles on. */
    assert(live()==blocks);
    const uint32_t kept=fx_z63_worker_heap_reserved();
    assert(kept<loaded && loaded-kept==69632u-8208u);
    for(uint32_t round=2u;round<=21u;++round) {
        worker=0;
        entry.image_bytes=round&1u?4096u:20480u;  /* another file may need another size */
        assert(fx_z63_worker_start(&entry,1u,round,&worker,0)==FX_OK && worker==first && creates==1u);
        assert(live()==blocks+1u);
        unload(worker);
        assert(fx_z63_worker_heap_reserved()==kept && live()==blocks);
    }
    /* A failed start gives its scope back and leaves the slot usable. */
    worker=0;admitted=0;
    assert(fx_z63_worker_start(&entry,1u,30u,&worker,0)==FX_CAPABILITY && !worker);
    admitted=1;
    assert(fx_z63_worker_heap_reserved()==kept && live()==blocks);
    assert(fx_z63_worker_start(&entry,1u,31u,&worker,0)==FX_OK && worker==first);
    fx_z63_worker_request_stop(worker);
    run_until_park();
    /* A second plugin gets its own thread; the menu reaches only live ones. */
    assert(fx_z63_worker_start(&entry,2u,31u,&other,0)==FX_OK && other!=first && creates==2u);
    assert(fx_z63_worker_bind_menu(2u,21u)==1 && fx_z63_worker_action_feature(21u,7u)==1);
    unload(other);
    assert(fx_z63_worker_action_feature(21u,7u)==0);
    return 0;
}
#else
int main(void) {
    const FxDiscoveredModule entry={.file="sample.wlm",.bytes=512u,.image_bytes=4096u,.required=FX_Z63_SDK_CAPS,
        .enabled=1u,.period_ms=33u,.budget_ms=100u,.entry_abi=FX_MODULE_ENTRY_SERVICES,
        .stacks={FX_MODULE_STACK_DEFAULT,FX_MODULE_STACK_DEFAULT}};
    FxZ63ModuleWorker *worker=0;
    FxZ63PluginFail fail={0};
    assert(fx_z63_task_delay_ticks(0u)==FX_ARGUMENT);
    assert(fx_z63_task_delay_ticks(2501u)==FX_OK);
    assert(delays==3u && delayed_ticks==2501u);
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,&fail)==FX_CAPABILITY && !worker && !allocations && !creates);
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,0)==FX_CAPABILITY && !worker && !allocations && !creates);
    admitted=create_failure=1;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,&fail)==FX_IO && !worker);
    assert(allocations==2u && releases==2u && creates==1u && !resumes && !invocations);
    assert(fail.kind==FX_Z63_PLUGIN_FAIL_TASK_CREATE && fail.native==UINT32_MAX && fail.created==0u);

    reset();admitted=close_on_create=1;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,0)==FX_INTERRUPTED && worker);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && !releases && !resumes && !invocations);

    reset();admitted=resume_failure=1;worker=0;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,&fail)==FX_IO && worker);
    assert(fail.kind==FX_Z63_PLUGIN_FAIL_TASK_RESUME && resumes==1u);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_FAULT && !releases && resumes==1u);
    run_until_park();
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_FAULT && stops==1u && !invocations);

    reset();admitted=1;worker=0;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker,0)==FX_OK && worker);
    assert(layout_stacks.native_bytes==32768u && layout_stacks.user_bytes==8192u);
    assert(init_stacks.native_bytes==32768u && init_stacks.user_bytes==8192u);
    assert(created_stack_bytes()==32768u);
    assert(fx_z63_worker_runtime_enabled(worker)==1u);
    /* Menu return path: bind feature 21 to owner 1, post an action, and let
     * the worker loop hand it to EL0 as FX_EVENT_ACTION exactly once. */
    assert(fx_z63_worker_bind_menu(0u,21u)==0 && fx_z63_worker_bind_menu(1u,0u)==0);
    assert(fx_z63_worker_bind_menu(99u,21u)==0);
    assert(fx_z63_worker_bind_menu(1u,21u)==1 && fx_z63_worker_bind_menu(1u,21u)==1);
    assert(fx_z63_worker_action_feature(21u,0u)==0);
    assert(fx_z63_worker_action_feature(22u,7u)==0);
    assert(fx_z63_worker_action_feature(21u,7u)==1);
    assert(api_slot->event==0u && !action_events);
    assert(fx_z63_worker_set_runtime_enabled(worker,0u)==1);
    assert(fx_z63_worker_runtime_enabled(worker)==0u);
    assert(fx_z63_worker_set_runtime_enabled(worker,1u)==1);
    fx_z63_worker_request_stop(worker);
    run_until_park();
    assert(!action_events);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && stops==1u && !invocations);

    FxDiscoveredModule compose=entry;
    FxDiscoveredModule explicit_v3=entry;
    explicit_v3.explicit_stacks=1u;
    explicit_v3.stacks=(FxModuleStacks){49152u,8192u};
    reset();admitted=1;worker=0;
    assert(fx_z63_worker_start(&explicit_v3,1u,1u,&worker,0)==FX_OK && worker);
    assert(layout_stacks.native_bytes==49152u && layout_stacks.user_bytes==8192u);
    assert(init_stacks.native_bytes==49152u && init_stacks.user_bytes==8192u);
    assert(created_stack_bytes()==49152u);
    reset();admitted=1;worker=0;
    strcpy(compose.file,"1234567890123456789012345678.wlm");
    assert(fx_z63_worker_start(&compose,4u,1u,&worker,&fail)==FX_ARGUMENT && !allocations && fail.kind==FX_Z63_PLUGIN_FAIL_OTHER);
    memset(compose.file,0,sizeof(compose.file));
    strcpy(compose.file,"compose.wlm");
    for(primary=0;primary<=1;++primary) {
        reset();admitted=1;worker=0;
        assert(fx_z63_worker_start(&compose,4u,1u,&worker,0)==FX_OK && worker);
        run_until_park();
        assert(invocations==4u && fx_z63_worker_entered(worker));
        assert(fx_z63_worker_ui_receipts(worker)==3u);
        uint32_t native_used=9u,user_used=9u;
        fx_z63_worker_stack_water(worker,&native_used,&user_used);
        assert(native_used==1234u && user_used==5678u);
        assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_FAULT && !stops);
    }
    uint32_t native_used=9u,user_used=9u;
    fx_z63_worker_stack_water(0,&native_used,&user_used);
    assert(!native_used && !user_used);
    /* With the worker running, the posted action reaches the module API. */
    reset();admitted=1;worker=0;
    assert(fx_z63_worker_start(&compose,1u,1u,&worker,0)==FX_OK && worker);
    assert(fx_z63_worker_bind_menu(1u,21u)==1);
    assert(fx_z63_worker_action_feature(21u,7u)==1);
    stop_on_action=worker;
    run_until_park();
    stop_on_action=0;
    assert(action_events==1u && last_event==FX_EVENT_ACTION && last_event_value==7u);
    /* Normal stop first sends the cooperative FX_EVENT_STOP notice and gives
     * the module the bounded grace window before stopping services. */
    assert(last_grace_event==FX_EVENT_STOP && grace_calls==16u);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && stops==1u);
    /* A stopped worker no longer accepts menu actions. */
    assert(fx_z63_worker_action_feature(21u,8u)==0);
    /* A computing module sleeps now and then for the stock tasks below it, not
     * after every tick. */
    reset();admitted=1;worker=0;computing_ms=100u;
    assert(fx_z63_worker_start(&compose,1u,1u,&worker,&fail)==FX_OK && worker);
    run_until_park();
    assert(!computing_ms && short_waits>=9u && short_waits<=11u);
    /* Grace deadline expiry is a clean stop, not a fault. */
    reset();admitted=1;worker=0;grace_timeout=1;
    assert(fx_z63_worker_start(&compose,1u,1u,&worker,0)==FX_OK && worker);
    assert(fx_z63_worker_bind_menu(1u,21u)==1);
    assert(fx_z63_worker_action_feature(21u,7u)==1);
    stop_on_action=worker;
    run_until_park();
    stop_on_action=0;
    assert(grace_calls==1u && last_grace_event==FX_EVENT_STOP);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && stops==1u);
    /* Card steps of 90 ms: each served one renews the 200 ms, for 500 ms in all.
     * Refused ones renew nothing. */
    for(uint32_t refused=0u;refused<2u;++refused) {
        reset();admitted=1;worker=0;grace_steps_ms=90u;grace_refused=refused;
        assert(fx_z63_worker_start(&compose,1u,1u,&worker,0)==FX_OK && worker);
        assert(fx_z63_worker_bind_menu(1u,21u)==1);
        assert(fx_z63_worker_action_feature(21u,7u)==1);
        stop_on_action=worker;
        run_until_park();
        stop_on_action=0;
        assert(grace_calls==(refused?3u:6u) && last_grace_event==FX_EVENT_STOP);
        assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && stops==1u);
    }
    /* FX_S_EVENT -> FX_EMPTY with no queued events ends the grace loop early. */
    reset();admitted=1;worker=0;grace_empty_event=1;
    assert(fx_z63_worker_start(&compose,1u,1u,&worker,0)==FX_OK && worker);
    assert(fx_z63_worker_bind_menu(1u,21u)==1);
    assert(fx_z63_worker_action_feature(21u,7u)==1);
    stop_on_action=worker;
    run_until_park();
    stop_on_action=0;
    assert(grace_calls==1u && last_grace_event==FX_EVENT_STOP);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && stops==1u);
    /* Too little left in one piece for the stock tasks: nothing is created, the
     * memory goes back and so does the claim. */
    reset();admitted=1;heap_low=1u;worker=0;
    {
        const uint32_t before=fx_z63_worker_heap_reserved();
        assert(fx_z63_worker_start(&compose,4u,1u,&worker,&fail)==FX_BUDGET && !worker);
        assert(fail.kind==FX_Z63_PLUGIN_FAIL_BUDGET && allocations==2u && releases==2u && !creates && reserve_looks);
        assert(fx_z63_worker_heap_reserved()==before);
    }
    heap_low=0u;
    /* The stock-heap reserve: once the running total would cross the budget a
     * worker is refused before the stock allocator is asked, and named as a
     * budget refusal rather than a task failure. */
    reset();admitted=1;
    uint32_t started=0u,refused=0u;
    /* One accepted start asks the allocator for scope + worker record. */
    uint32_t unit=0u;
    for(uint32_t i=0u;i<150u;++i) {
        worker=0;
        requested_bytes=0u;
        FxResult r=fx_z63_worker_start(&compose,4u,1u,&worker,&fail);
        if(r==FX_OK) {
            if(!started)unit=requested_bytes;
            ++started;
        }
        else {
            assert(r==FX_BUDGET && !worker && fail.kind==FX_Z63_PLUGIN_FAIL_BUDGET &&
                   fail.requested==unit && !requested_bytes);
            ++refused;
        }
        if(refused)break;
    }
    /* scope (65536+4096) plus the worker record. */
    assert(unit>69632u);
    /* The twelve workers created above still hold their claims, as on the
     * camera until reboot. */
    assert(started+12u==FX_Z63_PLUGIN_HEAP_BUDGET/unit && refused==1u && allocations==started*2u && releases==0u);
    reset();
    return 0;
}

#endif
