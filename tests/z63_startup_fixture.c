#define _CRT_SECURE_NO_WARNINGS
#include "port.h"
#include "r3d_ne.h"

int fx_z63_r3d_ne_state(void) { return FX_Z63_R3D_STOCK; }

void fx_z63_record_session_init(FxZ63RecordSession *record) {
    (void)record;
}

void fx_z63_nraw_init(FxZ63Nraw *nraw) {
    (void)nraw;
}
void fx_z63_ptp_init(FxPtp *ptp) { (void)ptp; }
void fx_z63_ptp_probe(FxZ63PortState *state) { (void)state; }
void fx_z63_debug_prepare(FxZ63PortState *state) { (void)state; }
void fx_z63_debug_shutdown(FxZ63PortState *state) { (void)state; }
void fx_z63_debug_log(FxZ63DebugState *state, uint32_t level, uint32_t time_ms,
                      const char *text) { (void)state; (void)level; (void)time_ms; (void)text; }
void fx_z63_bootdiag_enable(void) {}
int bootdiag_writes, bootdiag_fail;
uint32_t bootdiag_ar, bootdiag_src, bootdiag_tms, bootdiag_diag_step;
FxResult fx_z63_bootdiag_write(const char *stage) {
    (void)stage; ++bootdiag_writes; return bootdiag_fail ? FX_IO : FX_OK;
}
void fx_z63_bootdiag_set_app_ready(uint32_t ar, uint32_t src, uint32_t t_ms, uint32_t diag_step) {
    bootdiag_ar = ar; bootdiag_src = src; bootdiag_tms = t_ms; bootdiag_diag_step = diag_step;
}
void fx_z63_timing_begin(void) {}
void fx_z63_timing_end(uint32_t slot) { (void)slot; }
void fx_z63_timing_set(uint32_t slot, uint32_t ms) { (void)slot; (void)ms; }
uint32_t fx_z63_timing_get(uint32_t slot) { (void)slot; return 0u; }
int timing_writes, timing_fail;
FxResult fx_z63_timing_write(const uint32_t *worker_ms, uint32_t count) {
    (void)worker_ms; (void)count; ++timing_writes; return timing_fail ? FX_IO : FX_OK;
}
uint32_t fx_z63_diag_dump_now(void *context) { (void)context; return 0u; }
uint32_t fx_z63_diag_last_step(void) { return 0u; }
uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *worker) {
    (void)worker; return 0u;
}
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *state, uint32_t feature)
{
    (void)feature;
    /* Read-only query, like the real gate: the mock must not flip master
     * back on under a test that turned it off. */
    (void)state;
    return 0;
}
int fx_z63_fenestra_gate_set_feature(FxZ63PortState *state, uint32_t id_code, int on) {
    (void)state; (void)id_code; (void)on; return 0;
}
int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *state) {
    (void)state; return 0;
}
void fx_z63_ai_init(FxZ63AiModels *state) { (void)state; }
void fx_z63_photo_tools_init(FxZ63PhotoTools *photo) { (void)photo; }
void fx_z63_pixel_shift_service_init(FxZ63PixelShiftService *service) { (void)service; }
void fx_z63_movie_trace_tick(FxZ63PortState *state) { (void)state; }
void fx_z63_font_boot_if_attached(FxZ63PortState *state) { (void)state; }
#include "card_boot_profile.h"
#include "fenestra_text.h"
#include "save_diag.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FX_Z63_BOOT_GUARD
#define FX_Z63_BOOT_GUARD 0
#endif

static uint8_t records[3][FX_STARTUP_RECORD + 1u];
static uint32_t sizes[3], opens, closes, reads, menu_calls, cursor;
static int mounted, aborted, deny_open, fail_close, notify_ready, abort_read, current;
static FxZ63PortState *port;
static int guard,claimed,window,closing,confirmed,catalog,close_during_launch,shutdown_during_confirm,wrong_flag;
static uint32_t writes,removes,starts;
static void *settings_stack;
static uint8_t settings_task[56];
static uint32_t settings_resumes,shutdown_waits,release_catalog_after;
static int shutdown_on_create,attached;
static uint32_t dispatch_calls;
static uint32_t arm_removes;
/* Port-judged APP_READY (ar_src=4): the stock-menu probe is a mock so the
 * fixture can prove the gate waits on it instead of on a delay. */
static int stock_menu_ready;
static int record_busy;
int fx_z63_stock_menu_ready(void) { return stock_menu_ready; }
int fx_z63_item51_record_busy(void) { return record_busy; }
static const char *const paths[] = {
    "A:\\FENESTRA\\B_236BBD.FLG", "A:\\FENESTRA\\S_236BBD.0", "A:\\FENESTRA\\S_236BBD.1",
};
/* Boot record sink: its own buffer so the journal asserts stay untouched. */
static char bootrec[3072];
static uint32_t bootrec_len,bootrec_writes;
static int bootrec_fail_write;
static char pct_buf[1536];
static uint32_t pct_len, pct_writes;
static char pct_last_path[32];
static int test_sys_state = 1, test_sys_pend = 0, test_sys_pd = 0;
static uint32_t test_menu_uninstall_calls;
static uint32_t test_stock_direct_calls;
int fx_z63_test_read_sysctrl(uint32_t *st, uint32_t *pend, uint32_t *pd) {
    if (st) *st = (uint32_t)test_sys_state;
    if (pend) *pend = (uint32_t)test_sys_pend;
    if (pd) *pd = (uint32_t)test_sys_pd;
    return 1;
}
uint32_t fx_z63_menu_uninstall(FxZ63PortState *owner) {
    (void)owner; ++test_menu_uninstall_calls; return 7u;
}
uint64_t fx_z63_test_stock_dispatch_direct(void *msg, uint32_t sync) {
    (void)msg; ++test_stock_direct_calls; return 42u + sync;
}
extern void fx_z63_port_test_reset_shutdown(void);
extern int fx_z63_port_shutdown_pending(void);
extern uint32_t fx_z63_port_hot_resume_count(void);
static int is_bootrec(const char *path) { return !strcmp(path,"A:\\FENESTRA\\BOOTREC.TXT"); }
static int is_pct(const char *path) { return !strncmp(path,"A:\\FENESTRA\\PCT",15); }
enum { MOCK_LIMIT=16u };
struct FxZ63ModuleWorker { uint32_t phase, entered, stop; FxResult result; const char *name; };
static FxZ63ModuleWorker mock_worker;
static FxZ63ModuleWorker *mock_workers[1];
/* Activation mocks: one row per catalog entry; the masks pick the rows that
 * fail to create, never enter (late) or report a fault. */
