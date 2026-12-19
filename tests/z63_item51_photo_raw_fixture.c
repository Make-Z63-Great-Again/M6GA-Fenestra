#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_crop.h"
#include "../src/platform/z63_c201/photo_nef_writer.h"
#include "../src/platform/z63_c201/photo_raw.h"
#include "../src/platform/z63_c201/photo_tools.h"
#include "../src/platform/z63_c201/xmp_meta_core.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
int fx_test_z63_photo_preimage_ok = 1;
static uint32_t setting_area, setting_tone, setting_release;
static uint32_t setting_writes;
static int feature_allowed;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    return port && id && strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0 &&
           feature_allowed;
}

uint32_t fx_z63_photo_setting_get(uint32_t key) {
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) return setting_area;
    if (key == FX_Z63_PHOTO_KEY_TONE_MODE) return setting_tone;
    if (key == FX_Z63_PHOTO_KEY_RELEASE) return setting_release;
    return 0u;
}

uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value) {
    ++setting_writes;
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) {
        setting_area = value;
        return 1u;
    }
    if (key == FX_Z63_PHOTO_KEY_TONE_MODE) {
        setting_tone = value;
        return 1u;
    }
    return 0u;
}

static void init_port(void) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_test_z63_photo_preimage_ok = 1;
    fx_z63_item51_init(&host_port.item51);
    fx_z63_photo_tools_init(&host_port.photo);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.fenestra_booted, 1u,
                          memory_order_release);
    feature_allowed = 1;
    setting_area = setting_tone = setting_release = 0u;
    setting_writes = 0u;
}

static void test_fail_closed_wide_areas(void) {
    FxZ63PortState *port = &host_port;
    const uint32_t retired[3] = {
        FX_Z63_PHOTO_AREA_43, FX_Z63_PHOTO_AREA_239, FX_Z63_PHOTO_AREA_6524
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        init_port();
        assert(fx_z63_photo_tools_select_area(port, FX_Z63_PHOTO_AREA_DX) == FX_OK);
        setting_writes = 0u;
        assert(fx_z63_photo_tools_select_area(port, retired[i]) == FX_CAPABILITY);
        assert(setting_writes == 0u);
        assert(setting_area == FX_Z63_PHOTO_AREA_DX);
        assert(fx_z63_photo_tools_image_area(port) == FX_Z63_PHOTO_AREA_DX);
    }

    init_port();
    assert(fx_z63_photo_tools_select_area(port, FX_Z63_PHOTO_AREA_DX) == FX_OK);
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
    assert(fx_z63_photo_tools_raw_uncropped(port));
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
    assert(!fx_z63_photo_tools_raw_uncropped(port));
    assert(fx_z63_photo_tools_select_area(port, FX_Z63_PHOTO_AREA_DX) == FX_OK);
    setting_release = 3u;
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_CAPABILITY);
    assert(!fx_z63_photo_tools_raw_uncropped(port));

    FxZ63PhotoCropDims dims;
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_FX, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 4032u);
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_DX, 6048u, 4032u, &dims));
    assert(dims.width == 4032u && dims.height == 2688u);
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_169, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 3400u);
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_11, 6048u, 4032u, &dims));
    assert(dims.width == 4032u && dims.height == 4032u);
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_43, 6048u, 4032u, &dims));
    assert(dims.width == 5376u && dims.height == 4032u);
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_239, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 2528u);
    assert(fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_6524, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 2232u);
    assert(!fx_z63_photo_crop_dims(7u, 6048u, 4032u, &dims));
    assert(!fx_z63_photo_crop_dims(FX_Z63_PHOTO_AREA_FX, 0u, 4032u, &dims));

    FxZ63PhotoCropRect rect;
    assert(fx_z63_photo_crop_rect(FX_Z63_PHOTO_AREA_43, &rect));
    assert(rect.x0 == 336u && rect.y0 == 0u &&
           rect.width == 5376u && rect.height == 4032u);
    assert(fx_z63_photo_crop_rect(FX_Z63_PHOTO_AREA_239, &rect));
    assert(rect.x0 == 0u && rect.y0 == 752u &&
           rect.width == 6048u && rect.height == 2528u);
    assert(fx_z63_photo_crop_rect(FX_Z63_PHOTO_AREA_6524, &rect));
    assert(rect.x0 == 0u && rect.y0 == 900u &&
           rect.width == 6048u && rect.height == 2232u);
    assert(!fx_z63_photo_crop_rect(7u, &rect));

    xmp_meta_aspect aspect;
    assert(fx_z63_photo_crop_xmp_aspect(FX_Z63_PHOTO_AREA_239, &aspect));
    assert(aspect == XMP_META_ASPECT_239_100);
    assert(fx_z63_photo_crop_xmp_aspect(FX_Z63_PHOTO_AREA_6524, &aspect));
    assert(aspect == XMP_META_ASPECT_65_24);
    assert(!fx_z63_photo_crop_xmp_aspect(FX_Z63_PHOTO_AREA_FX, &aspect));
    assert(!fx_z63_photo_crop_xmp_aspect(FX_Z63_PHOTO_AREA_DX, &aspect));
    assert(!fx_z63_photo_crop_xmp_aspect(FX_Z63_PHOTO_AREA_11, &aspect));

    FxZ63PhotoCropView view;
    assert(!fx_z63_photo_crop_view(FX_Z63_PHOTO_AREA_DX, 1024u, 682u, &view));
    assert(fx_z63_photo_crop_view(FX_Z63_PHOTO_AREA_239, 1024u, 682u, &view));
    uint16_t sy = 0u, sh = 0u;
    assert(fx_z63_photo_crop_view_to_sensor_y(&view,
                                              (uint16_t)view.offset_y, &sy));
    assert(sy == 752u);
    assert(!fx_z63_photo_crop_view_to_sensor_y(&view, 0u, &sy));
    assert(fx_z63_photo_crop_view_height_to_sensor(
               &view, (uint16_t)view.shown_height, &sh));
    assert(sh >= 2500u && sh <= 2528u);
    assert(fx_z63_photo_crop_view(FX_Z63_PHOTO_AREA_6524, 1024u, 682u, &view));
    assert(fx_z63_photo_crop_view_to_sensor_y(&view,
                                              (uint16_t)view.offset_y, &sy));
    assert(sy == 900u);
}

