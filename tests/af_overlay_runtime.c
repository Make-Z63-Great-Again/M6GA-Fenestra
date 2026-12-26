/* Host-only C2.01 memory fixtures. Dispatch and rendering use the real services. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "services.h"
#include "platform/common/port_state.h"
#include "z63_ext_abi.h"
#include "af_overlay_addrs.h"
#include "af_firmware.h"
#include "ms_addrs.h"
#include "port_af_overlay.h"
#include "port_subjects.h"
#include "core/display_scene.h"

int fenestra_module_entry(const FxModuleServices *);

/* The dispatcher also references unrelated devices. */
#define fx_z63_af_overlay_service unused_af_stub
#include "z63_extra_service_stubs.h"
#undef fx_z63_af_overlay_service
#define UNUSED_SERVICE(n) const FxZ63ModuleService fx_z63_##n##_service = {0}
UNUSED_SERVICE(language); UNUSED_SERVICE(grid); UNUSED_SERVICE(shutter_sound);
UNUSED_SERVICE(orientation); UNUSED_SERVICE(power_status); UNUSED_SERVICE(highlight);
UNUSED_SERVICE(prefer); UNUSED_SERVICE(ui_theme); UNUSED_SERVICE(record_sound);
UNUSED_SERVICE(photo_finish); UNUSED_SERVICE(photo_log); UNUSED_SERVICE(stabilizer);
UNUSED_SERVICE(h265_rate); UNUSED_SERVICE(prores_grade); UNUSED_SERVICE(module_memory);
void fx_z63_stabilizer_tick(void) {}
void fx_z63_grid_tick(void) {}
void fx_z63_shutter_tick(void) {}
void fx_z63_rewrite_tick(void) {}
void fx_z63_rewrite_shutdown(void) {}
void fx_z63_stabilizer_layer(const void *p) { (void)p; }

static FxPortState port;
static uint8_t feature, ready, master = 1, movie, one = 1;
static uint32_t settings, reads, submits, change_crop;
static uint64_t clock_ticks;
FxPortState *fx_port_state(void) { port.feature_state = &feature; return &port; }
int fx_z63_app_ready(void) { return ready; }
int fx_card_port_boot_aborted(void) { return 0; }
int fx_z63_port_master_on(void) { return master; }
struct FxZ63FeatureState;
int fx_z63_gate_get_feature(struct FxZ63FeatureState *fs, uint32_t id) {
    assert(fs == port.feature_state && id == Z63_FEATURE_AF_SUBJECT_OVERLAY);
    return feature;
}
uint32_t fx_test_z63_af_overlay_stock_setting_get(uint32_t key) {
    assert(ready && feature && master);
    ++settings;
    switch (key) {
    case Z63_AF_OVL_FOCUS_KEY: return 2;
    case Z63_AF_OVL_AREA_KEY: case Z63_AF_OVL_SUBJECT_KEY: case Z63_PHOTO_KEY_DRIVE: return 1;
    case Z63_PHOTO_KEY_RELEASE: return 0;
    default: assert(0); return 0;
    }
}
uint64_t fx_test_ticks(void) { return clock_ticks += 240; }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t a, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)b; (void)w; assert(0); return FX_ARGUMENT;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *p, uint32_t b, uint32_t w) {
    assert(o && a && b && p);
    if (w) { assert(b == sizeof(Subject)); memcpy((void *)(uintptr_t)a, p, b); }
    else { assert(b <= 9 * sizeof(FxSceneCommand)); memcpy(p, (const void *)(uintptr_t)a, b); }
    return FX_OK;
}

