#define _CRT_SECURE_NO_WARNINGS
#include "fenestra_z63_sdk.h"
#include "port.h"
#include "sdk_services/z63_nlog_nr.h"
#include "sdk_services/z63_pixel_shift.h"
#include "sdk_services/z63_photo_enhance.h"
#include "sdk_services/z63_photo_tools.h"
#include "sdk_services/z63_raw_precapture.h"

#include <assert.h>
#include <stdatomic.h>
#include <string.h>

static FxZ63PortState port_state;

static int nlog_apply_rc;
static uint32_t nlog_apply_calls, nlog_apply_level, nlog_restore_calls;
static int nlog_restore_rc;

int fx_z63_nlog_nr_apply(FxZ63PortState *port, uint32_t level)
{
    assert(port == &port_state);
    nlog_apply_level = level;
    ++nlog_apply_calls;
    return nlog_apply_rc;
}

int fx_z63_nlog_nr_restore(FxZ63PortState *port)
{
    assert(port == &port_state);
    ++nlog_restore_calls;
    return nlog_restore_rc;
}

static uint32_t raw_release = 6u, raw_quality = 0u, raw_compression = 4u;
static uint32_t raw_hsfc = 2u, raw_mode_out = 1u;
static int raw_selection_ok = 1, raw_master = 1, raw_allowed = 1;
static int tools_menu = 1;

uint32_t fx_z63_raw_setting_get(uint32_t key)
{
    if (key == FX_Z63_PC_KEY_RELEASE)
        return raw_release;
    if (key == FX_Z63_PC_KEY_QUALITY)
        return raw_quality;
    if (key == FX_Z63_PC_KEY_COMPRESSION)
        return raw_compression;
    assert(0);
    return 0u;
}

int fx_z63_pc_selection(uint32_t release, uint32_t quality,
                        uint32_t compression, uint32_t *frame_mode)
{
    assert(release == raw_release && quality == raw_quality &&
           compression == raw_compression && frame_mode);
    if (!raw_selection_ok)
        return 0;
    *frame_mode = raw_mode_out;
    return 1;
}

uint32_t fx_z63_pc_hsfc(void)
{
    return raw_hsfc;
}

int fx_z63_item51_master(const FxZ63Item51 *item51)
{
    assert(item51 == &port_state.item51);
    return raw_master;
}

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    assert(port == &port_state);
    assert(strcmp(id, FX_Z63_RAW_PRECAPTURE_FEATURE_ID) == 0 ||
           strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0);
    return strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0 ? tools_menu : raw_allowed;
}

static int pixel_allowed = 1;
static uint32_t pixel_size = 8u, pixel_selected = 2u;
static int pixel_cycle_rc = 1, pixel_clear_rc = 1, pixel_toggle_rc = 1;
static uint32_t pixel_cycle_calls, pixel_clear_calls, pixel_toggle_calls;
static uint32_t pixel_toggle_index;

int fx_z63_pixel_shift_allowed(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return pixel_allowed;
}

uint32_t fx_z63_pixel_shift_size(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return pixel_size;
}

uint32_t fx_z63_pixel_shift_selected(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return pixel_selected;
}

int fx_z63_pixel_shift_cycle_size(FxZ63PortState *port)
{
    assert(port == &port_state);
    ++pixel_cycle_calls;
    return pixel_cycle_rc;
}

int fx_z63_pixel_shift_clear(FxZ63PortState *port)
{
    assert(port == &port_state);
    ++pixel_clear_calls;
    return pixel_clear_rc;
}

int fx_z63_pixel_shift_toggle(FxZ63PortState *port, uint32_t index)
{
    assert(port == &port_state);
    pixel_toggle_index = index;
    ++pixel_toggle_calls;
    return pixel_toggle_rc;
}

/* photo_tools.c is linked for real; these are the Port-internal symbols it
 * calls (gate, stock setting access, worker action queue). */
