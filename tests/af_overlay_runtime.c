/* Host-only C2.01 memory fixtures. Dispatch and rendering use the real services. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fenestra_module.h"
#include "fenestra_worker_pace.h"
#include "recording_state.h"
#include "platform/common/port_state.h"
#include "z63_features.h"
#include "native_menus/menu3_registry.h"
#include "native_menus/native_page_override.h"
#include "af_text.h"
#include "af_overlay_addrs.h"
#include "af_firmware.h"
#include "ms_addrs.h"
#include "port_af_overlay.h"
#include "port_subjects.h"
#include "core/display_scene.h"

int fenestra_module_entry(const FxModuleServices *);

static FxPortState port;
static FxZ63FeatureState fs;
static uint8_t ready, movie, one = 1;
static uint32_t settings, reads, submits, change_crop, area = 1, category = 1;
static uint64_t clock_ticks;
FxPortState *fx_port_state(void) { return &port; }
int fx_z63_app_ready(void) { return ready; }
static int read_gate(uint32_t id) { return ready && fx_z63_gate_get_feature(&fs, id); }
int fx_card_port_boot_aborted(void) { return 0; }
_Atomic uint32_t fx_port_media_lost;
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return 0; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { (void)w; return 0; }
void *fx_port_allocate(uint32_t n) { (void)n; assert(0); return 0; }
void fx_port_release(void *p) { (void)p; assert(0); }
void fx_z63_font_detach(FxPortState *s) { (void)s; assert(0); }
int fx_z63_opengate_can_toggle(void) { return 0; }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return 0; }
void fx_ptp_enable(FxPtp *p, int on) { (void)p; assert(!on); }
void fx_linux_revoke(void) {}
uint32_t fx_test_z63_af_overlay_stock_setting_get(uint32_t key) {
    assert(ready && fx_z63_af_overlay_allowed());
    ++settings;
    switch (key) {
    case Z63_AF_OVL_FOCUS_KEY: return 2;
    case Z63_AF_OVL_AREA_KEY: return area;
    case Z63_AF_OVL_SUBJECT_KEY: return category;
    case Z63_PHOTO_KEY_DRIVE: return 0;   /* Single frame */
    case Z63_PHOTO_KEY_RELEASE: return 3; /* C30 retained after switching back */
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
    put(ring, 1); put(ring + 4, 1); /* one entry in slot 0; next write cursor is 1 */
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
    VIEW(Z63_DS_EVF_SELECTED, zero) VIEW(Z63_DS_LCD_GRID, one)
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
enum { MENU = FX_Z63_MS_END, GATE };
static uint64_t cookie[GATE + 1];
static FxResult resource(FxPlatformOwner *o, uint32_t id, uint32_t op, uint64_t token, uint64_t *c,
                         FxServiceRequest *q, FxServiceReply *r) {
    FxNamedBinding binding = {.bytes = id};
    return fx_z63_module_service_resource(0, op, &binding, o, token, c, q, r);
}
static uint32_t period, jitter, paced, pacing, busy, confirmations, rollbacks, hides, reads_at_select;
static uint64_t observed, last_submit;
static FxWorkerPace pace;

