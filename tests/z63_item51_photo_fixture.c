#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_menu.h"
#include "../src/platform/z63_c201/photo_tools.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
static int feature_allowed;
uint32_t fx_test_z63_movie_state;
int fx_test_z63_photo_preimage_ok = 1;
int fx_test_z63_photo_tools_sdr_wired = 0;
int fx_test_z63_photo_tools_sdr_preimage_ok = 1;

static uint32_t setting_area, setting_tone, setting_release = 0u;
static int allow_write = 1;
static int mismatch_area_readback;
static int mismatch_after_area_write;
static uint32_t mismatch_value;
static uint32_t setting_writes;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    return port && id && strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0 && feature_allowed;
}

uint32_t fx_z63_photo_setting_get(uint32_t key) {
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) {
        if (mismatch_area_readback) {
            mismatch_area_readback = 0;
            return mismatch_value;
        }
        return setting_area;
    }
    if (key == FX_Z63_PHOTO_KEY_TONE_MODE) return setting_tone;
    if (key == FX_Z63_PHOTO_KEY_RELEASE) return setting_release;
    return 0u;
}

uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value) {
    ++setting_writes;
    if (!allow_write) return 0u;
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) {
        setting_area = value;
        if (mismatch_after_area_write) {
            mismatch_after_area_write = 0;
            mismatch_area_readback = 1;
        }
    }
    else if (key == FX_Z63_PHOTO_KEY_TONE_MODE) setting_tone = value;
    else return 0u;
    return 1u;
}

static int ui_stock_enter_calls;

uint32_t fx_z63_photo_ui_stock_enter(FxNativePage *page) {
    (void)page;
    ++ui_stock_enter_calls;
    return 1u;
}

static void init_port(void) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&host_port.item51);
    fx_z63_photo_tools_init(&host_port.photo);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    atomic_store_explicit(&host_port.fenestra_booted, 1u, memory_order_release);
    feature_allowed = 1;
    fx_test_z63_photo_preimage_ok = 1;
    fx_test_z63_photo_tools_sdr_wired = 0;
    fx_test_z63_photo_tools_sdr_preimage_ok = 1;
    setting_area = setting_tone = setting_release = 0u;
    allow_write = 1;
    mismatch_area_readback = 0;
    mismatch_after_area_write = 0;
    setting_writes = 0u;
    ui_stock_enter_calls = 0;
}

