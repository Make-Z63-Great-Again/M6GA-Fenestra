#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_menu.h"
#include "../src/platform/z63_c201/photo_tools.h"
#include "../src/platform/z63_c201/sdk_services/z63_photo_tools.h"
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
int fx_test_z63_photo_routeb_preimages_ok = 1;
static uint32_t action_head, action_tail;
static uint32_t action_log[32];
int fx_z63_worker_action_feature(uint32_t feature, uint32_t action) {
    assert(feature == FX_Z63_PHOTO_TOOLS_FEATURE_ID);
    if (!action || action > FX_Z63_PT_ACT_AREA_ENTER) return 0;
    if (action_tail - action_head >= 32u) return -1;
    action_log[action_tail++ % 32u] = action;
    return 1;
}
static uint32_t action_pop(void) {
    assert(action_head < action_tail);
    return action_log[action_head++ % 32u];
}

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

static void publish(uint32_t flags, uint32_t area, uint32_t custom);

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
    action_head = action_tail = 0u;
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
    assert(action_pop() == FX_Z63_PT_ACT_RAW_TOGGLE);
    /* The raw row only forwards; the plugin performs the toggle through the
     * service and the Port shows whatever the plugin republishes. */
    assert(!fx_z63_photo_tools_raw_uncropped(&host_port));
    publish(FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(fx_z63_photo_tools_raw_uncropped(&host_port));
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
    /* Page entry no longer repairs the key itself: it asks the plugin to
     * re-sync, which restores through RESTORE when it decides to. */
    assert(action_pop() == FX_Z63_PT_ACT_AREA_ENTER);
    assert(setting_writes == 0u && setting_area == FX_Z63_PHOTO_AREA_239);
    assert(z63_svc_photo_tools_restore(&host_port) == FX_OK);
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
    /* The tone page callbacks forward to the plugin regardless of the build;
     * the plugin refuses SDR HEIF when STATUS lacks SDR_WIRED. */
    assert(fx_z63_photo_sdr_open(NULL) == 1u);
    assert(action_pop() == FX_Z63_PT_ACT_SDR_JPEG);
    assert(fx_z63_photo_select_heif(NULL) == 1u);
    assert(action_pop() == FX_Z63_PT_ACT_SDR_HEIF);
    fx_test_z63_photo_tools_sdr_wired = 1;
    setting_tone = 1u;
    assert(fx_z63_photo_sdr_open(NULL) == 1u);
    assert(action_pop() == FX_Z63_PT_ACT_SDR_JPEG);
    assert(fx_z63_photo_select_heif(NULL) == 1u);
    assert(action_pop() == FX_Z63_PT_ACT_SDR_HEIF);
    /* The plugin performs the write through the service. */
    assert(z63_svc_photo_tools_write_tone(&host_port, 0u) == FX_OK);
    assert(setting_tone == 0u);
    assert(z63_svc_photo_tools_write_tone(&host_port, 1u) == FX_OK);
    assert(atomic_load_explicit(&host_port.photo.diag_last_tone_set,
                                memory_order_relaxed) == 1u);
    assert(atomic_load_explicit(&host_port.photo.diag_last_tone_readback,
                                memory_order_relaxed) == 1u);
    publish(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_READY, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(fx_z63_photo_tools_sdr_heif(&host_port));
    uint32_t ctx_words[0x300u / sizeof(uint32_t)] = {0};
    ctx_words[FX_Z63_PHOTO_CTX_COMBO_OFFSET / sizeof(uint32_t)] = 0u;
    ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / sizeof(uint32_t)] = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u);
    assert(ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / sizeof(uint32_t)] == 1u);
    assert(atomic_load_explicit(&host_port.photo.diag_ctx_callbacks,
                                memory_order_relaxed) == 1u);
    assert(fx_z63_photo_select_jpeg(NULL) == 1u);
    assert(action_pop() == FX_Z63_PT_ACT_SDR_JPEG);
    publish(0u, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(!fx_z63_photo_tools_sdr_heif(&host_port));
    fx_test_z63_photo_tools_sdr_preimage_ok = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(&host_port));
    fx_test_z63_photo_tools_sdr_preimage_ok = 1;
    feature_allowed = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(&host_port));
}