static FxZ63ModuleWorker mocks[MOCK_LIMIT];
static FxDiscoveredModule entries[MOCK_LIMIT];
static uint32_t catalog_count, create_fail_mask, stall_mask, fault_mask, clock_ms, entry_waits;
static uint32_t start_order[MOCK_LIMIT], start_order_n;
static int workers_stopped(void);
static void event(uint32_t id);

int fx_card_port_boot_aborted(void) { return aborted; }
int fx_card_port_card_mounted(void) { return mounted; }
int fx_card_port_attachment_ready(void) { return attached; }
void fx_card_port_notify_shutdown(void) { aborted = 1; }
void fx_card_port_quiesce(void) {}
void fx_card_port_uninstall(void) {}
int fx_card_port_wait_attach_idle(uint32_t max_ms) { (void)max_ms; return 1; }
void fx_card_port_uninstall_ex(uint32_t f, uint32_t a, int idle) { (void)f; (void)a; (void)idle; }
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) {
    (void)ctx;
    void *allocation = malloc(bytes);
    if (bytes == 16399u) settings_stack = allocation;
    return allocation;
}
void fx_card_boot_release(void *ctx, void *p) { (void)ctx; free(p); }
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return clock_ms; }
FxResult fx_card_boot_wait_ms(void *ctx,uint32_t n) {
    (void)ctx;
    if (n == 5u) ++entry_waits;
    clock_ms += n;
    if (aborted && ++shutdown_waits == release_catalog_after)
        atomic_store(&port->catalog_lock,0u);
    return n == 33u ? FX_INTERRUPTED : FX_OK;
}
int32_t fx_z63_native_task_create(const void *task) {
    memcpy(settings_task,task,sizeof(settings_task));
    uintptr_t context,entry,stack;
    uint64_t stack_bytes;
    memcpy(&context,settings_task+8,sizeof(context));
    memcpy(&entry,settings_task+16,sizeof(entry));
    memcpy(&stack_bytes,settings_task+32,sizeof(stack_bytes));
    memcpy(&stack,settings_task+40,sizeof(stack));
    assert(context == (uintptr_t)port && entry && stack_bytes == 16384u);
    assert(settings_stack && stack >= (uintptr_t)settings_stack);
    return 3;
}
int32_t fx_z63_native_task_resume(int32_t task) {
    uintptr_t entry = 0u;
    memcpy(&entry, settings_task + 16, sizeof(entry));
    assert(task == 3 && entry);
    ++settings_resumes;
    return 0;
}
int32_t fx_z63_native_task_delay(uint32_t ticks) { (void)ticks; return 0; }
uintptr_t fx_card_port_state_get(void) { return (uintptr_t)port; }
uintptr_t fx_card_port_state_publish(uintptr_t candidate) {
    if (!port) port = (FxZ63PortState *)candidate;
    atomic_store(&port->fenestra_master_on, 1u);
    return (uintptr_t)port;
}
void fx_z63_menu_reserve(FxZ63PortState *p) { (void)p; }
/* Like the real install: publishes owner->menu, so a repeat call is a no-op
 * and the worker's retry never installs twice. */
void fx_z63_menu_install(FxZ63PortState *p) {
    assert(port && p == port);
    if (atomic_load(&p->menu)) return;
    ++menu_calls;
    atomic_store(&p->menu, (uintptr_t)&mock_worker);
}
int fx_z63_fenestra_gate_persist_pending(FxZ63PortState *p) { (void)p; return 0; }
int fx_z63_data_service_guard_active(void) { return port && atomic_load(&port->nvm_guard_latched); }
int fx_card_port_can_start_workers(void) { return guard && window && claimed && !closing && !aborted; }
int fx_card_port_workers_confirmed(void) { return confirmed; }
int fx_card_port_workers_can_run(void) { return !aborted && (confirmed || fx_card_port_can_start_workers()); }
FxResult fx_card_port_claim_workers(void) {
    if(closing || aborted)return FX_INTERRUPTED;
    if(!guard)return FX_CAPABILITY;
    if(!window)return FX_STATE;
    if(claimed)return FX_BUSY;
    claimed=1;
    return FX_OK;
}
FxResult fx_card_port_close_start_window(void) {
    closing=1;
    return FX_OK;
}
FxResult fx_card_port_confirm_workers(void) {
    if(!fx_card_port_can_start_workers())return FX_INTERRUPTED;
    confirmed=1;
    if(shutdown_during_confirm)event(FX_BOOT_SHUTDOWN);
    return FX_OK;
}
FxResult fx_z63_catalog_collect(FxModuleInventory *inventory) {
    if(catalog){inventory->count=catalog_count?catalog_count:1u;inventory->entries=entries;}
    return FX_OK;
}
void fx_modules_destroy(FxModuleInventory *inventory) { inventory->count=0u; }
void fx_z63_worker_stack_water(const FxZ63ModuleWorker *w,uint32_t *native_used,uint32_t *user_used) {
    if(native_used)*native_used=w?1u:0u;
    if(user_used)*user_used=w?2u:0u;
}
FxResult fx_z63_worker_start(const FxDiscoveredModule *entry,uint32_t owner,uint32_t generation,FxZ63ModuleWorker **out,
                             FxZ63PluginFail *fail) {
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_data_service_guard_active() && fx_card_port_can_start_workers() && sizes[0]==FX_STARTUP_RECORD);
#else
    assert(fx_z63_data_service_guard_active() && fx_card_port_can_start_workers());