static void test_photo_tools_state(void) {
    FxZ63PortState *p = &host_port;
    init_port();
    setting_tone = 1u;
    assert(fx_z63_photo_tools_menu_allowed(p));
    assert(!fx_z63_photo_tools_sdr_heif_wired());
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    assert(!fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_CAPABILITY);
    assert(setting_tone == 1u);
    fx_test_z63_photo_tools_sdr_wired = 1;
    assert(fx_z63_photo_tools_sdr_menu_allowed(p));
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_OK);
    assert(setting_tone == 0u && fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_select_sdr(p, 0) == FX_OK);
    assert(!fx_z63_photo_tools_sdr_heif(p));

    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_FX) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_DX) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_DX);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_DX);
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_11);
    assert(!atomic_load_explicit(&p->photo.selected_custom, memory_order_acquire));
    assert(atomic_load_explicit(&p->photo.stock_area, memory_order_acquire) ==
           FX_Z63_PHOTO_AREA_11);
    assert(fx_z63_photo_tools_toggle_raw(p) == FX_OK);
    assert(fx_z63_photo_tools_raw_uncropped(p));
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_OK);
    assert(fx_z63_photo_tools_rollback(p) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_11);
    assert(!fx_z63_photo_tools_raw_uncropped(p));
    assert(!fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_11);

    const uint32_t retired[3] = {
        FX_Z63_PHOTO_AREA_43, FX_Z63_PHOTO_AREA_239, FX_Z63_PHOTO_AREA_6524
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        init_port();
        assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_OK);
        setting_writes = 0u;
        assert(fx_z63_photo_tools_select_area(p, retired[i]) == FX_CAPABILITY);
        assert(setting_writes == 0u);
        assert(setting_area == FX_Z63_PHOTO_AREA_11);
        assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_11);
    }

    init_port();
    mismatch_after_area_write = 1;
    mismatch_value = FX_Z63_PHOTO_AREA_DX;
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_INTEGRITY);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);

    init_port();
    fx_test_z63_photo_tools_sdr_wired = 1;
    setting_release = 3u;
    setting_tone = 1u;
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_11);
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_43) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_239) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_6524) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_toggle_raw(p) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_select_sdr(p, 0) == FX_OK);
    assert(setting_tone == 0u);

    init_port();
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_CAPABILITY);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    feature_allowed = 0;
    assert(!fx_z63_photo_tools_menu_allowed(p));
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_toggle_raw(p) == FX_CAPABILITY);
    assert(setting_writes == 0u);
    feature_allowed = 1;
    fx_test_z63_photo_preimage_ok = 0;
    assert(fx_z63_photo_tools_select_area(p, FX_Z63_PHOTO_AREA_11) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_rollback(p) == FX_INTEGRITY);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);

    init_port();
    atomic_store_explicit(&p->fenestra_booted, 0u, memory_order_release);
    setting_area = FX_Z63_PHOTO_AREA_239;
    setting_writes = 0u;
    assert(fx_z63_photo_tools_rollback(p) == FX_OK);
    assert(setting_writes == 0u);
    assert(setting_area == FX_Z63_PHOTO_AREA_239);

    for (uint32_t i = 0u; i < 3u; ++i) {
        init_port();
        setting_area = retired[i];
        setting_writes = 0u;
        assert(fx_z63_photo_tools_rollback(p) == FX_OK);
        assert(setting_writes == 1u);
        assert(setting_area == FX_Z63_PHOTO_AREA_FX);
        assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);
        assert(!atomic_load_explicit(&p->photo.selected_custom, memory_order_acquire));

        init_port();
        setting_area = retired[i];
        setting_writes = 0u;
        fx_z63_photo_tools_arm(p);
        assert(setting_writes == 1u);
        assert(setting_area == FX_Z63_PHOTO_AREA_FX);
        assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);

        init_port();
        setting_area = retired[i];
        setting_writes = 0u;
        uint32_t area = retired[i];
        assert(fx_z63_photo_tools_sync_area(p, &area) == 1);
        assert(setting_writes == 1u);
        assert(area == FX_Z63_PHOTO_AREA_FX);
        assert(setting_area == FX_Z63_PHOTO_AREA_FX);
        assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);
    }

    init_port();
    atomic_store_explicit(&p->photo.stock_area, FX_Z63_PHOTO_AREA_11, memory_order_release);
    setting_area = FX_Z63_PHOTO_AREA_239;
    assert(fx_z63_photo_tools_rollback(p) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_11);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_11);

    init_port();
    setting_area = FX_Z63_PHOTO_AREA_DX;
    setting_writes = 0u;
    fx_z63_photo_tools_arm(p);
    assert(setting_writes == 0u);
    assert(setting_area == FX_Z63_PHOTO_AREA_DX);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_DX);

    init_port();
    setting_area = FX_Z63_PHOTO_AREA_239;
    allow_write = 0;
    setting_writes = 0u;
    assert(fx_z63_photo_tools_rollback(p) == FX_INTEGRITY);
    assert(setting_writes == 1u);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);
}

