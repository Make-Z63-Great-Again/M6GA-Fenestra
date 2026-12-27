#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "z63_features.h"
#include "fenestra_resources.h"

static FxPortState port;
static FxZ63FeatureState fs;
static FxStartupService startup;
static _Atomic(FxPortModuleWorker *) workers[2];
static _Atomic(FxPlatformOwner *) owners[2];
static FxResident *residents[2];
static const char *update;
static FILE *handles[2];
static unsigned ready, recording, opens, closes, allocations, corrupt, fail_close, revoke, phase, responded;
_Atomic uint32_t fx_port_media_lost;
int fx_z63_app_ready(void) { return ready; }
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
FxResult fx_port_start_deferred(FxPortState *s, uint32_t i, uint32_t t, FxDemandCheck v) { abort(); }
void *fx_port_allocate(uint32_t n) { ++allocations; return malloc(n); }
void fx_port_release(void *p) { assert(p && allocations); --allocations; free(p); }
int fx_service_name(const char *n, uint32_t size, int file) { return !!n[0]; }
void fx_port_module_dir_path(char *p, uint32_t n) { abort(); }
void fx_port_module_file_path(char *p, uint32_t n, const char *f) { abort(); }
uint32_t test_card_dir_open(const char *p, int32_t *fd) { abort(); }
uint32_t test_card_dir_close(int32_t fd) { abort(); }
int32_t test_card_open(const char *path, uint32_t flags, uint32_t attr) {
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
    FILE *f=fopen("BOOTPKG.BIN","rb"); assert(f && fread(port.retained_header,1,128,f)==128); fclose(f);
    check(Z63_UPDATE_BUSY); ready=recording=1; check(Z63_UPDATE_BUSY); assert(!opens);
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
}
