/* Native rear-LCD Desqueeze for the ordinary 16:9 movie view.
 *
 * Only the 1024x682 output-0 window with class 1 and stock rows 54..630 is
 * changed.  That keeps photo live view (class 0 / rows 0..682), EVF and HDMI
 * on the stock path.  The recorded file is never touched.  Photo tools/wide
 * crop must chain its mapping after this movie branch in the shared AF/touch
 * wrappers and reuse these route sites instead of adding duplicate routes. */
#include "desqueeze.h"
#include "item51.h"
#include "port.h"
#include "../../../include/fenestra_memory.h"
#include <stddef.h>

#define FX_Z63_DESQ_INSET UINT64_C(0x44b189a8)
#define FX_Z63_MOVIE_X1 1024u
#define FX_Z63_MOVIE_Y0 54u
#define FX_Z63_MOVIE_Y1 630u
#define FX_Z63_OPEN_Y1 682u
#define FX_Z63_PB_SLOT UINT64_C(0x20f800)

#ifdef FX_Z63_DESQ_HOST
extern int16_t fx_z63_desq_host_inset(uint32_t output);
extern int fx_z63_desq_host_h265_view_want(void);
extern uint64_t *fx_z63_desq_host_window(void);
#endif

/* The 3:2 view of an H.265 open-gate recording. Stock writes the output-0
 * window only in a view pass whose change mask is nonzero (never at record
 * start or stop), and nothing at the start pass tells it from the stop pass,
 * so the decision is a state: 1 from a record-start pass of an admitted
 * session until the recording-end event or the next pass, 2 from that event
 * until the next pass, else 0. */
#ifndef FX_Z63_DESQ_HOST
#define FX_Z63_LV_WINDOW UINT64_C(0xa03d75e78)
#define FX_Z63_LV_MODE UINT64_C(0xa03d804ac)
#define FX_Z63_LV_MODE_REC 8u
#define FX_Z63_MOVIE_READY UINT64_C(0xa048bb160)
#define FX_Z63_MOVIE_WORK UINT64_C(0xa03324ce0)
#define FX_Z63_MOVIE_OUT UINT64_C(0xa03324dc8)
#define FX_Z63_PIPE_STATE UINT64_C(0xa03d42100)
#define FX_Z63_PIPE_CLASS UINT64_C(0xa03d42108)

static uint32_t ld32(uintptr_t address) {
    return *(const volatile uint32_t *)address;
}
#endif

static uint64_t rect_word(uint16_t y0, uint16_t y1) {
    return (uint64_t)y0 << 16 | (uint64_t)FX_Z63_MOVIE_X1 << 32 | (uint64_t)y1 << 48;
}

/* 1 only at a record-start pass of an admitted H.265 open-gate session: the
 * view-pass mode word 8, the readiness word 1, movie live view running and
 * nothing recording. */
static int h265_view_want(uint32_t state) {
    if (state) return 0;
#ifdef FX_Z63_DESQ_HOST
    return fx_z63_desq_host_h265_view_want();
#else
    if (ld32((uintptr_t)FX_Z63_LV_MODE) != FX_Z63_LV_MODE_REC) return 0;
    if (ld32((uintptr_t)FX_Z63_MOVIE_READY) != 1u || ld32((uintptr_t)FX_Z63_MOVIE_WORK) ||
        ld32((uintptr_t)FX_Z63_MOVIE_OUT))
        return 0;
    uint32_t pipeline = ld32((uintptr_t)FX_Z63_PIPE_STATE), klass = ld32((uintptr_t)FX_Z63_PIPE_CLASS);
    if (pipeline != 2u || klass >= 32u || !((0xFC0u >> klass) & 1u)) return 0;
    return fx_z63_record_h265_active();
#endif
}

/* The window this pass wants: the 3:2 rows 0..682 instead of stock's 16:9
 * band while an H.265 open-gate recording's view is decided. */
static void h265_view_rect(uint64_t window_class, FxZ63DesqRect *rect) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || window_class != 1u ||
        rect->x0 != 0u || rect->x1 != FX_Z63_MOVIE_X1 ||
        rect->y0 != FX_Z63_MOVIE_Y0 || rect->y1 != FX_Z63_MOVIE_Y1)
        return;
    uint32_t state = atomic_load_explicit(&port->item51.h265_view, memory_order_acquire);
    if (state == 1u) {
        rect->y0 = 0u;
        rect->y1 = FX_Z63_OPEN_Y1;
    }
}
static const uint32_t desq_numerators[FX_Z63_DESQ_COUNT] = {
    100u, 125u, 130u, 133u, 150u, 160u, 180u, 200u,
};