/* Port primitives: the plugin chose the value; the Port only proves the
 * write, reads it back and restores the previous value on a mismatch. */
static void publish(uint32_t flags, uint32_t area, uint32_t custom) {
    FxZ63PhotoToolsReport report = {flags, area, custom, 0u, 0u, 0u};
    assert(z63_svc_photo_tools_report(&host_port, &report) == FX_OK);
}

static void test_port_primitives(void) {
    FxZ63PortState *p = &host_port;
    init_port();
    assert(fx_z63_photo_tools_menu_allowed(p));
    assert(!fx_z63_photo_tools_sdr_wired());
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    assert(!fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_FX);
    assert(fx_z63_photo_tools_report() == NULL);
    fx_test_z63_photo_tools_sdr_wired = 1;
    assert(fx_z63_photo_tools_sdr_wired());
    assert(fx_z63_photo_tools_sdr_menu_allowed(p));

    /* Stock identities only: retired and private selectors never reach the
     * key. */
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_FX) == FX_OK);
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_DX) == FX_OK);
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_169) == FX_OK);
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_11) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_11);
    const uint32_t retired[3] = {
        FX_Z63_PHOTO_AREA_43, FX_Z63_PHOTO_AREA_239, FX_Z63_PHOTO_AREA_6524
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        setting_writes = 0u;
        assert(fx_z63_photo_tools_write_area(retired[i]) == FX_CAPABILITY);
        assert(setting_writes == 0u && setting_area == FX_Z63_PHOTO_AREA_11);
    }
    assert(fx_z63_photo_tools_write_area(5u) == FX_CAPABILITY);
    /* A non-stock key is replaced by the requested stock area and is never
     * written back on a failed read-back. */
    setting_area = FX_Z63_PHOTO_AREA_239;
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_DX) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_DX);
    assert(fx_z63_photo_tools_stock_area() == FX_Z63_PHOTO_AREA_DX);

    init_port();
    mismatch_after_area_write = 1;
    mismatch_value = FX_Z63_PHOTO_AREA_DX;
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_11) == FX_INTEGRITY);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX); /* previous value restored */
    allow_write = 0;
    assert(fx_z63_photo_tools_write_area(FX_Z63_PHOTO_AREA_11) == FX_INTEGRITY);
    allow_write = 1;
    setting_tone = 1u;
    assert(fx_z63_photo_tools_write_tone(0u) == FX_OK && setting_tone == 0u);
    assert(fx_z63_photo_tools_write_tone(1u) == FX_OK && setting_tone == 1u);
    assert(fx_z63_photo_tools_write_tone(2u) == FX_ARGUMENT);
    assert(fx_z63_photo_tools_release_mode() == setting_release);

    /* Service admission: busy recording and a withdrawn gate refuse writes. */
    init_port();
    assert(z63_svc_photo_tools_write_area(NULL, FX_Z63_PHOTO_TOOLS_AREA_DX) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_write_area(p, FX_Z63_PHOTO_TOOLS_AREA_239) == FX_CAPABILITY);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(z63_svc_photo_tools_write_area(p, FX_Z63_PHOTO_TOOLS_AREA_DX) == FX_CAPABILITY);
    assert(z63_svc_photo_tools_write_tone(p, 1u) == FX_CAPABILITY);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    feature_allowed = 0;
    assert(!fx_z63_photo_tools_menu_allowed(p));
    assert(z63_svc_photo_tools_write_area(p, FX_Z63_PHOTO_TOOLS_AREA_DX) == FX_CAPABILITY);
    assert(z63_svc_photo_tools_write_tone(p, 1u) == FX_CAPABILITY);
    assert(z63_svc_photo_tools_report(p, &(FxZ63PhotoToolsReport){0u}) == FX_OK);
    assert(setting_writes == 0u);
}

