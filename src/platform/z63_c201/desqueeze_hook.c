#include "desqueeze_hook.h"
#include "port.h"
#include "item51.h"
#include "fenestra_gate.h"
#include "fenestra_platform.h"
#include "fenestra_memory.h"
#include <stddef.h>

/* Desqueeze policy, ratio table, fitted geometry and labels live in the
 * desqueeze WLM, which publishes both normal (54..630) and open-gate
 * (0..682) shown rows in one packed value. This Port file only decodes
 * that value, applies the mandatory stock window/AF/touch/lit hooks, and
 * keeps the firmware h265-view/stop/restore and playback-cap primitives. */
#define DESQ_MOVIE_X1 1024u
#define DESQ_MOVIE_Y0 54u
#define DESQ_MOVIE_Y1 630u
#define DESQ_OPEN_Y1 682u
#define DESQ_BASE_HEIGHT (DESQ_MOVIE_X1 * 9u / 16u)
#define DESQ_PB_SLOT UINT64_C(0x20f800)
#define DESQ_LIT_MAX_POINTS 0x12bu
#define DESQ_MASK_CHANGE_BITS 5u

#ifdef FX_Z63_DESQ_HOST
extern int fx_z63_desq_host_h265_view_want(void);
extern uint64_t *fx_z63_desq_host_window(void);
#endif

typedef struct {
    uint32_t generation;
    uint16_t y0, y1;
    uint16_t open_y0, open_y1;
} DesqSelection;

static int32_t round_div(int64_t numerator, int32_t denominator) {
    if (denominator <= 0) return 0;
    if (numerator >= 0)
        return (int32_t)((numerator + denominator / 2) / denominator);
    return -(int32_t)((-numerator + denominator / 2) / denominator);
}

static uint32_t pack_rows(uint16_t y0, uint16_t y1) {
    return (uint32_t)y0 | (uint32_t)y1 << 16;
}

static uint64_t rect_word(uint16_t y0, uint16_t y1) {
    return (uint64_t)y0 << 16 | (uint64_t)DESQ_MOVIE_X1 << 32 |
           (uint64_t)y1 << 48;
}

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

static int h265_view_want(uint32_t state) {
    if (state) return 0;
#ifdef FX_Z63_DESQ_HOST
    return fx_z63_desq_host_h265_view_want();
#else
    if (ld32((uintptr_t)FX_Z63_LV_MODE) != FX_Z63_LV_MODE_REC) return 0;
    if (ld32((uintptr_t)FX_Z63_MOVIE_READY) != 1u ||
        ld32((uintptr_t)FX_Z63_MOVIE_WORK) || ld32((uintptr_t)FX_Z63_MOVIE_OUT))
        return 0;
    uint32_t pipeline = ld32((uintptr_t)FX_Z63_PIPE_STATE);
    uint32_t klass = ld32((uintptr_t)FX_Z63_PIPE_CLASS);
    if (pipeline != 2u || klass >= 32u || !((0xFC0u >> klass) & 1u))
        return 0;
    return fx_z63_record_h265_active();
#endif
}

static void h265_view_rect(uint64_t window_class, FxZ63DesqRect *rect) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || window_class != 1u ||
        rect->x0 != 0u || rect->x1 != DESQ_MOVIE_X1 ||
        rect->y0 != DESQ_MOVIE_Y0 || rect->y1 != DESQ_MOVIE_Y1)
        return;
    uint32_t state = atomic_load_explicit(&port->item51.h265_view,
                                          memory_order_acquire);
    if (state == 1u) {
        rect->y0 = 0u;
        rect->y1 = DESQ_OPEN_Y1;
    }
}

static _Atomic uint32_t s_rows;
static _Atomic uint32_t s_rows_generation;

static uint32_t rows_generation(void) {
    return atomic_load_explicit(&s_rows_generation, memory_order_acquire);
}

/* Even row halves packed as normal_y0[6:0], normal_y1[15:7],
 * open_y0[22:16], open_y1[31:23]. */