/* A single completed tracking descriptor, one face, and an independent OSD layer. */
enum { WIDTH = 1024, HEIGHT = 682, TABLE = 0x10000 };
static uint8_t colour[WIDTH * HEIGHT * 2], alpha[WIDTH * HEIGHT];
static uint32_t rear[0x3200 / 4];
static uint16_t live_window[] = {0, 0, WIDTH, HEIGHT};
static uint64_t levels[8], table = TABLE;
static uint16_t digital[12], adc[18];
static _Alignas(8) uint8_t subjects[0x848 + 0x2e0], ring[0x1a8];
static void put(void *to, uint32_t v) { memcpy(to, &v, sizeof v); }
static void init_memory(void) {
    levels[4] = 0x01010101u; levels[7] = Z63_AF_TEMP_PROFILE;
    for (unsigned i = 0; i < 4; ++i) {
        digital[5 + i] = 400;
        for (unsigned j = 0; j < 3; ++j) adc[6*j + 1 + i] = 512;
    }
    put(ring, 1); put(ring + 4, 2);
    put(ring + 0xd0 + 0x28, 320); put(ring + 0xd0 + 0x36, 320 | (240u << 16));
    put(ring + 0xd0 + 0x50, 0x1234); /* Pixel access would fail the view check below. */
    put(subjects + AF_COUNT_AT, 1); put(subjects + AF_S_STATE, AF_VALID);
    put(subjects + AF_S_BIRTH, 9); put(subjects + AF_S_ID, 12);
    memset(subjects + AF_S_PART + 1, 0xff, SUBJECT_CLASSES - 1);
    uint8_t *part = subjects + 0x848;
    put(part + 0x2a0, 1); put(part + 0x298, 1);
    put(part + 0xd0, 160 | (120u << 16)); put(part + 0xd4, 80 | (100u << 16));
    rear[0x1200/4] = rear[0x2100/4] = rear[0x3100/4] = 3;
    rear[0x2200/4] = 6; rear[0x2204/4] = rear[0x2400/4] = WIDTH | (HEIGHT << 16);
    rear[0x2640/4] = 1; rear[0x2580/4] = WIDTH * 2; rear[0x25c0/4] = WIDTH;
    rear[0x2444/4] = rear[0x2504/4] = (uint32_t)(Z63_DS_BUS_MIN >> 32);
    rear[0x2500/4] = sizeof colour;
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    static const uint32_t setting = Z63_AF_OVL_SETTING_WORD, step = Z63_AF_TEMP_DIGITAL_WORD;
    static const uint32_t adc_step = Z63_AF_TEMP_ADC_WORD, level = Z63_AF_TEMP_LEVEL_WORD;
    static const uint32_t route = 0x14000000u, zero = 0, live = 2, id = 12;
    assert(ready && bytes && at != 0x1234);
#define VIEW(addr, obj) if (at == (addr)) { assert(bytes <= sizeof(obj)); return (const uint8_t *)&(obj); }
    VIEW(Z63_AF_OVL_STOCK_SETTING_GET, setting)
    VIEW(Z63_AF_TEMP_DIGITAL_STEP, step) VIEW(Z63_AF_TEMP_ADC_STEP, adc_step)
    VIEW(Z63_AF_TEMP_LEVEL_GET, level) VIEW(Z63_AF_TEMP_ENABLED, one)
    VIEW(Z63_AF_TEMP_LEVELS, levels) VIEW(Z63_AF_TEMP_DIGITAL, digital) VIEW(Z63_AF_TEMP_ADC, adc)
    VIEW(Z63_REC_START_SITE, route) VIEW(Z63_REC_STOP_SITE, route) VIEW(Z63_LAYER_SWITCH_SITE, route)
    VIEW(Z63_REC_RESOLVE_SITE, route) VIEW(Z63_REC_DRAIN_SITE, route)
    VIEW(Z63_REC_CANCEL_SITE, route) VIEW(Z63_REC_ERROR_SITE, route)
    VIEW(Z63_REC_H26X_WAIT_SITE, route) VIEW(Z63_REC_PRORES_WAIT_SITE, route)
    VIEW(Z63_GRID_MODE_ADDR, movie) VIEW(Z63_AF_TABLE_ADDR, table) VIEW(Z63_AF_RING_ADDR, ring)
    VIEW(TABLE, subjects) VIEW(Z63_AF_READY_ADDR, one) VIEW(AF_CURRENT, live) VIEW(AF_CURRENT + 4, id)
    VIEW(Z63_AF_REQUEST_ADDR + 0x188, zero) VIEW(Z63_AF_REQUEST_ADDR + 0x190, zero)
    VIEW(Z63_DS_SHOOTING_SCREEN, one) VIEW(Z63_DS_PIPE_STATE, live)
    VIEW(Z63_DS_DRAM_MIN, colour) VIEW(Z63_DS_DRAM_MIN + sizeof colour, alpha)
    if (at >= TABLE + 0x848 && at + bytes <= TABLE + sizeof subjects) return subjects + (at - TABLE);
    if (at >= Z63_DS_REAR && at + bytes <= Z63_DS_REAR + sizeof rear)
        return (const uint8_t *)rear + (at - Z63_DS_REAR);
    if (at >= Z63_DS_LV_WINDOW && at + bytes <= Z63_DS_LV_WINDOW + sizeof live_window)
        return (const uint8_t *)live_window + (at - Z63_DS_LV_WINDOW);
    if (at >= Z63_DS_WINDOWS && at < Z63_DS_WINDOWS + 120) return (const uint8_t *)&zero;
    assert(0); return 0;
}

