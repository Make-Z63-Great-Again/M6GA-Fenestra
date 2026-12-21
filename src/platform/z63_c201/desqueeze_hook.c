#include "desqueeze_hook.h"
#include "port.h"
#include "item51.h"
#include "fenestra_gate.h"
#include "fenestra_platform.h"
#include "sdk_services/z63_menu.h"
#include "fenestra_memory.h"
#include <stddef.h>

/* Desqueeze policy, ratio table, labels and fitted geometry live in the
 * desqueeze WLM. This Port file only applies the published shown rows to
 * the mandatory stock window/AF/touch/lit hooks and protects their scope. */
#define DESQ_FEATURE_ID 23u
#define DESQ_MOVIE_X1 1024u
#define DESQ_MOVIE_Y0 54u
#define DESQ_MOVIE_Y1 630u
#define DESQ_BASE_HEIGHT (DESQ_MOVIE_X1 * 9u / 16u)
#define DESQ_LIT_MAX_POINTS 0x12bu
#define DESQ_MASK_CHANGE_BITS 5u

typedef struct {
    uint32_t generation;
    uint16_t y0, y1;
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

static uint32_t menu_generation(FxZ63PortState *port) {
    uint32_t event, value, generation;
    return fx_z63_menu_ext_snapshot(port, DESQ_FEATURE_ID, &event, &value, &generation)
        ? generation : 0u;
}

/* Return the row selection most recently dispatched by the WLM. The gate
 * and generation barrier make disable/rollback fail closed even if a stale
 * DISPATCH value remains in the menu slot. */
static int selected_rows(FxZ63PortState *port, DesqSelection *selection) {
    if (!port || !selection || !fx_z63_item51_master(&port->item51) ||
        !fx_z63_fenestra_feature_allowed(port, "desqueeze"))
        return 0;
    uint32_t event, value, generation;
    if (!fx_z63_menu_ext_snapshot(port, DESQ_FEATURE_ID, &event, &value, &generation) ||
        event != FX_INPUT_CHANGE ||
        generation <= atomic_load_explicit(&port->desq_hook.barrier_generation,
                                           memory_order_acquire))
        return 0;
    uint16_t y0 = (uint16_t)value;
    uint16_t y1 = (uint16_t)(value >> 16);
    if (y0 < DESQ_MOVIE_Y0 || y1 > DESQ_MOVIE_Y1 || y1 <= y0 ||
        ((uint32_t)(y1 - y0) & 1u) ||
        (uint32_t)(y1 - y0) >= DESQ_MOVIE_Y1 - DESQ_MOVIE_Y0)
        return 0;
    selection->generation = generation;
    selection->y0 = y0;
    selection->y1 = y1;
    return 1;
}

static void clear_window(FxZ63PortState *port) {
    if (!port) return;
    atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->desq_hook.window_generation, 0u, memory_order_release);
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
    uint32_t native = (uint32_t)(map >> 32);
    uint32_t shown = (uint32_t)map;
    uint16_t ny0 = (uint16_t)native, ny1 = (uint16_t)(native >> 16);
    uint16_t sy0 = (uint16_t)shown, sy1 = (uint16_t)(shown >> 16);
    if (ny1 <= ny0 || sy1 <= sy0 || sy0 != selection.y0 || sy1 != selection.y1 ||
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
    if (window_class != 1u || rect->x0 != 0u || rect->x1 != DESQ_MOVIE_X1 ||
        rect->y0 != DESQ_MOVIE_Y0 || rect->y1 != DESQ_MOVIE_Y1) {
        clear_window(port);
        return result;
    }
    uint32_t native = pack_rows(rect->y0, rect->y1);
    DesqSelection selection;
    if (selected_rows(port, &selection)) {
        rect->y0 = selection.y0;
        rect->y1 = selection.y1;
        uint64_t map = ((uint64_t)native << 32) | pack_rows(selection.y0, selection.y1);
        atomic_store_explicit(&port->item51.window_rows, map, memory_order_release);
        atomic_store_explicit(&port->desq_hook.window_generation, selection.generation,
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
    uint32_t generation = menu_generation(port);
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
        return DESQ_MASK_CHANGE_BITS;
    }
    uint32_t seen = atomic_load_explicit(&port->desq_hook.mask_generation,
                                         memory_order_acquire);
    if (seen == boundary) return 0u;
    atomic_store_explicit(&port->desq_hook.mask_generation, boundary, memory_order_release);
    return DESQ_MASK_CHANGE_BITS;
}

void fx_z63_desq_hook_reset(FxZ63PortState *port) {
    if (!port) return;
    uint32_t generation = menu_generation(port);
    atomic_store_explicit(&port->desq_hook.barrier_generation, generation,
                          memory_order_release);
    atomic_store_explicit(&port->desq_hook.window_generation, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.desqueeze, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.last_mask_ratio, 0u, memory_order_release);
}
