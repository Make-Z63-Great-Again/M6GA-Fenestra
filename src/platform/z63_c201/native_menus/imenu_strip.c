/* PIE-safe i-menu strip projection for Open Gate / N-RAW / ProRes / R3D NE
 * on Nikon Z6III C2.01. Zero dependency on legacy item51 structs.
 *
 * All raw firmware hex addresses live solely in imenu_strip_addrs.h (R-ARCH-11).
 * All string tables are 2D char arrays: zero relocations in .data.rel.ro. */
#include "imenu_strip_internal.h"
#include "menu3_registry.h"
#include "port_opengate.h"

#include <stdatomic.h>
#include <stddef.h>

__attribute__((weak)) extern int fx_z63_port_master_on(void);
__attribute__((weak)) extern uint32_t fx_z63_recording_phase(void);
#pragma weak fx_z63_menu3_dispatch_imenu

typedef struct {
    uint16_t icons_high[Z63_IMENU_MAX_COUNT];
    uint16_t icons_normal[Z63_IMENU_MAX_COUNT];
    uint32_t conditions[Z63_IMENU_MAX_COUNT];
    uint32_t labels[Z63_IMENU_MAX_COUNT];
    _Atomic uint32_t count;
    _Atomic uint32_t ready;
    _Atomic uint32_t cur;
    _Atomic uint32_t next;
    _Atomic uint32_t dir;
} FxImenuStripState;

static FxZ63ImenuStripCallbacks s_im_cbs;
static FxImenuStripState s_im;
#define IM_CANCELLED_TARGET (UINT32_MAX - 1u)