static void dispatch(void) {
    assert(fenestra_module_entry(&api.base) == 0);
    FxServiceRequest *q = &ex.request;
    if (q->sequence == ex.reply.sequence) return;
    assert(q->operation == FX_S_PLATFORM);
    FxServiceReply *r = &ex.reply;
    *r = (FxServiceReply){.sequence = q->sequence};
    uint32_t id = (uint32_t)q->arg[1];
    if (q->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)q->data;
        if (!strcmp(name, FX_Z63_MENU_BINDING)) id = MENU;
        else if (!strcmp(name, FX_Z63_GATE_BINDING)) id = GATE;
        else if (!strcmp(name, FX_Z63_AF_OVERLAY_BINDING)) id = FX_Z63_MS_AF_OVERLAY;
        else if (!strcmp(name, SUBJECTS_NAME)) id = FX_Z63_MS_AF_SUBJECTS;
        else { assert(!strcmp(name, "camera.display.scene")); id = FX_Z63_MS_DISPLAY_SCENE; }
        r->value[0] = id;
    }
    assert(id && id <= GATE);
    const uint32_t op = q->arg[0] == FX_BIND_OPEN ? FX_RESOURCE_ATTACH :
                        q->arg[0] == FX_BIND_CLOSE ? FX_RESOURCE_DETACH : FX_RESOURCE_CALL;
    if (id == MENU || id == GATE) {
        if (op == FX_RESOURCE_ATTACH) assert(q->arg[1] == 1 && !cookie[id]);
        r->result = (id == MENU ? fx_z63_menu_resource : fx_z63_gate_resource)(
            0, op, 0, &af, id, &cookie[id], q, r);
        return;
    }
    if (op == FX_RESOURCE_CALL && id == FX_Z63_MS_AF_SUBJECTS) {
        assert(q->arg[2] == SUBJECTS_LOOK); ++reads;
        if (change_crop) live_window[1] = 50;
    }
    r->result = resource(&af, id, op, id, &cookie[id], q, r);
    if (op == FX_RESOURCE_ATTACH && id == FX_Z63_MS_AF_SUBJECTS && r->result == FX_BUSY) ++busy;
    if (op != FX_RESOURCE_CALL) return;
    if (id == FX_Z63_MS_AF_OVERLAY) {
        if (q->arg[2] == FX_Z63_AF_OP_ROLLBACK) ++rollbacks;
        if (q->arg[2] == FX_Z63_AF_OP_SELECT && r->result == FX_OK) reads_at_select = reads;
        if (q->arg[2] == FX_Z63_AF_OP_OBSERVE && r->result == FX_OK) {
            assert(!observed || api.time_ms - observed >= 200);
            observed = api.time_ms;
        }
    } else if (id == FX_Z63_MS_DISPLAY_SCENE) {
        if (q->arg[2] == FX_SCENE_HIDE) ++hides;
        if (q->arg[2] == FX_SCENE_SUBMIT && r->result == FX_OK) {
            assert(observed && api.time_ms - observed < 250);
            assert(reads >= reads_at_select + 2); /* Never reuse the previous selection's frame. */
            ++submits;
            last_submit = api.time_ms;
        }
        if (q->arg[2] == FX_SCENE_STATUS && r->result == FX_OK && r->value[1] && r->value[2])
            ++confirmations;
    }
}

/* The fixed cadences give every reply a full tick. Also exercise the worker's
 * bounded bursts of successful calls and its normal delay after EMPTY/BUSY. */
