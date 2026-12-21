#define _CRT_SECURE_NO_WARNINGS
#include "fenestra_z63_sdk.h"
#include "port.h"
#include "sdk_services/z63_pixel_shift.h"
#include "sdk_services/z63_photo_enhance.h"
#include "sdk_services/z63_photo_tools.h"

#include <assert.h>
#include <stdatomic.h>
#include <string.h>

static FxZ63PortState port_state;
static int tools_menu = 1;
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    assert(port == &port_state);
    if (id && strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0)
        return tools_menu;
    return id && strcmp(id, FX_Z63_PHOTO_ENHANCE_FEATURE) == 0;
}
uint32_t fx_test_z63_photo_enhance_stock[2];
uint32_t fx_test_z63_photo_enhance_exposure[FX_Z63_EXPOSURE_TRACKED_COUNT];
uint32_t fx_test_z63_photo_enhance_release;
uint32_t fx_test_z63_photo_enhance_set_calls;
int fx_test_z63_photo_enhance_preimage_ok = 1;
static uint8_t photo_cfg[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES];
static uint32_t photo_cfg_calls;
uint32_t fx_test_z63_photo_enhance_cfg_read(uint8_t *out, uint32_t capacity)
{
    if (!out || capacity < sizeof(photo_cfg)) return 0u;
    memcpy(out, photo_cfg, sizeof(photo_cfg));
    ++photo_cfg_calls;
    return sizeof(photo_cfg);
}
uint32_t fx_test_z63_photo_enhance_cfg_write(const uint8_t *data, uint32_t bytes)
{
    if (!data || bytes != sizeof(photo_cfg)) return 0u;
    memcpy(photo_cfg, data, bytes);
    ++photo_cfg_calls;
    return bytes;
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
static void test_pixel_shift(void)
{
    fx_z63_pixel_shift_service_init(&port_state.pixel_shift.service);
    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    memset(&reply, 0, sizeof(reply));
    request.arg[2] = FX_Z63_PIXEL_SHIFT_STATUS;

    assert(z63_svc_pixel_shift_call(NULL, &request, &reply) == FX_ARGUMENT);
    assert(z63_svc_pixel_shift_call(&port_state, NULL, &reply) == FX_ARGUMENT);
    assert(z63_svc_pixel_shift_call(&port_state, &request, NULL) == FX_ARGUMENT);
    assert(z63_svc_pixel_shift_call(&port_state, &request, &reply) == FX_OK);
    FxZ63PixelShiftStatus status;
    memcpy(&status, reply.data, sizeof(status));
    assert(reply.bytes == sizeof(status) && status.busy == 0u &&
           status.merge_state == FX_Z63_PIXEL_SHIFT_IDLE &&
           status.scan_active == 0u);

    request.bytes = 1u;
    assert(z63_svc_pixel_shift_call(&port_state, &request, &reply) == FX_ARGUMENT);
    request.bytes = 0u;
    request.arg[2] = FX_Z63_PIXEL_SHIFT_RUN;
    assert(z63_svc_pixel_shift_call(&port_state, &request, &reply) == FX_STATE);
    request.arg[2] = 99u;
    assert(z63_svc_pixel_shift_call(&port_state, &request, &reply) == FX_ARGUMENT);

    fx_z63_pixel_shift_hook_reset(&port_state);
    request.arg[2] = FX_Z63_PIXEL_SHIFT_STATUS;
    assert(z63_svc_pixel_shift_call(&port_state, &request, &reply) == FX_OK);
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
    memset(&port_state, 0, sizeof(port_state));
    fx_z63_photo_enhance_init(&port_state.photo_enhance);
    atomic_store(&port_state.fenestra_master_on, 1u);
    atomic_store(&port_state.app_ready, 1u);
    fx_test_z63_photo_enhance_stock[0] = 0u;
    fx_test_z63_photo_enhance_stock[1] = 0u;
    fx_test_z63_photo_enhance_release = 0u;
    fx_test_z63_photo_enhance_set_calls = 0u;
    fx_test_z63_photo_enhance_preimage_ok = 1;
    FxZ63PhotoEnhanceStatus status;
    assert(z63_svc_photo_enhance_status(NULL, &status) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_status(&port_state, NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_status(&port_state, &status) == FX_OK);
    assert((status.flags & FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED) != 0u);
    assert(z63_svc_photo_enhance_write_smoothing(NULL, 1u) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_write_smoothing(&port_state, 2u) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_write_smoothing(&port_state, 1u) == FX_OK);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);
    FxZ63PhotoEnhanceReport report = {1u, 2u, 1u, 43u, 352u, 0u};
    report.flicker_level = 3u;
    assert(z63_svc_photo_enhance_report(&port_state, &report) == FX_ARGUMENT);
    report.flicker_level = 2u;
    assert(z63_svc_photo_enhance_report(NULL, &report) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_report(&port_state, &report) == FX_OK);
    assert(atomic_load(&port_state.photo_enhance.flicker_smooth) == 2u);
    assert(z63_svc_photo_enhance_clear(NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_enhance_clear(&port_state) == FX_OK);
    assert(atomic_load(&port_state.photo_enhance.flicker_smooth) == 0u);
    uint8_t raw[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES];
    uint32_t bytes = 0u;
    assert(z63_svc_photo_enhance_config_read(&port_state, raw, &bytes) == FX_OK);
    assert(bytes == FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES);
    assert(z63_svc_photo_enhance_config_write(&port_state, raw, bytes) == FX_OK);
    assert(photo_cfg_calls == 2u);
}

int main(void)
{
    memset(&port_state, 0, sizeof(port_state));
    test_pixel_shift();
    test_photo_tools();
    test_photo_enhance();
    return 0;
}