/* REPORT mirror: what the Port projects into menus and hooks. */
static void test_report_mirror(void) {
    FxZ63PortState *p = &host_port;
    FxZ63PhotoToolsReport report = {0u, FX_Z63_PHOTO_AREA_DX, 0u, 0u, 0u, 0u};
    init_port();
    fx_test_z63_photo_tools_sdr_wired = 1;
    assert(z63_svc_photo_tools_report(NULL, &report) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_report(p, NULL) == FX_ARGUMENT);
    report.flags = 1u << 20;
    assert(z63_svc_photo_tools_report(p, &report) == FX_ARGUMENT);
    report.flags = 0u;
    report.selected_custom = 4u;
    assert(z63_svc_photo_tools_report(p, &report) == FX_ARGUMENT);
    report.reserved = 1u;
    assert(z63_svc_photo_tools_report(p, &report) == FX_ARGUMENT);
    report.reserved = 0u;
    report.selected_custom = 0u;
    report.flags = FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_RAW_UNCROPPED;
    assert(z63_svc_photo_tools_report(p, &report) == FX_OK);
    assert(fx_z63_photo_tools_sdr_heif(p) && fx_z63_photo_tools_raw_uncropped(p));
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_DX);
    assert(fx_z63_photo_tools_display_area(p) == FX_Z63_PHOTO_AREA_DX);
    /* A private selector is only displayed while the plugin says Route B is
     * live. */
    report.flags = 0u;
    report.selected_custom = FX_Z63_PHOTO_AREA_239;
    assert(z63_svc_photo_tools_report(p, &report) == FX_OK);
    assert(fx_z63_photo_tools_display_area(p) == FX_Z63_PHOTO_AREA_DX);
    report.flags = FX_Z63_PT_R_ROUTEB_ACTIVE;
    assert(z63_svc_photo_tools_report(p, &report) == FX_OK);
    /* Without the production adapters the Port never shows a private
     * selector (the Route B production fixture covers that path). */
    assert(fx_z63_photo_tools_display_area(p) == FX_Z63_PHOTO_AREA_DX);
    assert(fx_z63_photo_tools_image_area(p) == FX_Z63_PHOTO_AREA_DX);
    /* arm() drops the mirror: the plugin must republish after any re-arm. */
    fx_z63_photo_tools_arm(p);
    assert(fx_z63_photo_tools_report() == NULL);
    assert(!fx_z63_photo_tools_sdr_heif(p));
    assert(fx_z63_photo_tools_display_area(p) == FX_Z63_PHOTO_AREA_FX);
}

/* RESTORE is the exit path: it needs APP_READY and preimage, never admission. */
static void test_restore(void) {
    FxZ63PortState *p = &host_port;
    const uint32_t retired[3] = {
        FX_Z63_PHOTO_AREA_43, FX_Z63_PHOTO_AREA_239, FX_Z63_PHOTO_AREA_6524
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        init_port();
        publish(FX_Z63_PT_R_ROUTEB_ACTIVE, FX_Z63_PHOTO_AREA_DX, FX_Z63_PHOTO_AREA_239);
        setting_area = retired[i];
        setting_writes = 0u;
        assert(z63_svc_photo_tools_restore(p) == FX_OK);
        assert(setting_writes == 1u && setting_area == FX_Z63_PHOTO_AREA_FX);
        assert(fx_z63_photo_tools_report() == NULL);
        assert(fx_z63_photo_tools_display_area(p) == FX_Z63_PHOTO_AREA_FX);
    }
    init_port();
    /* A retired key is replaced by a valid ordinary area (FX), not by a
     * mirror. */
    setting_area = FX_Z63_PHOTO_AREA_239;
    assert(z63_svc_photo_tools_restore(p) == FX_OK);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    init_port();
    setting_area = FX_Z63_PHOTO_AREA_DX;
    setting_writes = 0u;
    assert(z63_svc_photo_tools_restore(p) == FX_OK);
    assert(setting_writes == 0u && setting_area == FX_Z63_PHOTO_AREA_DX);
    init_port();
    feature_allowed = 0;
    setting_area = FX_Z63_PHOTO_AREA_239;
    assert(z63_svc_photo_tools_restore(p) == FX_OK); /* gate already withdrawn */
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    init_port();
    fx_test_z63_photo_preimage_ok = 0;
    assert(z63_svc_photo_tools_restore(p) == FX_INTEGRITY);
    assert(fx_z63_photo_tools_report() == NULL); /* mirrors dropped even on failure */
    init_port();
    atomic_store_explicit(&p->fenestra_booted, 0u, memory_order_release);
    setting_area = FX_Z63_PHOTO_AREA_239;
    setting_writes = 0u;
    assert(z63_svc_photo_tools_restore(p) == FX_OK); /* no setting I/O before APP_READY */
    assert(setting_writes == 0u && setting_area == FX_Z63_PHOTO_AREA_239);
    init_port();
    setting_area = FX_Z63_PHOTO_AREA_239;
    allow_write = 0;
    assert(z63_svc_photo_tools_restore(p) == FX_INTEGRITY);
    init_port();
    setting_area = FX_Z63_PHOTO_AREA_239;
    setting_writes = 0u;
    fx_z63_photo_tools_arm(p);
    assert(setting_writes == 0u && setting_area == FX_Z63_PHOTO_AREA_239); /* arm never writes */
    init_port();
    setting_area = FX_Z63_PHOTO_AREA_DX;
    fx_z63_photo_tools_arm(p);
    assert(setting_area == FX_Z63_PHOTO_AREA_DX);
}

