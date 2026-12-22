#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/desqueeze_hook.h"
#include "../src/platform/z63_c201/fenestra_gate.h"
#include "../src/platform/z63_c201/menu_layout.h"
#include "../src/platform/z63_c201/sdk_services/z63_menu.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t address;
    uint32_t bytes, flags;
    uint8_t digest[32];
} TestPreimage;

static uint8_t preimage_sample[4] = {1u, 2u, 3u, 4u};
static uint8_t raw_preimage_sample[4] = {5u, 6u, 7u, 8u};
static uint8_t wav_preimage_sample[4] = {9u, 10u, 11u, 12u};
TestPreimage fx_z63_item51_preimages[3] = {
    {(uint64_t)(uintptr_t)preimage_sample, 4u, 0u,
     {159u, 100u, 167u, 71u, 225u, 185u, 127u, 19u, 31u, 171u, 182u, 180u, 71u, 41u, 108u, 155u,
      111u, 2u, 1u, 231u, 159u, 179u, 197u, 53u, 110u, 108u, 119u, 232u, 155u, 106u, 128u, 106u}},
    {UINT64_C(0x45501514), 0x24u, 3u, {0}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_raw_precapture_preimages[2] = {
    {(uint64_t)(uintptr_t)raw_preimage_sample, 4u, 0u,
     {85u, 229u, 80u, 159u, 128u, 82u, 153u, 130u, 148u, 38u, 110u, 229u, 181u, 12u, 181u, 146u,
      147u, 129u, 145u, 251u, 93u, 103u, 247u, 60u, 172u, 46u, 96u, 176u, 39u, 107u, 27u, 221u}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_wav_shutter_preimages[2] = {
    {(uint64_t)(uintptr_t)wav_preimage_sample, 4u, 0u,
     {225u, 232u, 83u, 104u, 74u, 32u, 111u, 22u, 46u, 232u, 0u, 165u, 75u, 105u, 92u, 156u,
      193u, 168u, 209u, 213u, 84u, 164u, 127u, 203u, 19u, 254u, 81u, 34u, 156u, 23u, 119u, 63u}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_c6_preimages[2] = {
    {UINT64_C(0x4061dc30), 0x70u, 3u, {0}},
    {0u, 0u, 0u, {0}},
};
TestPreimage fx_z63_c24_preimages[2] = {
    {UINT64_C(0x45303170), 0x58u, 3u, {0}},
    {0u, 0u, 0u, {0}},
};

int fx_z63_test_preimage_mapped(uint64_t address, uint32_t bytes) {
    return bytes == 4u &&
        (address == (uint64_t)(uintptr_t)preimage_sample ||
         address == (uint64_t)(uintptr_t)raw_preimage_sample ||
         address == (uint64_t)(uintptr_t)wav_preimage_sample);
}

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
static int af_calls, touch_calls, lit_calls, window_fail;
static int pb_fit_calls;
static int h265_view_want;
static uint64_t h265_window;
static uint64_t got_mode_a0;
static uint64_t pb_last_a0, pb_last_a1, pb_last_a2, pb_last_a3;
static const uint8_t *pb_own_result;
static const void *pb_preserve_result;
static uintptr_t got_af_centre, got_af_size;
static uintptr_t got_touch_ptr;
static uint16_t got_af_x, got_af_c2, got_af_sx, got_af_s2;
static uint16_t got_af_y, got_af_h, got_touch_x, got_touch_y;
static uint64_t got_af_a7, got_touch_a7;
static uint64_t got_window_a4, got_touch_a4, got_lit_a4;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
FxResult fx_card_port_preimage_check(void);
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes);
}
int16_t fx_z63_desq_stock_inset(uint32_t output) {
    return output == 0u ? 2 : output == 1u ? 4 : 6;
}
int fx_z63_desq_host_h265_view_want(void) {
    return h265_view_want;
}
uint64_t *fx_z63_desq_host_window(void) {
    return &h265_window;
}
uint64_t fx_z63_desq_stock_mode(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    got_mode_a0 = a0;
    return 0x9u;
}
static int feature_denied;
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port; (void)id;
    return !feature_denied;
}
void fx_z63_menu_sync_setup(FxZ63PortState *port) { (void)port; }

void *fx_z63_desq_stock_window(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a5; (void)a6; (void)a7;
    if (window_fail) return 0;
    got_window_a4 = a4;
    return (void *)(uintptr_t)1u;
}

void *fx_z63_desq_stock_af(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a3; (void)a4; (void)a5; (void)a6;
    ++af_calls;
    got_af_centre = (uintptr_t)a1;
    got_af_size = (uintptr_t)a2;
    got_af_a7 = a7;
    const volatile uint16_t *c = (const volatile uint16_t *)got_af_centre;
    const volatile uint16_t *s = (const volatile uint16_t *)got_af_size;
    got_af_x = c[0];
    got_af_c2 = c[2];
    got_af_y = c[1];
    got_af_sx = s[0];
    got_af_s2 = s[2];
    got_af_h = s[1];
    return (void *)(uintptr_t)1u;
}

void *fx_z63_desq_stock_touch(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a5; (void)a6;
    ++touch_calls;
    got_touch_ptr = (uintptr_t)a0;
    got_touch_a4 = a4;
    got_touch_a7 = a7;
    if (a0) {
        got_touch_x = ((const volatile uint16_t *)(uintptr_t)a0)[0];
        got_touch_y = ((const volatile uint16_t *)(uintptr_t)a0)[1];
    }
    return (void *)(uintptr_t)1u;
}

void *fx_z63_desq_stock_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a4; (void)a5; (void)a6; (void)a7;
    ++lit_calls;
    got_lit_a4 = a4;
    volatile int16_t *rects = (volatile int16_t *)(uintptr_t)a3;
    rects[0] = 100; rects[1] = 100; rects[2] = 200; rects[3] = 200;
    rects[4] = 300; rects[5] = 200; rects[6] = 400; rects[7] = 300;
    return (void *)(uintptr_t)1u;
}

void *fx_z63_desq_stock_memcmp(void *a0, const void *a1, uint64_t a2) {
    (void)a0; (void)a1; (void)a2;
    return 0;
}

void *fx_z63_desq_stock_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a5; (void)a6; (void)a7;
    ++pb_fit_calls;
    pb_last_a0 = a0; pb_last_a1 = a1; pb_last_a2 = a2; pb_last_a3 = a3;
    if (a4 && pb_own_result && (const void *)(uintptr_t)a4 != pb_preserve_result)
        memcpy((void *)(uintptr_t)a4, pb_own_result, 0x1c);
    return (void *)(uintptr_t)1u;
}

static void set_pb_rect(uint8_t result[0x1c], int16_t width, int16_t height) {
    memset(result, 0, 0x1c);
    memcpy(result + 2, &width, 2);
    memcpy(result + 4, &height, 2);
    int16_t x1 = width, y1 = height;
    memcpy(result + 0x0a, &x1, 2);
    memcpy(result + 0x0c, &y1, 2);
}

static void test_playback_fit_cap(void) {
    uint8_t result[0x1c], own[0x1c];
    uint8_t ok[0x1c];
    set_pb_rect(ok, 1600, 900);
    memset(result, 0, sizeof(result));
    set_pb_rect(result, 1000, 666);
    pb_fit_calls = 0; pb_own_result = ok; pb_preserve_result = result;
    assert(fx_z63_desq_pb_fit(1u, 2u, 3u, 4u, (uint64_t)(uintptr_t)result,
                              6u, 7u, 8u) == (void *)(uintptr_t)1u);
    assert(pb_fit_calls == 1);
    assert(result[4] == 0x9au && result[5] == 0x02u);

    set_pb_rect(result, 1600, 1064);
    pb_fit_calls = 0;
    assert(fx_z63_desq_pb_fit(1u, 6048u, 4032u, 4u,
                              (uint64_t)(uintptr_t)result, 6u, 7u, 8u) ==
           (void *)(uintptr_t)1u);
    assert(pb_fit_calls == 2 && pb_last_a0 == 1u && pb_last_a1 == 6048u &&
           pb_last_a2 == 4032u && pb_last_a3 == 4u);
    int16_t stride, height, x0, y0, x1, y1;
    memcpy(&stride, result + 2, 2); memcpy(&height, result + 4, 2);
    memcpy(&x0, result + 6, 2); memcpy(&y0, result + 8, 2);
    memcpy(&x1, result + 0x0a, 2); memcpy(&y1, result + 0x0c, 2);
    assert(stride == 1344 && height == 896);
    assert(x0 == 128 && y0 == 84 && x1 == 1472 && y1 == 980);
    assert((y0 & 1) == 0 && (x1 - x0) == 3 * (y1 - y0) / 2);
    assert((uint64_t)stride * (uint64_t)height * 3u / 2u <= 0x20f800u);

    set_pb_rect(own, 1600, 1064);
    set_pb_rect(result, 1600, 1064);
    pb_fit_calls = 0; pb_own_result = own;
    (void)fx_z63_desq_pb_fit(1u, 2u, 3u, 4u, (uint64_t)(uintptr_t)result,
                             6u, 7u, 8u);
    assert(pb_fit_calls == 2 && memcmp(result, own, 0x1c) == 0);

    set_pb_rect(own, 0, 0);
    set_pb_rect(result, 1600, 1064);
    pb_fit_calls = 0; pb_own_result = own;
    (void)fx_z63_desq_pb_fit(1u, 2u, 3u, 4u, (uint64_t)(uintptr_t)result,
                             6u, 7u, 8u);
    assert(pb_fit_calls == 2);
    memcpy(&height, result + 4, 2); memcpy(&stride, result + 2, 2);
    assert(height == 896 && stride == 1344);
}

static uint32_t dummy_action(void *context) {
    (void)context;
    return 1u;
}

static void reset_desq_window(FxZ63DesqRect *rect) {
    rect->x0 = 0u; rect->y0 = 54u; rect->x1 = 1024u; rect->y1 = 630u;
}

static FxZ63NativeExtRow *desq_register(FxZ63PortState *p) {
    FxZ63NativeExtRow *row = &p->ext_rows[0];
    memset(row, 0, sizeof(*row));
    row->in_use = 1u;
    row->visible = 1u;
    row->desc.id_code = 23u;
    return row;
}

static void desq_dispatch(FxZ63PortState *p, FxZ63NativeExtRow *row,
                          uint16_t y0, uint16_t y1,
                          uint16_t open_y0, uint16_t open_y1) {
    uint32_t value = ((uint32_t)y0 >> 1) |
                     (((uint32_t)y1 >> 1) << 7) |
                     (((uint32_t)open_y0 >> 1) << 16) |
                     (((uint32_t)open_y1 >> 1) << 23);
    assert(fx_z63_menu_ext_event(p, row, FX_INPUT_CHANGE, value) == Z63_GATE_OK);
}

#if 0
/* Historical Port-policy tests kept only as a reference while this fixture
 * migrates to the plugin-published z63.menu value; superseded below. */
static void test_desqueeze(void) {
    FxZ63PortState *p = &host_port;
    (void)got_af_sx; (void)got_af_s2; (void)got_touch_x;
    (void)got_af_a7; (void)got_touch_a7;
    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_select_desqueeze(p, FX_Z63_DESQ_200) == 1);

    FxZ63DesqRect rect;
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0x44u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_window_a4 == 0x44u);
    assert(rect.y0 == 198u && rect.y1 == 486u);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);

    uint16_t centre[4] = {500u, 342u, 0u, 0u};
    uint16_t size[4] = {100u, 100u, 0u, 0u};
    af_calls = 0;
    assert(fx_z63_desq_af((uint64_t)(uintptr_t)&rect, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(af_calls == 1 && got_af_centre != (uintptr_t)centre);
    assert(got_af_y == 342u && got_af_h == 200u);
    assert(centre[1] == 342u && size[1] == 100u);

    uint16_t point[2] = {500u, 342u};
    touch_calls = 0;
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0x55u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(touch_calls == 1);
    assert(got_touch_y == 342u && got_touch_a4 == 0x55u);
    assert(point[0] == 500u && point[1] == 342u);

    int16_t points[8];
    memset(points, 0, sizeof(points));
    uint32_t record = 0u;
    lit_calls = 0;
    assert(fx_z63_desq_lit(1u, (uint64_t)(uintptr_t)&record, 2u,
                           (uint64_t)(uintptr_t)points, 0x66u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(lit_calls == 1 && got_lit_a4 == 0x66u);
    assert(points[1] == 51 && points[3] == 100);
    assert(points[5] == 101 && points[7] == 150);

    FxZ63DesqRect photo = {0u, 0u, 1024u, 682u};
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 0u, 0u, (uint64_t)(uintptr_t)&photo, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(photo.y0 == 0u && photo.y1 == 682u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 198u && rect.y1 == 486u);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    af_calls = 0;
    got_af_centre = got_af_size = 0u;
    assert(fx_z63_desq_af((uint64_t)(uintptr_t)&rect, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(af_calls == 1 && got_af_centre == (uintptr_t)centre &&
           got_af_size == (uintptr_t)size);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);

    assert(fx_z63_item51_toggle_master(p) == 1);
    assert(fx_z63_item51_master(&p->item51) == 1);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 198u && rect.y1 == 486u);

    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_item51_toggle_master(p) == 0);
    assert(fx_z63_item51_select_desqueeze(p, FX_Z63_DESQ_125) == 0);

    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
}

static void test_desq_geometry(void) {
    static const uint16_t expected[7][2] = {
        {112u, 572u}, {120u, 564u}, {124u, 558u}, {150u, 534u},
        {162u, 522u}, {182u, 502u}, {198u, 486u},
    };
    for (uint32_t ratio = FX_Z63_DESQ_125; ratio <= FX_Z63_DESQ_200; ++ratio) {
        uint16_t y0 = 54u, y1 = 630u;
        assert(fx_z63_desq_fit_height(&y0, &y1, ratio) == 1);
        assert(y0 == expected[ratio - 1u][0] && y1 == expected[ratio - 1u][1]);
    }

    uint16_t y0 = 54u, y1 = 630u;
    assert(fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_OFF) == 0);
    assert(y0 == 54u && y1 == 630u);
    assert(fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_COUNT) == 0);
    assert(y0 == 54u && y1 == 630u);
    assert(fx_z63_desq_fit_height(&y0, 0u, FX_Z63_DESQ_200) == 0);
    assert(y0 == 54u);
    assert(fx_z63_desq_fit_height(0u, &y1, FX_Z63_DESQ_200) == 0);
    assert(y1 == 630u);
    y0 = 630u; y1 = 54u;
    assert(fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_200) == 0);
    assert(y0 == 630u && y1 == 54u);
    y0 = 0u; y1 = 1u;
    assert(fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_200) == 0);
    assert(y0 == 0u && y1 == 1u);

    assert(fx_z63_desq_map_y(198u, 198u, 486u, 54u, 630u) == 54u);
    assert(fx_z63_desq_map_y(342u, 198u, 486u, 54u, 630u) == 342u);
    assert(fx_z63_desq_map_y(486u, 198u, 486u, 54u, 630u) == 629u);
    assert(fx_z63_desq_map_y(0u, 198u, 486u, 54u, 630u) == 54u);
    assert(fx_z63_desq_map_y(65535u, 198u, 486u, 54u, 630u) == 629u);
    assert(fx_z63_desq_map_y(342u, 198u, 198u, 54u, 630u) == 342u);
    assert(fx_z63_desq_map_y(342u, 486u, 198u, 630u, 54u) == 342u);

    assert(fx_z63_desq_scale_height(100u, 288u, 576u) == 200u);
    assert(fx_z63_desq_scale_height(1u, 288u, 576u) == 2u);
    assert(fx_z63_desq_scale_height(1u, 500u, 100u) == 2u);
    assert(fx_z63_desq_scale_height(0u, 288u, 576u) == 0u);
    assert(fx_z63_desq_scale_height(100u, 0u, 576u) == 100u);
    assert(fx_z63_desq_scale_height(100u, 288u, 0u) == 100u);
}