#endif
    assert(owner>=1u && owner<=catalog_count && !strcmp(entry->id,entries[owner-1u].id) && generation==1u && !*out);
    start_order[start_order_n++]=owner;
    ++starts;
    uint32_t index=owner-1u, bit=1u<<index;
    if(create_fail_mask&bit) {
        if(fail)*fail=(FxZ63PluginFail){.kind=FX_Z63_PLUGIN_FAIL_TASK_CREATE,.native=(uint32_t)-1};
        return FX_IO;
    }
    FxZ63ModuleWorker *w=&mocks[index];
    *w=(FxZ63ModuleWorker){.phase=FX_Z63_WORKER_ACTIVE,.entered=!(stall_mask&bit) && !(fault_mask&bit),
        .result=(fault_mask&bit)?FX_INTEGRITY:FX_OK,.name=entry->file};
    if(stall_mask&bit)w->phase=FX_Z63_WORKER_LOADING;
    if(fault_mask&bit)w->phase=FX_Z63_WORKER_FAULT;
    *out=w;
    if(close_during_launch && !index)closing=1;
    return FX_OK;
}
/* Like the real worker, a stop request ends the loop: a late loader parks
 * STOPPED once its load returns; a fault stays FAULT. */
void fx_z63_worker_request_stop(FxZ63ModuleWorker *w) {
    if (!w) return;
    w->stop=1u;
    if(w->phase!=FX_Z63_WORKER_FAULT)w->phase=FX_Z63_WORKER_STOPPED;
}
uint32_t fx_z63_worker_phase(const FxZ63ModuleWorker *w) { return w?w->phase:FX_Z63_WORKER_STOPPED; }
FxResult fx_z63_worker_result(const FxZ63ModuleWorker *w) { return w->result; }
const char *fx_z63_worker_name(const FxZ63ModuleWorker *w) { return w->name?w->name:""; }
int fx_z63_worker_entered(const FxZ63ModuleWorker *w) { return w && w->entered; }
int fx_z63_worker_snapshot(const FxZ63ModuleWorker *worker, FxZ63DebugModule *out) {
    if (!worker || !out) return 0;
    memset(out, 0, sizeof(*out));
    strcpy(out->name, fx_z63_worker_name(worker));
    out->phase = worker->phase;
    out->entered = worker->entered;
    return 1;
}
uint64_t fx_z63_bootstrap_dispatch(void *message, uint32_t sync)
{
    (void)message;
    ++dispatch_calls;
    return 42u + sync;
}

static void event_slot(uint32_t id, uint32_t slot) {
    uint32_t message[11] = {0};
    message[8] = id;
    message[10] = slot;
    assert(fx_z63_card_port_dispatch(message, 1u) == 43u);
}

static void short_event(uint32_t id) {
    uint32_t message[9] = {0};
    message[8] = id;
    assert(fx_z63_card_port_dispatch(message, 1u) == 43u);
}

static void event(uint32_t id) { event_slot(id, 0u); }

#if FX_Z63_BOOT_GUARD
static void run_settings(void) {
    assert(settings_resumes == 1u);
    uintptr_t entry,context;
    memcpy(&context,settings_task+8,sizeof(context));
    memcpy(&entry,settings_task+16,sizeof(entry));
    ((void (*)(void *))entry)((void *)context);
}
#endif

static FxResult attach(void) {
    FxResult result = fx_z63_card_port_attach();
    if (result == FX_OK) attached = 1;
    return result;
}

static int path_id(const char *path) {
    for (int i = 0; i < 3; ++i) if (!strcmp(path, paths[i])) return i;
    assert(0);
    return -1;
}

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx;
    assert(mode == FX_TEXT_READ && mounted && current < 0 && (!aborted || confirmed));
    ++opens;
    if (notify_ready) { notify_ready = 0; event(FX_BOOT_APP_READY); }
    if (deny_open) return (int32_t)UINT32_C(0x80001003);
    int i = path_id(path);
    if (!sizes[i]) return (int32_t)UINT32_C(0x80000010);
    cursor = 0;
    current = i;
    return i;
}

uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buffer, uint32_t bytes, uint32_t *actual) {
    (void)ctx;
    assert((!aborted || confirmed) && bytes && fd == current && cursor <= sizes[fd]);
    *actual = sizes[fd] - cursor;
    if (*actual > 17u) *actual = 17u;
    if (*actual > bytes) *actual = bytes;
    memcpy(buffer, records[fd] + cursor, *actual);
    cursor += *actual;
    ++reads;
    if (abort_read) event(FX_BOOT_SHUTDOWN);
    return 0u;
}

uint32_t fx_card_boot_close(void *ctx, int32_t fd) {
    (void)ctx;
    assert(current == fd);
    current = -1;
    ++closes;
    if (fd==3 || fd==4) return 0u;
    return (uint32_t)fail_close;
}

int32_t fx_z63_journal_native_open(const char *path,uint32_t flags,uint32_t attributes) {
    if (is_bootrec(path)) {
        assert(flags==0x302u && attributes==FX_Z63_WRITE_ATTR && attached && mounted && current<0);
        ++opens;current=3;
        return 3;
    }
    if (is_pct(path)) {
        assert(flags==0x302u && attributes==FX_Z63_WRITE_ATTR && attached && mounted && current<0);
        ++opens;current=4;
        return 4;
    }
    int id = path_id(path);
    assert(flags==0x101u && !attributes && !sizes[id] && current<0 && !aborted && mounted);
    assert(id ? atomic_load(&port->settings)==FX_Z63_SETTINGS_BUSY : guard && fx_card_port_can_start_workers());
    ++opens;current=id;
    if (shutdown_on_create) event(FX_BOOT_SHUTDOWN);
    return id;
}
uint32_t fx_z63_journal_native_write(int32_t fd,const void *data,uint32_t bytes,uint32_t *done,void *arg) {
    if (fd==3) {
        assert(!arg && bytes<sizeof(bootrec));
        if (bootrec_fail_write) { *done=0u; return 1u; }
        memcpy(bootrec,data,bytes);bootrec[bytes]=0;bootrec_len=bytes;++bootrec_writes;*done=bytes;
        return 0u;
    }
    if (fd==4) {
        assert(!arg && bytes<sizeof(pct_buf));
        memcpy(pct_buf,data,bytes);pct_buf[bytes]=0;pct_len=bytes;++pct_writes;*done=bytes;
        return 0u;
    }
    assert(fd==current && !arg && bytes==FX_STARTUP_RECORD && !aborted);
    assert(fd ? atomic_load(&port->settings)==FX_Z63_SETTINGS_BUSY : guard);
    ++writes;
    memcpy(records[fd],data,bytes);
    if(wrong_flag && !fd)records[fd][0]^=1u;
    sizes[fd]=bytes;
    *done=bytes;
    return 0u;
}
uint32_t fx_z63_journal_native_remove(const char *path) {
    if (is_bootrec(path)) return 0u;
    if (is_pct(path)) { strcpy(pct_last_path, path); return 0u; }
    int id = path_id(path);
    if (aborted) assert(!id && confirmed && workers_stopped());
    /* No guard also drops a left-over flag while arming (start window open);
     * counted apart so shutdown/settings asserts keep their meaning. */
    else if (!FX_Z63_BOOT_GUARD && !id && fx_card_port_can_start_workers()) { ++arm_removes;sizes[id]=0u;return 0u; }
    else assert(atomic_load(&port->settings)==FX_Z63_SETTINGS_BUSY);
    ++removes;sizes[id]=0u;
    return 0u;
}