/* Firmware hook: it projects the plugin's SDR_READY decision, nothing else. */
static void test_sdr_hook(void) {
    FxZ63PortState *p = &host_port;
    uint32_t ctx_words[0x300u / sizeof(uint32_t)] = {0};
    uint32_t *combo = &ctx_words[FX_Z63_PHOTO_CTX_COMBO_OFFSET / sizeof(uint32_t)];
    uint32_t *mode = &ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / sizeof(uint32_t)];
    init_port();
    assert(fx_z63_photo_tools_sdr_apply_ctx(NULL) == FX_Z63_PHOTO_SDR_MODE_JPEG);
    *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* no report: stock */
    publish(FX_Z63_PT_R_SDR_HEIF, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* SDR_HEIF alone is not READY */
    publish(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_READY, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
    assert(atomic_load_explicit(&p->photo.diag_last_route_ready, memory_order_relaxed) == 1u);
    assert(atomic_load_explicit(&p->photo.diag_last_ctx_combo, memory_order_relaxed) == 0u);
    assert(atomic_load_explicit(&p->photo.diag_last_ctx_mode, memory_order_relaxed) == 0u);
    assert(atomic_load_explicit(&p->photo.diag_last_ctx_effective, memory_order_relaxed) == 1u);
    *mode = 1u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u); /* HEIF stays HEIF */
    *mode = 2u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 2u && *mode == 2u); /* untouched */
    *mode = 0u; *combo = 3u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u);
    *mode = 0u; *combo = 1u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* combo 1 untouched */
    *combo = 0u;
    assert(atomic_load_explicit(&p->photo.diag_ctx_callbacks, memory_order_relaxed) == 7u);
    /* The Port menu still refuses the SDR page when the build lacks the route. */
    fx_test_z63_photo_tools_sdr_wired = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    fx_test_z63_photo_tools_sdr_preimage_ok = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    fx_test_z63_photo_tools_sdr_preimage_ok = 1;
    feature_allowed = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
}

static void test_menu_actions_forwarded(void) {
    init_port();
    /* Every Port menu callback only forwards an action code to the plugin. */
    assert(fx_z63_photo_sdr_open(NULL) == 1u && action_pop() == FX_Z63_PT_ACT_SDR_JPEG);
    assert(fx_z63_photo_select_jpeg(NULL) == 1u && action_pop() == FX_Z63_PT_ACT_SDR_JPEG);
    assert(fx_z63_photo_select_heif(NULL) == 1u && action_pop() == FX_Z63_PT_ACT_SDR_HEIF);
    assert(fx_z63_photo_tools_menu_action(99u) == 0);
    assert(action_head == action_tail);
    assert(setting_writes == 0u && setting_tone == 0u); /* the Port wrote nothing */
    /* Page entry: AREA_ENTER first, then the stock enter, no setting write. */
    init_port();
    assert(fx_z63_photo_area_enter(NULL) == 0u && ui_stock_enter_calls == 0);
    assert(fx_z63_photo_area_item(FX_Z63_PHOTO_AREA_DX) == 0x2a28u);
}

int main(void) {
    test_port_primitives();
    test_report_mirror();
    test_restore();
    test_sdr_hook();
    test_image_area_layout();
    test_area_layout();
    test_tone_layout();
    test_menu_actions_forwarded();
    printf("PASS item51 photo tools: primitives/report-mirror/restore/sdr-hook/menu-forward\n");
    return 0;
}