static int deny_feature(const z63_fenestra_adapter_t *adapter, const char *feature) {
    (void)adapter;
    (void)feature;
    return 0;
}

static void test_desq_scope_and_fail_closed(void) {
    FxZ63PortState *p = &host_port;
    FxZ63DesqRect rect;
    uint16_t centre[4] = {500u, 342u, 77u, 88u};
    uint16_t size[4] = {100u, 100u, 21u, 22u};
    uint16_t point[2] = {500u, 342u};
    int16_t points[8] = {100, 100, 200, 200, 300, 200, 400, 300};
    uint32_t record = 0u;
    uint64_t lcd_map;

    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_select_desqueeze(p, FX_Z63_DESQ_200) == 1);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);

    af_calls = touch_calls = lit_calls = 0;
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0x15u) ==
           (void *)(uintptr_t)1u);
    assert(af_calls == 1 && got_af_centre == (uintptr_t)centre &&
           got_af_size == (uintptr_t)size && got_af_a7 == 0x15u &&
           got_af_y == 342u && got_af_h == 100u);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0x25u) == (void *)(uintptr_t)1u);
    assert(touch_calls == 1 && got_touch_ptr == (uintptr_t)point &&
           got_touch_y == 342u && got_touch_a7 == 0x25u);
    assert(fx_z63_desq_lit(1u, (uint64_t)(uintptr_t)&record, 2u,
                           (uint64_t)(uintptr_t)points, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(lit_calls == 1 && points[1] == 100 && points[3] == 200);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0x44u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_window_a4 == 0x44u && rect.y0 == 198u && rect.y1 == 486u);

    centre[1] = 0u;
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(got_af_centre != (uintptr_t)centre && got_af_size != (uintptr_t)size);
    assert(got_af_x == 500u && got_af_y == 54u && got_af_c2 == 77u);
    assert(got_af_sx == 100u && got_af_h == 200u && got_af_s2 == 21u);
    assert(centre[1] == 0u && centre[2] == 77u && size[2] == 21u);

    point[1] = 486u;
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_touch_ptr != (uintptr_t)point && got_touch_x == 500u &&
           got_touch_y == 629u);
    assert(point[0] == 500u && point[1] == 486u);

    record = 1u;
    assert(fx_z63_desq_lit(1u, (uint64_t)(uintptr_t)&record, 2u,
                           (uint64_t)(uintptr_t)points, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(points[1] == 100 && points[3] == 200 &&
           points[5] == 200 && points[7] == 300);
    record = 0u;
    assert(fx_z63_desq_lit(1u, (uint64_t)(uintptr_t)&record, 2u,
                           (uint64_t)(uintptr_t)points, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(points[1] == 51 && points[3] == 100 &&
           points[5] == 101 && points[7] == 150);

    FxZ63DesqRect photo = {0u, 0u, 1024u, 682u};
    assert(fx_z63_desq_window(0u, 0u, 0u, (uint64_t)(uintptr_t)&photo,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(photo.y0 == 0u && photo.y1 == 682u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);
    centre[1] = 342u; size[1] = 100u; point[1] = 342u;
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(got_af_centre == (uintptr_t)centre && got_af_size == (uintptr_t)size &&
           got_af_y == 342u && got_af_h == 100u);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_touch_ptr == (uintptr_t)point && got_touch_y == 342u);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(fx_z63_desq_window(0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(got_af_centre == (uintptr_t)centre && got_af_size == (uintptr_t)size);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_touch_ptr == (uintptr_t)point && got_touch_y == 342u);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    window_fail = 1;
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == 0);
    window_fail = 0;
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    lcd_map = atomic_load_explicit(&p->item51.window_rows, memory_order_acquire);
    FxZ63DesqRect evf = {0u, 150u, 1600u, 1050u};
    assert(fx_z63_desq_window(1u, 1u, 0u, (uint64_t)(uintptr_t)&evf,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(evf.y0 == 150u && evf.y1 == 1050u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) ==
           lcd_map);
    FxZ63DesqRect bad = {1u, 54u, 1024u, 630u};
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&bad,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(bad.y0 == 54u && bad.y1 == 630u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    p->fenestra_allowed_fn = deny_feature;
    atomic_store_explicit(&p->fenestra_gate_enforced, 1u, memory_order_release);
    assert(fx_z63_item51_desq_ratio(p) == FX_Z63_DESQ_OFF);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(got_af_centre == (uintptr_t)centre && got_af_size == (uintptr_t)size);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_touch_ptr == (uintptr_t)point && got_touch_y == 342u);
    p->fenestra_allowed_fn = 0;
    atomic_store_explicit(&p->fenestra_gate_enforced, 0u, memory_order_release);
}

#endif

static void test_desqueeze(void) {
    FxZ63PortState *p = &host_port;
    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    feature_denied = 0;
    window_fail = 0;
    (void)got_af_sx; (void)got_af_s2; (void)got_touch_x;
    (void)got_af_a7; (void)got_touch_a7;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    FxZ63NativeExtRow *row = desq_register(p);
    desq_dispatch(p, row, 198u, 486u, 170u, 510u);

    FxZ63DesqRect rect;
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0x44u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_window_a4 == 0x44u);
    assert(rect.y0 == 198u && rect.y1 == 486u);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);

    uint16_t centre[4] = {500u, 342u, 0u, 0u};
    uint16_t size[4] = {100u, 100u, 0u, 0u};
    af_calls = 0;
    assert(fx_z63_desq_af((uint64_t)(uintptr_t)&rect, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(af_calls == 1 && got_af_centre != (uintptr_t)centre);
    assert(got_af_y == 342u && got_af_h == 200u);
    assert(centre[1] == 342u && size[1] == 100u);

    uint16_t point[2] = {500u, 342u};
    touch_calls = 0;
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0x55u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(touch_calls == 1);
    assert(got_touch_y == 342u && got_touch_a4 == 0x55u);
    assert(point[0] == 500u && point[1] == 342u);

    int16_t points[8];
    memset(points, 0, sizeof(points));
    uint32_t record = 0u;
    lit_calls = 0;
    assert(fx_z63_desq_lit(1u, (uint64_t)(uintptr_t)&record, 2u,
                           (uint64_t)(uintptr_t)points, 0x66u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(lit_calls == 1 && got_lit_a4 == 0x66u);
    assert(points[1] == 51 && points[3] == 100);
    assert(points[5] == 101 && points[7] == 150);

    FxZ63DesqRect photo = {0u, 0u, 1024u, 682u};
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 0u, 0u, (uint64_t)(uintptr_t)&photo, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(photo.y0 == 0u && photo.y1 == 682u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);

    desq_dispatch(p, row, 150u, 534u, 114u, 568u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 150u && rect.y1 == 534u);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    af_calls = 0;
    got_af_centre = got_af_size = 0u;
    assert(fx_z63_desq_af((uint64_t)(uintptr_t)&rect, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(af_calls == 1 && got_af_centre == (uintptr_t)centre &&
           got_af_size == (uintptr_t)size);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);

    assert(fx_z63_item51_toggle_master(p) == 1);
    assert(fx_z63_item51_master(&p->item51) == 1);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 150u && rect.y1 == 534u);
}

static void test_desq_scope_and_fail_closed(void) {
    FxZ63PortState *p = &host_port;
    FxZ63DesqRect rect;
    uint16_t centre[4] = {500u, 0u, 77u, 88u};
    uint16_t size[4] = {100u, 100u, 21u, 22u};
    uint16_t point[2] = {500u, 486u};
    int16_t points[8] = {100, 100, 200, 200, 300, 200, 400, 300};
    uint32_t record = 0u;
    uint64_t lcd_map;

    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    feature_denied = 0;
    window_fail = 0;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    FxZ63NativeExtRow *row = desq_register(p);

    /* No DISPATCH means stock pass-through even with master On. */
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);

    desq_dispatch(p, row, 198u, 486u, 170u, 510u);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    /* AF/touch before the window hook has published a mapping stay stock. */
    af_calls = touch_calls = lit_calls = 0;
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0x15u) ==
           (void *)(uintptr_t)1u);
    assert(got_af_centre == (uintptr_t)centre && got_af_size == (uintptr_t)size);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0x25u) == (void *)(uintptr_t)1u);
    assert(got_touch_ptr == (uintptr_t)point);

    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0x44u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 198u && rect.y1 == 486u);
    assert(fx_z63_desq_af(1u, (uint64_t)(uintptr_t)centre,
                          (uint64_t)(uintptr_t)size, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(got_af_centre != (uintptr_t)centre && got_af_y == 54u &&
           got_af_h == 200u && got_af_x == 500u && got_af_c2 == 77u);
    assert(fx_z63_desq_touch((uint64_t)(uintptr_t)point, 0u, 0u, 0u,
                             0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(got_touch_ptr != (uintptr_t)point && got_touch_y == 629u);
    assert(fx_z63_desq_lit(1u, (uint64_t)(uintptr_t)&record, 2u,
                           (uint64_t)(uintptr_t)points, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    assert(points[1] == 51 && points[3] == 100 &&
           points[5] == 101 && points[7] == 150);

    /* Out-of-scope photo window, null rect, failed stock call and EVF clear. */
    FxZ63DesqRect photo = {0u, 0u, 1024u, 682u};
    assert(fx_z63_desq_window(0u, 0u, 0u, (uint64_t)(uintptr_t)&photo,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(photo.y0 == 0u && photo.y1 == 682u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);
    assert(fx_z63_desq_window(0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u) ==
           (void *)(uintptr_t)1u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    lcd_map = atomic_load_explicit(&p->item51.window_rows, memory_order_acquire);
    FxZ63DesqRect evf = {0u, 150u, 1600u, 1050u};
    assert(fx_z63_desq_window(1u, 1u, 0u, (uint64_t)(uintptr_t)&evf,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(evf.y0 == 150u && evf.y1 == 1050u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) ==
           lcd_map);
    window_fail = 1;
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == 0);
    window_fail = 0;
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);

    /* Invalid PUBLISH rows are rejected and leave the stock window intact. */
    desq_dispatch(p, row, 486u, 198u, 0u, 682u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) == 0u);

    /* Feature gate denial fails closed even with a fresh DISPATCH. */
    desq_dispatch(p, row, 198u, 486u, 170u, 510u);
    feature_denied = 1;
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    feature_denied = 0;
    fx_z63_desq_hook_reset(p);
}

static uint64_t window_word(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    return (uint64_t)y1 << 48 | (uint64_t)x1 << 32 | (uint64_t)y0 << 16 | x0;
}

static void test_h265_view(void) {
    FxZ63PortState *p = &host_port;
    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    h265_view_want = 0;
    h265_window = 0u;
    feature_denied = 0;
    window_fail = 0;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    FxZ63NativeExtRow *row = desq_register(p);

    FxZ63DesqRect rect;
    reset_desq_window(&rect);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 54u && rect.y1 == 630u);

    h265_view_want = 1;
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(atomic_load_explicit(&p->item51.h265_view, memory_order_acquire) == 1u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u,
                              0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 0u && rect.y1 == 682u);
    assert(atomic_load_explicit(&p->item51.window_rows, memory_order_acquire) ==
           UINT64_C(0x02aa000002aa0000));

    h265_view_want = 0;
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(atomic_load_explicit(&p->item51.h265_view, memory_order_acquire) == 0u);
    reset_desq_window(&rect);
    (void)fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                             0u, 0u, 0u, 0u);
    assert(rect.y0 == 54u && rect.y1 == 630u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);

    h265_window = window_word(0u, 0u, 1024u, 682u);
    assert(fx_z63_desq_stop_event(9u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x9u);
    assert(got_mode_a0 == 9u);
    assert(h265_window == window_word(0u, 0u, 1024u, 682u));

    h265_view_want = 1;
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    reset_desq_window(&rect);
    (void)fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                             0u, 0u, 0u, 0u);
    assert(rect.y0 == 0u && rect.y1 == 682u);
    FxZ63DesqRect other = {0u, 54u, 1024u, 630u};
    (void)fx_z63_desq_window(1u, 1u, 0u, (uint64_t)(uintptr_t)&other,
                             0u, 0u, 0u, 0u);
    assert(other.y0 == 54u && other.y1 == 630u);
    other = (FxZ63DesqRect){0u, 54u, 1024u, 630u};
    (void)fx_z63_desq_window(0u, 0u, 0u, (uint64_t)(uintptr_t)&other,
                             0u, 0u, 0u, 0u);
    assert(other.y0 == 54u && other.y1 == 630u);
    h265_window = window_word(0u, 0u, 1024u, 682u);
    assert(fx_z63_desq_stop_event(9u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x9u);
    assert(h265_window == window_word(0u, 54u, 1024u, 630u));
    assert(atomic_load_explicit(&p->item51.h265_view, memory_order_acquire) == 2u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    assert(atomic_load_explicit(&p->item51.h265_view, memory_order_acquire) == 0u);

    desq_dispatch(p, row, 112u, 572u, 68u, 614u);
    h265_view_want = 1;
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    assert(atomic_load_explicit(&p->item51.h265_view, memory_order_acquire) == 1u);
    reset_desq_window(&rect);
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect,
                              0u, 0u, 0u, 0u) == (void *)(uintptr_t)1u);
    assert(rect.y0 == 68u && rect.y1 == 614u);
    h265_window = window_word(0u, 68u, 1024u, 614u);
    assert(fx_z63_desq_stop_event(9u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x9u);
    assert(h265_window == window_word(0u, 112u, 1024u, 572u));

    h265_view_want = 0;
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    atomic_store_explicit(&p->item51.h265_view, 1u, memory_order_release);
    h265_window = window_word(0u, 20u, 800u, 600u);
    (void)fx_z63_desq_stop_event(9u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(h265_window == window_word(0u, 20u, 800u, 600u));
    h265_window = window_word(0u, 0u, 1024u, 682u);
    (void)fx_z63_desq_stop_event(6u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(h265_window == window_word(0u, 0u, 1024u, 682u));
}

static void test_feature_state(void) {
    FxZ63PortState *p = &host_port;
    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    uint32_t value = 0u;
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_NORMAL) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_SLOG3) == 0);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_ON) == 0);
    atomic_store_explicit(&p->item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_NORMAL) == 1);
    assert(fx_z63_item51_nlog_nr(p, &value) == 1 && value == FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_LOG3G10) == 1);
    assert(fx_z63_item51_log_type(p, &value) == 1 && value == FX_Z63_LOG_LOG3G10);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_ON) == 1);
    assert(fx_z63_item51_view_assist(p, &value) == 1 && value == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_COUNT) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_COUNT) == 0);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_COUNT) == 0);
    atomic_store_explicit(&p->item51.allowed,
                          FX_Z63_ITEM51_ALLOW_LOG_ALL & ~FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                          memory_order_release);
    assert(fx_z63_item51_log_type(p, &value) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_SLOG3) == 0);
    atomic_store_explicit(&p->item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_item51_select_nlog_nr(p, FX_Z63_NLOG_NR_HIGH) == 0);
    assert(fx_z63_item51_select_log_type(p, FX_Z63_LOG_SLOG3) == 0);
    assert(fx_z63_item51_select_view_assist(p, FX_Z63_VIEW_ASSIST_OFF) == 0);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_item51_nlog_nr(p, &value) == 0);
    assert(fx_z63_item51_log_type(p, &value) == 0);
    assert(fx_z63_item51_view_assist(p, &value) == 0);
}