static int decode_rows(uint32_t value, DesqSelection *selection) {
    uint16_t y0 = (uint16_t)((value & 0x7fu) << 1);
    uint16_t y1 = (uint16_t)(((value >> 7) & 0x1ffu) << 1);
    uint16_t open_y0 = (uint16_t)(((value >> 16) & 0x7fu) << 1);
    uint16_t open_y1 = (uint16_t)(((value >> 23) & 0x1ffu) << 1);
    if (y0 < DESQ_MOVIE_Y0 || y1 > DESQ_MOVIE_Y1 || y1 <= y0 ||
        open_y1 <= open_y0 || open_y1 > DESQ_OPEN_Y1)
        return 0;
    selection->y0 = y0;
    selection->y1 = y1;
    selection->open_y0 = open_y0;
    selection->open_y1 = open_y1;
    return 1;
}

int fx_z63_desq_rows_valid(uint32_t rows) {
    DesqSelection selection;
    return decode_rows(rows, &selection);
}

void fx_z63_desq_set_rows(uint32_t rows) {
    if (atomic_exchange_explicit(&s_rows, rows, memory_order_acq_rel) != rows)
        atomic_fetch_add_explicit(&s_rows_generation, 1u, memory_order_release);
}

/* Return the row selection most recently published by the plugin. The gate
 * and generation barrier make disable/rollback fail closed even if a stale
 * value remains. */
static int selected_rows(FxZ63PortState *port, DesqSelection *selection) {
    if (!port || !selection || !fx_z63_item51_master(&port->item51) ||
        !fx_z63_fenestra_feature_allowed(port, "desqueeze"))
        return 0;
    uint32_t generation = rows_generation();
    uint32_t value = atomic_load_explicit(&s_rows, memory_order_acquire);
    if (!value || generation != rows_generation() ||
        generation <= atomic_load_explicit(&port->desq_hook.barrier_generation,
                                           memory_order_acquire))
        return 0;
    if (!decode_rows(value, selection))
        return 0;
    selection->generation = generation;
    return 1;
}

static void clear_window(FxZ63PortState *port) {
    if (!port) return;
    atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->desq_hook.window_generation, 0u, memory_order_release);
    atomic_store_explicit(&port->desq_hook.policy_rows, 0u, memory_order_release);
}

static int active_mapping(FxZ63PortState *port, uint16_t *native_y0, uint16_t *native_y1,
                          uint16_t *shown_y0, uint16_t *shown_y1) {
    DesqSelection selection;
    if (!selected_rows(port, &selection))
        return 0;
    if (atomic_load_explicit(&port->desq_hook.window_generation,
                             memory_order_acquire) != selection.generation)
        return 0;
    uint64_t map = atomic_load_explicit(&port->item51.window_rows, memory_order_acquire);
    uint32_t policy = atomic_load_explicit(&port->desq_hook.policy_rows,
                                           memory_order_acquire);
    uint32_t native = (uint32_t)(map >> 32);
    uint32_t shown = (uint32_t)map;
    uint16_t ny0 = (uint16_t)native, ny1 = (uint16_t)(native >> 16);
    uint16_t sy0 = (uint16_t)shown, sy1 = (uint16_t)(shown >> 16);
    if (ny1 <= ny0 || sy1 <= sy0 ||
        policy != pack_rows(selection.y0, selection.y1) ||
        sy1 - sy0 >= ny1 - ny0)
        return 0;
    *native_y0 = ny0; *native_y1 = ny1;
    *shown_y0 = sy0; *shown_y1 = sy1;
    return 1;
}

