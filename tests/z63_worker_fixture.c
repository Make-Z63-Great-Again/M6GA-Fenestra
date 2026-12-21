#define _CRT_SECURE_NO_WARNINGS
#include "module_session.h"
#include "module_worker.h"
#include "port.h"
#include "sdk.h"
#include "storage_paths.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FxZ63NativeTask task;
static jmp_buf parked;
static FxServiceExchange exchange;
static FxServiceModule test_api;
static void *allocated[2];
static uint32_t allocations,releases,creates,resumes,invocations,stops;
static int admitted,create_failure,resume_failure,close_on_create,primary;
static int action_mode,action_injected,saw_stop;
static uint32_t action_seen;
static uint32_t routed_id,routed_event,routed_value;
static FxZ63ModuleWorker *active_worker;
static FxZ63PortState *active_port;
static const char *expected_file="compose.wlm";

FxZ63PortState *fx_z63_port_state(void) { return 0; }
void fx_z63_prores_service(FxZ63PortState *state) { (void)state; }

int fx_z63_port_admits_modules(void) { return admitted; }
int fx_z63_port_can_start_workers(void) { return admitted; }
void *fx_card_boot_allocate(void *ctx,uint32_t n) {
    (void)ctx;
    assert(allocations<2u);
    return allocated[allocations++]=malloc(n);
}
void fx_card_boot_release(void *ctx,void *p) {
    (void)ctx;
    for(uint32_t i=0u;i<allocations;++i)if(allocated[i]==p)allocated[i]=0;
    ++releases;
    free(p);
}
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return 1u; }
FxResult fx_card_boot_wait_ms(void *ctx,uint32_t n) {
    (void)ctx;
    if(action_mode && !action_injected && n<100u) {
        action_injected=1;
        assert(active_port && active_worker);
        assert(fx_z63_worker_present(active_port,"h265q"));
        assert(fx_z63_worker_ui_route(active_port,"h265q",2u,
                                      FX_INPUT_CHANGE,4u)==FX_OK);
        assert(routed_id==2u && routed_event==FX_INPUT_CHANGE && routed_value==4u);
        assert(fx_z63_worker_action(active_port,"h265q",7u)==1);
    }
    if(n==100u)longjmp(parked,1);
    return FX_OK;
}
static void run_until_park(void) {
    if(setjmp(parked)==0) {
        ((void (*)(void *))task.entry)((void *)task.context);
        assert(0 && "native worker returned instead of parking");
    }
}
int32_t fx_card_boot_open(void *ctx,const char *path,uint32_t mode) {
    (void)ctx; (void)mode;
    char expected[64];
    snprintf(expected,sizeof(expected),"%s%s",FX_Z63_PLUGIN_PREFIX,expected_file);
    assert(!strcmp(path,expected));
    return primary?1:-1;
}
uint32_t fx_card_boot_close(void *ctx,int32_t fd) { (void)ctx; (void)fd; return 0u; }
int32_t fx_z63_native_task_create(const FxZ63NativeTask *args) {
    ++creates;task=*args;
    assert(task.context && task.entry && task.stack && task.stack_bytes==65536u);
    if(close_on_create)admitted=0;
    return create_failure?-1:7;
}
int32_t fx_z63_native_task_resume(int32_t id) { assert(id==7); ++resumes; return resume_failure; }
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
FxResult fx_ui_route(FxPlatformOwner *o,uint32_t id,uint32_t event,uint32_t value) {
    (void)o;routed_id=id;routed_event=event;routed_value=value;return FX_OK;
}
int fx_z63_port_media_removed(void) { return 0; }
void fx_service_fault(FxServiceOwner *s) { s->fault=1u; }
void fx_service_init(FxServiceOwner *s,uint32_t owner,uint32_t generation,uint32_t caps,FxServiceBackend b) {
    s->owner=owner;s->generation=generation;s->capabilities=caps;s->backend=b;s->active=1u;
}
FxResult fx_service_event(FxServiceOwner *s,uint32_t event,uint32_t value) {
    (void)s; (void)event; (void)value; return FX_OK;
}
FxResult fx_service_dispatch(FxServiceOwner *s,const FxServiceRequest *q,FxServiceReply *a) {
    s->last_sequence=q->sequence;
    *a=(FxServiceReply){.sequence=q->sequence,.result=FX_OK};
    return FX_OK;
}
FxResult fx_service_stop(FxServiceOwner *s) { (void)s; ++stops; return FX_OK; }
FxResult fx_z63_session_layout_stacks(uint32_t package,uint32_t image,FxModuleStacks stacks,FxExecLayout *l) {
    (void)package; (void)image; (void)stacks; l->bytes=65536u; return FX_OK;
}
FxResult fx_z63_session_init_stacks(void *p,uint32_t bytes,uint32_t package,uint32_t image,FxModuleStacks stacks,
                                   FxZ63ModuleSession **s,FxZ63SessionBuffers *b) {
    (void)bytes; (void)package; (void)image; (void)stacks;
    *s=(FxZ63ModuleSession *)p;
    *b=(FxZ63SessionBuffers){.api=&test_api,.exchange=&exchange,.kernel_stack=p,.stack_bytes=65536u};
    return FX_OK;
}
FxResult fx_z63_session_load(FxZ63ModuleSession *s,const char *native,const char *logical,uint32_t bytes,
                            const uint8_t digest[32],uint64_t caps) {
    (void)s; (void)bytes; (void)digest; (void)caps;
    char primary_path[64],fallback_path[64],logical_path[64];
    snprintf(primary_path,sizeof(primary_path),"%s%s",FX_Z63_PLUGIN_PREFIX,expected_file);
    snprintf(fallback_path,sizeof(fallback_path),"%s%s",FX_Z63_PLUGIN_FALLBACK_PREFIX,expected_file);
    snprintf(logical_path,sizeof(logical_path),"FENESTRA/%s",expected_file);
    assert(!strcmp(native,primary?primary_path:fallback_path));
    assert(!strcmp(logical,logical_path));
    return FX_OK;
}
FxResult fx_z63_session_invoke(FxZ63ModuleSession *s,uint32_t budget,int *result) {
    (void)s; (void)budget; (void)result;
    if(action_mode) {
        ++invocations;
        if(test_api.event==FX_EVENT_STOP) ++saw_stop;
        if(test_api.event==FX_EVENT_ACTION) {
            action_seen=test_api.event_value;
            memset(&exchange.request,0,sizeof(exchange.request));
            fx_z63_worker_request_stop(active_worker);
        }
        return FX_OK;
    }
    if(++invocations==4u)return FX_TIMEOUT;
    exchange.request=(FxServiceRequest){.sequence=invocations,.operation=FX_S_UI,.arg={FX_UI_PUT}};
    return FX_OK;
}
int fx_z63_session_pending(const FxZ63ModuleSession *s) { (void)s; return 0; }
FxResult fx_z63_session_close(FxZ63ModuleSession *s) { assert(s); return FX_OK; }