static void test_layout(void) {
    FxNativeRow stock_rows[FX_Z63_VIDEO_STOCK_ROWS];
    uintptr_t stock_events[FX_Z63_VIDEO_STOCK_ROWS];
    FxNativeRow rows[FX_Z63_VIDEO_ROWS];
    uintptr_t events[FX_Z63_VIDEO_ROWS];
    FxNativeEvent handlers[FX_Z63_MENU_HANDLERS][FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent source[FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent iso_source[FX_Z63_MENU_HANDLER_EVENTS];
    memset(stock_rows, 0, sizeof(stock_rows));
    memset(stock_events, 0, sizeof(stock_events));
    memset(source, 0, sizeof(source));
    memset(iso_source, 0, sizeof(iso_source));
    stock_rows[9].word[4] = 0x10104du;
    stock_rows[9].word[6] = FX_Z63_VIDEO_NRAW_STOCK_ROW_ID;
    stock_rows[10].word[0] = 0x123u;
    stock_rows[19].word[6] = FX_Z63_VIDEO_ISO_STOCK_ROW_ID;
    source[0].event = 0x2b3u;
    source[FX_Z63_MENU_HANDLER_EVENTS - 2u].event = 0x3f2u;
    iso_source[0].event = 0x2b3u;
    iso_source[1].event = 0x2b8u;
    iso_source[2].event = 0x2ccu;
    iso_source[3].event = 0x2dbu;
    iso_source[FX_Z63_MENU_HANDLER_EVENTS - 1u].event = 0x3f2u;
    stock_events[9] = (uintptr_t)source;
    stock_events[19] = (uintptr_t)iso_source;
    stock_events[10] = 0xabcdu;
    const FxZ63PageRowOp ops[] = {
        {.index = 9u, .replace = 1u, .donor_index = 9u, .row_id = 0x7f40u, .text_id = 1000u, .next_page = 0x7005u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f41u, .text_id = 1001u, .next_page = 0x7004u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f42u, .text_id = 1002u, .next_page = 0x7006u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f43u, .text_id = 1004u, .next_page = 0x7007u, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f44u, .text_id = 1003u, .next_page = 0x700au, .action = (uintptr_t)dummy_action},
        {.index = 10u, .replace = 0u, .donor_index = 9u, .row_id = 0x7f45u, .text_id = 1005u, .next_page = 0x7019u, .action = (uintptr_t)dummy_action},
        {.index = 19u, .replace = 1u, .donor_index = 19u, .row_id = FX_Z63_VIDEO_ISO_STOCK_ROW_ID, .text_id = 1006u, .next_page = 0x7009u, .action = (uintptr_t)dummy_action},
    };
    uint32_t count = 0u;
    assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                    handlers, FX_Z63_MENU_HANDLERS,
                                    stock_rows, stock_events,
                                    FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                    ops, 7u, &count) == FX_OK);
    assert(count == FX_Z63_VIDEO_ROWS);
    assert(rows[9].word[0] == 1000u && rows[9].word[6] == 0x7f40u);
    assert(rows[10].word[0] == 1001u && rows[11].word[0] == 1002u &&
           rows[12].word[0] == 1004u && rows[12].word[6] == 0x7f43u &&
           rows[13].word[0] == 1003u && rows[13].word[6] == 0x7f44u &&
           rows[14].word[0] == 1005u && rows[14].word[6] == 0x7f45u);
    for (uint32_t r = 9u; r <= 14u; ++r) {
        assert((rows[r].word[4] & UINT32_C(0x221d)) == 0u);
        assert((rows[r].word[4] & UINT32_C(0x40)) == UINT32_C(0x40));
        assert(rows[r].word[4] == UINT32_C(0x00101040));
        assert(rows[r].word[5] == 0xffffu);
    }
    assert(rows[15].word[0] == stock_rows[10].word[0]);
    assert(events[9] == (uintptr_t)handlers[0]);
    assert(events[10] == (uintptr_t)handlers[1]);
    assert(events[11] == (uintptr_t)handlers[2]);
    assert(events[12] == (uintptr_t)handlers[3]);
    assert(events[13] == (uintptr_t)handlers[4]);
    assert(events[14] == (uintptr_t)handlers[5]);
    assert(events[15] == stock_events[10]);
    assert(events[24] == (uintptr_t)handlers[6]);
    assert(handlers[0][0].callback == (uintptr_t)dummy_action);
    assert(handlers[0][0].next == 0x7005u);
    assert(handlers[1][0].next == 0x7004u);
    assert(handlers[2][0].next == 0x7006u);
    assert(handlers[3][0].next == 0x7007u);
    assert(handlers[4][0].next == 0x700au);
    assert(handlers[5][0].next == 0x7019u);
    assert(handlers[6][3].next == 0x7009u);
    {
        uint32_t fcount = 0u;
        assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                        handlers, FX_Z63_MENU_HANDLERS,
                                        stock_rows, stock_events,
                                        FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                        NULL, 0u, &fcount) == FX_OK);
        assert(fcount == FX_Z63_VIDEO_STOCK_ROWS);
        assert(rows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
        assert(events[9] == stock_events[9]);
        assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                        handlers, FX_Z63_MENU_HANDLERS,
                                        stock_rows, stock_events,
                                        FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                        &ops[1], 1u, &fcount) == FX_OK);
        assert(fcount == FX_Z63_VIDEO_STOCK_ROWS + 1u);
        assert(rows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
        assert(rows[10].word[0] == 1001u && rows[10].word[6] == 0x7f41u);
        assert(rows[11].word[0] == stock_rows[10].word[0]);
    }
    iso_source[FX_Z63_MENU_HANDLER_EVENTS - 1u].event = 0u;
    assert(fx_z63_native_page_apply(rows, events, FX_Z63_VIDEO_ROWS,
                                    handlers, FX_Z63_MENU_HANDLERS,
                                    stock_rows, stock_events,
                                    FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                    ops, 7u, &count) == FX_INTEGRITY);
    assert(fx_z63_native_page_apply(rows, events, 40u,
                                    handlers, FX_Z63_MENU_HANDLERS,
                                    stock_rows, stock_events,
                                    FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                    ops, 0u, &count) == FX_ARGUMENT);

    uintptr_t monitor_stock[FX_Z63_MONITOR_STOCK_ROWS];
    uintptr_t monitor_events[FX_Z63_MONITOR_STOCK_ROWS];
    FxNativeEvent monitor_source[FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent monitor_handler[FX_Z63_MENU_HANDLER_EVENTS];
    memset(monitor_stock, 0, sizeof(monitor_stock));
    memset(monitor_source, 0, sizeof(monitor_source));
    monitor_source[0].event = 0x2ccu;
    monitor_source[21].event = 0x3f2u;
    monitor_stock[88] = (uintptr_t)monitor_source;
    monitor_stock[1] = 0x1234u;
    FxZ63MonitorLayout monitor_layout = {
        .row = FX_Z63_MONITOR_VIEW_ASSIST_ROW,
        .terminal = 0x3f2u, .page = 0x7009u,
        .action = (uintptr_t)dummy_action, .enabled = 1,
    };
    assert(fx_z63_monitor_layout(monitor_events, monitor_handler, monitor_stock,
                                 &monitor_layout) == FX_OK);
    assert(monitor_events[88] == (uintptr_t)monitor_handler);
    assert(monitor_events[1] == 0x1234u);
    assert(monitor_handler[0].callback == (uintptr_t)dummy_action);
    assert(monitor_handler[0].condition == 0u);
    assert(monitor_handler[0].next == 0x7009u);
    monitor_layout.enabled = 0;
    assert(fx_z63_monitor_layout(monitor_events, monitor_handler, monitor_stock,
                                 &monitor_layout) == FX_OK);
    assert(monitor_events[88] == (uintptr_t)monitor_source);
}