static int32_t round_div(int64_t numerator, int32_t denominator) {
    if (denominator <= 0) return 0;
    if (numerator >= 0)
        return (int32_t)((numerator + denominator / 2) / denominator);
    return -(int32_t)((-numerator + denominator / 2) / denominator);
}

static uint32_t pack_rows(uint16_t y0, uint16_t y1) {
    return (uint32_t)y0 | (uint32_t)y1 << 16;
}

static int16_t pb_ld16(const volatile uint8_t *bytes) {
    return (int16_t)(uint16_t)((uint16_t)bytes[0] | (uint16_t)((uint16_t)bytes[1] << 8));
}

static void pb_st16(volatile uint8_t *bytes, int16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)((uint16_t)value >> 8);
}

static uint64_t pb_bytes(const volatile uint8_t *result) {
    int32_t width = (int32_t)pb_ld16(result + 0x0au) - (int32_t)pb_ld16(result + 6u);
    int32_t height = (int32_t)pb_ld16(result + 0x0cu) - (int32_t)pb_ld16(result + 8u);
    if (width <= 0 || height <= 0) return 0u;
    uint64_t pitch = ((3u * ((uint32_t)width / 3u) + 63u) & ~UINT32_C(63));
    return pitch * (uint64_t)(uint32_t)height * 3u / 2u;
}