/* Every started mock parked; a faulted one is isolated and may stay FAULT. */
static int workers_stopped(void) {
    for (uint32_t i = 0u; i < catalog_count; ++i)
        if (!(create_fail_mask & (1u << i)) && mocks[i].phase != FX_Z63_WORKER_STOPPED &&
            mocks[i].phase != FX_Z63_WORKER_FAULT) return 0;
    return 1;
}

static void reset(void) {
    fx_z63_port_test_reset_shutdown();
    test_sys_state = 1; test_sys_pend = 0; test_sys_pd = 0;
    test_menu_uninstall_calls = 0u; test_stock_direct_calls = 0u;
    pct_len = 0u; pct_writes = 0u; pct_last_path[0] = 0; pct_buf[0] = 0;
    if(port)free(port->plugin_results);
    if(port)free(port->workers);
    free(port);
    free(settings_stack);
    settings_stack = 0;
    memset(settings_task,0,sizeof(settings_task));
    port = 0;
    current = -1;
    mounted = 1;
    aborted = deny_open = fail_close = notify_ready = abort_read = 0;
    opens = closes = reads = menu_calls = 0u;
    guard=claimed=window=closing=confirmed=catalog=close_during_launch=shutdown_during_confirm=wrong_flag=0;
    writes=removes=starts=0u;
    arm_removes=0u;
    settings_resumes=shutdown_waits=0u;
    shutdown_on_create=attached=0;
    stock_menu_ready=0;
    record_busy=0;
    bootdiag_ar=bootdiag_src=bootdiag_tms=bootdiag_diag_step=0u;
    bootdiag_writes=bootdiag_fail=0;
    memset(sizes, 0, sizeof(sizes));
    memset(mocks,0,sizeof(mocks));
    catalog_count = 1u; create_fail_mask = stall_mask = fault_mask = clock_ms = entry_waits = start_order_n = 0u;
    for (uint32_t i = 0u; i < MOCK_LIMIT; ++i) {
        snprintf(entries[i].id,sizeof(entries[i].id),"p%u",(unsigned)i);
        snprintf(entries[i].file,sizeof(entries[i].file),"p%u.wlm",(unsigned)i);
        entries[i].entry_abi = FX_MODULE_ENTRY_SERVICES;
    }
}

static uint32_t status(void) { assert(port); return atomic_load_explicit(&port->journal_status, memory_order_acquire); }

int main(int argc, char **argv) {
    assert(argc == 3);
    for (int i = 1; i <= 2; ++i) {
        FILE *in = fopen(argv[i], "rb");
        assert(in && fread(records[i], 1u, FX_STARTUP_RECORD, in) == FX_STARTUP_RECORD && fgetc(in) == EOF);
        assert(fclose(in) == 0);
    }
    uint8_t on_cfg[FX_STARTUP_RECORD];
    memcpy(on_cfg,records[2],sizeof(on_cfg));
    reset();
    mounted = 0;
    assert(fx_z63_card_port_attach() == FX_TIMEOUT && !port && opens == 0u);
    mounted = 1;
    notify_ready = 1;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_OFF);
    assert(opens == 3u && reads == 0u && menu_calls == 1u);
#else
    /* No-guard default: zero journal card I/O at boot; AUTO stays enabled. */
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ON);
    assert(opens == 0u && reads == 0u && removes == 0u && settings_resumes == 1u);
    event(FX_BOOT_APP_READY);
    assert(menu_calls == 1u);
#endif

    reset();
    sizes[1] = sizes[2] = FX_STARTUP_RECORD;
    event(FX_BOOT_APP_READY);
    FxZ63PortState *initial = port;
    assert(initial && status() == FX_Z63_JOURNAL_UNCHECKED);
    assert(fx_z63_card_port_attach() == FX_OK && port == initial && status() == FX_Z63_JOURNAL_ON);
#if FX_Z63_BOOT_GUARD
    assert(port->startup.slot == 1u && closes == 2u && reads == 10u);
#else
    assert(opens == 0u && reads == 0u && closes == 0u && !port->startup.owned);
#endif

    reset();
    records[0][0] = 'x';
    sizes[0] = 1u;
    sizes[2] = FX_STARTUP_RECORD;
    /* A left-over flag from a boot that never reached clean shutdown. */
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ABNORMAL);
    assert(!(port->startup.desired & FX_STARTUP_AUTO) && opens == 3u && closes == 2u);
#else
    /* No guard: leftover/damaged flag is never opened, read, or deleted; AUTO stays on. */
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ON);
    assert(port->startup.desired & FX_STARTUP_AUTO);
    assert(opens == 0u && reads == 0u && removes == 0u && sizes[0] == 1u);
#endif

    reset();
    sizes[2] = FX_STARTUP_RECORD + 1u;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_INVALID);
#else
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ON && opens == 0u);
#endif
    event(FX_BOOT_APP_READY);
    assert(menu_calls == 1u);

    reset();
    deny_open = 1;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_IO);
    assert(opens == 1u && closes == 0u);
#else
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ON && opens == 0u);
#endif

    reset();
    sizes[0] = 1u;
    fail_close = 1;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_CLOSE);
    assert(opens == 1u && closes == 1u);
#else
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ON && opens == 0u && closes == 0u);
#endif

    reset();
    sizes[0] = 1u;
    abort_read = 1;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach() == FX_INTERRUPTED && status() == FX_Z63_JOURNAL_UNCHECKED);
    assert(opens == 1u && reads == 1u && closes == 1u);
    event(FX_BOOT_APP_READY);
    assert(menu_calls == 0u);