static void test_image_area_layout(void) {
    FxNativePage page;
    FxNativeDescriptor desc;
    FxNativeRow rows[3];
    uintptr_t events[3];
    FxNativeEvent alert[FX_Z63_PHOTO_HANDLER_EVENTS];
    FxNativeEvent stored[FX_Z63_PHOTO_HANDLER_EVENTS];
    FxZ63PhotoImageAreaMenu out;
    memset(&page, 0, sizeof(page));
    memset(&desc, 0, sizeof(desc));
    memset(rows, 0, sizeof(rows));
    memset(events, 0, sizeof(events));
    memset(alert, 0, sizeof(alert));
    memset(&out, 0, sizeof(out));
    page.identity = UINT32_C(0x002b0002);
    page.descriptor = (uintptr_t)&desc;
    desc.flags = UINT32_C(0x80001000);
    desc.rows = (uintptr_t)rows;
    desc.events = (uintptr_t)events;
    desc.count = 2u;
    rows[0].word[6] = 0x2a27u;
    rows[1].word[0] = 1785u;
    rows[1].word[6] = 0x2d89u;
    rows[1].word[4] = UINT32_C(0x20901005);
    events[0] = (uintptr_t)alert;
    events[1] = (uintptr_t)alert;
    alert[5].event = 0x2b3u;
    alert[5].callback = 0x1234u;
    alert[5].next = 0x712u;
    alert[6].event = 0x2b8u;
    alert[10].event = 0x2dbu;
    memcpy(stored, alert, sizeof(stored));
    assert(fx_z63_photo_image_area_layout(&out, &page, &desc, rows, events, alert,
                                          NULL, 3317u, FX_Z63_PHOTO_RAW_ROW_ID) == FX_OK);
    assert(out.descriptor.count == 3u);
    assert(out.rows[0].word[6] == 0x2a27u && out.rows[1].word[6] == 0x2d89u);
    assert(out.rows[2].word[0] == 3317u);
    assert(out.rows[2].word[2] == 0xffffu);
    assert(out.rows[2].word[6] == FX_Z63_PHOTO_RAW_ROW_ID);
    assert(out.events[0] == events[0] && out.events[1] == events[1]);
    assert(out.events[2] == (uintptr_t)out.handlers[0]);
    assert(memcmp(alert, stored, sizeof(stored)) == 0);
    assert(out.handlers[0][5].event == 0x2b3u &&
           out.handlers[0][5].callback != stored[5].callback &&
           out.handlers[0][5].condition == 0u);
    assert(out.handlers[0][6].event == 0x2b8u);
    assert(out.handlers[0][10].event == 0x2dbu);
    init_port();
    uint32_t (*toggle)(void *) = (uint32_t (*)(void *))out.handlers[0][5].callback;
    assert(toggle(NULL) == 1u);
    assert(fx_z63_photo_tools_raw_uncropped(&host_port));
    assert(toggle(NULL) == 1u);
    assert(!fx_z63_photo_tools_raw_uncropped(&host_port));
    setting_release = 3u;
    assert(toggle(NULL) == 0u);
    assert(!fx_z63_photo_tools_raw_uncropped(&host_port));
    assert(fx_z63_photo_image_area_layout(&out, &page, &desc, rows, events, alert,
                                          NULL, 0u, FX_Z63_PHOTO_RAW_ROW_ID) == FX_ARGUMENT);
}

static void test_area_layout(void) {
    FxNativePage page;
    FxNativeDescriptor desc;
    FxNativeRow rows[5];
    uintptr_t events[5];
    FxNativeEvent handlers[5][FX_Z63_PHOTO_HANDLER_EVENTS];
    uintptr_t callbacks[5] = {1u, 2u, 3u, 4u, 5u};
    FxZ63PhotoAreaMenu out;
    memset(&page, 0, sizeof(page));
    memset(&desc, 0, sizeof(desc));
    memset(rows, 0, sizeof(rows));
    memset(events, 0, sizeof(events));
    memset(handlers, 0, sizeof(handlers));
    memset(&out, 0, sizeof(out));
    page.identity = UINT32_C(0x002c0002);
    page.descriptor = (uintptr_t)&desc;
    page.callbacks = (uintptr_t)callbacks;
    desc.flags = UINT32_C(0x80001008);
    desc.rows = (uintptr_t)rows;
    desc.events = (uintptr_t)events;
    desc.count = 5u;
    const uint32_t ids[5] = {0x2c5bu, 0x2a28u, 0x2c59u, 0x2c5au, 0x2ccfu};
    for (uint32_t i = 0u; i < 5u; ++i) {
        rows[i].word[6] = ids[i];
        events[i] = (uintptr_t)handlers[i];
        handlers[i][5].event = 0x2b3u;
        handlers[i][5].next = 0x714u;
        handlers[i][6].event = 0x2b8u;
        handlers[i][10].event = 0x2dbu;
        handlers[i][12].event = 0x2abu;
    }
    rows[2].word[0] = 1096u;
    rows[2].word[4] = UINT32_C(0x101000);
    assert(fx_z63_photo_area_layout(&out, &page, &desc, rows, events, &handlers[0][0],
                                    callbacks, 3317u, 3318u, 3319u) == FX_OK);
    assert(out.descriptor.count == 5u);
    assert(out.page.callbacks == (uintptr_t)callbacks);
    assert(out.rows[2].word[0] == 1096u);
    assert(out.rows[2].word[4] == UINT32_C(0x101000));
    assert(out.rows[2].word[6] == 0x2c59u);
    assert(out.rows[5].word[0] == 0u && out.rows[6].word[0] == 0u);
    for (uint32_t i = 0u; i < 5u; ++i) {
        assert(memcmp(&out.rows[i], &rows[i], sizeof(rows[i])) == 0);
        assert(out.events[i] == events[i]);
    }
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_FX) == 0x2c5bu);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_DX) == 0x2a28u);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_169) == 0x2ccfu);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_11) == 0x2c5au);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_43) == 0x2c5bu);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_239) == 0x2c5bu);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_6524) == 0x2c5bu);

    init_port();
    uint32_t (*enter)(void *) = (uint32_t (*)(void *))fx_z63_photo_area_enter;
    assert(enter(&page) == 1u);
    assert(ui_stock_enter_calls == 1);

    init_port();
    setting_area = FX_Z63_PHOTO_AREA_239;
    setting_writes = 0u;
    assert(enter(&page) == 1u);
    assert(setting_writes == 1u);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    assert(ui_stock_enter_calls == 1);
}