static void test_preimage(void) {
    preimage_sample[0] = 1u;
    fx_z63_item51_preimages[1].flags = 3u;
    assert(fx_card_port_preimage_check() == FX_OK);
    /* Deferred without host-verified bit must fail closed without dereferencing. */
    fx_z63_item51_preimages[1].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    /* Unmarked out-of-stage6 / unmapped address must fail closed without faulting. */
    fx_z63_item51_preimages[1].flags = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_item51_preimages[1].flags = 3u;
    preimage_sample[0] = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    preimage_sample[0] = 1u;
    assert(fx_card_port_preimage_check() == FX_OK);
    raw_preimage_sample[0] = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    raw_preimage_sample[0] = 5u;
    fx_z63_raw_precapture_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_raw_precapture_preimages[0].flags = 0u;
    assert(fx_card_port_preimage_check() == FX_OK);
    wav_preimage_sample[0] = 0u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    wav_preimage_sample[0] = 9u;
    fx_z63_wav_shutter_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_wav_shutter_preimages[0].flags = 0u;
    assert(fx_card_port_preimage_check() == FX_OK);
    fx_z63_c6_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_c6_preimages[0].flags = 3u;
    assert(fx_card_port_preimage_check() == FX_OK);
    fx_z63_c24_preimages[0].flags = 1u;
    assert(fx_card_port_preimage_check() == FX_INTEGRITY);
    fx_z63_c24_preimages[0].flags = 3u;
    assert(fx_card_port_preimage_check() == FX_OK);
}