static void step(unsigned count) {
    static const unsigned delays[] = {24, 41, 33, 52, 28, 35, 18, 47, 39, 23, 33};
    static unsigned index;
    static uint32_t seed = 37u;
    while (count--) {
        unsigned elapsed = period;
        if (jitter == 1) elapsed = delays[index++ % (sizeof delays / sizeof delays[0])];
        if (jitter == 2) {
            /* Replay 18..52 ms delays. Before separating attach and LOOK, the
             * first LOOK after a pause landed exactly on the 250 ms cutoff. */
            seed = seed * 1664525u + 1013904223u;
            elapsed = 18u + (seed >> 16) % 35u;
        }
        if (paced && api.event == FX_EVENT_STOP) elapsed = 1;
        else if (paced && pacing != FX_WORKER_POLL) elapsed = pacing == FX_WORKER_YIELD ? 1 : 0;
        api.time_ms += elapsed;
        /* CNTVCT keeps running across several invocations in the same ms. */
        if (clock_ticks < api.time_ms * 24000) clock_ticks = api.time_ms * 24000;
        const uint16_t age = (uint16_t)(4 | ((api.time_ms / 1000 % 4) << 8));
        digital[10] = adc[0] = adc[6] = adc[12] = age;
        put(ring + 8, (uint32_t)(1 + api.time_ms / 40));
        fx_z63_module_services_tick();
        uint64_t previous = ex.reply.sequence;
        dispatch();
        pacing = fx_worker_pace_reply(&pace, previous, ex.request.sequence, &ex.reply);
    }
}
static void run_for(unsigned ms) {
    const uint64_t end = api.time_ms + ms;
    while (api.time_ms < end) step(1);
}
static void check_text(unsigned on) {
    _Static_assert(Z63_TEXT_BASE + 58 == 3369 && Z63_TEXT_M2_BASE + 8 * Z63_TEXT_M2_STRIDE + 1 == 3424,
                   "C2.01 AF and menu2 text slots");
    const unsigned slots[] = {on, 2, 3 + on, 6 - on, 7};
    const uint16_t *text;
    uint32_t bytes;
    for (unsigned lang = 0; lang < 2; ++lang) {
        const AfTextEntry *entries = af_text_entries(lang, 0);
        for (unsigned i = 0; i < 5; ++i) {
            const uint16_t *want = entries[slots[i]].text;
            unsigned n = 0;
            while (want[n]) ++n;
            assert(fx_z63_lookup_text_lang(&port, lang ? 9 : 0, 3369 + i, &text, &bytes));
            assert(bytes == 2 * n && !memcmp(text, want, bytes));
        }
    }
    /* The old base is the help string of the ninth live menu2 slot. */
    assert(fx_z63_lookup_text_lang(&port, 0, 3424, &text, &bytes));
    assert(bytes && text == fs.menu2.slots[8].help[0]);
}
static void check_box(void) {
    /* (160 - 40, 120 - 50) on 320x240 projects to (384,198) on 1024x682. */
    assert(fx_z63_af_overlay_selected() && api.time_ms - last_submit < 500);
    assert(alpha[198 * WIDTH + 384] == DS_ALPHA && !alpha[341 * WIDTH + 512]);
    assert(alpha[10 * WIDTH + 10] == DS_ALPHA);
}
static void steady(unsigned ms) {
    const unsigned prev = confirmations, old_hides = hides, old_rollbacks = rollbacks;
    const uint64_t end = api.time_ms + ms;
    while (api.time_ms < end) {
        step(1);
        check_box();
        assert(hides == old_hides && rollbacks == old_rollbacks);
    }
    assert(confirmations >= prev + ms / 500);
}
static void draw(void) {
    const unsigned prev = submits, checked = confirmations;
    const uint64_t end = api.time_ms + 2600;
    while (api.time_ms < end && submits == prev) step(1);
    assert(submits > prev);
    check_box();
    if (api.time_ms < end) steady((unsigned)(end - api.time_ms));
    assert(confirmations > checked);
}
FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    (void)group; (void)id; assert(0); return 0;
}
static uint32_t af_row(uint32_t page, unsigned selected) {
    FxZ63Menu3RenderRow item[2];
    assert(fx_z63_menu3_collect_inserted(2, page, item, 2) == 1);
    assert(item[0].control == 1 && item[0].value == (int32_t)selected);
    return item[0].handle;
}
static void enable(void) {
    assert(!fx_z63_af_overlay_selected() && fx_z63_af_overlay_request(1));
    draw();
}
int main(int argc, char **argv) {
    const char *cadence = argc > 1 ? argv[1] : "33";
    period = FX_MODULE_PERIOD_DEFAULT;
    if (!strcmp(cadence, "5")) period = 5;
    else if (!strcmp(cadence, "41")) period = 41;
    else if (!strcmp(cadence, "jitter")) jitter = 1;
    else if (!strcmp(cadence, "jitter-pause")) jitter = 2;
    else if (!strcmp(cadence, "worker")) paced = 1;
    else assert(!strcmp(cadence, "33") && period == 33);
    init_memory();
    port.feature_state = &fs;
    fx_z63_gate_init(&fs);
    fx_z63_menu3_set_providers(0, read_gate);
    for (unsigned i = 0; i < 8; ++i) fs.menu2.slots[i].in_use = 1;
    api.base = (FxModuleServices){.abi = FX_ABI, .bytes = sizeof api};
    api.service_abi = FX_SERVICE_ABI; api.owner = af.owner; api.generation = af.generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING; api.exchange = &ex;
    run_for(400);
    assert(!fx_z63_af_overlay_request(1) && !settings && !reads);
    ready = 1; run_for(400);
    assert(!fx_z63_af_overlay_request(1) && !settings && !reads);
    FxZ63Menu2Slot *row = &fs.menu2.slots[8];
    check_text(0);
    assert(row->in_use && row->gate_code == Z63_FEATURE_AF_SUBJECT_OVERLAY && !row->value);
    row->value = 1;
    fx_z63_menu2_push_event(row, 1, 1);
    run_for(500);
    assert(row->value && fx_z63_af_overlay_allowed());
    assert(!reads && !submits);
    assert(!fx_z63_menu_lookup_page_override(&port, 2, 0x92) && !fx_z63_menu3_has_page_content(2, 0x16a));
    assert(fx_z63_menu3_dispatch_row_action(af_row(0x266, 0)));
    area = 0; run_for(900); /* Pinpoint, then disabled detection: neither may draw. */
    assert(fx_z63_af_overlay_selected() && row->value && !reads && !submits);
    area = 1; category = 0; run_for(600);
    assert(!reads && !submits);
    assert(fx_z63_menu3_dispatch_row_action(af_row(0x266, 1)));
    run_for(800); category = 1;
    assert(!fx_z63_af_overlay_selected() && row->value && fx_z63_af_overlay_allowed());
    if (paced && argc > 2) {
        assert(!fx_z63_gate_set_master(&port, 0));
        run_for(1200);
        assert(!fx_z63_af_overlay_allowed() && !cookie[FX_Z63_MS_AF_OVERLAY]);
        assert(!fx_z63_gate_set_master(&port, 1));
        run_for(1800);
        assert(row->in_use && row->value && fx_z63_af_overlay_allowed());
        check_text(0);
    }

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
    if (argc > 2) {
        assert(!strcmp(argv[2], "cold"));
        assert(fx_z63_menu3_dispatch_row_action(af_row(0x92, 0)));
        draw();
        assert(!busy);
    } else {
        assert(resource(&other, sub, FX_RESOURCE_ATTACH, 83, &extra, 0, 0) == FX_OK);
        assert(fx_z63_menu3_dispatch_row_action(af_row(0x92, 0)));
        const uint64_t busy_deadline = api.time_ms + 2600;
        run_for(1450);
        /* Variable pacing may place the first observation just after a sensor
         * update. Hold both slots through a confirmed refusal and detach. */
        while ((!busy || cookie[ds]) && api.time_ms < busy_deadline) step(1);
        assert(busy && !reads && !submits && !cookie[ds] && !cookie[sub] && fx_z63_af_overlay_selected());
        assert(resource(&other, sub, FX_RESOURCE_DETACH, 83, &extra, 0, 0) == FX_OK);
        draw(); /* The original selection must recover without a second ON. */
    }
    steady(12000);
    check_text(1);
    /* A live AF frame without a detection must never acquire a synthetic box. */
    const unsigned before_empty = submits;
    put(subjects + AF_COUNT_AT, 0); put(subjects + AF_S_STATE, 0);
    run_for(900);
    assert(submits == before_empty && !alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10]);
    put(subjects + AF_COUNT_AT, 1); put(subjects + AF_S_STATE, AF_VALID);
    draw();
    assert(fx_z63_menu3_dispatch_row_action(af_row(0x266, 1)));
    run_for(850);
    assert(!fx_z63_af_overlay_selected() && !alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10]);
    run_for(600); /* SELECT can have just returned. Allow the other page its SET_VALUE turn. */
    assert(af_row(0x92, 0));
    assert(row->value && fx_z63_menu3_dispatch_row_action(af_row(0x266, 0)));
    draw();
    assert(resource(&other, sub, FX_RESOURCE_ATTACH, 83, &extra, 0, 0) == FX_BUSY);
    assert(!fx_z63_gate_set_feature(&port, Z63_FEATURE_AF_SUBJECT_OVERLAY, 0));
    step(1);
    assert(!alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10] == DS_ALPHA);
    run_for(400);
    assert(!cookie[ds] && !cookie[sub] && !fx_z63_af_overlay_selected());
    assert(resource(&other, sub, FX_RESOURCE_ATTACH, 83, &extra, 0, 0) == FX_OK);
    assert(resource(&other, sub, FX_RESOURCE_DETACH, 83, &extra, 0, 0) == FX_OK);
    assert(resource(&af, sub, FX_RESOURCE_CALL, 82, &sc, &q, &r) == FX_STALE);
    assert(!row->value);
    assert(!fx_z63_gate_set_feature(&port, Z63_FEATURE_AF_SUBJECT_OVERLAY, 1));
    enable(); steady(3000);
    assert(row->value);
    movie = 1; step(1);
    assert(!alpha[198 * WIDTH + 384] && !fx_z63_af_overlay_selected());
    run_for(400); movie = 0; enable(); steady(3000);
    fx_z63_recording_begin(); step(1);
    assert(!alpha[198 * WIDTH + 384] && !fx_z63_af_overlay_selected());
    fx_z63_recording_stopping(); run_for(400);
    fx_z63_recording_stopped(); enable(); steady(3000);
    change_crop = 1; run_for(400);
    assert(!alpha[198 * WIDTH + 384] && !fx_z63_af_overlay_selected());
    change_crop = 0; live_window[1] = 0; enable();
    /* A stalled task cannot leave a box behind, even with a healthy neighbour. */
    clock_ticks += 12000000u; fx_z63_module_services_tick();
    assert(!alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10] == DS_ALPHA);
    /* Re-enable before EL0 consumes the outstanding pre-pause reply. */
    api.time_ms += 500; enable(); steady(3000);
    assert(fx_z63_af_overlay_request(0));
    assert(!alpha[198 * WIDTH + 384] && alpha[10 * WIDTH + 10] == DS_ALPHA);
    run_for(400);
    /* Lose a live menu2 handle while the AF service still owns its native menu. */
    const FxZ63MenuHandle handle = {9, 0};
    q = (FxServiceRequest){.bytes = sizeof handle};
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UNREGISTER;
    memcpy(q.data, &handle, sizeof handle);
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &af, MENU, &cookie[MENU], &q, &r) == FX_OK);
    assert(!row->in_use);
    run_for(2000);
    assert(row->in_use && row->value && row->gate_code == Z63_FEATURE_AF_SUBJECT_OVERLAY);
    for (unsigned on = 0; on < 2; ++on) {
        row->value = on;
        fx_z63_menu2_push_event(row, 1, on);
        run_for(600);
        assert(row->value == on && fx_z63_af_overlay_allowed() == (int)on);
        assert(!fx_z63_af_overlay_selected());
    }
    enable(); steady(3000);
    api.event = FX_EVENT_STOP; step(16);
    assert(!alpha[198 * WIDTH + 384] && !cookie[ds] && !cookie[sub]);
    assert(alpha[10 * WIDTH + 10] == DS_ALPHA);
    assert(resource(&other, ds, FX_RESOURCE_PANIC, 81, &dc, 0, 0) == FX_OK);
    assert(!alpha[10 * WIDTH + 10]);
    fx_z63_module_services_stop_all();
    return 0;
}
