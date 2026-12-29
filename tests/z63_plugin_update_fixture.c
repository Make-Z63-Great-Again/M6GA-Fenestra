#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "z63_features.h"
#include "port_bootpkg.h"
#include "fenestra_resources.h"

static FxPortState port;
static FxZ63FeatureState fs;
static FxStartupService startup;
static _Atomic(FxPortModuleWorker *) workers[2];
static _Atomic(FxPlatformOwner *) owners[2];
static FxResident *residents[2];
static const char *update;
static FILE *handles[2];
static unsigned app_ready, recording, opens, closes, allocations, corrupt, fail_close, revoke, phase, responded;
_Atomic uint32_t fx_port_media_lost, fx_port_format_state;
static uint64_t ticks;
static unsigned starts, stops, files, cursor;
#define fx_load_ticks_now() ticks
#define fx_load_frq_hz() 1000u
#include "z63_plugin_switch.c"
int fx_z63_app_ready(void) { return app_ready; }
uint32_t fx_z63_recording_phase(void) { return recording; }
uint32_t fxi_pc_plan_release(void) { return 0; }
uint64_t fx_z63_debug_session(void) { return 0; }
int fx_z63_debug_ctrl_quiesced(FxPortState *s) { return 1; }
int fx_z63_demand_allowed(FxZ63FeatureState *f, uint32_t slot) { return slot == 1 && f->gate.next_mask; }
int fx_card_port_card_mounted(void) { return 1; }
int fx_card_port_boot_aborted(void) { return 0; }
FxPortState *fx_port_state(void) { return &port; }
FxStartupService *fx_port_core_startup(FxPortState *s) { return &startup; }
FxCapacityRegistry *fx_port_core_capacity(FxPortState *s) { return NULL; }
FxFileObserver fx_capacity_file_observer(FxCapacityRegistry *c) { return (FxFileObserver){0}; }
void fx_port_refresh_core(FxPortState *s) {}
FxNativeMenu *fx_port_core_menu(FxPortState *s) { abort(); }
const FxPortHal *fx_port_hal(void) { abort(); }
int fx_port_worker_responded(const FxPortModuleWorker *w) { return responded; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { return w ? phase : FX_PORT_WORKER_EMPTY; }
int fx_port_nvm_guard_latch(void) { port.nvm_guard_latched=1; return FX_OK; }
FxResult fx_port_startup_health(void *s) { return FX_OK; }
int fx_z63_pixel_idle(FxPortState *s) { return 1; }
void fx_port_worker_unload(FxPortModuleWorker *w) {
    assert(phase==FX_PORT_WORKER_ACTIVE); phase=FX_PORT_WORKER_STOPPING; ++stops;
}
FxResult fx_port_worker_reclaim(FxPortModuleWorker *w, uint32_t *bytes) {
    assert(phase==FX_PORT_WORKER_QUIESCED); *bytes=4096; return FX_OK;
}
FxResult fx_port_start_deferred(FxPortState *s, uint32_t i, uint32_t t, FxDemandCheck v) {
    assert(i==0 && v(s,i,t) && (s->deferred_slots&1));
    ++starts; phase=FX_PORT_WORKER_ACTIVE; workers[i]=(FxPortModuleWorker *)&port;
    s->deferred_slots&=~1ull;
    if (s->boot_rows[i].staged) { fx_port_release(s->boot_rows[i].staged); s->boot_rows[i].staged=0; }
    return FX_OK;
}
void *fx_port_allocate(uint32_t n) { ++allocations; return malloc(n); }
void fx_port_release(void *p) { assert(p && allocations); --allocations; free(p); }
int fx_service_name(const char *n, uint32_t size, int file) { return !!n[0]; }
void fx_port_module_dir_path(char *p, uint32_t n) { strcpy(p,"PLUGINS"); }
void fx_port_module_file_path(char *p, uint32_t n, const char *f) { strcpy(p,f); }
uint32_t test_card_dir_open(const char *p, int32_t *fd) { cursor=0; *fd=3; return 0; }
uint32_t test_card_dir_close(int32_t fd) { assert(fd==3); return 0; }
uint32_t test_dir_next(int32_t fd, void *out) {
    if (cursor>=files) return 0x80000030u;
    const char *name=cursor++ ? "zed.wlm" : "pixshift.wlm";
    uint8_t *p=out;
    for (unsigned i=0; name[i]; ++i) p[14+2*i]=name[i];
    FILE *f=fopen(name,"rb"); assert(f && !fseek(f,0,SEEK_END));
    uint32_t n=(uint32_t)ftell(f); fclose(f); memcpy(p+0x218,&n,4); return 0;
}
int32_t test_card_open(const char *path, uint32_t flags, uint32_t attr) {
    if (!strcmp(path,"pixshift.wlm") || !strcmp(path,"zed.wlm")) {
        handles[1]=fopen(path,"rb"); assert(handles[1]); ++opens; return 1;
    }
    int fd = !strcmp(path, "B:\\FENESTRA\\UPDATE.BIN");
    assert(!flags && !attr && (fd || !strcmp(path, "B:\\FENESTRA\\BOOTPKG.BIN")));
    if (fd && !update) return (int32_t)0x80000010;
    handles[fd] = fopen(fd ? update : "BOOTPKG.BIN", "rb");
    assert(handles[fd]); ++opens; return fd;
}
uint32_t test_card_close(int32_t fd) {
    assert(!fclose(handles[fd])); ++closes;
    if (fd && revoke) fs.gate.next_mask = 0;
    return fd && fail_close;
}
uint32_t test_card_read(int32_t fd, void *out, uint32_t n, uint32_t *got) {
    *got = (uint32_t)fread(out, 1, n, handles[fd]);
    if (fd && corrupt && ftell(handles[fd]) > 1176 && *got) ((uint8_t *)out)[*got - 1] ^= 1;
    return 0;
}
static uint32_t seek64(int32_t fd, int64_t off, uint32_t whence, uint64_t *pos) {
    assert(!fseek(handles[fd], (long)off, whence == FX_SEEK_END ? SEEK_END : SEEK_SET));
    *pos = (uint64_t)ftell(handles[fd]); return 1;
}
const FxPlatform *fx_port_platform(void) {
    static const FxNamedBinding seek = {.name="camera.card.seek64", .kind=FX_BIND_FUNCTION,
        .abi=FX_CALL_U64_8, .address=(uintptr_t)seek64};
    static FxPlatform platform = {.count=1, .bindings=&seek};
    for (unsigned i=0; i<32; ++i) platform.identity[i]=(uint8_t)i;
    return &platform;
}
static void check(uint32_t want) {
    fs.update_status = Z63_UPDATE_REQUEST;
    fx_z63_update_tick(&port, &fs);
    assert(fs.update_status == want && opens == closes && allocations == !!port.update_data);
}
int main(void) {
    port.workers=workers; port.owners=owners; port.residents=residents; port.capacity=2;
    port.feature_state=&fs; port.static_gates=port.boot_settled=port.nvm_guard_latched=1;
    port.phase=2; startup.phase=FX_STARTUP_RUNNING; port.deferred_slots=port.reclaim_slots=1;
    fs.gate.master_on=fs.gate.booted=fs.gate.next_mask=1;
    fs.menu2.catalog_count=2; fs.menu2.boot_bits[1]=1; fs.gate.catalog_mask=3;
    strcpy(port.boot_rows[0].id,"pixshift"); strcpy(port.boot_rows[1].id,"zed");
    FILE *f=fopen("BOOTPKG.BIN","rb"); assert(f && fread(port.retained_header,1,128,f)==128); fclose(f);
    check(Z63_UPDATE_BUSY); app_ready=recording=1; check(Z63_UPDATE_BUSY); assert(!opens);
    recording=0; check(Z63_UPDATE_MISSING);
    update="BOOTPKG.BIN"; check(Z63_UPDATE_SAME);
    update="trigger.bin"; check(Z63_UPDATE_INVALID);
    update="both.bin"; check(Z63_UPDATE_RESTART);
    update="caps.bin"; check(Z63_UPDATE_RESTART);
    port.retained_header[72] ^= 1; check(Z63_UPDATE_INVALID); port.retained_header[72] ^= 1;
    update="next.bin"; corrupt=1; check(Z63_UPDATE_INVALID);
    corrupt=0; fail_close=1; check(Z63_UPDATE_INVALID);
    fail_close=0; revoke=1; check(Z63_UPDATE_BUSY); assert(!port.update_data);
    revoke=0; fs.gate.next_mask=1; check(Z63_UPDATE_STAGED);
    uint8_t *saved=port.update_data; assert(saved && port.update_slot==1);
    check(Z63_UPDATE_STAGED); assert(port.update_data==saved);
    port.deferred_slots=0; workers[0]=(FxPortModuleWorker *)&port;
    phase=FX_PORT_WORKER_ACTIVE; responded=1;
    check(Z63_UPDATE_WAIT); assert(port.update_data==saved);
    fx_z63_update_tick(&port,&fs); assert(fs.update_status==Z63_UPDATE_WAIT);
    phase=FX_PORT_WORKER_QUIESCED; port.deferred_slots=1; responded=0;
    fx_z63_update_tick(&port,&fs); assert(fs.update_status==Z63_UPDATE_STAGED);
    update="caps.bin"; check(Z63_UPDATE_RESTART); assert(port.update_data==saved);
    fs.update_status=Z63_UPDATE_STAGED; port.deferred_slots=0; port.update_started=1;
    phase=FX_PORT_WORKER_ACTIVE;
    fx_z63_update_tick(&port,&fs); assert(fs.update_status==Z63_UPDATE_LOADING);
    responded=1; fx_z63_update_tick(&port,&fs); assert(fs.update_status==Z63_UPDATE_LOADED);
    phase=FX_PORT_WORKER_FAULT; fx_z63_update_tick(&port,&fs); assert(fs.update_status==Z63_UPDATE_FAILED);
    update="BOOTPKG.BIN"; check(Z63_UPDATE_RESTART); assert(port.update_data==saved);
    phase=FX_PORT_WORKER_QUIESCED; port.deferred_slots=1; check(Z63_UPDATE_STAGED);
    assert(!port.update_data && !allocations);
    /* Start with no eager workers. A disabled replacement stays off. */
    port.update_slot=0; port.nvm_guard_latched=0; workers[0]=0; fs.switch_pending=1;
    ticks=1; app_ready=0; fx_z63_switch_tick(&port,&fs); assert(!starts);
    app_ready=1; fx_z63_switch_tick(&port,&fs); assert(starts==1 && port.nvm_guard_latched);
    fx_z63_switch_tick(&port,&fs); assert(!fs.switch_pending && fs.menu2.boot_mask==1);
    update=0; files=2; fs.update_status=Z63_UPDATE_REQUEST;
    fx_z63_update_tick(&port,&fs);
    assert(fs.update_status==Z63_UPDATE_LOADING && fs.reload_slots==1 && allocations==1);
    assert(port.boot_rows[1].loose.bytes && !port.boot_rows[1].staged && !workers[1]);
    fx_z63_switch_tick(&port,&fs); ticks+=300; fx_z63_switch_tick(&port,&fs);
    assert(stops==1 && fs.switch_stopping==1);
    phase=FX_PORT_WORKER_QUIESCED; fx_z63_switch_tick(&port,&fs);
    fx_z63_switch_tick(&port,&fs); fx_z63_switch_tick(&port,&fs); fx_z63_update_tick(&port,&fs);
    assert(starts==2 && fs.reclaimed_bytes==4096 && !allocations && fs.update_status==Z63_UPDATE_LOADED);
    check(Z63_UPDATE_SAME);
    /* The disabled candidate is re-read and pinned to the digest chosen by the click. */
    for (unsigned bad=0; bad<2; ++bad) {
        FxBootPkg pkg; FxDiscoveredModule entry;
        assert(!fx_port_bootpkg_reopen(&pkg,fx_port_platform()->identity,(FxFileObserver){0},port.retained_header));
        port.boot_rows[1].loose.digest[0]^=bad;
        assert(fx_port_bootpkg_selected(&pkg,&port,1,0,&entry)==(bad ? FX_INTEGRITY : FX_OK));
        port.boot_rows[1].loose.digest[0]^=bad;
        fx_port_bootpkg_release(&pkg); assert(!allocations);
    }
    fs.gate.next_mask=0; fs.switch_pending=1;
    fx_z63_switch_tick(&port,&fs); ticks+=300; fx_z63_switch_tick(&port,&fs);
    phase=FX_PORT_WORKER_QUIESCED; fx_z63_switch_tick(&port,&fs);
    assert(stops==2 && !fs.menu2.boot_mask && !fs.switch_pending && fs.reclaimed_bytes==8192);
    fs.gate.next_mask=1; fs.switch_pending=1; fx_z63_switch_tick(&port,&fs);
    assert(starts==3 && opens==closes);
    fx_z63_switch_tick(&port,&fs);
    /* ON during STOP must wait for the old session and then launch exactly once. */
    fs.gate.next_mask=0; fs.switch_pending=1;
    fx_z63_switch_tick(&port,&fs); ticks+=300; fx_z63_switch_tick(&port,&fs);
    fs.gate.next_mask=1; fx_z63_switch_tick(&port,&fs);
    assert(stops==3 && starts==3 && fs.switch_pending && fs.switch_stopping);
    phase=FX_PORT_WORKER_QUIESCED; fx_z63_switch_tick(&port,&fs);
    fx_z63_switch_tick(&port,&fs); fx_z63_switch_tick(&port,&fs);
    assert(starts==4 && !fs.switch_pending && !fs.switch_stopping && fs.menu2.boot_mask==1);
    /* A stalled STOP must never release or replace a live session. */
    fs.gate.next_mask=0; fs.switch_pending=1;
    fx_z63_switch_tick(&port,&fs); ticks+=300; fx_z63_switch_tick(&port,&fs);
    ticks+=3100; fx_z63_switch_tick(&port,&fs);
    assert(fs.isolated_slots==1 && fs.switch_failed==1 && fs.reclaim_count==3 && starts==4);
    /* A live ON arms the same retouch entry as boot. Do not allocate until a click. */
    fs.isolated_slots=fs.switch_failed=0; fs.catalog_pixel=1; fs.catalog_reclaim=1;
    fs.gate.next_mask=1; fs.gate.enabled_mask=fs.menu2.boot_mask=0;
    port.deferred_slots=port.reclaim_slots=0; workers[0]=0;
    fs.switch_pending=1; fx_z63_switch_tick(&port,&fs);
    assert(starts==4 && !fs.switch_pending && fs.pixel_slot==1 && fs.pixel_ticket==PX_IDLE);
    assert(fs.menu2.boot_mask==1 && fs.gate.enabled_mask==1 && fs.switch_enable==1);
    assert(port.deferred_slots==1 && port.reclaim_slots==1 && !workers[0]);
    fs.gate.next_mask=0; fs.switch_pending=1; fx_z63_switch_tick(&port,&fs);
    assert(!fs.switch_pending && !fs.switch_enable && !fs.gate.enabled_mask && !fs.menu2.boot_mask);
    workers[0]=(FxPortModuleWorker *)&port; phase=FX_PORT_WORKER_QUIESCED;
    fs.gate.next_mask=1; fs.switch_pending=1; fx_z63_switch_tick(&port,&fs);
    assert(starts==4 && fs.gate.enabled_mask==1 && !fs.switch_pending && port.deferred_slots==1);
    fs.scan_wait=fs.switch_pending=1; fx_z63_switch_tick(&port,&fs);
    assert(starts==5 && fs.pixel_ticket==PX_STARTED && !port.deferred_slots);
}