#else
    assert(fx_z63_card_port_attach() == FX_OK && status() == FX_Z63_JOURNAL_ON);
    assert(opens == 0u && reads == 0u && closes == 0u && removes == 0u);
#endif

    reset();window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
    assert(fx_z63_card_port_attach()==FX_OK && !claimed && !writes && !starts);

    reset();guard=window=catalog=closing=1;sizes[2]=FX_STARTUP_RECORD;
    assert(fx_z63_card_port_attach()==FX_OK && !claimed && !writes && !starts);

    reset();guard=window=1;sizes[2]=FX_STARTUP_RECORD;
    assert(fx_z63_card_port_attach()==FX_OK && claimed && closing && !writes && !starts && !confirmed);

    reset();guard=window=catalog=wrong_flag=1;sizes[2]=FX_STARTUP_RECORD;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach()==FX_OK && writes==1u && !starts && !confirmed);
#else
    /* No guard: flag is never touched or written; plugins start immediately. */
    assert(fx_z63_card_port_attach()==FX_OK && writes==0u && starts==1u && confirmed);
    assert(!port->startup.owned);
#endif
    event(FX_BOOT_SHUTDOWN);
#if FX_Z63_BOOT_GUARD
    assert(!removes && sizes[0]==FX_STARTUP_RECORD);
#else
    assert(!removes && sizes[0]==0u);
#endif
    assert(arm_removes==0u);

    reset();guard=window=catalog=close_during_launch=1;sizes[2]=FX_STARTUP_RECORD;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach()==FX_OK && writes==1u && starts==1u && !confirmed);
#else
    assert(fx_z63_card_port_attach()==FX_OK && writes==0u && starts==1u && !confirmed);
#endif
    event(FX_BOOT_SHUTDOWN);
#if FX_Z63_BOOT_GUARD
    assert(!removes && sizes[0]==FX_STARTUP_RECORD);
#else
    assert(!removes && sizes[0]==0u);
#endif

    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
#if FX_Z63_BOOT_GUARD
    assert(fx_z63_card_port_attach()==FX_OK && writes==1u && starts==1u && confirmed);
#else
    assert(fx_z63_card_port_attach()==FX_OK && writes==0u && starts==1u && confirmed);
#endif
    assert(fx_card_port_close_start_window()==FX_OK && claimed && confirmed && closing);
    closing=1;
    assert(!fx_z63_port_can_start_workers() && fx_z63_port_admits_modules());
    event(FX_BOOT_SHUTDOWN);
    /* Deferred uninstall: ev=8 pauses card writes, bypasses Loader ABORT,
     * and leaves module admission / menu intact until ev=15/17/PD_POLL. */
    assert(fx_z63_port_admits_modules() && test_stock_direct_calls == 1u && !test_menu_uninstall_calls);
    assert(removes == 0u);
    event(15u);
    assert(!fx_z63_port_admits_modules() && test_menu_uninstall_calls == 1u);
#if FX_Z63_BOOT_GUARD
    assert(removes==1u && !sizes[0]);
#else
    assert(removes==0u);
#endif
    assert(fx_z63_data_service_guard_active());

    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed);
    /* APP_READY boot record: one line per plugin plus the journal/media header. */
    assert(fx_z63_boot_record_write(port)==FX_OK && bootrec_writes==1u);
#if FX_Z63_BOOT_GUARD
    assert(strstr(bootrec,"unclean=0 journal=2 flag_owned=1"));
#else
    assert(strstr(bootrec,"unclean=0 journal=2 flag_owned=0"));
#endif
    assert(strstr(bootrec,"media_removed=0 card_io_rejected="));
    assert(strstr(bootrec,"workers=1"));
    assert(strstr(bootrec,"p0.wlm phase=active result=0 entered=1 load_ms=0 stage_ms=0"));
    assert(!strchr(bootrec,'\n') || strstr(bootrec,"\r\n"));
    assert(bootrec_len==strlen(bootrec) && bootrec_len<1024u);
    /* APP_READY only raises the pending bits; the settings worker's tick
     * writes the boot record once and clears them. */
    atomic_store(&port->boot_files_pending,2u);
    fx_z63_startup_maintenance(port);
    assert(bootrec_writes==2u && !atomic_load(&port->boot_files_pending));
    fx_z63_startup_maintenance(port);
    assert(bootrec_writes==2u);
    /* The timing files retry the same way. */
    timing_fail=1;
    atomic_store(&port->boot_files_pending,1u);
    fx_z63_startup_maintenance(port);
    assert(atomic_load(&port->boot_files_pending)==1u);
    timing_fail=0;
    fx_z63_startup_maintenance(port);
    assert(!atomic_load(&port->boot_files_pending) && timing_writes>=1);
    /* A failed write comes back on the next tick, bounded to 32 retries. */
    bootrec_fail_write=1;
    atomic_store(&port->boot_files_pending,2u);
    atomic_store(&port->boot_files_retry,0u);
    fx_z63_startup_maintenance(port);
    assert(atomic_load(&port->boot_files_pending)==2u && atomic_load(&port->boot_files_retry)==1u);
    bootrec_fail_write=0;
    fx_z63_startup_maintenance(port);
    assert(!atomic_load(&port->boot_files_pending) && bootrec_writes==3u);
    bootrec_fail_write=1;
    atomic_store(&port->boot_files_pending,2u);
    for(int i=0;i<40;++i) fx_z63_startup_maintenance(port);
    assert(!atomic_load(&port->boot_files_pending) && atomic_load(&port->boot_files_retry)==33u);
    bootrec_fail_write=0;
    atomic_store(&port->catalog_lock,1u);
    release_catalog_after=2u;
    event(15u);
#if FX_Z63_BOOT_GUARD
    assert(shutdown_waits==52u && removes==1u && !sizes[0]);
#else
    assert(shutdown_waits==52u && removes==0u);
#endif
    release_catalog_after=0u;

    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed);
    atomic_store(&port->catalog_lock,1u);
    event(15u);
#if FX_Z63_BOOT_GUARD
    assert(shutdown_waits==150u && !removes && sizes[0]==FX_STARTUP_RECORD);
#else
    assert(shutdown_waits==150u && !removes && sizes[0]==0u);