static void test_raw_frames_stock_crops(void) {
    FxZ63PortState *port = &host_port;
    const uint32_t stock[3] = {
        FX_Z63_PHOTO_AREA_DX, FX_Z63_PHOTO_AREA_169, FX_Z63_PHOTO_AREA_11
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        init_port();
        assert(fx_z63_photo_tools_select_area(port, stock[i]) == FX_OK);
        assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
        assert(fx_z63_photo_raw_admitted(port));
        FxZ63PhotoCropRect nef, compressed, expected;
        assert(fx_z63_photo_crop_rect(stock[i], &expected));
        assert(fx_z63_photo_raw_frames(port, &nef, &compressed));
        assert(nef.x0 == 0u && nef.y0 == 0u &&
               nef.width == FX_Z63_PHOTO_FULL_WIDTH &&
               nef.height == FX_Z63_PHOTO_FULL_HEIGHT);
        assert(memcmp(&compressed, &expected, sizeof(expected)) == 0);
        assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
        assert(!fx_z63_photo_raw_admitted(port));
        assert(fx_z63_photo_raw_frames(port, &nef, &compressed));
        assert(memcmp(&nef, &expected, sizeof(expected)) == 0);
        assert(memcmp(&compressed, &expected, sizeof(expected)) == 0);
    }

    init_port();
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
    assert(fx_z63_photo_raw_admitted(port));
    FxZ63PhotoCropRect nef, compressed;
    assert(fx_z63_photo_raw_frames(port, &nef, &compressed));
    assert(nef.width == 6048u && nef.height == 4032u);
    assert(memcmp(&nef, &compressed, sizeof(nef)) == 0);

    init_port();
    assert(fx_z63_photo_tools_select_area(port, FX_Z63_PHOTO_AREA_DX) == FX_OK);
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
    setting_release = 3u;
    assert(!fx_z63_photo_raw_admitted(port));
    assert(fx_z63_photo_raw_frames(port, &nef, &compressed));
    assert(nef.width == 4032u && nef.height == 2688u);
    assert(memcmp(&nef, &compressed, sizeof(nef)) == 0);
    setting_release = 0u;

    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE,
                          memory_order_release);
    assert(!fx_z63_photo_raw_admitted(port));
    assert(fx_z63_photo_raw_frames(port, &nef, &compressed));
    assert(nef.width == 4032u && nef.height == 2688u);
    assert(memcmp(&nef, &compressed, sizeof(nef)) == 0);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE,
                          memory_order_release);

    feature_allowed = 0;
    assert(!fx_z63_photo_raw_admitted(port));
    feature_allowed = 1;
    fx_test_z63_photo_preimage_ok = 0;
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_CAPABILITY);
}