static void pb_cap(const volatile uint8_t *result, const volatile uint8_t *own) {
    uint64_t need = pb_bytes(result);
    if (need <= FX_Z63_PB_SLOT) return;
    uint64_t limit = pb_bytes(own);
    if (limit < FX_Z63_PB_SLOT) limit = FX_Z63_PB_SLOT;
    if (need <= limit) return;
    int32_t x0 = pb_ld16(result + 6u), y0 = pb_ld16(result + 8u);
    uint32_t width = (uint32_t)((int32_t)pb_ld16(result + 0x0au) - x0);
    uint32_t height = (uint32_t)((int32_t)pb_ld16(result + 0x0cu) - y0);
    uint64_t pitch = ((3u * (width / 3u) + 63u) & ~UINT32_C(63));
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

int fx_z63_desq_fit_height(uint16_t *y0, uint16_t *y1, uint32_t ratio) {
    if (!y0 || !y1 || ratio == FX_Z63_DESQ_OFF || ratio >= FX_Z63_DESQ_COUNT ||
        *y1 <= *y0)
        return 0;
    uint32_t height = (uint32_t)*y1 - *y0;
    uint32_t scaled = height * 100u;
    uint32_t denominator = 2u * desq_numerators[ratio];
    uint32_t q = scaled / denominator;
    uint32_t r = scaled % denominator;
    if (2u * r > denominator || (2u * r == denominator && (q & 1u))) ++q;
    uint32_t next = 2u * q;
    if (!next || next >= height) return 0;
    uint16_t origin = (uint16_t)(*y0 + 2u * ((height - next) / 4u));
    *y0 = origin;
    *y1 = (uint16_t)(origin + next);
    return 1;
}

uint16_t fx_z63_desq_map_y(uint16_t y, uint16_t shown_y0, uint16_t shown_y1,
                           uint16_t native_y0, uint16_t native_y1) {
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

uint16_t fx_z63_desq_scale_height(uint16_t height, uint16_t shown_height,
                                  uint16_t native_height) {
    if (!height || !shown_height || !native_height) return height;
    int32_t scaled = round_div((int64_t)height * native_height, shown_height);
    if (scaled < 2) scaled = 2;
    return (uint16_t)scaled;
}

static FxZ63PortState *active_port(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port && fx_z63_item51_master(&port->item51) ? port : 0;
}

static int active_mapping(FxZ63PortState *port, uint16_t *native_y0, uint16_t *native_y1,
                          uint16_t *shown_y0, uint16_t *shown_y1) {
    if (!port || !fx_z63_item51_desq_ratio(port)) return 0;
    uint64_t map = atomic_load_explicit(&port->item51.window_rows, memory_order_acquire);
    uint32_t native = (uint32_t)(map >> 32);
    uint32_t shown = (uint32_t)map;
    uint16_t ny0 = (uint16_t)native, ny1 = (uint16_t)(native >> 16);
    uint16_t sy0 = (uint16_t)shown, sy1 = (uint16_t)(shown >> 16);
    if (ny1 <= ny0 || sy1 <= sy0 || sy1 - sy0 >= ny1 - ny0) return 0;
    *native_y0 = ny0; *native_y1 = ny1;
    *shown_y0 = sy0; *shown_y1 = sy1;
    return 1;
}

void *fx_z63_desq_window(uint64_t output, uint64_t window_class, uint64_t flags,
                         uint64_t rect_pointer, uint64_t a4, uint64_t a5,
                         uint64_t a6, uint64_t a7) {
    void *result = fx_z63_desq_stock_window(output, window_class, flags, rect_pointer,
                                            a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || output != 0u) return result;
    if (!rect_pointer || !result) {
        atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
        return result;
    }
    FxZ63DesqRect *rect = (FxZ63DesqRect *)(uintptr_t)rect_pointer;
    /* The H.265 open-gate recording's 3:2 view: the decided state widens
     * stock's movie window before the Desqueeze fit below applies to it. */
    h265_view_rect(window_class, rect);
    if (window_class != 1u || rect->x0 != 0u || rect->x1 != FX_Z63_MOVIE_X1 ||
        !((rect->y0 == FX_Z63_MOVIE_Y0 && rect->y1 == FX_Z63_MOVIE_Y1) ||
          (rect->y0 == 0u && rect->y1 == FX_Z63_OPEN_Y1))) {
        atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
        return result;
    }
    uint32_t native = pack_rows(rect->y0, rect->y1);
    uint32_t ratio = fx_z63_item51_desq_ratio(port);
    uint16_t y0 = rect->y0, y1 = rect->y1;
    if (ratio && fx_z63_desq_fit_height(&y0, &y1, ratio)) {
        rect->y0 = y0;
        rect->y1 = y1;
    }
    uint64_t map = ((uint64_t)native << 32) | pack_rows(rect->y0, rect->y1);
    atomic_store_explicit(&port->item51.window_rows, map, memory_order_release);
    return result;
}

void *fx_z63_desq_af(uint64_t out, uint64_t centre, uint64_t size, uint64_t a3,
                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = active_port();
    uint16_t ny0, ny1, sy0, sy1;
    if (out && centre && size &&
        active_mapping(port, &ny0, &ny1, &sy0, &sy1)) {
        const volatile uint16_t *c = (const volatile uint16_t *)(uintptr_t)centre;
        const volatile uint16_t *s = (const volatile uint16_t *)(uintptr_t)size;
        uint16_t copy_c[4] = {c[0], c[1], c[2], c[3]};
        uint16_t copy_s[4] = {s[0], s[1], s[2], s[3]};
        copy_c[1] = fx_z63_desq_map_y(copy_c[1], sy0, sy1, ny0, ny1);
        copy_s[1] = fx_z63_desq_scale_height(copy_s[1], sy1 - sy0, ny1 - ny0);
        return fx_z63_desq_stock_af(out, (uint64_t)(uintptr_t)copy_c,
                                    (uint64_t)(uintptr_t)copy_s, a3, a4, a5, a6, a7);
    }
    return fx_z63_desq_stock_af(out, centre, size, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_touch(uint64_t point, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = active_port();
    uint16_t ny0, ny1, sy0, sy1;
    if (point && active_mapping(port, &ny0, &ny1, &sy0, &sy1)) {
        const volatile uint16_t *p = (const volatile uint16_t *)(uintptr_t)point;
        uint16_t copy[2] = {p[0], p[1]};
        copy[1] = fx_z63_desq_map_y(copy[1], sy0, sy1, ny0, ny1);
        return fx_z63_desq_stock_touch((uint64_t)(uintptr_t)copy, a1, a2, a3,
                                       a4, a5, a6, a7);
    }
    return fx_z63_desq_stock_touch(point, a1, a2, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_lit(uint64_t bits, uint64_t record, uint64_t count, uint64_t out,
                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    void *result = fx_z63_desq_stock_lit(bits, record, count, out, a4, a5, a6, a7);
    FxZ63PortState *port = active_port();
    uint16_t ny0, ny1, sy0, sy1;
    if (!port || !record || !out || ((uintptr_t)result & 1u) == 0u ||
        !active_mapping(port, &ny0, &ny1, &sy0, &sy1))
        return result;
    const volatile uint32_t *state = (const volatile uint32_t *)(uintptr_t)record;
    uint32_t output = state[0];
    uint32_t points = (uint32_t)count;
    if (output != 0u || !points) return result;
    if (points > 0x12bu) points = 0x12bu;
    uint32_t base_height = 1024u * 9u / 16u;
    uint32_t shown_height = (uint32_t)sy1 - sy0;
    uint32_t gap = shown_height > base_height ? shown_height - base_height :
                                                  base_height - shown_height;
    if (!shown_height || gap <= base_height / 64u) return result;
#ifdef FX_Z63_DESQ_HOST
    int32_t inset = fx_z63_desq_host_inset(output);
#else
    const volatile int16_t *inset_table = (const volatile int16_t *)(uintptr_t)FX_Z63_DESQ_INSET;
    int32_t inset = inset_table[output];
#endif
    inset = (inset + (inset < 0 ? 1 : 0)) / 2;
    volatile int16_t *rects = (volatile int16_t *)(uintptr_t)out;
    for (uint32_t i = 0u; i < points; ++i) {
        volatile int16_t *r = rects + i * 4u;
        int32_t y0 = round_div((int64_t)((int32_t)r[1] - inset) * (int32_t)shown_height,
                               (int32_t)base_height) + inset;
        int32_t y1 = round_div((int64_t)((int32_t)r[3] + inset) * (int32_t)shown_height,
                               (int32_t)base_height) - inset;
        r[1] = (int16_t)y0;
        r[3] = (int16_t)y1;
    }
    return result;
}

uint32_t fx_z63_desq_mask_bits(uint32_t current) {
    (void)current;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0u;
    uint32_t bits = 0u;
    uint32_t state = atomic_load_explicit(&port->item51.h265_view, memory_order_acquire);
    if (state == 2u)
        atomic_store_explicit(&port->item51.h265_view, 0u, memory_order_release);
    else {
        uint32_t view = h265_view_want(state) ? 1u : 0u;
        if (view != state) {
            atomic_store_explicit(&port->item51.h265_view, view, memory_order_release);
            bits |= 5u;
        }
    }
    uint32_t wanted = fx_z63_item51_desq_ratio(port);
    uint32_t seen = atomic_load_explicit(&port->item51.last_mask_ratio, memory_order_acquire);
    if (seen != wanted) {
        atomic_store_explicit(&port->item51.last_mask_ratio, wanted, memory_order_release);
        bits |= 5u;
    }
    return bits;
}

/* The recording-end mode event (stock 0x40F62768, w0 = 9) runs right before
 * the standby plan, so the window still holding the 3:2 rows goes back to the
 * 16:9 rows here (squeezed by the Desqueeze ratio when one is set); any other
 * window is left as it is. Compared and written as one 64-bit word. */
#define DQ_ROWS(y0, y1) ((uint64_t)(y0) | (uint64_t)(y1) << 16)
static const uint64_t desq_open_rows[FX_Z63_DESQ_COUNT] = {
    0u, DQ_ROWS(68u, 614u), DQ_ROWS(78u, 602u), DQ_ROWS(84u, 596u), DQ_ROWS(114u, 568u),
    DQ_ROWS(128u, 554u), DQ_ROWS(152u, 530u), DQ_ROWS(170u, 510u),
};
static const uint64_t desq_stock_rows[FX_Z63_DESQ_COUNT] = {
    0u, DQ_ROWS(112u, 572u), DQ_ROWS(120u, 564u), DQ_ROWS(124u, 558u), DQ_ROWS(150u, 534u),
    DQ_ROWS(162u, 522u), DQ_ROWS(182u, 502u), DQ_ROWS(198u, 486u),
};

uint64_t fx_z63_desq_stop_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
#ifdef FX_Z63_DESQ_HOST
    uint64_t *window = fx_z63_desq_host_window();
#else
    volatile uint64_t *window = (volatile uint64_t *)(uintptr_t)FX_Z63_LV_WINDOW;
#endif
    if (port && a0 == 9u && window &&
        atomic_load_explicit(&port->item51.h265_view, memory_order_acquire) == 1u) {
        uint64_t current = *window;
        if ((current & UINT64_C(0xffff0000ffff)) == ((uint64_t)FX_Z63_MOVIE_X1 << 32)) {
            uint64_t restored = 0u;
            uint16_t y0 = (uint16_t)(current >> 16), y1 = (uint16_t)(current >> 48);
            if (y0 == 0u && y1 == FX_Z63_OPEN_Y1)
                restored = rect_word(FX_Z63_MOVIE_Y0, FX_Z63_MOVIE_Y1);
            uint64_t rows = DQ_ROWS(y0, y1);
            for (uint32_t ratio = 1u; ratio < FX_Z63_DESQ_COUNT; ++ratio)
                if (rows == desq_open_rows[ratio])
                    restored = rect_word((uint16_t)desq_stock_rows[ratio],
                                         (uint16_t)(desq_stock_rows[ratio] >> 16));
            if (restored)
                *window = restored;
        }
        atomic_store_explicit(&port->item51.h265_view, 2u, memory_order_release);
    }
    return fx_z63_desq_stock_mode(a0, a1, a2, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    void *result = fx_z63_desq_stock_pb_fit(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!result || !a4) return result;
    volatile uint8_t *fitted = (volatile uint8_t *)(uintptr_t)a4;
    if (pb_bytes(fitted) <= FX_Z63_PB_SLOT) return result;
    uint8_t own[0x1c] = {0};
    (void)fx_z63_desq_stock_pb_fit(a0, a1, a2, a3, (uint64_t)(uintptr_t)own,
                                   a5, a6, a7);
    pb_cap(fitted, own);
    return result;
}