#endif

    reset();guard=window=catalog=shutdown_during_confirm=1;sizes[2]=FX_STARTUP_RECORD;
    assert(fx_z63_card_port_attach()==FX_INTERRUPTED && confirmed);
    assert(removes==0u);
    event(15u);
#if FX_Z63_BOOT_GUARD
    assert(removes==1u && !sizes[0]);
#else
    assert(removes==0u && !sizes[0]);
#endif

#if FX_Z63_BOOT_GUARD
    reset();
    event(FX_BOOT_APP_READY);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_STATE);
    assert(fx_z63_card_port_attach()==FX_OK && status()==FX_Z63_JOURNAL_OFF && settings_resumes==1u);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_STATE);
    attached=1;
    guard=window=catalog=1;
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_BUSY);
    assert(!writes && !starts);
    run_settings();
    assert(status()==FX_Z63_JOURNAL_NEXT_ON && writes==1u && !starts && !sizes[0]);

    reset();guard=window=catalog=1;sizes[1]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && status()==FX_Z63_JOURNAL_ON && starts==1u && confirmed);
    uint8_t current_flag[FX_STARTUP_RECORD];
    memcpy(current_flag,records[0],sizeof(current_flag));
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    run_settings();
    assert(status()==FX_Z63_JOURNAL_NEXT_OFF && writes==2u && !removes && sizes[2]==FX_STARTUP_RECORD);
    assert(!memcmp(current_flag,records[0],sizeof(current_flag)));
    event(15u);
    assert(removes==1u && !sizes[0]);
    reset();guard=window=catalog=1;sizes[1]=sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && status()==FX_Z63_JOURNAL_OFF && !starts);

    reset();
    assert(attach()==FX_OK && status()==FX_Z63_JOURNAL_OFF);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    memcpy(records[2],on_cfg,sizeof(on_cfg));
    sizes[2]=FX_STARTUP_RECORD;
    run_settings();
    assert(status()==FX_Z63_JOURNAL_NEXT_ON && !writes && !removes);

    reset();sizes[1]=FX_STARTUP_RECORD + 1u;
    assert(attach()==FX_OK && status()==FX_Z63_JOURNAL_INVALID);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_STATE);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_RESET)==FX_OK);
    run_settings();
    assert(status()==FX_Z63_JOURNAL_OFF && removes==1u && writes==1u && sizes[1]==FX_STARTUP_RECORD);

    reset();sizes[0]=1u;sizes[1]=FX_STARTUP_RECORD + 1u;
    assert(attach()==FX_OK && status()==FX_Z63_JOURNAL_INVALID);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_RESET)==FX_OK);
    run_settings();
    /* Reset reads the card afresh (not through inspect), so it still reports
     * the left-over flag in both builds. */
    assert(status()==FX_Z63_JOURNAL_ABNORMAL && removes==1u && writes==1u && sizes[0]==1u);

    reset();sizes[1]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && status()==FX_Z63_JOURNAL_OFF);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_RESET)==FX_STATE);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    fail_close=1;
    run_settings();
    assert(status()==FX_Z63_JOURNAL_CLOSE && !writes && !removes);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_STATE);

    reset();
    assert(attach()==FX_OK);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    shutdown_on_create=1;
    test_sys_state = 2; test_sys_pend = 1; test_sys_pd = 0;
    run_settings();
    assert(fx_z63_port_shutdown_pending() && !writes && !removes && closes==1u && current<0);
    event(15u);
    assert(aborted && !writes && !removes);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_STATE);
    reset();
    assert(attach()==FX_OK);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    test_sys_state = 2; test_sys_pend = 1; test_sys_pd = 0;
    event(FX_BOOT_SHUTDOWN);
    run_settings();
    assert(!writes && !removes && !closes);

    reset();
    assert(attach()==FX_OK && opens==3u);
    assert(fx_z63_startup_settings_request(port,FX_Z63_SETTINGS_TOGGLE)==FX_OK);
    mounted=0;
    run_settings();
    assert(status()==FX_Z63_JOURNAL_IO && opens==3u && !writes && !removes && !closes);