static void test_tone_layout(void) {
    FxNativePage page;
    FxNativeDescriptor desc;
    FxNativeRow rows[2];
    uintptr_t events[2];
    FxNativeEvent handlers[FX_Z63_PHOTO_HANDLER_EVENTS];
    FxNativeEvent second[FX_Z63_PHOTO_HANDLER_EVENTS];
    FxZ63PhotoToneMenu out;
    memset(&page, 0, sizeof(page));
    memset(&desc, 0, sizeof(desc));
    memset(rows, 0, sizeof(rows));
    memset(events, 0, sizeof(events));
    memset(handlers, 0, sizeof(handlers));
    memset(second, 0, sizeof(second));
    memset(&out, 0, sizeof(out));
    page.identity = UINT32_C(0x002d0002);
    page.descriptor = (uintptr_t)&desc;
    desc.flags = UINT32_C(0x80001008);
    desc.rows = (uintptr_t)rows;
    desc.events = (uintptr_t)events;
    desc.count = 2u;
    rows[0].word[6] = 0x2e18u;
    rows[1].word[6] = 0x2e19u;
    events[0] = (uintptr_t)handlers;
    events[1] = (uintptr_t)second;
    handlers[0].event = 0x2abu;
    handlers[5].event = 0x2b3u;
    handlers[5].callback = 0x55u;
    handlers[5].next = 0x713u;
    handlers[6].event = 0x2b8u;
    handlers[8].event = 0x2ccu;
    handlers[10].event = 0x2dbu;
    handlers[11].event = 0x3f2u;
    assert(fx_z63_photo_tone_layout(&out, &page, &desc, rows, events, handlers,
                                    3313u, FX_Z63_PHOTO_SDR_PAGE) == FX_OK);
    assert(out.rows[0].word[0] == 3313u && out.rows[0].word[6] == 0x2e18u);
    assert(out.rows[1].word[0] == 0u && out.rows[1].word[6] == 0x2e19u);
    assert(out.events[0] == (uintptr_t)out.handlers[0]);
    assert(out.events[1] == (uintptr_t)second);
    assert(out.handlers[0][5].callback == (uintptr_t)fx_z63_photo_sdr_open);
    assert(out.handlers[0][8].callback == (uintptr_t)fx_z63_photo_sdr_open);
    assert(out.handlers[0][8].next == FX_Z63_PHOTO_SDR_PAGE);
    assert(out.handlers[0][5].next == FX_Z63_PHOTO_SDR_PAGE);
    init_port();
    assert(fx_z63_photo_sdr_open(NULL) == 0u);
    assert(fx_z63_photo_select_heif(NULL) == 0u);
    fx_test_z63_photo_tools_sdr_wired = 1;
    setting_tone = 1u;
    const uint32_t callbacks_before =
        atomic_load_explicit(&host_port.photo.diag_sdr_callbacks, memory_order_relaxed);
    assert(fx_z63_photo_sdr_open(NULL) == 1u);
    assert(setting_tone == 0u);
    assert(atomic_load_explicit(&host_port.photo.diag_sdr_callbacks,
                                memory_order_relaxed) == callbacks_before + 1u);
    assert(atomic_load_explicit(&host_port.photo.diag_last_tone_set,
                                memory_order_relaxed) == 1u);
    assert(atomic_load_explicit(&host_port.photo.diag_last_tone_readback,
                                memory_order_relaxed) == 0u);
    assert(fx_z63_photo_select_heif(NULL) == 1u);
    assert(fx_z63_photo_tools_sdr_heif(&host_port));
    uint32_t ctx_words[0x300u / sizeof(uint32_t)] = {0};
    ctx_words[FX_Z63_PHOTO_CTX_COMBO_OFFSET / sizeof(uint32_t)] = 0u;
    ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / sizeof(uint32_t)] = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u);
    assert(ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / sizeof(uint32_t)] == 1u);
    assert(atomic_load_explicit(&host_port.photo.diag_ctx_callbacks,
                                memory_order_relaxed) == 1u);
    assert(fx_z63_photo_select_jpeg(NULL) == 1u);
    assert(!fx_z63_photo_tools_sdr_heif(&host_port));
    fx_test_z63_photo_tools_sdr_preimage_ok = 0;
    assert(fx_z63_photo_sdr_open(NULL) == 0u);
    assert(fx_z63_photo_select_heif(NULL) == 0u);
    fx_test_z63_photo_tools_sdr_preimage_ok = 1;
    feature_allowed = 0;
    assert(fx_z63_photo_sdr_open(NULL) == 0u);
}

