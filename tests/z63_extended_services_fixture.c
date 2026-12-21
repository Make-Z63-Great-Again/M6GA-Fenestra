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
FxZ63PortState *fx_z63_port_state(void) { return &port_state; }
int fx_z63_item51_record_busy(void) { return 0; }
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    assert(port == &port_state);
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

static int tools_menu = 1, tools_sdr = 1, tools_raw = 0, tools_ordinary = 1;
static int tools_routeb = 0, tools_ready = 1;
static uint32_t tools_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
static uint32_t tools_sdr_calls, tools_sdr_mode, tools_area_calls;
static uint32_t tools_area_value, tools_toggle_calls, tools_restore_calls;

int fx_z63_photo_tools_menu_allowed(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_menu;
}

int fx_z63_photo_tools_sdr_heif(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_sdr;
}

int fx_z63_photo_tools_raw_uncropped(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_raw;
}

uint32_t fx_z63_photo_tools_image_area(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_area;
}

int fx_z63_photo_tools_ordinary_mode(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_ordinary;
}

int fx_z63_photo_tools_routeb_active(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_routeb;
}

int fx_z63_photo_tools_sdr_route_ready(const FxZ63PortState *port)
{
    assert(port == &port_state);
    return tools_ready;
}

FxResult fx_z63_photo_tools_select_sdr(FxZ63PortState *port, int heif)
{
    assert(port == &port_state);
    tools_sdr_mode = heif ? FX_Z63_PHOTO_TOOLS_SDR_HEIF : FX_Z63_PHOTO_TOOLS_SDR_JPEG;
    ++tools_sdr_calls;
    return FX_OK;
}

FxResult fx_z63_photo_tools_select_area(FxZ63PortState *port, uint32_t area)
{
    assert(port == &port_state);
    tools_area_value = area;
    ++tools_area_calls;
    return FX_OK;
}

FxResult fx_z63_photo_tools_toggle_raw(FxZ63PortState *port)
{
    assert(port == &port_state);
    ++tools_toggle_calls;
    return FX_OK;
}

FxResult fx_z63_photo_tools_rollback(FxZ63PortState *port)
{
    assert(port == &port_state);
    ++tools_restore_calls;
    return FX_OK;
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
    assert(z63_svc_photo_tools_status(NULL, &status) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_status(&port_state, NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_status(&port_state, &status) == FX_OK);
    assert(status.menu_allowed == 1u && status.sdr_heif == 1u &&
           status.raw_uncropped == 0u && status.image_area == tools_area &&
           status.ordinary_mode == 1u && status.routeb_active == 0u &&
           status.sdr_route_ready == 1u && status.reserved == 0u);
    assert(z63_svc_photo_tools_select_sdr(NULL, 0u) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_select_sdr(&port_state, FX_Z63_PHOTO_TOOLS_SDR_HEIF + 1u) ==
           FX_ARGUMENT);
    assert(z63_svc_photo_tools_select_sdr(&port_state, FX_Z63_PHOTO_TOOLS_SDR_HEIF) == FX_OK);
    assert(tools_sdr_calls == 1u && tools_sdr_mode == FX_Z63_PHOTO_TOOLS_SDR_HEIF);
    assert(z63_svc_photo_tools_select_area(&port_state, FX_Z63_PHOTO_TOOLS_AREA_16_9) ==
           FX_OK);
    assert(tools_area_calls == 1u && tools_area_value == FX_Z63_PHOTO_TOOLS_AREA_16_9);
    assert(z63_svc_photo_tools_select_area(&port_state, 3u) == FX_CAPABILITY);
    assert(tools_area_calls == 1u);
    assert(z63_svc_photo_tools_select_area(&port_state, 5u) == FX_ARGUMENT);
    assert(tools_area_calls == 1u);
    assert(z63_svc_photo_tools_toggle_raw(NULL) == FX_ARGUMENT);
    assert(z63_svc_photo_tools_toggle_raw(&port_state) == FX_OK);
    assert(z63_svc_photo_tools_restore(&port_state) == FX_OK);
    assert(tools_toggle_calls == 1u && tools_restore_calls == 1u);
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