#endif
    /* Plugin fault isolation: one create failure must not stop the others. */
    FxZ63PluginResult plugin;
    reset();guard=window=catalog=1;catalog_count=3u;create_fail_mask=2u;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && starts==3u && confirmed);
    assert(fx_z63_plugin_result_count(port)==3u && atomic_load(&port->worker_count)==3u && !port->workers[1]);
    assert(fx_z63_plugin_result_get(port,0u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ENTERED && plugin.result==FX_OK &&
           plugin.phase==FX_Z63_WORKER_ACTIVE && !strcmp(plugin.name,"p0.wlm"));
    assert(fx_z63_plugin_result_get(port,1u,&plugin) && plugin.stage==FX_Z63_PLUGIN_CREATE_FAILED && plugin.result==FX_IO &&
           plugin.phase==FX_Z63_WORKER_STOPPED && !strcmp(plugin.name,"p1.wlm") &&
           plugin.fail.kind==FX_Z63_PLUGIN_FAIL_TASK_CREATE && plugin.fail.native==UINT32_MAX && plugin.fail.created==1u);
    assert(fx_z63_plugin_result_get(port,2u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ENTERED &&
           !mocks[0].stop && !mocks[2].stop);
    assert(!fx_z63_plugin_result_get(port,3u,&plugin));
    event(15u);
#if FX_Z63_BOOT_GUARD
    assert(removes==1u && !sizes[0]);
#else
    assert(removes==0u);
#endif

    /* A plugin that faults is isolated alone and no longer holds the shutdown flag. */
    reset();guard=window=catalog=1;catalog_count=2u;fault_mask=2u;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed);
    assert(fx_z63_plugin_result_get(port,1u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ISOLATED &&
           plugin.result==FX_INTEGRITY && plugin.phase==FX_Z63_WORKER_FAULT && mocks[1].stop);
    assert(fx_z63_plugin_result_get(port,0u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ENTERED &&
           mocks[0].phase==FX_Z63_WORKER_ACTIVE && !mocks[0].stop);
    event(15u);
#if FX_Z63_BOOT_GUARD
    assert(removes==1u && !sizes[0]);
#else
    assert(removes==0u);
#endif

    /* Late plugins share one budget instead of stacking per-worker timeouts,
     * and are stopped on their own once it runs out. */
    reset();guard=window=catalog=1;catalog_count=3u;stall_mask=5u;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed && entry_waits==5000u);
    assert(fx_z63_plugin_result_get(port,0u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ISOLATED &&
           plugin.result==FX_TIMEOUT && plugin.elapsed_ms>=25000u && mocks[0].stop);
    assert(fx_z63_plugin_result_get(port,2u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ISOLATED &&
           plugin.result==FX_TIMEOUT && plugin.elapsed_ms==25000u && mocks[2].stop);
    assert(fx_z63_plugin_result_get(port,1u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ENTERED &&
           plugin.elapsed_ms<25000u && mocks[1].phase==FX_Z63_WORKER_ACTIVE && !mocks[1].stop);
    event(15u);
#if FX_Z63_BOOT_GUARD
    assert(removes==1u && !sizes[0]);
#else
    assert(removes==0u);
#endif

    /* Only when no plugin entered is the whole activation a failure. */
    reset();guard=window=catalog=1;catalog_count=2u;fault_mask=3u;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && !confirmed);
    assert(fx_z63_plugin_result_get(port,0u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ISOLATED &&
           fx_z63_plugin_result_get(port,1u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ISOLATED);
    event(FX_BOOT_SHUTDOWN);
#if FX_Z63_BOOT_GUARD
    assert(!removes && sizes[0]==FX_STARTUP_RECORD);
#else
    assert(!removes && sizes[0]==0u);
#endif
    assert(!fx_z63_plugin_result_count(0) && !fx_z63_plugin_result_get(0,0u,&plugin));
    /* The debug bridge starts first and keeps running while another plugin faults. */
    reset();guard=window=catalog=1;catalog_count=3u;fault_mask=2u;sizes[2]=FX_STARTUP_RECORD;
    strcpy(entries[2].id,"dbgbrdg");strcpy(entries[2].file,"dbgbrdg.wlm");
    assert(attach()==FX_OK && confirmed && start_order_n==3u);
    assert(start_order[0]==1u && start_order[1]==2u && start_order[2]==3u);
    assert(fx_z63_plugin_result_get(port,0u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ENTERED &&
           !strcmp(plugin.name,"dbgbrdg.wlm") && mocks[0].phase==FX_Z63_WORKER_ACTIVE && !mocks[0].stop);
    assert(fx_z63_plugin_result_get(port,1u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ISOLATED &&
           !strcmp(plugin.name,"p0.wlm"));
    assert(fx_z63_plugin_result_get(port,2u,&plugin) && plugin.stage==FX_Z63_PLUGIN_ENTERED &&
           !strcmp(plugin.name,"p1.wlm"));

    /* Media events are forwarded exactly once, slot-qualified, and remain
     * fail-closed across the interval before Port state exists. */
    reset();
    dispatch_calls = 0u;
    short_event(1u);
    assert(dispatch_calls == 1u && !fx_z63_port_media_removed());
    dispatch_calls = 0u;
    assert(fx_z63_card_port_dispatch(0, 1u) == 43u && dispatch_calls == 1u);
    event_slot(24u, 0u);
    assert(!port && fx_z63_port_media_removed());
    event_slot(23u, 1u);
    assert(fx_z63_port_media_removed());
    event_slot(25u, 1u);
    assert(fx_z63_port_media_removed());
    event(FX_BOOT_APP_READY);
    assert(port && fx_z63_port_media_removed() &&
           atomic_load(&port->media_epoch) == 1u &&
           atomic_load(&port->media_first_error) == UINT32_C(0x80005010));
    mock_worker = (FxZ63ModuleWorker){FX_Z63_WORKER_ACTIVE, 1u, 0u, FX_OK, "media.wlm"};
    mock_workers[0] = &mock_worker;
    port->workers = mock_workers;
    atomic_store(&port->worker_count, 1u);
    const uint32_t forwarded = dispatch_calls;
    event_slot(25u, 0u);
    assert(dispatch_calls == forwarded + 1u && !fx_z63_port_media_removed() &&
           atomic_load(&port->media_epoch) == 2u &&
           mock_worker.phase == FX_Z63_WORKER_ACTIVE);
    event_slot(24u, 1u);
    assert(!fx_z63_port_media_removed());
    event_slot(26u, 0u);
    assert(fx_z63_port_media_removed() && mock_worker.phase == FX_Z63_WORKER_STOPPED);
    event_slot(28u, 0u);
    assert(fx_z63_port_media_removed() && mock_worker.phase == FX_Z63_WORKER_STOPPED);
    event_slot(25u, 0u);
    assert(!fx_z63_port_media_removed() && atomic_load(&port->media_epoch) == 4u);
    event_slot(27u, 0u);
    assert(fx_z63_port_media_removed() && atomic_load(&port->media_epoch) == 5u);
    event_slot(25u, 0u);
    assert(!fx_z63_port_media_removed() && atomic_load(&port->media_epoch) == 6u);
    port->workers = 0;
    reset();

    /* Port-judged APP_READY (ar_src=4): raised from the settings worker with
     * no user action and no stock APP_READY event, once the card is attached,
     * activation has finished and the stock menu roots are published. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed && !menu_calls && !bootdiag_src);
    /* Not attached (attach() reported other than OK) never raises it. */
    {
        uint32_t seen[4]={1u,1u,1u,1u};
        reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;stock_menu_ready=1;
        assert(fx_z63_card_port_attach()==FX_OK && !attached);
        for(int i=0;i<50;++i) fx_z63_startup_maintenance(port);
        assert(!bootdiag_src && !menu_calls);
        fx_z63_port_sysc_seen(seen);
        assert(!seen[0] && !seen[1] && !seen[2] && !seen[3] && fx_z63_port_sysc_event_count()==0u);
    }
    /* Attached and plugins active, but the stock menu is not up yet: the
     * gate stays shut across many ticks (a condition, not a timeout). */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed);
    for(int i=0;i<200;++i) fx_z63_startup_maintenance(port);
    assert(!bootdiag_src && !menu_calls && !atomic_load(&port->app_ready));
    /* Recording active (movie_state != 0): even with stock menu up, ar_src=4
     * stays shut until recording ends. */
    stock_menu_ready=1;record_busy=1;
    for(int i=0;i<50;++i) fx_z63_startup_maintenance(port);
    assert(!bootdiag_src && !menu_calls && !atomic_load(&port->app_ready));
    record_busy=0;
    /* The stock roots come up: the very next tick raises APP_READY and the
     * menu installs without any Setup page being opened. */
    stock_menu_ready=1;
    bootdiag_writes=timing_writes=0;
    fx_z63_startup_maintenance(port);
    assert(bootdiag_src==4u && bootdiag_ar==1u && atomic_load(&port->app_ready) && menu_calls==1u);
    /* The same tick flushes the boot files (bits 1|2|4|8), as after the
     * stock event. */
    assert(atomic_load(&port->boot_files_pending)==0u && timing_writes==1);
    /* Exactly once: later ticks never re-run the handler. */
    menu_calls=0;
    for(int i=0;i<20;++i) fx_z63_startup_maintenance(port);
    assert(!menu_calls && bootdiag_src==4u && timing_writes==1);
    /* A stock APP_READY that arrives later is ignored, the source stays 4. */
    event(FX_BOOT_APP_READY);
    assert(bootdiag_src==4u && menu_calls==0u);

    /* Media removed holds the gate even with everything else ready. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;stock_menu_ready=1;
    assert(attach()==FX_OK && confirmed);
    event_slot(24u,0u);
    for(int i=0;i<50;++i) fx_z63_startup_maintenance(port);
    assert(!bootdiag_src && !menu_calls);

    /* Sysc event record: the first 128 ids as a mask, for the DIAG line. */
    reset();
    {
        uint32_t seen[4]={0};
        /* Like the camera: the Port state exists (attach) before the events
         * that are to be judged arrive. */
        assert(attach()==FX_OK);
        short_event(20u);event_slot(25u,0u);short_event(7u);short_event(127u);short_event(128u);
        fx_z63_port_sysc_seen(seen);
        assert(seen[0]==((1u<<20)|(1u<<25)|(1u<<7)) && !seen[1] && !seen[2] &&
               seen[3]==(1u<<31) && fx_z63_port_sysc_event_count()==4u);
        /* The record is per boot: a fresh state starts it over. */
        reset();
        assert(attach()==FX_OK);
        fx_z63_port_sysc_seen(seen);
        assert(!seen[0] && !seen[3] && fx_z63_port_sysc_event_count()==0u);
    }
    /* A stock APP_READY before the roots are up installs nothing and the
     * worker retries the install on later ticks once they are. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;
    assert(attach()==FX_OK && confirmed);
    event(FX_BOOT_APP_READY);
    assert(bootdiag_src==1u && menu_calls==1u && atomic_load(&port->app_ready));
    /* Master off keeps the install gated even with retries. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;stock_menu_ready=1;
    assert(attach()==FX_OK && confirmed);
    atomic_store(&port->fenestra_master_on,0u);
    fx_z63_startup_maintenance(port);
    assert(bootdiag_src==4u && !menu_calls && !atomic_load(&port->menu));
    /* Master back on: the retry installs it on a later tick. */
    atomic_store(&port->fenestra_master_on,1u);
    fx_z63_startup_maintenance(port);
    assert(menu_calls==1u && atomic_load(&port->menu));
    /* The retry budget is bounded: past 256 ticks it stops trying. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;stock_menu_ready=1;
    assert(attach()==FX_OK && confirmed);
    atomic_store(&port->fenestra_master_on,0u);
    for(int i=0;i<300;++i) fx_z63_startup_maintenance(port);
    assert(bootdiag_src==4u && !menu_calls && atomic_load(&port->menu_retry_ticks)>256u);
    atomic_store(&port->menu_retry_ticks,300u);
    atomic_store(&port->fenestra_master_on,1u);
    fx_z63_startup_maintenance(port);
    assert(!menu_calls);

    /* Hot resume regression: repeated ev=11 -> ev=8 -> ev=12 -> ev=9 keeps
     * workers/menu alive, increments hot_resume_count, bypasses Loader ABORT,
     * and writes a fresh rotating PCT record on the next maintenance tick. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;stock_menu_ready=1;
    assert(attach()==FX_OK && confirmed);
    fx_z63_startup_maintenance(port);
    assert(atomic_load(&port->app_ready) && pct_writes == 1u);
    for (uint32_t c = 1u; c <= 3u; ++c) {
        test_sys_state = 2; test_sys_pend = 1; test_sys_pd = 0;
        short_event(11u);
        short_event(8u);
        assert(!aborted && fx_z63_port_admits_modules() && test_stock_direct_calls == c);
        assert(test_menu_uninstall_calls == 0u);
        test_sys_state = 3; test_sys_pend = 0;
        short_event(12u);
        short_event(9u);
        assert(!aborted && fx_z63_port_admits_modules() && fx_z63_port_hot_resume_count() == c);
        test_sys_state = 1;
        fx_z63_startup_maintenance(port);
        assert(pct_writes == 1u + c && pct_len > 0u && strstr(pct_buf, "kind=HOT_RESUME"));
    }
    /* Missed ev=12/9 cancel: SYSCTRL_STATE returning to 1 auto-recovers. */
    test_sys_state = 2; test_sys_pend = 1; test_sys_pd = 0;
    short_event(8u);
    assert(fx_z63_port_shutdown_pending());
    test_sys_state = 1; test_sys_pend = 0;
    fx_z63_startup_maintenance(port);
    assert(!fx_z63_port_shutdown_pending() && fx_z63_port_hot_resume_count() == 4u && !aborted);
    /* Missed ev=15/17 power-down-done: SYSCTRL_STATE=2 && PD_DONE=1 finalizes. */
    test_sys_state = 2; test_sys_pend = 1; test_sys_pd = 0;
    short_event(8u);
    test_sys_pd = 1;
    fx_z63_startup_maintenance(port);
    assert(aborted && test_menu_uninstall_calls == 1u && !fx_z63_port_admits_modules());
    /* ev=17 (BSWaitEnableSuspend) also finalizes once and unpublishes menu. */
    reset();guard=window=catalog=1;sizes[2]=FX_STARTUP_RECORD;stock_menu_ready=1;
    assert(attach()==FX_OK && confirmed);
    short_event(8u);
    short_event(17u);
    assert(aborted && test_menu_uninstall_calls == 1u && !fx_z63_port_admits_modules());
    return 0;
}