FxZ63PortState *fx_z63_port_state(void) { return &port_state; }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes) != 0;
}
/* Stock Route B targets and the firmware allocator (defsym on target). */
static uint8_t routeb_heap[8192];
uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t a, uint64_t b) { (void)a; (void)b; return 0u; }
uint64_t fx_z63_photo_routeb_stock_heif(uint64_t a, uint64_t b) { (void)a; (void)b; return 0u; }
uint32_t fx_z63_photo_routeb_stock_lv(uint64_t a, uint64_t b) { (void)a; (void)b; return 0u; }
uint64_t fx_z63_photo_routeb_stock_af(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; return 0u; }
void *fx_z63_photo_routeb_alloc(uint32_t a, uint32_t b)
{ (void)b; return a <= sizeof(routeb_heap) ? routeb_heap : NULL; }
void fx_z63_photo_routeb_release(void *p) { (void)p; }
static int tools_busy = 0;
int fx_test_z63_photo_preimage_ok = 1;
int fx_test_z63_photo_routeb_preimages_ok = 1;
int fx_test_z63_photo_tools_sdr_wired = 0;
int fx_test_z63_photo_tools_sdr_preimage_ok = 1;
static uint32_t setting_image_area = 1u, setting_tone = 0u, setting_release = 1u;
static uint32_t setting_set_calls, setting_set_fail_key;

uint32_t fx_z63_photo_setting_get(uint32_t key)
{
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) return setting_image_area;
    if (key == FX_Z63_PHOTO_KEY_TONE_MODE) return setting_tone;
    if (key == FX_Z63_PHOTO_KEY_RELEASE) return setting_release;
    return 0u;
}

uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value)
{
    ++setting_set_calls;
    if (key == setting_set_fail_key) return 0u; /* stock refuses */
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) setting_image_area = value;
    else if (key == FX_Z63_PHOTO_KEY_TONE_MODE) setting_tone = value;
    return 1u;
}

int fx_z63_item51_record_busy(void)
{
    return tools_busy;
}


int fx_z63_worker_action_feature(uint32_t feature, uint32_t action)
{
    assert(feature == FX_Z63_PHOTO_TOOLS_FEATURE_ID);

    (void)action;
    return 0;
}
static int enhance_menu = 1;
static uint32_t enhance_flicker = FX_Z63_PHOTO_ENHANCE_FLICKER_LOW;
static uint32_t enhance_dark = FX_Z63_PHOTO_ENHANCE_DARK_STOCK;
static uint32_t enhance_flicker_calls, enhance_flicker_level;
static uint32_t enhance_dark_calls, enhance_dark_level, enhance_restore_calls;

int fx_z63_photo_enhance_menu_allowed(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return enhance_menu;
}

uint32_t fx_z63_photo_enhance_flicker(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return enhance_flicker;
}

uint32_t fx_z63_photo_enhance_dark_current(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return enhance_dark;
}

FxResult fx_z63_photo_enhance_select_flicker(FxZ63PortState *port, uint32_t level)
{
    assert(port == &port_state);
    enhance_flicker_level = level;
    ++enhance_flicker_calls;
    return FX_OK;
}

FxResult fx_z63_photo_enhance_select_dark_current(FxZ63PortState *port, uint32_t level)
{
    assert(port == &port_state);
    enhance_dark_level = level;
    ++enhance_dark_calls;
    return FX_OK;
}

FxResult fx_z63_photo_enhance_rollback(FxZ63PortState *port)
{
    assert(port == &port_state);
    ++enhance_restore_calls;
    return FX_OK;
}

static void test_nlog_nr(void)
{
    assert(z63_svc_nlog_nr_apply(NULL, 0u) == FX_ARGUMENT);
    assert(z63_svc_nlog_nr_apply(&port_state, FX_Z63_NLOG_NR_LEVEL_HIGH + 1u) == FX_ARGUMENT);
    assert(nlog_apply_calls == 0u);
    nlog_apply_rc = 0;
    assert(z63_svc_nlog_nr_apply(&port_state, FX_Z63_NLOG_NR_LEVEL_HIGH) == FX_OK);
    assert(nlog_apply_calls == 1u && nlog_apply_level == FX_Z63_NLOG_NR_LEVEL_HIGH);
    nlog_apply_rc = -1;
    assert(z63_svc_nlog_nr_apply(&port_state, FX_Z63_NLOG_NR_LEVEL_LOW) == FX_CAPABILITY);
    nlog_restore_rc = 0;
    assert(z63_svc_nlog_nr_restore(NULL) == FX_ARGUMENT);
    assert(z63_svc_nlog_nr_restore(&port_state) == FX_OK);
    assert(nlog_restore_calls == 1u);
    nlog_restore_rc = -1;
    assert(z63_svc_nlog_nr_restore(&port_state) == FX_CAPABILITY);
}

