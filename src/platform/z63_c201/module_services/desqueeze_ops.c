/* camera.video.desqueeze v1 window, AF, touch, lit, stop-event and pb hooks. */
#include "desqueeze_internal.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING)
extern int16_t fx_z63_desq_stock_inset(uint32_t output);

static void *stock_window(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((void *(*)(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_DESQ_STOCK_WINDOW)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_af(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((void *(*)(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_DESQ_STOCK_AF)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_touch(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((void *(*)(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_DESQ_STOCK_TOUCH)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                       uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((void *(*)(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_DESQ_STOCK_LIT)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((void *(*)(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_DESQ_STOCK_PB_FIT)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_mode(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t,
                          uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_DESQ_STOCK_MODE)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static volatile uint64_t *lv_window_ptr(void)
{
    return (volatile uint64_t *)(uintptr_t)Z63_DESQ_LV_WINDOW;
}
#else
extern int16_t fx_z63_desq_stock_inset(uint32_t output);
extern void *fx_z63_desq_stock_window(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
extern void *fx_z63_desq_stock_af(uint64_t, uint64_t, uint64_t, uint64_t,
                                  uint64_t, uint64_t, uint64_t, uint64_t);
extern void *fx_z63_desq_stock_touch(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern void *fx_z63_desq_stock_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
extern void *fx_z63_desq_stock_pb_fit(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_desq_stock_mode(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);

static void *stock_window(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_desq_stock_window(a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_af(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_desq_stock_af(a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_touch(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_desq_stock_touch(a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                       uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_desq_stock_lit(a0, a1, a2, a3, a4, a5, a6, a7);
}
static void *stock_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_desq_stock_pb_fit(a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_mode(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_desq_stock_mode(a0, a1, a2, a3, a4, a5, a6, a7);
}
static volatile uint64_t *lv_window_ptr(void)
{
    const volatile uint8_t *p = fw_view(Z63_DESQ_LV_WINDOW, sizeof(uint64_t));
    return p ? (volatile uint64_t *)(uintptr_t)p : 0;
}
#endif

static int32_t round_div(int64_t numerator, int32_t denominator)
{
    if (denominator <= 0) return 0;
    if (numerator >= 0)
        return (int32_t)((numerator + denominator / 2) / denominator);
    return -(int32_t)((-numerator + denominator / 2) / denominator);
}

static uint16_t map_y(uint16_t y, uint16_t shown_y0, uint16_t shown_y1,
                      uint16_t native_y0, uint16_t native_y1)
{
    int32_t hs = (int32_t)shown_y1 - (int32_t)shown_y0;
    int32_t hn = (int32_t)native_y1 - (int32_t)native_y0;
    if (hs <= 0 || hn <= 0) return y;
    int32_t mapped = (int32_t)native_y0 +
        round_div((int64_t)((int32_t)y - (int32_t)shown_y0) * hn, hs);
    int32_t low = (int32_t)native_y0;
    int32_t high = (int32_t)native_y1 - 1;
    if (mapped < low) mapped = low;
    if (mapped > high) mapped = high;
    return (uint16_t)mapped;
}

static uint16_t scale_height(uint16_t height, uint16_t shown_height,
                             uint16_t native_height)
{
    if (!height || !shown_height || !native_height) return height;
    int32_t scaled = round_div((int64_t)height * native_height, shown_height);
    if (scaled < 2) scaled = 2;
    return (uint16_t)scaled;
}

void *fx_z63_desq_window(uint64_t output, uint64_t window_class, uint64_t flags,
                         uint64_t rect_pointer, uint64_t a4, uint64_t a5,
                         uint64_t a6, uint64_t a7)
{
    void *result = stock_window(output, window_class, flags, rect_pointer,
                                a4, a5, a6, a7);
    if (output != 0u)
        return result;
    if (!rect_pointer || !result) {
        fxi_desq_clear_window();
        return result;
    }
    FxZ63DesqRect *rect = (FxZ63DesqRect *)(uintptr_t)rect_pointer;
    fxi_desq_h265_view_rect(window_class, rect);
    if (window_class != 1u || rect->x0 != 0u || rect->x1 != DESQ_MOVIE_X1 ||
        !((rect->y0 == DESQ_MOVIE_Y0 && rect->y1 == DESQ_MOVIE_Y1) ||
          (rect->y0 == 0u && rect->y1 == DESQ_OPEN_Y1))) {
        fxi_desq_clear_window();
        return result;
    }
    uint32_t native = desq_pack_rows(rect->y0, rect->y1);
    DesqSelection selection;
    if (fxi_desq_selected_rows(&selection)) {
        uint16_t y0 = selection.y0;
        uint16_t y1 = selection.y1;
        if (native != desq_pack_rows(DESQ_MOVIE_Y0, DESQ_MOVIE_Y1)) {
            y0 = selection.open_y0;
            y1 = selection.open_y1;
        }
        rect->y0 = y0;
        rect->y1 = y1;
        uint64_t map = ((uint64_t)native << 32) | desq_pack_rows(y0, y1);
        fxi_desq_store_window(map, desq_pack_rows(selection.y0, selection.y1),
                              selection.generation);
    } else if (rect->y0 == 0u && rect->y1 == DESQ_OPEN_Y1) {
        fxi_desq_store_window(((uint64_t)native << 32) | native, 0u, 0u);
    } else {
        fxi_desq_clear_window();
    }
    return result;
}

void *fx_z63_desq_af(uint64_t out, uint64_t centre, uint64_t size, uint64_t a3,
                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint16_t ny0, ny1, sy0, sy1;
    if (out && centre && size && fxi_desq_active_mapping(&ny0, &ny1, &sy0, &sy1)) {
        const volatile uint16_t *c = (const volatile uint16_t *)(uintptr_t)centre;
        const volatile uint16_t *s = (const volatile uint16_t *)(uintptr_t)size;
        uint16_t copy_c[4] = {c[0], c[1], c[2], c[3]};
        uint16_t copy_s[4] = {s[0], s[1], s[2], s[3]};
        copy_c[1] = map_y(copy_c[1], sy0, sy1, ny0, ny1);
        copy_s[1] = scale_height(copy_s[1], (uint16_t)(sy1 - sy0), (uint16_t)(ny1 - ny0));
        return stock_af(out, (uint64_t)(uintptr_t)copy_c,
                        (uint64_t)(uintptr_t)copy_s, a3, a4, a5, a6, a7);
    }
    return stock_af(out, centre, size, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_touch(uint64_t point, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint16_t ny0, ny1, sy0, sy1;
    if (point && fxi_desq_active_mapping(&ny0, &ny1, &sy0, &sy1)) {
        const volatile uint16_t *p = (const volatile uint16_t *)(uintptr_t)point;
        uint16_t copy[2] = {p[0], p[1]};
        copy[1] = map_y(copy[1], sy0, sy1, ny0, ny1);
        return stock_touch((uint64_t)(uintptr_t)copy, a1, a2, a3, a4, a5, a6, a7);
    }
    return stock_touch(point, a1, a2, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_lit(uint64_t bits, uint64_t record, uint64_t count, uint64_t out,
                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    void *result = stock_lit(bits, record, count, out, a4, a5, a6, a7);
    uint16_t ny0, ny1, sy0, sy1;
    if (!record || !out || ((uintptr_t)result & 1u) == 0u ||
        !fxi_desq_active_mapping(&ny0, &ny1, &sy0, &sy1))
        return result;
    const volatile uint32_t *state = (const volatile uint32_t *)(uintptr_t)record;
    uint32_t output = state[0];
    uint32_t points = (uint32_t)count;
    if (output != 0u || !points) return result;
    if (points > DESQ_LIT_MAX_POINTS) points = DESQ_LIT_MAX_POINTS;
    uint32_t shown_height = (uint32_t)sy1 - sy0;
    uint32_t gap = shown_height > DESQ_BASE_HEIGHT ? shown_height - DESQ_BASE_HEIGHT :
                                                     DESQ_BASE_HEIGHT - shown_height;
    if (!shown_height || gap <= DESQ_BASE_HEIGHT / 64u) return result;
    int32_t inset = fx_z63_desq_stock_inset(output);
    inset = (inset + (inset < 0 ? 1 : 0)) / 2;
    volatile int16_t *rects = (volatile int16_t *)(uintptr_t)out;
    for (uint32_t i = 0u; i < points; ++i) {
        volatile int16_t *r = rects + i * 4u;
        int32_t y0 = round_div((int64_t)((int32_t)r[1] - inset) * (int32_t)shown_height,
                               (int32_t)DESQ_BASE_HEIGHT) + inset;
        int32_t y1 = round_div((int64_t)((int32_t)r[3] + inset) * (int32_t)shown_height,
                               (int32_t)DESQ_BASE_HEIGHT) - inset;
        r[1] = (int16_t)y0;
        r[3] = (int16_t)y1;
    }
    return result;
}

uint64_t fx_z63_desq_stop_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    if (a0 == 9u)
        fxi_desq_h265_stop_restore(lv_window_ptr());
    return stock_mode(a0, a1, a2, a3, a4, a5, a6, a7);
}

static int16_t pb_ld16(const volatile uint8_t *bytes)
{
    return (int16_t)(uint16_t)((uint16_t)bytes[0] |
                               (uint16_t)((uint16_t)bytes[1] << 8));
}

static void pb_st16(volatile uint8_t *bytes, int16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)((uint16_t)value >> 8);
}

static uint64_t pb_bytes(const volatile uint8_t *result)
{
    int32_t width = (int32_t)pb_ld16(result + 0x0au) - (int32_t)pb_ld16(result + 6u);
    int32_t height = (int32_t)pb_ld16(result + 0x0cu) - (int32_t)pb_ld16(result + 8u);
    if (width <= 0 || height <= 0) return 0u;
    uint64_t pitch = (uint64_t)((3u * ((uint32_t)width / 3u) + 63u) & ~UINT32_C(63));
    return pitch * (uint64_t)(uint32_t)height * 3u / 2u;
}

static void pb_cap(const volatile uint8_t *result, const volatile uint8_t *own)
{
    uint64_t need = pb_bytes(result);
    if (need <= DESQ_PB_SLOT) return;
    uint64_t limit = pb_bytes(own);
    if (limit < DESQ_PB_SLOT) limit = DESQ_PB_SLOT;
    if (need <= limit) return;
    int32_t x0 = pb_ld16(result + 6u), y0 = pb_ld16(result + 8u);
    uint32_t width = (uint32_t)((int32_t)pb_ld16(result + 0x0au) - x0);
    uint32_t height = (uint32_t)((int32_t)pb_ld16(result + 0x0cu) - y0);
    uint64_t pitch = (uint64_t)((3u * (width / 3u) + 63u) & ~UINT32_C(63));
    uint32_t new_height = (uint32_t)(2u * limit / (3u * pitch)) & ~UINT32_C(7);
    uint32_t new_width = 3u * new_height / 2u;
    if (new_width > width) new_width = width;
    new_width &= ~UINT32_C(15);
    if (new_width < 16u || new_height < 8u) return;
    int32_t nx0 = x0 + (int32_t)((width - new_width) / 2u);
    int32_t ny0 = (y0 + (int32_t)((height - new_height) / 2u)) & ~1;
    volatile uint8_t *out = (volatile uint8_t *)result;
    pb_st16(out + 2u, (int16_t)((new_width + 63u) & ~UINT32_C(63)));
    pb_st16(out + 4u, (int16_t)new_height);
    pb_st16(out + 6u, (int16_t)nx0);
    pb_st16(out + 8u, (int16_t)ny0);
    pb_st16(out + 0x0au, (int16_t)(nx0 + (int32_t)new_width));
    pb_st16(out + 0x0cu, (int16_t)(ny0 + (int32_t)new_height));
}

void *fx_z63_desq_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    void *result = stock_pb_fit(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!result || !a4) return result;
    volatile uint8_t *fitted = (volatile uint8_t *)(uintptr_t)a4;
    if (pb_bytes(fitted) <= DESQ_PB_SLOT) return result;
    uint8_t own[0x1c] = {0};
    (void)stock_pb_fit(a0, a1, a2, a3, (uint64_t)(uintptr_t)own, a5, a6, a7);
    pb_cap(fitted, own);
    return result;
}
