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
    assert(strcmp(id, FX_Z63_RAW_PRECAPTURE_FEATURE_ID) == 0);
    return raw_allowed;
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