static void test_raw_precapture(void)
{
    FxZ63RawPrecaptureStatus status;
    memset(&status, 0xff, sizeof(status));
    port_state.precapture.used = 2u;
    port_state.precapture.rejected = 1u;
    port_state.precapture.admitted = 9u;
    port_state.precapture.kept = 8u;
    port_state.precapture.published = 7u;
    port_state.precapture.refused = 3u;
    port_state.precapture.last_refused = 5u;
    assert(z63_svc_raw_precapture_status(NULL, &status) == FX_ARGUMENT);
    assert(z63_svc_raw_precapture_status(&port_state, NULL) == FX_ARGUMENT);
    assert(z63_svc_raw_precapture_status(&port_state, &status) == FX_OK);
    assert(status.allowed == 1u && status.release == raw_release &&
           status.quality == raw_quality && status.compression == raw_compression &&
           status.frame_mode == raw_mode_out && status.hsfc == raw_hsfc);
    assert(status.ring_used == 2u && status.ring_rejected == 1u &&
           status.admitted == 9u && status.kept == 8u &&
           status.published == 7u && status.refused == 3u &&
           status.last_refused == 5u);
    raw_selection_ok = 0;
    raw_master = 0;
    assert(z63_svc_raw_precapture_status(&port_state, &status) == FX_OK);
    assert(status.allowed == 0u &&
           status.frame_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
}

static void test_pixel_shift(void)
{
    fx_z63_pixel_shift_init(&port_state.pixel_shift);
    port_state.pixel_shift.frame_count = 6u;
    atomic_store_explicit(&port_state.pixel_shift.busy, 0u, memory_order_release);
    atomic_store_explicit(&port_state.pixel_shift.merge_state, 2u, memory_order_release);
    atomic_store_explicit(&port_state.pixel_shift.last_result, 0u, memory_order_release);
    atomic_store_explicit(&port_state.pixel_shift.progress_staged, 3u, memory_order_release);
    atomic_store_explicit(&port_state.pixel_shift.progress_total, 8u, memory_order_release);

    FxZ63PixelShiftStatus status;
    assert(z63_svc_pixel_shift_status(NULL, &status) == FX_ARGUMENT);
    assert(z63_svc_pixel_shift_status(&port_state, NULL) == FX_ARGUMENT);
    assert(z63_svc_pixel_shift_status(&port_state, &status) == FX_OK);
    assert(status.allowed == 1u && status.group_size == 8u &&
           status.frame_count == 6u && status.selected == 2u &&
           status.merge_state == 2u && status.progress_staged == 3u &&
           status.progress_total == 8u);

    assert(z63_svc_pixel_shift_toggle(NULL, 0u) == FX_ARGUMENT);
    assert(z63_svc_pixel_shift_toggle(&port_state, FX_Z63_PIXEL_SHIFT_MAX_FRAMES) ==
           FX_ARGUMENT);
    assert(pixel_toggle_calls == 0u);
    assert(z63_svc_pixel_shift_cycle_size(&port_state) == FX_OK);
    assert(z63_svc_pixel_shift_clear(&port_state) == FX_OK);
    assert(z63_svc_pixel_shift_toggle(&port_state, 3u) == FX_OK);
    assert(pixel_cycle_calls == 1u && pixel_clear_calls == 1u &&
           pixel_toggle_calls == 1u && pixel_toggle_index == 3u);

    pixel_allowed = 0;
    pixel_cycle_rc = 0;
    assert(z63_svc_pixel_shift_cycle_size(&port_state) == FX_CAPABILITY);
    pixel_allowed = 1;
    atomic_store_explicit(&port_state.pixel_shift.busy, 1u, memory_order_release);
    pixel_clear_rc = 0;
    assert(z63_svc_pixel_shift_clear(&port_state) == FX_BUSY);
}

static void test_photo_tools(void)
{
    FxZ63PhotoToolsStatus status;
    FxZ63PhotoToolsReport report;
    FxZ63PhotoToolsRouteB routeb;
    FxZ63PhotoToolsXmpChunk chunk;
    uint32_t area_calls;

    raw_master = 1;
    fx_z63_photo_tools_init(&port_state.photo);
    /* STATUS is observation only: every flag derives from the environment. */
    assert(z63_svc_photo_tools_status(NULL, &status) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_status(&port_state, NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_status(&port_state, &status) == FX_OK);

    assert(status.flags == (FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE |
                            FX_Z63_PT_F_SDR_PREIMAGE | FX_Z63_PT_F_ROUTEB_PREIMAGE |
                            FX_Z63_PT_F_ORDINARY));
    assert(status.stock_area == FX_Z63_PHOTO_TOOLS_AREA_DX && status.tone_mode == 0u &&
           status.release_mode == 1u && status.reserved == 0u);
    atomic_store_explicit(&port_state.fenestra_booted, 1u, memory_order_release);
    tools_busy = 1;
    fx_test_z63_photo_tools_sdr_wired = 1;
    setting_release = 5u;
    assert(z63_svc_photo_tools_status(&port_state, &status) == FX_OK);
    assert(status.flags == (FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE |
                            FX_Z63_PT_F_SDR_PREIMAGE | FX_Z63_PT_F_ROUTEB_PREIMAGE |
                            FX_Z63_PT_F_RECORD_BUSY | FX_Z63_PT_F_BOOTED |
                            FX_Z63_PT_F_SDR_WIRED));
    tools_busy = 0;
    fx_test_z63_photo_tools_sdr_wired = 0;
    setting_release = 1u;

    /* WRITE_AREA: Port validates the stock identity, the plugin chose it. */
    assert(z63_svc_photo_tools_write_area(NULL, FX_Z63_PHOTO_TOOLS_AREA_DX) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_write_area(&port_state, FX_Z63_PHOTO_TOOLS_AREA_239) ==
           FX_CAPABILITY);
    area_calls = setting_set_calls;
    tools_busy = 1;
    assert(z63_svc_photo_tools_write_area(&port_state, FX_Z63_PHOTO_TOOLS_AREA_16_9) ==
           FX_CAPABILITY);
    assert(setting_set_calls == area_calls);
    tools_busy = 0;
    assert(z63_svc_photo_tools_write_area(&port_state, FX_Z63_PHOTO_TOOLS_AREA_16_9) == FX_OK);
    assert(setting_set_calls == area_calls + 1u && setting_image_area == FX_Z63_PHOTO_TOOLS_AREA_16_9);
    /* Stock refuses: the read-back differs, the previous value is restored. */
    setting_set_fail_key = FX_Z63_PHOTO_KEY_IMAGE_AREA;
    assert(z63_svc_photo_tools_write_area(&port_state, FX_Z63_PHOTO_TOOLS_AREA_DX) == FX_INTEGRITY);
    setting_set_fail_key = 0u;
    assert(setting_image_area == FX_Z63_PHOTO_TOOLS_AREA_16_9);
    assert(z63_svc_photo_tools_write_area(&port_state, FX_Z63_PHOTO_TOOLS_AREA_DX) == FX_OK);

    /* WRITE_TONE */
    assert(z63_svc_photo_tools_write_tone(NULL, 0u) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_write_tone(&port_state, 2u) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_write_tone(&port_state, FX_Z63_PHOTO_TOOLS_SDR_HEIF) == FX_OK);
    assert(setting_tone == 1u);
    assert(z63_svc_photo_tools_write_tone(&port_state, FX_Z63_PHOTO_TOOLS_SDR_JPEG) == FX_OK);
    assert(setting_tone == 0u);

    /* REPORT: unknown flags and non-catalog custom selectors are rejected. */
    memset(&report, 0, sizeof(report));
    assert(z63_svc_photo_tools_report(NULL, &report) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_report(&port_state, NULL) == FX_ARGUMENT);
    report.flags = 1u << 31;
    assert(z63_svc_photo_tools_report(&port_state, &report) == FX_ARGUMENT);
    report.flags = 0u;
    report.selected_custom = 5u;
    assert(z63_svc_photo_tools_report(&port_state, &report) == FX_ARGUMENT);
    report.selected_custom = FX_Z63_PHOTO_TOOLS_AREA_239;
    report.reserved = 1u;
    assert(z63_svc_photo_tools_report(&port_state, &report) == FX_ARGUMENT);
    report.reserved = 0u;
    report.flags = FX_Z63_PT_R_RAW_UNCROPPED | FX_Z63_PT_R_ROUTEB_ACTIVE;
    report.image_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    assert(z63_svc_photo_tools_report(&port_state, &report) == FX_OK);
    assert(fx_z63_photo_tools_raw_uncropped(&port_state));
    /* The menu only shows a private selector once a valid ROUTEB_CONFIG
     * is live (published further below). */
    assert(fx_z63_photo_tools_display_area(&port_state) == FX_Z63_PHOTO_TOOLS_AREA_DX);

    /* ROUTEB_CONFIG: trust boundary on the published geometry. */
    memset(&routeb, 0, sizeof(routeb));
    routeb.selector = 7u;
    assert(z63_svc_photo_tools_routeb_config(NULL, &routeb) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_routeb_config(&port_state, &routeb) == FX_ARGUMENT);
    routeb.selector = FX_Z63_PHOTO_TOOLS_AREA_239;
    routeb.roi_x = 8u;
    assert(z63_svc_photo_tools_routeb_config(&port_state, &routeb) == FX_ARGUMENT);
    routeb.roi_x = 0u;
    routeb.roi_w = FX_Z63_PHOTO_ROI_FX_L_W;
    routeb.roi_h = 7u; /* not 8-aligned */
    assert(z63_svc_photo_tools_routeb_config(&port_state, &routeb) == FX_ARGUMENT);
    routeb.roi_y = 752u;
    routeb.roi_h = 2528u;
    routeb.lv_num = 239u;
    routeb.lv_den = 100u;
    routeb.af_x = 1u;
    assert(z63_svc_photo_tools_routeb_config(&port_state, &routeb) == FX_ARGUMENT);
    routeb.af_x = 0u;
    routeb.af_y = routeb.roi_y;
    routeb.af_w = routeb.roi_w;
    routeb.af_h = routeb.roi_h;
    fx_test_z63_photo_routeb_preimages_ok = 0;
    assert(z63_svc_photo_tools_routeb_config(&port_state, &routeb) == FX_CAPABILITY);
    fx_test_z63_photo_routeb_preimages_ok = 1;
    assert(z63_svc_photo_tools_routeb_config(&port_state, &routeb) == FX_OK);
    assert(atomic_load_explicit(&port_state.photo.selected_custom, memory_order_acquire) ==
           FX_Z63_PHOTO_TOOLS_AREA_239);
    assert(atomic_load_explicit(&port_state.photo.wide_roi_h, memory_order_acquire) == 2528u);
    assert(fx_z63_photo_tools_display_area(&port_state) == FX_Z63_PHOTO_TOOLS_AREA_239);

    /* XMP bridge: chunks must be contiguous and a commit needs the markers. */
    memset(&chunk, 0, sizeof(chunk));
    assert(z63_svc_photo_tools_xmp_chunk(NULL, &chunk, 1u) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 0u) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk,
           FX_Z63_PHOTO_TOOLS_XMP_CHUNK + 1u) == FX_ARGUMENT);
    chunk.total = 40u;
    chunk.offset = 4u; /* out of order */
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 4u) == FX_ARGUMENT);
    chunk.offset = 0u;
    memcpy(chunk.data, "<?xpacket begin=\x22\x22 id=\x22W5M0Mp", 32u);
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 32u) == FX_OK);
    chunk.offset = 36u; /* gap */
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 4u) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_xmp_commit(NULL, &chunk) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_xmp_commit(&port_state, &chunk) == FX_INTEGRITY); /* incomplete */
    assert(fx_z63_photo_tools_xmp_packet(NULL, NULL) == NULL);
    chunk.offset = 32u;
    memcpy(chunk.data, "CehiHzre SzNTc\x22?>\0", 17u);
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 7u) == FX_OK); /* 39 bytes */
    assert(z63_svc_photo_tools_xmp_commit(&port_state, &chunk) == FX_INTEGRITY); /* no NUL yet */
    chunk.offset = 39u;
    chunk.data[0] = 0u;
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 1u) == FX_OK); /* complete */
    assert(z63_svc_photo_tools_xmp_chunk(&port_state, &chunk, 1u) == FX_ARGUMENT); /* overrun */
    chunk.aspect = 3u;
    assert(z63_svc_photo_tools_xmp_commit(&port_state, &chunk) == FX_OK);
    {
        uint32_t bytes = 0u, aspect = 1u;
        const uint8_t *packet = fx_z63_photo_tools_xmp_packet(&bytes, &aspect);
        assert(packet && bytes == 40u && aspect == chunk.aspect);
        assert(memcmp(packet, "<?xpacket begin=", 16u) == 0);
    }
    fx_z63_photo_tools_xmp_clear();
    assert(z63_svc_photo_tools_xmp_commit(&port_state, &chunk) == FX_INTEGRITY);
    assert(fx_z63_photo_tools_xmp_packet(NULL, NULL) == NULL);

    /* RESTORE: exit path, needs APP_READY + preimage but not admission. */
    tools_menu = 0;
    assert(z63_svc_photo_tools_restore(&port_state) == FX_OK);
    assert(fx_z63_photo_tools_report() == NULL);
    tools_menu = 1;
    fx_test_z63_photo_preimage_ok = 0;
    assert(z63_svc_photo_tools_restore(&port_state) == FX_INTEGRITY);
    fx_test_z63_photo_preimage_ok = 1;
    assert(z63_svc_photo_tools_restore(NULL) == FX_ARGUMENT);
}
static void test_photo_enhance(void)
{
    FxZ63PhotoEnhanceStatus status;
    assert(z63_svc_photo_enhance_status(NULL, &status) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_status(&port_state, NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_status(&port_state, &status) == FX_OK);
    assert(status.menu_allowed == 1u &&
           status.flicker == FX_Z63_PHOTO_ENHANCE_FLICKER_LOW &&
           status.dark_current == FX_Z63_PHOTO_ENHANCE_DARK_STOCK &&
           status.reserved == 0u);
    assert(z63_svc_photo_enhance_select_flicker(NULL, 0u) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_select_flicker(&port_state,
                                                FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH + 1u) ==
           FX_ARGUMENT);
    assert(z63_svc_photo_enhance_select_flicker(&port_state,
                                                FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH) == FX_OK);
    assert(enhance_flicker_calls == 1u &&
           enhance_flicker_level == FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH);
    assert(z63_svc_photo_enhance_select_dark_current(&port_state,
                                                     FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED + 1u) ==
           FX_ARGUMENT);
    assert(z63_svc_photo_enhance_select_dark_current(&port_state,
                                                     FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED) ==
           FX_OK);
    assert(enhance_dark_calls == 1u &&
           enhance_dark_level == FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED);
    assert(z63_svc_photo_enhance_restore(NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_restore(&port_state) == FX_OK);
    assert(enhance_restore_calls == 1u);
}

int main(void)
{
    memset(&port_state, 0, sizeof(port_state));
    test_nlog_nr();
    test_raw_precapture();
    test_pixel_shift();
    test_photo_tools();
    test_photo_enhance();
    return 0;
}