static void test_xmp_fail_closed_stock(void) {
    FxZ63PortState *port = &host_port;
    init_port();
    assert(fx_z63_photo_tools_select_area(port, FX_Z63_PHOTO_AREA_169) == FX_OK);
    assert(fx_z63_photo_tools_toggle_raw(port) == FX_OK);
    FxResult result = FX_OK;
    assert(fx_z63_photo_raw_xmp_measure(port, "DSC_0001.NEF", 12u,
                                        &result) == 0u);
    assert(result == FX_CAPABILITY);
    assert(fx_z63_nef_xmp_measure(port, "DSC_0001.NEF", 12u,
                                  &result) == 0u);
    assert(result == FX_CAPABILITY);
    char out[2048];
    assert(fx_z63_photo_raw_xmp_write(port, "DSC_0001.NEF", 12u,
                                      out, sizeof(out)) == FX_CAPABILITY);
    assert(fx_z63_nef_xmp_write(port, "DSC_0001.NEF", 12u,
                                (uint8_t *)out, sizeof(out)) == FX_CAPABILITY);

    xmp_meta_crop_request request = {
        FX_Z63_PHOTO_FULL_WIDTH, FX_Z63_PHOTO_FULL_HEIGHT,
        XMP_META_ASPECT_239_100, 0u
    };
    xmp_meta_crop crop;
    assert(xmp_meta_center_crop(&request, &crop) == XMP_META_OK);
    assert(crop.top > 0u && crop.left == 0u);
    size_t required = 0u;
    assert(xmp_meta_measure(&request, "DSC_0001.NEF", 12u,
                            &required) == XMP_META_OK);
    assert(required > 1u && required <= sizeof(out));
    assert(xmp_meta_write(&request, "DSC_0001.NEF", 12u,
                          out, sizeof(out)) == XMP_META_OK);
    assert(strstr(out, "crs:HasCrop=\"True\"") != NULL);
}

static uint8_t cr45[8];
static uint8_t info0b[16];
static uint8_t xmp[0x1000];
static uint8_t tag_entry[16];
static uint8_t state[0x30];
static uint8_t stock45[8];
static uint8_t stock0b[16];
static uint8_t stock_xmp[0x1000];