static void reset(void) {
    for(uint32_t i=0u;i<allocations;++i)free(allocated[i]);
    memset(allocated,0,sizeof(allocated));
    allocations=releases=creates=resumes=invocations=stops=0u;
    admitted=create_failure=resume_failure=close_on_create=0;
    action_mode=action_injected=saw_stop=action_seen=0;
    routed_id=routed_event=routed_value=0u;
    active_worker=0;active_port=0;
    expected_file="compose.wlm";
}

int main(void) {
    const FxDiscoveredModule entry={.file="sample.wlm",.bytes=512u,.image_bytes=4096u,.required=FX_Z63_SDK_CAPS,
        .enabled=1u,.period_ms=33u,.budget_ms=100u,.entry_abi=FX_MODULE_ENTRY_SERVICES,
        .stacks={FX_MODULE_STACK_DEFAULT,FX_MODULE_STACK_DEFAULT}};
    FxZ63ModuleWorker *worker=0;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker)==FX_CAPABILITY && !worker && !allocations && !creates);
    admitted=create_failure=1;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker)==FX_IO && !worker);
    assert(allocations==2u && releases==2u && creates==1u && !resumes && !invocations);

    reset();admitted=close_on_create=1;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker)==FX_INTERRUPTED && worker);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && !releases && !resumes && !invocations);

    reset();admitted=resume_failure=1;worker=0;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker)==FX_IO && worker);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_FAULT && !releases && resumes==1u);
    run_until_park();
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_FAULT && stops==1u && !invocations);

    reset();admitted=1;worker=0;
    assert(fx_z63_worker_start(&entry,1u,1u,&worker)==FX_OK && worker);
    assert(fx_z63_worker_runtime_enabled(worker)==1u);
    assert(fx_z63_worker_set_runtime_enabled(worker,0u)==1);
    assert(fx_z63_worker_runtime_enabled(worker)==0u);
    assert(fx_z63_worker_set_runtime_enabled(worker,1u)==1);
    fx_z63_worker_request_stop(worker);
    run_until_park();
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED && stops==1u && !invocations);

    FxDiscoveredModule h265=entry;
    strcpy(h265.file,"h265q.wlm");
    reset();admitted=1;worker=0;expected_file="h265q.wlm";
    assert(fx_z63_worker_start(&h265,5u,1u,&worker)==FX_OK && worker);
    FxZ63ModuleWorker *slot=worker;
    FxZ63PortState state={0};
    state.workers=&slot;
    atomic_store_explicit(&state.worker_count,1u,memory_order_release);
    active_worker=worker;active_port=&state;action_mode=1;
    run_until_park();
    assert(action_injected==1 && action_seen==7);
    assert(routed_id==2u && routed_event==FX_INPUT_CHANGE && routed_value==4u);
    assert(saw_stop>=1 && stops==1u);
    assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_STOPPED);

    FxDiscoveredModule compose=entry;
    reset();admitted=1;worker=0;
    strcpy(compose.file,"1234567890123456789012345678.wlm");
    assert(fx_z63_worker_start(&compose,4u,1u,&worker)==FX_ARGUMENT && !allocations);
    memset(compose.file,0,sizeof(compose.file));
    strcpy(compose.file,"compose.wlm");
    for(primary=0;primary<=1;++primary) {
        reset();admitted=1;worker=0;
        assert(fx_z63_worker_start(&compose,4u,1u,&worker)==FX_OK && worker);
        run_until_park();
        assert(invocations==4u && fx_z63_worker_entered(worker));
        assert(fx_z63_worker_ui_receipts(worker)==3u);
        assert(fx_z63_worker_phase(worker)==FX_Z63_WORKER_FAULT && !stops);
    }
    reset();
    return 0;
}