static uint16_t map_y(uint16_t y, uint16_t shown_y0, uint16_t shown_y1,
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

static uint16_t scale_height(uint16_t height, uint16_t shown_height,
                             uint16_t native_height) {
    if (!height || !shown_height || !native_height) return height;
    int32_t scaled = round_div((int64_t)height * native_height, shown_height);
    if (scaled < 2) scaled = 2;
    return (uint16_t)scaled;
}

void *fx_z63_desq_window(uint64_t output, uint64_t window_class, uint64_t flags,
                         uint64_t rect_pointer, uint64_t a4, uint64_t a5,
                         uint64_t a6, uint64_t a7) {
    void *result = fx_z63_desq_stock_window(output, window_class, flags, rect_pointer,
                                            a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || output != 0u)
        return result;
    if (!rect_pointer || !result) {
        clear_window(port);
        return result;
    }
    FxZ63DesqRect *rect = (FxZ63DesqRect *)(uintptr_t)rect_pointer;
    h265_view_rect(window_class, rect);
    if (window_class != 1u || rect->x0 != 0u || rect->x1 != DESQ_MOVIE_X1 ||
        !((rect->y0 == DESQ_MOVIE_Y0 && rect->y1 == DESQ_MOVIE_Y1) ||
          (rect->y0 == 0u && rect->y1 == DESQ_OPEN_Y1))) {
        clear_window(port);
        return result;
    }
    uint32_t native = pack_rows(rect->y0, rect->y1);
    DesqSelection selection;
    if (selected_rows(port, &selection)) {
        uint16_t y0 = selection.y0;
        uint16_t y1 = selection.y1;
        if (native != pack_rows(DESQ_MOVIE_Y0, DESQ_MOVIE_Y1)) {
            y0 = selection.open_y0;
            y1 = selection.open_y1;
        }
        rect->y0 = y0;
        rect->y1 = y1;
        uint64_t map = ((uint64_t)native << 32) | pack_rows(y0, y1);
        atomic_store_explicit(&port->item51.window_rows, map, memory_order_release);
        atomic_store_explicit(&port->desq_hook.policy_rows,
                              pack_rows(selection.y0, selection.y1),
                              memory_order_release);
        atomic_store_explicit(&port->desq_hook.window_generation, selection.generation,
                              memory_order_release);
    } else if (rect->y0 == 0u && rect->y1 == DESQ_OPEN_Y1) {
        uint64_t map = ((uint64_t)native << 32) | native;
        atomic_store_explicit(&port->item51.window_rows, map, memory_order_release);
        atomic_store_explicit(&port->desq_hook.policy_rows, 0u, memory_order_release);
        atomic_store_explicit(&port->desq_hook.window_generation, 0u,
                              memory_order_release);
    } else {
        clear_window(port);
    }
    return result;
}

void *fx_z63_desq_af(uint64_t out, uint64_t centre, uint64_t size, uint64_t a3,
                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    uint16_t ny0, ny1, sy0, sy1;
    if (out && centre && size &&
        active_mapping(port, &ny0, &ny1, &sy0, &sy1)) {
        const volatile uint16_t *c = (const volatile uint16_t *)(uintptr_t)centre;
        const volatile uint16_t *s = (const volatile uint16_t *)(uintptr_t)size;
        uint16_t copy_c[4] = {c[0], c[1], c[2], c[3]};
        uint16_t copy_s[4] = {s[0], s[1], s[2], s[3]};
        copy_c[1] = map_y(copy_c[1], sy0, sy1, ny0, ny1);
        copy_s[1] = scale_height(copy_s[1], sy1 - sy0, ny1 - ny0);
        return fx_z63_desq_stock_af(out, (uint64_t)(uintptr_t)copy_c,
                                    (uint64_t)(uintptr_t)copy_s, a3, a4, a5, a6, a7);
    }
    return fx_z63_desq_stock_af(out, centre, size, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_touch(uint64_t point, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    uint16_t ny0, ny1, sy0, sy1;
    if (point && active_mapping(port, &ny0, &ny1, &sy0, &sy1)) {
        const volatile uint16_t *p = (const volatile uint16_t *)(uintptr_t)point;
        uint16_t copy[2] = {p[0], p[1]};
        copy[1] = map_y(copy[1], sy0, sy1, ny0, ny1);
        return fx_z63_desq_stock_touch((uint64_t)(uintptr_t)copy, a1, a2, a3,
                                       a4, a5, a6, a7);
    }
    return fx_z63_desq_stock_touch(point, a1, a2, a3, a4, a5, a6, a7);
}

void *fx_z63_desq_lit(uint64_t bits, uint64_t record, uint64_t count, uint64_t out,
                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    void *result = fx_z63_desq_stock_lit(bits, record, count, out, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    uint16_t ny0, ny1, sy0, sy1;
    if (!port || !record || !out || ((uintptr_t)result & 1u) == 0u ||
        !active_mapping(port, &ny0, &ny1, &sy0, &sy1))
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

uint32_t fx_z63_desq_mask_bits(uint32_t current) {
    (void)current;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0u;
    uint32_t bits = 0u;
    uint32_t h265 = atomic_load_explicit(&port->item51.h265_view,
                                         memory_order_acquire);
    if (h265 == 2u)
        atomic_store_explicit(&port->item51.h265_view, 0u, memory_order_release);
    else {
        uint32_t view = h265_view_want(h265) ? 1u : 0u;
        if (view != h265) {
            atomic_store_explicit(&port->item51.h265_view, view,
                                  memory_order_release);
            bits |= DESQ_MASK_CHANGE_BITS;
        }
    }
    uint32_t generation = rows_generation();
    uint32_t barrier = atomic_load_explicit(&port->desq_hook.barrier_generation,
                                            memory_order_acquire);
    uint32_t seen_barrier = atomic_load_explicit(&port->desq_hook.mask_barrier,
                                                 memory_order_acquire);
    int allowed = fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, "desqueeze");
    uint32_t boundary = allowed ? (generation > barrier ? generation : barrier)
                                : UINT32_MAX;
    if (seen_barrier != barrier) {
        atomic_store_explicit(&port->desq_hook.mask_barrier, barrier, memory_order_release);
        atomic_store_explicit(&port->desq_hook.mask_generation, boundary, memory_order_release);
        return bits | DESQ_MASK_CHANGE_BITS;
    }
    uint32_t seen = atomic_load_explicit(&port->desq_hook.mask_generation,
                                         memory_order_acquire);
    if (seen == boundary) return bits;
    atomic_store_explicit(&port->desq_hook.mask_generation, boundary, memory_order_release);
    return bits | DESQ_MASK_CHANGE_BITS;
}

void fx_z63_desq_hook_reset(FxZ63PortState *port) {
    if (!port) return;
    uint32_t generation = rows_generation();
    atomic_store_explicit(&port->desq_hook.barrier_generation, generation,
                          memory_order_release);
    atomic_store_explicit(&port->desq_hook.window_generation, 0u, memory_order_release);
    atomic_store_explicit(&port->desq_hook.policy_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.desqueeze, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.last_mask_ratio, 0u, memory_order_release);
}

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
        uint64_t map = atomic_load_explicit(&port->item51.window_rows,
                                            memory_order_acquire);
        uint32_t shown = (uint32_t)map;
        uint32_t policy = atomic_load_explicit(&port->desq_hook.policy_rows,
                                               memory_order_acquire);
        if ((current & UINT64_C(0xffff0000ffff)) ==
            ((uint64_t)DESQ_MOVIE_X1 << 32)) {
            uint16_t cy0 = (uint16_t)(current >> 16);
            uint16_t cy1 = (uint16_t)(current >> 48);
            uint32_t rows = pack_rows(cy0, cy1);
            if (map && rows == shown) {
                uint16_t y0 = (uint16_t)policy, y1 = (uint16_t)(policy >> 16);
                if (!policy) {
                    y0 = DESQ_MOVIE_Y0;
                    y1 = DESQ_MOVIE_Y1;
                }
                if (policy || ((uint16_t)shown == 0u &&
                               (uint16_t)(shown >> 16) == DESQ_OPEN_Y1))
                    *window = rect_word(y0, y1);
            } else if (cy0 == 0u && cy1 == DESQ_OPEN_Y1) {
                *window = rect_word(DESQ_MOVIE_Y0, DESQ_MOVIE_Y1);
            }
        }
        atomic_store_explicit(&port->item51.h265_view, 2u, memory_order_release);
    }
    return fx_z63_desq_stock_mode(a0, a1, a2, a3, a4, a5, a6, a7);
}

static int16_t pb_ld16(const volatile uint8_t *bytes) {
    return (int16_t)(uint16_t)((uint16_t)bytes[0] |
                               (uint16_t)((uint16_t)bytes[1] << 8));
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
    if (need <= DESQ_PB_SLOT) return;
    uint64_t limit = pb_bytes(own);
    if (limit < DESQ_PB_SLOT) limit = DESQ_PB_SLOT;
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

void *fx_z63_desq_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    void *result = fx_z63_desq_stock_pb_fit(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!result || !a4) return result;
    volatile uint8_t *fitted = (volatile uint8_t *)(uintptr_t)a4;
    if (pb_bytes(fitted) <= DESQ_PB_SLOT) return result;
    uint8_t own[0x1c] = {0};
    (void)fx_z63_desq_stock_pb_fit(a0, a1, a2, a3, (uint64_t)(uintptr_t)own,
                                   a5, a6, a7);
    pb_cap(fitted, own);
    return result;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int desq_gate_ctrl(struct FxZ63PortState *port, uint32_t op)
{
    (void)op;
    fx_z63_desq_hook_reset(port);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(desqueeze, {
    .id_code = Z63_FEATURE_DESQUEEZE,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = desq_gate_ctrl,
});