static int allow_opengate(const z63_fenestra_adapter_t *adapter, const char *id) {
    (void)adapter;
    return strcmp(id, "nraw_opengate") == 0;
}

/* Policy stub standing in for the opengate plugin in this standalone fixture. */
int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (rate >= 32u) return 0;
    uint32_t bit = 1u << rate;
    uint32_t std = (1u << FX_Z63_NRAW_RATE_30) | (1u << FX_Z63_NRAW_RATE_25) |
                   (1u << FX_Z63_NRAW_RATE_24);
    uint32_t praw6 = (1u << FX_Z63_NRAW_RATE_25) | (1u << FX_Z63_NRAW_RATE_24);
    if (file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW && kind == FX_Z63_NRAW_OPENGATE_6K)
        return (praw6 & bit) != 0u;
    if (file_type == FX_Z63_OPENGATE_FILE_NRAW ||
        file_type == FX_Z63_OPENGATE_FILE_PRORES_422 ||
        file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW)
        return (std & bit) != 0u &&
               (kind == FX_Z63_NRAW_OPENGATE_6K || kind == FX_Z63_NRAW_OPENGATE_4K);
    if (file_type == FX_Z63_OPENGATE_FILE_H265_8BIT ||
        file_type == FX_Z63_OPENGATE_FILE_H265_10BIT)
        return (std & bit) != 0u && kind == FX_Z63_H265_OPENGATE;
    return 0;
}