static void test_sdr_route_gate(void) {
    FxZ63PortState *p = &host_port;
    init_port();
    assert(!fx_z63_photo_tools_sdr_heif_wired());
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 3u) == 0u);
    atomic_store_explicit(&p->photo.sdr_heif, 1u, memory_order_release);
    assert(!fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_CAPABILITY);
    assert(!fx_z63_photo_tools_sdr_route_ready(p));

    init_port();
    fx_test_z63_photo_tools_sdr_wired = 1;
    assert(fx_z63_photo_tools_sdr_menu_allowed(p));
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_OK);
    assert(fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_sdr_route_ready(p));
    assert(atomic_load_explicit(&p->photo.diag_last_route_ready,
                                memory_order_relaxed) == 1u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 1u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 3u) == 1u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 1u, 0u) == 1u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 2u, 0u) == 2u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 1u) == 0u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 2u) == 0u);

    fx_test_z63_photo_tools_sdr_preimage_ok = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    assert(!fx_z63_photo_tools_sdr_heif(p));
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(atomic_load_explicit(&p->photo.diag_last_route_ready,
                                memory_order_relaxed) == 0u);
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 3u) == 0u);
    fx_test_z63_photo_tools_sdr_preimage_ok = 1;

    setting_tone = 1u;
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    setting_tone = 0u;

    atomic_store_explicit(&p->photo.image_area, FX_Z63_PHOTO_AREA_239, memory_order_release);
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    atomic_store_explicit(&p->photo.image_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);

    assert(fx_z63_photo_tools_toggle_raw(p) == FX_OK);
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    assert(fx_z63_photo_tools_toggle_raw(p) == FX_OK);
    assert(fx_z63_photo_tools_sdr_route_ready(p));

    setting_release = 3u;
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    setting_release = 0u;

    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    assert(fx_z63_photo_tools_sdr_route_ready(p));

    assert(fx_z63_photo_tools_select_sdr(p, 0) == FX_OK);
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);

    init_port();
    fx_test_z63_photo_tools_sdr_wired = 1;
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_OK);
    feature_allowed = 0;
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
    feature_allowed = 1;
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(!fx_z63_photo_tools_sdr_route_ready(p));
    assert(fx_z63_photo_tools_sdr_effective_mode(p, 0u, 0u) == 0u);
}

static void test_sdr_chain_mode(void) {
    FxZ63PortState *p = &host_port;
    init_port();
    fx_test_z63_photo_tools_sdr_wired = 1;
    assert(fx_z63_photo_tools_select_sdr(p, 1) == FX_OK);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 3u) == 1u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 3u, 1u, 3u) == 1u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 0u, 3u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 2u, 3u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 0u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 1u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 2u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 1u, 1u, 3u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 2u, 1u, 3u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 1u, 0u, 0u, 0u) == 1u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 2u, 0u, 1u, 3u) == 2u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 1u, 1u, 0u, 0u) == 1u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 2u, 1u, 0u, 0u) == 2u);
    fx_test_z63_photo_tools_sdr_preimage_ok = 0;
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 0u, 0u, 1u, 3u) == 0u);
    assert(fx_z63_photo_tools_sdr_chain_mode(p, 1u, 0u, 1u, 3u) == 1u);
}

int main(void) {
    test_photo_tools_state();
    test_image_area_layout();
    test_area_layout();
    test_tone_layout();
    test_sdr_route_gate();
    test_sdr_chain_mode();
    printf("PASS item51 photo tools: menu/gate/state/rollback/preimage/sdr-route/chain\n");
    return 0;
}