#if defined(__aarch64__) && defined(FX_FREESTANDING)
typedef uint64_t (*ImStockFn)(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
#define IM_CALL(addr, a0, a1, a2, a3, a4, a5, a6, a7) \
    (((ImStockFn)(uintptr_t)(addr))(a0, a1, a2, a3, a4, a5, a6, a7))

static uint64_t im_stock_strip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_STRIP, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_labels(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_LABELS_FN, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_match(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_MATCH, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_prev(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_PREV, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_next(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_NEXT, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_apply(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_APPLY, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_bind(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_BIND, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_clear(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_CLEAR, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_set(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_SET, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t im_stock_text_store(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return IM_CALL(Z63_IM_STOCK_TEXT_STORE, a0, a1, a2, a3, a4, a5, a6, a7);
}
#undef IM_CALL

static uint16_t im_ld16(uintptr_t addr) { return *(const volatile uint16_t *)addr; }
static uint32_t im_ld32(uintptr_t addr) { return *(const volatile uint32_t *)addr; }
static uint64_t im_ld64(uintptr_t addr) { return *(const volatile uint64_t *)addr; }
static void im_st32(uintptr_t addr, uint32_t v) { *(volatile uint32_t *)addr = v; }
static void im_st64(uintptr_t addr, uint64_t v) { *(volatile uint64_t *)addr = v; }
#endif

static uint32_t im_file_type(void) {
    return s_im_cbs.menu_file_type ? s_im_cbs.menu_file_type() : 0u;
}

static const char *im_label(uint32_t index) {
    return fxi_im_label_for_file_type(im_file_type(), index);
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static int im_master_on(void) {
    if (s_im_cbs.is_master_on)
        return s_im_cbs.is_master_on() != 0;
    if (fx_z63_port_master_on)
        return fx_z63_port_master_on() != 0;
    return 0;
}

static int im_record_busy(void) {
    if (s_im_cbs.is_record_busy)
        return s_im_cbs.is_record_busy() != 0;
    if (fx_z63_recording_phase)
        return fx_z63_recording_phase() != 0u;
    return 0;
}

static int im_og_available(uint32_t file_type) {
    if (!im_master_on() || !s_im_cbs.opengate_available)
        return 0;
    return s_im_cbs.opengate_available(file_type) != 0;
}

static uint32_t im_count(void) {
    return atomic_load_explicit(&s_im.count, memory_order_acquire);
}

static int im_enabled(void) {
    return atomic_load_explicit(&s_im.ready, memory_order_acquire) != 0u &&
           im_file_type() == FX_Z63_OG_FILE_NRAW &&
           im_og_available(FX_Z63_OG_FILE_NRAW);
}
#endif

void fx_z63_imenu_set_callbacks(const FxZ63ImenuStripCallbacks *cbs) {
    if (cbs) {
        s_im_cbs = *cbs;
    } else {
        uint8_t *p = (uint8_t *)&s_im_cbs;
        for (size_t i = 0u; i < sizeof(s_im_cbs); ++i)
            p[i] = 0u;
    }
}

void fx_z63_imenu_refresh_count(void) {
    if (!atomic_load_explicit(&s_im.ready, memory_order_acquire))
        return;
    int qual50 = s_im_cbs.opengate_50p_qualified ? (s_im_cbs.opengate_50p_qualified() != 0) : 0;
    atomic_store_explicit(&s_im.count, Z63_IMENU_STOCK_COUNT + 6u + (qual50 ? 2u : 0u),
                          memory_order_release);
}

int fx_z63_imenu_init(void) {
    atomic_store_explicit(&s_im.cur, UINT32_MAX, memory_order_release);
    atomic_store_explicit(&s_im.next, UINT32_MAX, memory_order_release);
    atomic_store_explicit(&s_im.dir, 0u, memory_order_release);
    fx_z63_imenu_prepare();
    return 1;
}

void fx_z63_imenu_stop(void) {
    fx_z63_imenu_detach();
    atomic_store_explicit(&s_im.ready, 0u, memory_order_release);
    atomic_store_explicit(&s_im.count, 0u, memory_order_release);
    atomic_store_explicit(&s_im.cur, UINT32_MAX, memory_order_release);
    /* A projected dial move may already have handed its 16:9 twin to stock. */
    uint32_t target = atomic_load_explicit(&s_im.next, memory_order_acquire);
    atomic_store_explicit(&s_im.next, target >= Z63_IMENU_STOCK_COUNT && target != UINT32_MAX
                                    ? IM_CANCELLED_TARGET : UINT32_MAX, memory_order_release);
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)

static int im_strip_ours(void) {
    if (!im_enabled() || im_ld64((uintptr_t)Z63_IM_STRIP_OBJ + 0x20u) != Z63_IM_STRIP_REC)
        return 0;
    uint64_t icons = im_ld64((uintptr_t)Z63_IM_STRIP_REC + 0x18u);
    return im_ld32((uintptr_t)Z63_IM_STRIP_REC) == im_count() &&
           (icons == (uint64_t)(uintptr_t)s_im.icons_high ||
            icons == (uint64_t)(uintptr_t)s_im.icons_normal);
}

int fx_z63_imenu_prepare(void) {
    if (!im_master_on() || !im_og_available(im_file_type()))
        return 0;
    for (uint32_t i = 0u; i < Z63_IMENU_STOCK_COUNT; ++i) {
        s_im.icons_high[i] = im_ld16((uintptr_t)Z63_IM_STOCK_ICONS_HIGH + 2u * i);
        s_im.icons_normal[i] = im_ld16((uintptr_t)Z63_IM_STOCK_ICONS_NORMAL + 2u * i);
        s_im.conditions[i] = im_ld32((uintptr_t)Z63_IM_STOCK_CONDITIONS + 4u * i);
        s_im.labels[i] = im_ld32((uintptr_t)Z63_IM_STOCK_LABELS + 4u * i);
    }
    if (s_im.labels[0] != Z63_IM_LABEL_FIRST_EXPECTED ||
        s_im.labels[Z63_IMENU_STOCK_COUNT - 1u] != Z63_IM_LABEL_LAST_EXPECTED)
        return 0;
    for (uint32_t i = 0u; i < Z63_IMENU_OG_EXTRA_COUNT; ++i) {
        uint32_t to = Z63_IMENU_STOCK_COUNT + i;
        uint32_t from = fxi_im_twin_id(i);
        s_im.icons_high[to] = s_im.icons_high[from];
        s_im.icons_normal[to] = s_im.icons_normal[from];
        s_im.conditions[to] = s_im.conditions[from];
        s_im.labels[to] = s_im.labels[from];
    }
    atomic_store_explicit(&s_im.ready, 1u, memory_order_release);
    fx_z63_imenu_refresh_count();
    for (uint32_t i = 0u; i < Z63_IMENU_OG_EXTRA_COUNT; ++i) {
        (void)im_stock_text_store((uint64_t)(uintptr_t)im_label(i),
                                  fxi_im_slot_id(i), 4u, 0u, 0u, 0u, 0u, 0u);
    }
    return 1;
}

void fx_z63_imenu_detach(void) {
    const uint64_t icons = im_ld64((uintptr_t)Z63_IM_STRIP_REC + 0x18u);
    const uint64_t high = (uint64_t)(uintptr_t)s_im.icons_high;
    const uint64_t normal = (uint64_t)(uintptr_t)s_im.icons_normal;
    if (icons == high || icons == normal) {
        im_st32((uintptr_t)Z63_IM_STRIP_REC, Z63_IMENU_STOCK_COUNT);
        if (im_ld32((uintptr_t)Z63_IM_STRIP_REC + 8u) >= Z63_IMENU_STOCK_COUNT)
            im_st32((uintptr_t)Z63_IM_STRIP_REC + 8u, 0u);
        im_st64((uintptr_t)Z63_IM_STRIP_REC + 0x18u,
                (icons == high) ? Z63_IM_STOCK_ICONS_HIGH : Z63_IM_STOCK_ICONS_NORMAL);
    }
    if (im_ld64((uintptr_t)Z63_IM_LABEL_LIST) == (uint64_t)(uintptr_t)s_im.labels)
        im_st64((uintptr_t)Z63_IM_LABEL_LIST, Z63_IM_STOCK_LABELS);
}

uint64_t fx_z63_imenu_strip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (im_enabled() && a0 == Z63_IM_STRIP_OBJ &&
        im_ld64((uintptr_t)Z63_IM_STRIP_OBJ + 0x20u) == Z63_IM_STRIP_REC &&
        im_ld32((uintptr_t)Z63_IM_STRIP_REC) == Z63_IMENU_STOCK_COUNT &&
        im_ld32((uintptr_t)Z63_IM_STRIP_REC + 4u) == 1u) {
        uint64_t icons = im_ld64((uintptr_t)Z63_IM_STRIP_REC + 0x18u);
        uint64_t ours = (icons == Z63_IM_STOCK_ICONS_HIGH)
            ? (uint64_t)(uintptr_t)s_im.icons_high
            : (icons == Z63_IM_STOCK_ICONS_NORMAL)
                ? (uint64_t)(uintptr_t)s_im.icons_normal : 0u;
        uint32_t current = im_ld32((uintptr_t)Z63_IM_STRIP_REC + 8u);
        uint32_t kind = 0u, rate = 0u, slot = UINT32_MAX;
        uint32_t count = im_count();
        if (ours && current < Z63_IMENU_STOCK_COUNT) {
            if (s_im_cbs.opengate_current &&
                s_im_cbs.opengate_current(im_file_type(), &kind, &rate))
                slot = fxi_im_og_slot(kind, rate);
            if (slot < Z63_IMENU_OG_EXTRA_COUNT && fxi_im_twin_id(slot) == current)
                current = Z63_IMENU_STOCK_COUNT + slot;
            if (current >= count)
                current = 0u;
            im_st32((uintptr_t)Z63_IM_STRIP_REC + 8u, current);
            im_st64((uintptr_t)Z63_IM_STRIP_REC + 0x18u, ours);
            im_st32((uintptr_t)Z63_IM_STRIP_REC, count);
        }
    }
    return im_stock_strip(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_labels(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (im_strip_ours() && a0 == Z63_IM_STOCK_LABELS)
        a0 = (uint64_t)(uintptr_t)s_im.labels;
    return im_stock_labels(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_dial_cur(uint64_t a0, uint64_t file_type) {
    uint64_t result = im_stock_match(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    if (!im_enabled()) {
        atomic_store_explicit(&s_im.cur, UINT32_MAX, memory_order_release);
        return result;
    }
    uint32_t current = a0 ? im_ld32((uintptr_t)a0) : UINT32_MAX;
    if ((uint32_t)file_type == FX_Z63_OG_FILE_NRAW && im_strip_ours() &&
        current < Z63_IMENU_STOCK_COUNT) {
        uint32_t kind = 0u, rate = 0u;
        if (s_im_cbs.opengate_current &&
            s_im_cbs.opengate_current(im_file_type(), &kind, &rate)) {
            uint32_t slot = fxi_im_og_slot(kind, rate);
            if (slot < Z63_IMENU_OG_EXTRA_COUNT && fxi_im_twin_index(kind, rate) == current)
                current = Z63_IMENU_STOCK_COUNT + slot;
        }
        if (a0 && current != UINT32_MAX)
            im_st32((uintptr_t)a0, current);
    }
    atomic_store_explicit(&s_im.cur, current, memory_order_release);
    atomic_store_explicit(&s_im.next, UINT32_MAX, memory_order_release);
    return result;
}

static uint64_t im_step(int previous, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (!im_enabled() || !im_strip_ours() ||
        (uint32_t)a1 != Z63_IMENU_STOCK_COUNT || a2 != Z63_IM_STOCK_CONDITIONS) {
        atomic_store_explicit(&s_im.next, UINT32_MAX, memory_order_release);
        return previous ? im_stock_prev(a0, a1, a2, a3, a4, a5, a6, a7)
                        : im_stock_next(a0, a1, a2, a3, a4, a5, a6, a7);
    }
    uint32_t count = im_count();
    uint32_t cur = (uint32_t)a3;
    uint32_t found;
    if (cur >= Z63_IMENU_STOCK_COUNT && cur < count) {
        found = (uint32_t)(previous
            ? im_stock_prev(a0, count, (uint64_t)(uintptr_t)s_im.conditions,
                            cur, a4, a5, a6, a7)
            : im_stock_next(a0, count, (uint64_t)(uintptr_t)s_im.conditions,
                            cur, a4, a5, a6, a7));
    } else if (previous && cur == 0u && (a4 & 1u)) {
        found = count - 1u;
    } else if (!previous && cur + 1u == Z63_IMENU_STOCK_COUNT && (a4 & 1u)) {
        found = Z63_IMENU_STOCK_COUNT;
    } else {
        found = (uint32_t)(previous ? im_stock_prev(a0, a1, a2, a3, a4, a5, a6, a7)
                                    : im_stock_next(a0, a1, a2, a3, a4, a5, a6, a7));
    }
    if (found == cur) {
        atomic_store_explicit(&s_im.next, UINT32_MAX, memory_order_release);
        return cur;
    }
    if (found >= Z63_IMENU_STOCK_COUNT && found < count) {
        uint32_t kind = 0u, rate = 0u;
        uint32_t slot = found - Z63_IMENU_STOCK_COUNT;
        if (!fxi_im_og_from_slot(slot, &kind, &rate))
            return cur;
        atomic_store_explicit(&s_im.next, found, memory_order_release);
        atomic_store_explicit(&s_im.dir, previous ? 1u : 0u, memory_order_release);
        return fxi_im_twin_index(kind, rate);
    }
    atomic_store_explicit(&s_im.next, found, memory_order_release);
    atomic_store_explicit(&s_im.dir, previous ? 1u : 0u, memory_order_release);
    return found;
}

uint64_t fx_z63_imenu_prev(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return im_step(1, a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_next(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return im_step(0, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* C2.01 dial apply receives the size, rate and quality property keys in this order. */
static int im_twin_matches(uintptr_t keys, uintptr_t values, uint64_t n, uint32_t kind, uint32_t rate) {
    return keys && values && n == 3u &&
           im_ld32(keys) == 0x05000f4eu && im_ld32(keys + 4u) == 0x05000f50u &&
           im_ld32(keys + 8u) == 0x05000f55u &&
           im_ld32(values) == kind && im_ld32(values + 4u) == rate;
}

uint64_t fx_z63_imenu_apply(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint32_t target = atomic_load_explicit(&s_im.next, memory_order_acquire);
    if (target >= Z63_IMENU_STOCK_COUNT && target != UINT32_MAX) {
        uint32_t kind = 0u, rate = 0u;
        if (target >= im_count() || !im_strip_ours() || im_record_busy() ||
            !fxi_im_og_from_slot(target - Z63_IMENU_STOCK_COUNT, &kind, &rate) ||
            !im_twin_matches(a0, a1, a2, kind, rate) ||
            !s_im_cbs.opengate_select || !s_im_cbs.opengate_select(FX_Z63_OG_FILE_NRAW, kind, rate)) {
            atomic_store_explicit(&s_im.next, UINT32_MAX, memory_order_release);
            return 0u;
        }
        if (fx_z63_menu3_dispatch_imenu)
            (void)fx_z63_menu3_dispatch_imenu(FX_Z63_M3_IMENU_VIDEO, target);
    } else if (target < Z63_IMENU_STOCK_COUNT && im_strip_ours() &&
               !im_record_busy() && s_im_cbs.opengate_clear) {
        s_im_cbs.opengate_clear();
    }
    return im_stock_apply(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_match(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = im_stock_match(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t cur = atomic_load_explicit(&s_im.cur, memory_order_acquire);
    uint32_t target = atomic_load_explicit(&s_im.next, memory_order_acquire);
    uint32_t count = im_count();
    if (im_enabled() && im_strip_ours() && a0 &&
        cur < count && target < count && cur != target) {
        int previous = atomic_load_explicit(&s_im.dir, memory_order_acquire) != 0u;
        uint32_t distance = previous ? ((cur + count - target) % count)
                                     : ((target + count - cur) % count);
        im_st32((uintptr_t)a0, previous ? (cur - distance) : (cur + distance));
        atomic_store_explicit(&s_im.cur, UINT32_MAX, memory_order_release);
        atomic_store_explicit(&s_im.next, UINT32_MAX, memory_order_release);
    }
    return result;
}

static int im_title_widget(uintptr_t widget) {
    uint32_t id = widget ? im_ld32(widget) : 0u;
    return id == 0x900u || id == 0x901u;
}

static uint64_t im_bind(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    /* Release mode reuses both title widgets. Allow OG cleanup only on the
     * projected movie list or its stock replacement after detach. */
    const uint64_t labels = im_ld64((uintptr_t)Z63_IM_LABEL_LIST);
    if (labels != Z63_IM_STOCK_LABELS && labels != (uint64_t)(uintptr_t)s_im.labels)
        return im_stock_bind(a0, a1, a2, a3, a4, a5, a6, a7);

    uintptr_t widget = (uintptr_t)a0;
    uint32_t label = (uint32_t)a1;
    int title = im_title_widget(widget);
    if (title && im_ld32(widget + 0x0cu) == 3u) {
        uint32_t slot = im_ld32(widget + 8u);
        for (uint32_t i = 0u; i < Z63_IMENU_OG_EXTRA_COUNT; ++i) {
            if (slot == fxi_im_slot_id(i)) {
                (void)im_stock_clear(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
                (void)im_stock_set(a0, 2u, label, 0u, 0u, 0u, 0u, 0u);
                break;
            }
        }
    }
    uint64_t result = im_stock_bind(a0, a1, a2, a3, a4, a5, a6, a7);
    if (title && im_enabled() && im_strip_ours() &&
        im_ld64((uintptr_t)Z63_IM_LABEL_LIST) == (uint64_t)(uintptr_t)s_im.labels) {
        uint32_t cursor = im_ld32((uintptr_t)Z63_IM_STRIP_REC + 8u);
        uint32_t count = im_count();
        if (cursor >= Z63_IMENU_STOCK_COUNT && cursor < count &&
            label == s_im.labels[cursor]) {
            uint32_t slot = cursor - Z63_IMENU_STOCK_COUNT;
            (void)im_stock_text_store((uint64_t)(uintptr_t)im_label(slot),
                                      fxi_im_slot_id(slot), 4u, 0u, 0u, 0u, 0u, 0u);
            (void)im_stock_clear(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
            if ((im_stock_set(a0, 3u, fxi_im_slot_id(slot), 0u, 0u, 0u, 0u, 0u) & 1u) == 0u) {
                (void)im_stock_clear(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
                (void)im_stock_set(a0, 2u, label, 0u, 0u, 0u, 0u, 0u);
            }
        }
    }
    return result;
}

uint64_t fx_z63_imenu_bind0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return im_bind(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_bind1(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return im_bind(a0, a1, a2, a3, a4, a5, a6, a7);
}

#else

int fx_z63_imenu_prepare(void) {
    (void)im_label(0u);
    (void)fxi_im_slot_id(0u);
    (void)fxi_im_twin_id(0u);
    return 0;
}
void fx_z63_imenu_detach(void) {}
uint64_t fx_z63_imenu_strip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_labels(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_dial_cur(uint64_t a0, uint64_t file_type) {
    (void)a0; (void)file_type;
    return 0u;
}
uint64_t fx_z63_imenu_prev(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_next(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_apply(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_match(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_bind0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_imenu_bind1(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}

#endif