static void test_opengate_state(void) {
    FxZ63PortState *p = &host_port;
    memset(p, 0, sizeof(*p));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&p->item51);
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);

    assert(fx_z63_item51_opengate_available(p, 6u));
    atomic_store_explicit(&p->fenestra_gate_enforced, 1u, memory_order_release);
    assert(!fx_z63_item51_opengate_available(p, 6u));
    p->fenestra_allowed_fn = allow_opengate;
    assert(fx_z63_item51_opengate_available(p, 6u));
    assert(fx_z63_item51_opengate_available(p, 2u));
    assert(fx_z63_item51_opengate_available(p, 3u));
    assert(fx_z63_item51_opengate_available(p, 4u)); /* ProRes 422 rides the same switch */
    assert(!fx_z63_item51_opengate_available(p, 1u)); /* H.264 stays fail-closed */
    assert(!fx_z63_item51_opengate_row_allowed(p, 6u, 0x3190u)); /* 6K 59.94p off */
    assert(!fx_z63_item51_opengate_row_allowed(p, 6u, 0x3191u)); /* 6K 50p off */
    assert(fx_z63_item51_opengate_row_allowed(p, 6u, 0x3192u));  /* 6K 30p */
    assert(fx_z63_item51_opengate_row_allowed(p, 6u, 0x3194u));  /* 6K 24p */
    assert(!fx_z63_item51_opengate_row_allowed(p, 6u, 0x3196u)); /* 4K 50p off */
    assert(fx_z63_item51_opengate_row_allowed(p, 6u, 0x3199u));  /* 4K 30p */
    assert(fx_z63_item51_opengate_row_allowed(p, 6u, 0x319bu));  /* 4K 24p */
    assert(fx_z63_item51_opengate_row_allowed(p, 4u, 0x3192u));  /* ProRes 422 6K 30p */
    assert(fx_z63_item51_opengate_row_allowed(p, 5u, 0x3193u));  /* ProRes RAW 6K 25p */
    assert(!fx_z63_item51_opengate_row_allowed(p, 5u, 0x3192u)); /* ProRes RAW 6K 30p off */
    assert(!fx_z63_item51_opengate_row_allowed(p, 2u, 0x3192u));
    uint32_t kind = 0u, rate = 0u;
    assert(!fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(fx_z63_item51_choose_opengate_row(p, 6u, 0x3192u));
    assert(fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(kind == FX_Z63_NRAW_OPENGATE_6K && rate == FX_Z63_NRAW_RATE_30);
    assert(fx_z63_item51_choose_opengate_row(p, 4u, 0x3192u));
    assert(fx_z63_item51_opengate(p, 4u, &kind, &rate));
    assert(kind == FX_Z63_NRAW_OPENGATE_6K && rate == FX_Z63_NRAW_RATE_30);
    assert(!fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(fx_z63_item51_opengate_row_id(6u, 6u) == 0x3192u);
    assert(fx_z63_item51_opengate_imenu_slot(6u, 6u) == 0u);
    assert(fx_z63_item51_opengate_imenu_slot(6u, 7u) == 1u);
    assert(fx_z63_item51_choose_opengate_row(p, 6u, 0x3193u));
    assert(fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(kind == FX_Z63_NRAW_OPENGATE_6K && rate == FX_Z63_NRAW_RATE_25);
    /* Rows whose rate is not offered clear the choice. */
    assert(fx_z63_item51_choose_opengate_row(p, 6u, 0x3198u));
    assert(!fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(fx_z63_item51_choose_opengate_row(p, 6u, 0x3199u));
    assert(fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(kind == FX_Z63_NRAW_OPENGATE_4K && rate == FX_Z63_NRAW_RATE_30);
    assert(fx_z63_item51_qualify_opengate_50p(p, 1));
    assert(!fx_z63_item51_opengate_row_allowed(p, 6u, 0x3191u));
    assert(!fx_z63_item51_opengate_row_allowed(p, 6u, 0x3198u));
    assert(fx_z63_item51_select_opengate_for_file(p, 6u, 6u, 6u));
    assert(fx_z63_item51_select_opengate_for_file(p, 6u, 4u, 5u) == 0);
    assert(fx_z63_item51_select_opengate_for_file(p, 6u, 5u, 6u) == 0);
    assert(fx_z63_item51_select_opengate_for_file(p, 2u, FX_Z63_H265_OPENGATE, 6u));
    assert(fx_z63_item51_opengate(p, 2u, &kind, &rate));
    assert(!fx_z63_item51_opengate(p, 3u, &kind, &rate));
    assert(fx_z63_item51_choose_opengate_row(p, 3u, 0x311au));
    assert(fx_z63_item51_opengate(p, 3u, &kind, &rate));
    assert(!fx_z63_item51_opengate(p, 2u, &kind, &rate));
    assert(fx_z63_item51_choose_opengate_row(p, 2u, 0x311au));
    assert(!fx_z63_item51_opengate(p, 2u, &kind, &rate));
    assert(fx_z63_item51_select_opengate_for_file(p, 6u, 6u, 6u));
    assert(fx_z63_item51_qualify_opengate_50p(p, 0));
    assert(fx_z63_item51_opengate(p, 6u, &kind, &rate));
    assert(fx_z63_item51_qualify_opengate_50p(p, 1));
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(!fx_z63_item51_opengate(p, 6u, &kind, &rate));
    atomic_store_explicit(&p->item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_qualify_opengate_50p(p, 0));
    assert(fx_z63_item51_select_opengate_for_file(p, 6u, 6u, 6u));

    uint16_t icons_high[FX_Z63_IMENU_STOCK], icons_normal[FX_Z63_IMENU_STOCK];
    uint32_t conditions[FX_Z63_IMENU_STOCK], labels[FX_Z63_IMENU_STOCK];
    for (uint32_t i = 0u; i < FX_Z63_IMENU_STOCK; ++i) {
        icons_high[i] = (uint16_t)(0x1800u + i);
        icons_normal[i] = (uint16_t)(0x1700u + i);
        conditions[i] = 10u + i;
        labels[i] = 2238u + i;
    }
    assert(fx_z63_imenu_build(&p->item51, icons_high, icons_normal,
                              conditions, labels));
    assert(p->item51.imenu_count == 23u &&
           p->item51.imenu_labels[17] == 2240u &&
           p->item51.imenu_labels[20] == 2245u &&
           p->item51.imenu_labels[22] == 2247u);
    assert(fx_z63_item51_qualify_opengate_50p(p, 1));
    assert(p->item51.imenu_count == 25u &&
           p->item51.imenu_labels[23] == 2239u &&
           p->item51.imenu_labels[24] == 2244u);

    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(!fx_z63_item51_choose_opengate_row(p, 6u, 0x3192u));
}

static void test_frame_layout_prepare(void) {
    FxNativeRow rows[FX_Z63_FRAME_ROWS];
    memset(rows, 0, sizeof(rows));
    const uint32_t idx[10] = {68u, 69u, 70u, 71u, 72u, 80u, 81u, 82u, 83u, 84u};
    const uint32_t ids[10] = {
        0x3190u, 0x3191u, 0x3192u, 0x3193u, 0x3194u,
        0x3197u, 0x3198u, 0x3199u, 0x319au, 0x319bu,
    };
    for (uint32_t i = 0u; i < 10u; ++i) {
        rows[idx[i]].word[6] = ids[i];
        rows[idx[i]].word[0] = 0x448u;
        rows[idx[i]].word[5] = 0x1600u + i;
        rows[idx[i] + 5u].word[6] = 0x3201u + i;
        rows[idx[i] + 5u].word[5] = 0x1800u + i;
    }
    const uint32_t h265_idx[6] = {12u, 13u, 14u, 36u, 37u, 38u};
    const uint32_t h265_ids[6] = {
        0x3109u, 0x310au, 0x310bu, 0x311au, 0x311bu, 0x311cu,
    };
    const uint32_t h265_twin[6] = {24u, 25u, 26u, 48u, 49u, 50u};
    const uint32_t h265_twin_ids[6] = {
        0x3110u, 0x3111u, 0x3112u, 0x3121u, 0x3122u, 0x3123u,
    };
    for (uint32_t i = 0u; i < 6u; ++i) {
        rows[h265_idx[i]].word[6] = h265_ids[i];
        rows[h265_idx[i]].word[0] = 0x448u;
        rows[h265_idx[i]].word[5] = 0x1600u + i;
        rows[h265_twin[i]].word[6] = h265_twin_ids[i];
        rows[h265_twin[i]].word[5] = 0x1800u + i;
    }
    static const FxZ63RowRemap maps[] = {
        {70u, 75u, 0x3192u, 0x3203u, FX_Z63_ITEM51_OG_TEXT_BASE + 0u},
        {71u, 76u, 0x3193u, 0x3204u, FX_Z63_ITEM51_OG_TEXT_BASE + 1u},
        {72u, 77u, 0x3194u, 0x3205u, FX_Z63_ITEM51_OG_TEXT_BASE + 2u},
        {82u, 87u, 0x3199u, 0x3208u, FX_Z63_ITEM51_OG_TEXT_BASE + 3u},
        {83u, 88u, 0x319au, 0x3209u, FX_Z63_ITEM51_OG_TEXT_BASE + 4u},
        {84u, 89u, 0x319bu, 0x320au, FX_Z63_ITEM51_OG_TEXT_BASE + 5u},
        {69u, 74u, 0x3191u, 0x3202u, FX_Z63_ITEM51_OG_TEXT_BASE + 6u},
        {81u, 86u, 0x3198u, 0x3207u, FX_Z63_ITEM51_OG_TEXT_BASE + 7u},
        {12u, 24u, 0x3109u, 0x3110u, FX_Z63_ITEM51_OG_TEXT_BASE + 0u},
        {13u, 25u, 0x310au, 0x3111u, FX_Z63_ITEM51_OG_TEXT_BASE + 1u},
        {14u, 26u, 0x310bu, 0x3112u, FX_Z63_ITEM51_OG_TEXT_BASE + 2u},
        {36u, 48u, 0x311au, 0x3121u, FX_Z63_ITEM51_OG_TEXT_BASE + 3u},
        {37u, 49u, 0x311bu, 0x3122u, FX_Z63_ITEM51_OG_TEXT_BASE + 4u},
        {38u, 50u, 0x311cu, 0x3123u, FX_Z63_ITEM51_OG_TEXT_BASE + 5u},
    };
    uint32_t map_count = (uint32_t)(sizeof(maps) / sizeof(maps[0]));
    assert(fx_z63_native_remap_rows(rows, FX_Z63_FRAME_ROWS, maps, map_count) == FX_OK);
    assert(rows[68u].word[0] == 0x448u && rows[80u].word[0] == 0x448u);
    assert(rows[70u].word[0] == FX_Z63_ITEM51_OG_TEXT_BASE);
    assert(rows[84u].word[0] == FX_Z63_ITEM51_OG_TEXT_BASE + 5u);
    assert(rows[69u].word[0] == FX_Z63_ITEM51_OG_TEXT_BASE + 6u);
    assert(rows[81u].word[0] == FX_Z63_ITEM51_OG_TEXT_BASE + 7u);
    assert(rows[70u].word[5] == rows[75u].word[5]);
    for (uint32_t i = 0u; i < 6u; ++i) {
        assert(rows[h265_idx[i]].word[0] == FX_Z63_ITEM51_OG_TEXT_BASE + i);
        assert(rows[h265_idx[i]].word[5] == rows[h265_twin[i]].word[5]);
    }
    rows[70u].word[6] = 0u;
    assert(fx_z63_native_remap_rows(rows, FX_Z63_FRAME_ROWS, maps, map_count) == FX_INTEGRITY);
}

int main(void) {
    test_desqueeze();
    test_desq_scope_and_fail_closed();
    test_h265_view();
    test_playback_fit_cap();
    test_feature_state();
    test_layout();
    test_preimage();
    test_opengate_state();
    test_frame_layout_prepare();
    return 0;
}