static uint64_t get64(const uint8_t *p) {
    uint64_t v = 0u;
    for (unsigned i = 0u; i < 8u; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static void put64(uint8_t *p, uint64_t v) {
    for (unsigned i = 0u; i < 8u; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

void fx_z63_photo_nef45_original(uint64_t a0, uint64_t a1, uint64_t a2) {
    (void)a0;
    (void)a1;
    uint8_t *record = (uint8_t *)(uintptr_t)get64(
        (const uint8_t *)(uintptr_t)a2 + 0x20);
    const uint8_t dx[8] = {0xf0u, 0x03u, 0xa0u, 0x02u, 0xc0u, 0x0fu, 0x80u, 0x0au};
    memcpy(record, dx, 8u);
    memcpy(stock45, record, 8u);
    put64((uint8_t *)(uintptr_t)a2 + 0x20,
          get64((const uint8_t *)(uintptr_t)a2 + 0x20) + 8u);
}

void fx_z63_photo_nef0b_original(uint64_t a0, uint64_t a1, uint64_t a2) {
    (void)a0;
    (void)a1;
    uint8_t *record = (uint8_t *)(uintptr_t)get64(
        (const uint8_t *)(uintptr_t)a2 + 0x20);
    memset(record, 0, 16u);
    record[0] = 1u;
    record[1] = 2u;
    record[2] = 3u;
    record[3] = 4u;
    record[4] = 0xf0u;
    record[5] = 0x03u;
    record[6] = 0xa0u;
    record[7] = 0x02u;
    record[8] = 0xc0u;
    record[9] = 0x0fu;
    record[10] = 0x80u;
    record[11] = 0x0au;
    uint16_t crc = fx_z63_nef_crc16(record, 12u);
    record[12] = (uint8_t)(crc & 0xffu);
    record[13] = (uint8_t)(crc >> 8);
    memcpy(stock0b, record, 16u);
    put64((uint8_t *)(uintptr_t)a2 + 0x20,
          get64((const uint8_t *)(uintptr_t)a2 + 0x20) + 16u);
}

void fx_z63_photo_nefxmp_original(uint64_t a0, uint64_t a1, uint64_t a2) {
    (void)a1;
    uint8_t *record = (uint8_t *)(uintptr_t)get64(
        (const uint8_t *)(uintptr_t)a2 + 0x20);
    memset(record, ' ', 0x1000u);
    const char stock[] =
        "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>"
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"/>"
        "<?xpacket end=\"w\"?>";
    memcpy(record, stock, sizeof(stock) - 1u);
    memcpy(stock_xmp, record, 0x1000u);
    uint8_t *entry = (uint8_t *)(uintptr_t)a0;
    entry[4] = 0x00u;
    entry[5] = 0x10u;
    entry[6] = 0x00u;
    entry[7] = 0x00u;
    put64((uint8_t *)(uintptr_t)a2 + 0x20,
          get64((const uint8_t *)(uintptr_t)a2 + 0x20) + 0x1000u);
}

static void test_nef_records_and_hooks(void) {
    static const uint8_t check[] = "123456789";
    assert(fx_z63_nef_crc16(check, sizeof(check) - 1u) == 0x29b1u);

    FxZ63PhotoCropRect rect = {336u, 0u, 5376u, 4032u};
    memset(cr45, 0, sizeof(cr45));
    assert(fx_z63_nef_write_crop45(cr45, &rect) == FX_OK);
    assert(cr45[0] == 0x50u && cr45[1] == 0x01u &&
           cr45[4] == 0x00u && cr45[5] == 0x15u &&
           cr45[6] == 0xc0u && cr45[7] == 0x0fu);
    assert(fx_z63_nef_write_crop45(cr45, NULL) == FX_ARGUMENT);
    FxZ63PhotoCropRect empty = {0u, 0u, 0u, 0u};
    assert(fx_z63_nef_write_crop45(cr45, &empty) == FX_BOUNDS);

    uint8_t info[16] = {1u, 2u, 3u, 4u};
    assert(fx_z63_nef_write_info0b(info, &rect) == FX_OK);
    assert(info[0] == 1u && info[3] == 4u &&
           info[4] == 0x50u && info[5] == 0x01u &&
           info[8] == 0x00u && info[9] == 0x15u);
    uint16_t crc = fx_z63_nef_crc16(info, 12u);
    assert(info[12] == (uint8_t)(crc & 0xffu));
    assert(info[13] == (uint8_t)(crc >> 8));

    init_port();
    assert(fx_z63_photo_tools_select_area(&host_port, FX_Z63_PHOTO_AREA_DX) == FX_OK);
    assert(fx_z63_photo_tools_toggle_raw(&host_port) == FX_OK);
    memset(cr45, 0, sizeof(cr45));
    put64(state + 0x20, (uint64_t)(uintptr_t)cr45);
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(cr45, stock45, 8u) != 0);
    assert(cr45[0] == 0u && cr45[1] == 0u &&
           cr45[2] == 0u && cr45[3] == 0u &&
           cr45[4] == 0xa0u && cr45[5] == 0x17u &&
           cr45[6] == 0xc0u && cr45[7] == 0x0fu);

    memset(info0b, 0, sizeof(info0b));
    put64(state + 0x20, (uint64_t)(uintptr_t)info0b);
    fx_z63_photo_nef0b_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(info0b, stock0b, 16u) != 0);
    assert(info0b[0] == 1u && info0b[3] == 4u);
    assert(info0b[4] == 0u && info0b[5] == 0u &&
           info0b[6] == 0u && info0b[7] == 0u &&
           info0b[8] == 0xa0u && info0b[9] == 0x17u &&
           info0b[10] == 0xc0u && info0b[11] == 0x0fu);
    crc = fx_z63_nef_crc16(info0b, 12u);
    assert(info0b[12] == (uint8_t)(crc & 0xffu));
    assert(info0b[13] == (uint8_t)(crc >> 8));

    init_port();
    assert(fx_z63_photo_tools_select_area(&host_port, FX_Z63_PHOTO_AREA_DX) == FX_OK);
    put64(state + 0x20, (uint64_t)(uintptr_t)cr45);
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(cr45, stock45, 8u) == 0);

    assert(fx_z63_photo_tools_toggle_raw(&host_port) == FX_OK);
    feature_allowed = 0;
    put64(state + 0x20, (uint64_t)(uintptr_t)cr45);
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(cr45, stock45, 8u) == 0);
    feature_allowed = 1;
    setting_release = 3u;
    put64(state + 0x20, (uint64_t)(uintptr_t)cr45);
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(cr45, stock45, 8u) == 0);
    setting_release = 0u;

    memset(xmp, 0, sizeof(xmp));
    memset(tag_entry, 0, sizeof(tag_entry));
    put64(state + 0x20, (uint64_t)(uintptr_t)xmp);
    fx_z63_photo_nefxmp_hook((uint64_t)(uintptr_t)tag_entry, 0u,
                             (uint64_t)(uintptr_t)state);
    assert(memcmp(xmp, stock_xmp, sizeof(xmp)) == 0);

    init_port();
    assert(fx_z63_photo_tools_select_area(&host_port, FX_Z63_PHOTO_AREA_6524) == FX_CAPABILITY);
    assert(fx_z63_photo_tools_toggle_raw(&host_port) == FX_OK);
    memset(tag_entry, 0, sizeof(tag_entry));
    put64(state + 0x20, (uint64_t)(uintptr_t)xmp);
    fx_z63_photo_nefxmp_hook((uint64_t)(uintptr_t)tag_entry, 0u,
                             (uint64_t)(uintptr_t)state);
    assert(memcmp(xmp, stock_xmp, sizeof(xmp)) == 0);
}

int main(void) {
    test_fail_closed_wide_areas();
    test_raw_frames_stock_crops();
    test_xmp_fail_closed_stock();
    test_nef_records_and_hooks();
    puts("item51-photo-raw: PASS");
    return 0;
}