static FxServiceExchange ex;
static FxServiceModule api;
static FxPlatformOwner af = {.owner = 1, .generation = 2}, other = {.owner = 2, .generation = 1};
static uint64_t cookie[FX_Z63_MS_END];
static FxResult resource(FxPlatformOwner *o, uint32_t id, uint32_t op, uint64_t token, uint64_t *c,
                         FxServiceRequest *q, FxServiceReply *r) {
    FxNamedBinding binding = {.bytes = id};
    return fx_z63_module_service_resource(0, op, &binding, o, token, c, q, r);
}
static void step(unsigned count) {
    while (count--) {
        api.time_ms += 5;
        clock_ticks = api.time_ms * 24000;
        const uint16_t age = (uint16_t)(4 | ((api.time_ms / 1000 % 4) << 8));
        digital[10] = adc[0] = adc[6] = adc[12] = age;
        put(ring + 8, (uint32_t)(1 + api.time_ms / 40));
        fx_z63_module_services_tick();
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == ex.reply.sequence) continue;
        assert(q->operation == FX_S_PLATFORM);
        FxServiceReply *r = &ex.reply;
        *r = (FxServiceReply){.sequence = q->sequence};
        uint32_t id = (uint32_t)q->arg[1];
        if (q->arg[0] == FX_BIND_OPEN) {
            const char *name = (const char *)q->data;
            if (!strcmp(name, "z63.menu")) { r->result = FX_CAPABILITY; continue; }
            if (!strcmp(name, FX_Z63_AF_OVERLAY_BINDING)) id = FX_Z63_MS_AF_OVERLAY;
            else if (!strcmp(name, SUBJECTS_NAME)) id = FX_Z63_MS_AF_SUBJECTS;
            else { assert(!strcmp(name, "camera.display.scene")); id = FX_Z63_MS_DISPLAY_SCENE; }
            r->value[0] = id;
        }
        assert(id && id < FX_Z63_MS_END);
        const uint32_t op = q->arg[0] == FX_BIND_OPEN ? FX_RESOURCE_ATTACH :
                            q->arg[0] == FX_BIND_CLOSE ? FX_RESOURCE_DETACH : FX_RESOURCE_CALL;
        if (op == FX_RESOURCE_CALL && id == FX_Z63_MS_AF_SUBJECTS) {
            assert(q->arg[2] == SUBJECTS_LOOK); ++reads;
            if (change_crop) live_window[1] = 50;
        }
        if (op == FX_RESOURCE_CALL && id == FX_Z63_MS_DISPLAY_SCENE && q->arg[2] == FX_SCENE_SUBMIT)
            ++submits;
        r->result = resource(&af, id, op, id, &cookie[id], q, r);
    }
}
static void draw(void) {
    const unsigned prev = submits;
    if (!fx_z63_af_overlay_selected()) assert(fx_z63_af_overlay_request(1));
    step(520);
    assert(submits > prev && fx_z63_af_overlay_selected());
    /* (160 - 40, 120 - 50) on 320x240 projects to (384,198) on 1024x682. */
    assert(alpha[198 * WIDTH + 384] == DS_ALPHA && !alpha[341 * WIDTH + 512]);
}
int main(void) {
    init_memory();
    api.base = (FxModuleServices){.abi = FX_ABI, .bytes = sizeof api};
    api.service_abi = FX_SERVICE_ABI; api.owner = af.owner; api.generation = af.generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING; api.exchange = &ex;
    step(80);
    assert(!fx_z63_af_overlay_request(1) && !settings && !reads);
    ready = 1; step(80);
    assert(!fx_z63_af_overlay_request(1) && !settings && !reads);
    feature = 1; step(80);
    assert(!reads && !submits);

    /* Another client already owns a scene and one of the two readers. */
    const uint32_t ds = FX_Z63_MS_DISPLAY_SCENE, sub = FX_Z63_MS_AF_SUBJECTS;
    uint64_t dc = 0, sc = 0, extra = 0;
    assert(resource(&other, ds, FX_RESOURCE_ATTACH, 81, &dc, 0, 0) == FX_OK);
    assert(resource(&other, sub, FX_RESOURCE_ATTACH, 82, &sc, 0, 0) == FX_OK);
    FxSceneCommand rect[] = {{FX_SCENE_CLEAR, 0, 0, 0, FX_SCENE_CLEAR_TRANSPARENT, 0},
                             fx_scene_rectangle(10, 10, 6, 4, 0xffffff)};
    FxSceneSubmission s = {FX_SCENE_ABI, sizeof s, FX_SCENE_GLOBAL_PAGE, WIDTH, HEIGHT, 2, (uintptr_t)rect};
    FxServiceRequest q = {.bytes = sizeof s}; FxServiceReply r = {0};
    q.arg[2] = FX_SCENE_SUBMIT; memcpy(q.data, &s, sizeof s);
    assert(resource(&other, ds, FX_RESOURCE_CALL, 81, &dc, &q, &r) == FX_OK);
    assert(resource(&other, sub, FX_RESOURCE_ATTACH, 83, &extra, 0, 0) == FX_OK);
    assert(fx_z63_af_overlay_request(1)); step(290);
    assert(!reads && !submits && !cookie[ds] && !cookie[sub] && fx_z63_af_overlay_selected());
    assert(resource(&other, sub, FX_RESOURCE_DETACH, 83, &extra, 0, 0) == FX_OK);
    draw();
    assert(resource(&other, sub, FX_RESOURCE_ATTACH, 83, &extra, 0, 0) == FX_BUSY);
    feature = 0; step(1);
    assert(!alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10] == DS_ALPHA);
    step(80);
    assert(!cookie[ds] && !cookie[sub] && !fx_z63_af_overlay_selected());
    assert(resource(&other, sub, FX_RESOURCE_ATTACH, 83, &extra, 0, 0) == FX_OK);
    assert(resource(&other, sub, FX_RESOURCE_DETACH, 83, &extra, 0, 0) == FX_OK);
    assert(resource(&af, sub, FX_RESOURCE_CALL, 82, &sc, &q, &r) == FX_STALE);
    feature = 1; draw();
    movie = 1; step(1);
    assert(!alpha[198 * WIDTH + 384] && !fx_z63_af_overlay_selected());
    step(80); movie = 0; draw();
    change_crop = 1; step(80);
    assert(!alpha[198 * WIDTH + 384] && !fx_z63_af_overlay_selected());
    change_crop = 0; live_window[1] = 0; draw();
    /* A stalled task cannot leave a box behind, even with a healthy neighbour. */
    clock_ticks += 12000000u; fx_z63_module_services_tick();
    assert(!alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10] == DS_ALPHA);
    api.time_ms += 500; step(80); draw();
    assert(fx_z63_af_overlay_request(0));
    assert(!alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10] == DS_ALPHA);
    step(80); draw();
    api.event = FX_EVENT_STOP; step(16);
    assert(!alpha[198 * WIDTH + 384] && !cookie[ds] && !cookie[sub]);
    assert(alpha[10 * WIDTH + 10] == DS_ALPHA);
    assert(resource(&other, ds, FX_RESOURCE_PANIC, 81, &dc, 0, 0) == FX_OK);
    assert(!alpha[10 * WIDTH + 10]);
    fx_z63_module_services_stop_all();
    return 0;
}
