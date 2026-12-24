#include "../src/platform/z63_c201/port.h"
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
static uint32_t setting_drive = 1u;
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
    if (key == FX_Z63_PHOTO_KEY_DRIVE) return setting_drive;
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
    (void)ui_stock_enter_calls;
    (void)action_pop;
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
    /* The kind of continuous shooting keeps its value on Single: it does not count there. */
    setting_release = 5u;
    assert(fx_z63_photo_tools_release_mode() == 5u);
    setting_drive = 0u;
    assert(fx_z63_photo_tools_release_mode() == 0u);
    setting_drive = 1u; setting_release = 0u;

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

/* Firmware hook: the user's choice, and the camera's state at the photo. */
static void test_sdr_hook(void) {
    FxZ63PortState *p = &host_port;
    uint32_t ctx_words[0x300u / sizeof(uint32_t)] = {0};
    uint32_t *combo = &ctx_words[FX_Z63_PHOTO_CTX_COMBO_OFFSET / sizeof(uint32_t)];
    uint32_t *mode = &ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / sizeof(uint32_t)];
    init_port();
    assert(fx_z63_photo_tools_sdr_apply_ctx(NULL) == FX_Z63_PHOTO_SDR_MODE_JPEG);
    *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* no report: stock */
    publish(FX_Z63_PT_R_SDR_READY, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* not chosen */
    publish(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_READY, FX_Z63_PHOTO_AREA_FX, 0u);
    setting_tone = 1u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* HLG since the report */
    setting_tone = 0u; setting_release = 3u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* high-speed frame capture */
    setting_release = 0u;
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* recording */
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    publish(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_AREA_FX, 0u);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && *mode == 0u);
    assert(atomic_load_explicit(&p->photo.diag_last_route_ready, memory_order_relaxed) == 0u);
    publish(FX_Z63_PT_R_SDR_HEIF, FX_Z63_PHOTO_AREA_FX, 0u); /* a report from before the camera was ready is enough */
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
    assert(atomic_load_explicit(&p->photo.diag_ctx_callbacks, memory_order_relaxed) == 11u);
    /* The Port menu still refuses the SDR page when the build lacks the route. */
    fx_test_z63_photo_tools_sdr_wired = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    fx_test_z63_photo_tools_sdr_preimage_ok = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
    fx_test_z63_photo_tools_sdr_preimage_ok = 1;
    feature_allowed = 0;
    assert(!fx_z63_photo_tools_sdr_menu_allowed(p));
}

int main(void) {
    test_port_primitives();
    test_report_mirror();
    test_restore();
    test_sdr_hook();
    printf("PASS item51 photo tools: primitives/report-mirror/restore/sdr-hook\n");
    return 0;
}
