#include "imenu.h"
#include "item51.h"
#include "port.h"

extern uint32_t fx_z63_menu_file_type(void);

extern uint64_t fx_z63_im_stock_strip(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_labels(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_match(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_prev(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_next(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_apply(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_bind(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_clear(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_set(uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_im_stock_text_store(uint64_t, uint64_t, uint64_t, uint64_t,
                                           uint64_t, uint64_t, uint64_t, uint64_t);

#if defined(__aarch64__)
#define IM_STOCK_ICONS_HIGH ((uintptr_t)UINT64_C(0xA028C00AC))
#define IM_STOCK_ICONS_NORMAL ((uintptr_t)UINT64_C(0xA028C00CE))
#define IM_STOCK_LABELS ((uintptr_t)UINT64_C(0xA028C00F0))
#define IM_STOCK_CONDITIONS ((uintptr_t)UINT64_C(0x43AC81B8))
#define IM_STRIP_OBJ ((uintptr_t)UINT64_C(0xA034826F8))
#define IM_STRIP_REC ((uintptr_t)UINT64_C(0xA03482D18))
#define IM_LABEL_LIST ((uintptr_t)UINT64_C(0xA03483CB8))

static uint16_t im_ld16(uintptr_t address) {
    return *(const volatile uint16_t *)address;
}

static uint32_t im_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)address;
}

static uint64_t im_ld64(uintptr_t address) {
    return *(const volatile uint64_t *)address;
}

static void im_st32(uintptr_t address, uint32_t value) {
    *(volatile uint32_t *)address = value;
}

static void im_st64(uintptr_t address, uint64_t value) {
    *(volatile uint64_t *)address = value;
}

static int im_enabled(const FxZ63PortState *port) {
    return port && port->item51.imenu_ready &&
           fx_z63_menu_file_type() == FX_Z63_OPENGATE_FILE_NRAW &&
           fx_z63_item51_opengate_available(port, FX_Z63_OPENGATE_FILE_NRAW);
}

static int im_strip_ours(const FxZ63PortState *port) {
    if (!im_enabled(port) || im_ld64(IM_STRIP_OBJ + 0x20u) != IM_STRIP_REC)
        return 0;
    uint64_t icons = im_ld64(IM_STRIP_REC + 0x18u);
    return im_ld32(IM_STRIP_REC) == port->item51.imenu_count &&
           (icons == (uint64_t)(uintptr_t)port->item51.imenu_icons_high ||
            icons == (uint64_t)(uintptr_t)port->item51.imenu_icons_normal);
}

static uint32_t im_twin(uint32_t kind, uint32_t rate) {
    return (kind == FX_Z63_NRAW_OPENGATE_6K ? 0u : 5u) +
           (rate - FX_Z63_NRAW_RATE_59_94);
}

static uint32_t im_count(const FxZ63PortState *port) {
    return port->item51.imenu_count;
}

static const char im_labels[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
    "[FX 3:2] 6048x4032 30p", "[FX 3:2] 6048x4032 25p",
    "[FX 3:2] 6048x4032 24p", "[FX 3:2] 4032x2688 30p",
    "[FX 3:2] 4032x2688 25p", "[FX 3:2] 4032x2688 24p",
    "[FX 3:2] 6048x4032 50p", "[FX 3:2] 4032x2688 50p",
};
/* ProRes rows name the scaled frame each encoder writes for the same
 * full-height readout: 422 scales 6K by 5376/6060 and 4K by 3840/4040, RAW
 * keeps the N-RAW sizes. */
static const char im_labels_prores422[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
    "[FX 3:2] 5376x3584 30p", "[FX 3:2] 5376x3584 25p",
    "[FX 3:2] 5376x3584 24p", "[FX 3:2] 3840x2560 30p",
    "[FX 3:2] 3840x2560 25p", "[FX 3:2] 3840x2560 24p",
    "[FX 3:2] 5376x3584 50p", "[FX 3:2] 3840x2560 50p",
};
static const char im_labels_prores_raw[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
    "[FX 3:2] 6060x4040 30p", "[FX 3:2] 6060x4040 25p",
    "[FX 3:2] 6060x4040 24p", "[FX 3:2] 4040x2692 30p",
    "[FX 3:2] 4040x2692 25p", "[FX 3:2] 4040x2692 24p",
    "[FX 3:2] 6060x4040 50p", "[FX 3:2] 4040x2692 50p",
};
static const uint32_t im_slots[FX_Z63_ITEM51_OG_TEXT_COUNT] = {
    286u, 287u, 288u, 289u, 290u, 291u, 246u, 247u,
};

static const char *im_label(uint32_t index) {
    uint32_t file_type = fx_z63_menu_file_type();
    if (index >= FX_Z63_ITEM51_OG_TEXT_COUNT) index = 0u;
    if (file_type == FX_Z63_OPENGATE_FILE_PRORES_422) return im_labels_prores422[index];
    if (file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW) return im_labels_prores_raw[index];
    return im_labels[index];
}

void fx_z63_imenu_prepare(FxZ63PortState *port) {
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !fx_z63_item51_opengate_available(port, fx_z63_menu_file_type())) return;
    uint16_t high[FX_Z63_IMENU_STOCK], normal[FX_Z63_IMENU_STOCK];
    uint32_t conditions[FX_Z63_IMENU_STOCK], labels[FX_Z63_IMENU_STOCK];
    for (uint32_t i = 0u; i < FX_Z63_IMENU_STOCK; ++i) {
        high[i] = im_ld16(IM_STOCK_ICONS_HIGH + 2u * i);
        normal[i] = im_ld16(IM_STOCK_ICONS_NORMAL + 2u * i);
        conditions[i] = im_ld32(IM_STOCK_CONDITIONS + 4u * i);
        labels[i] = im_ld32(IM_STOCK_LABELS + 4u * i);
    }
    if (labels[0] != 2238u || labels[FX_Z63_IMENU_STOCK - 1u] != 2254u) return;
    if (!fx_z63_imenu_build(&port->item51, high, normal, conditions, labels)) return;
    for (uint32_t i = 0u; i < FX_Z63_ITEM51_OG_TEXT_COUNT; ++i)
        (void)fx_z63_im_stock_text_store((uintptr_t)im_label(i), im_slots[i], 4u,
                                         0u, 0u, 0u, 0u, 0u);
}

uint64_t fx_z63_imenu_strip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    if (im_enabled(port) && a0 == IM_STRIP_OBJ &&
        im_ld64(IM_STRIP_OBJ + 0x20u) == IM_STRIP_REC &&
        im_ld32(IM_STRIP_REC) == FX_Z63_IMENU_STOCK &&
        im_ld32(IM_STRIP_REC + 4u) == 1u) {
        uint64_t icons = im_ld64(IM_STRIP_REC + 0x18u);
        uint64_t ours = icons == IM_STOCK_ICONS_HIGH
            ? (uint64_t)(uintptr_t)port->item51.imenu_icons_high
            : icons == IM_STOCK_ICONS_NORMAL
                ? (uint64_t)(uintptr_t)port->item51.imenu_icons_normal : 0u;
        uint32_t current = im_ld32(IM_STRIP_REC + 8u);
        uint32_t kind = 0u, rate = 0u, slot = UINT32_MAX;
        if (ours && current < FX_Z63_IMENU_STOCK) {
            if (fx_z63_item51_opengate(port, fx_z63_menu_file_type(), &kind, &rate))
                slot = fx_z63_item51_opengate_imenu_slot(kind, rate);
            if (slot < 8u) current = FX_Z63_IMENU_STOCK + slot;
            if (current >= im_count(port)) current = 0u;
            im_st32(IM_STRIP_REC + 8u, current);
            im_st64(IM_STRIP_REC + 0x18u, ours);
            im_st32(IM_STRIP_REC, im_count(port));
        }
    }
    return fx_z63_im_stock_strip(a0, a1, a2, a3, a4, a5, a6, a7);
}

#ifdef FX_HOT_RESUME
/* Power-off: an open strip must not keep arrays that live in the Port state. */
void fx_z63_imenu_detach(FxZ63PortState *port) {
    if (!port) return;
    const uint64_t icons = im_ld64(IM_STRIP_REC + 0x18u);
    const uint64_t high = (uint64_t)(uintptr_t)port->item51.imenu_icons_high;
    const uint64_t normal = (uint64_t)(uintptr_t)port->item51.imenu_icons_normal;
    if (icons == high || icons == normal) {
        im_st32(IM_STRIP_REC, FX_Z63_IMENU_STOCK);
        if (im_ld32(IM_STRIP_REC + 8u) >= FX_Z63_IMENU_STOCK) im_st32(IM_STRIP_REC + 8u, 0u);
        im_st64(IM_STRIP_REC + 0x18u, icons == high ? IM_STOCK_ICONS_HIGH : IM_STOCK_ICONS_NORMAL);
    }
    if (im_ld64(IM_LABEL_LIST) == (uint64_t)(uintptr_t)port->item51.imenu_labels)
        im_st64(IM_LABEL_LIST, IM_STOCK_LABELS);
}
#endif

uint64_t fx_z63_imenu_labels(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    if (im_strip_ours(port) && a0 == IM_STOCK_LABELS)
        a0 = (uint64_t)(uintptr_t)port->item51.imenu_labels;
    return fx_z63_im_stock_labels(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_dial_cur(uint64_t a0, uint64_t file_type) {
    uint64_t result = fx_z63_im_stock_match(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    FxZ63PortState *port = fx_z63_port_state();
    if (!im_enabled(port)) {
        if (port) atomic_store_explicit(&port->item51.imenu_cur, UINT32_MAX,
                                        memory_order_release);
        return result;
    }
    uint32_t current = a0 ? im_ld32((uintptr_t)a0) : UINT32_MAX;
    if ((uint32_t)file_type == 6u && im_strip_ours(port) &&
        current < FX_Z63_IMENU_STOCK) {
        uint32_t kind = 0u, rate = 0u;
        if (fx_z63_item51_opengate(port, fx_z63_menu_file_type(), &kind, &rate)) {
            uint32_t slot = fx_z63_item51_opengate_imenu_slot(kind, rate);
            if (slot < 8u && im_twin(kind, rate) == current)
                current = FX_Z63_IMENU_STOCK + slot;
        }
        if (a0 && current != UINT32_MAX) im_st32((uintptr_t)a0, current);
    }
    atomic_store_explicit(&port->item51.imenu_cur, current, memory_order_release);
    atomic_store_explicit(&port->item51.imenu_next, UINT32_MAX, memory_order_release);
    return result;
}

static uint64_t im_step(int previous, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!im_enabled(port) || !im_strip_ours(port) ||
        (uint32_t)a1 != FX_Z63_IMENU_STOCK || a2 != IM_STOCK_CONDITIONS)
        return previous ? fx_z63_im_stock_prev(a0, a1, a2, a3, a4, a5, a6, a7)
                        : fx_z63_im_stock_next(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t count = im_count(port), cur = (uint32_t)a3, found;
    if (cur >= FX_Z63_IMENU_STOCK && cur < count) {
        found = (uint32_t)(previous
            ? fx_z63_im_stock_prev(a0, count, (uint64_t)(uintptr_t)port->item51.imenu_conditions,
                                   cur, a4, a5, a6, a7)
            : fx_z63_im_stock_next(a0, count, (uint64_t)(uintptr_t)port->item51.imenu_conditions,
                                   cur, a4, a5, a6, a7));
    } else if (previous && cur == 0u && (a4 & 1u)) {
        found = count - 1u;
    } else if (!previous && cur + 1u == FX_Z63_IMENU_STOCK && (a4 & 1u)) {
        found = FX_Z63_IMENU_STOCK;
    } else {
        found = (uint32_t)(previous ? fx_z63_im_stock_prev(a0, a1, a2, a3, a4, a5, a6, a7)
                                    : fx_z63_im_stock_next(a0, a1, a2, a3, a4, a5, a6, a7));
    }
    if (found == cur) {
        atomic_store_explicit(&port->item51.imenu_next, UINT32_MAX, memory_order_release);
        return cur;
    }
    if (found >= FX_Z63_IMENU_STOCK && found < count) {
        uint32_t kind = 0u, rate = 0u, slot = found - FX_Z63_IMENU_STOCK;
        if (!fx_z63_item51_opengate_from_imenu(slot, &kind, &rate))
            return cur;
        atomic_store_explicit(&port->item51.imenu_next, found, memory_order_release);
        atomic_store_explicit(&port->item51.imenu_dir, previous ? 1u : 0u,
                              memory_order_release);
        return im_twin(kind, rate);
    }
    atomic_store_explicit(&port->item51.imenu_next, found, memory_order_release);
    atomic_store_explicit(&port->item51.imenu_dir, previous ? 1u : 0u, memory_order_release);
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

uint64_t fx_z63_imenu_apply(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t target = port
        ? atomic_load_explicit(&port->item51.imenu_next, memory_order_acquire) : UINT32_MAX;
    if (port && im_enabled(port) && im_strip_ours(port) && target != UINT32_MAX &&
        !fx_z63_item51_record_busy()) {
        if (target >= FX_Z63_IMENU_STOCK && target < im_count(port)) {
            uint32_t kind = 0u, rate = 0u;
            if (fx_z63_item51_opengate_from_imenu(target - FX_Z63_IMENU_STOCK, &kind, &rate))
                (void)fx_z63_item51_select_opengate_for_file(port, FX_Z63_OPENGATE_FILE_NRAW,
                                                             kind, rate);
        } else {
            fx_z63_item51_clear_opengate(port);
        }
    }
    return fx_z63_im_stock_apply(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_imenu_match(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_im_stock_match(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return result;
    uint32_t cur = atomic_load_explicit(&port->item51.imenu_cur, memory_order_acquire);
    uint32_t target = atomic_load_explicit(&port->item51.imenu_next, memory_order_acquire);
    if (im_enabled(port) && im_strip_ours(port) && a0 &&
        cur < im_count(port) && target < im_count(port) && cur != target) {
        int previous = atomic_load_explicit(&port->item51.imenu_dir, memory_order_acquire) != 0u;
        uint32_t count = im_count(port);
        uint32_t distance = previous ? (cur + count - target) % count
                                     : (target + count - cur) % count;
        im_st32((uintptr_t)a0, previous ? cur - distance : cur + distance);
        atomic_store_explicit(&port->item51.imenu_cur, UINT32_MAX, memory_order_release);
        atomic_store_explicit(&port->item51.imenu_next, UINT32_MAX, memory_order_release);
    }
    return result;
}

static int im_title_widget(uintptr_t widget) {
    uint32_t id = widget ? im_ld32(widget) : 0u;
    return id == 0x900u || id == 0x901u;
}

static uint64_t im_bind(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t widget = (uintptr_t)a0;
    uint32_t label = (uint32_t)a1;
    int title = im_title_widget(widget);
    if (title && im_ld32(widget + 0xcu) == 3u) {
        uint32_t slot = im_ld32(widget + 8u);
        for (uint32_t i = 0u; i < 8u; ++i) {
            if (slot == im_slots[i]) {
                (void)fx_z63_im_stock_clear(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
                (void)fx_z63_im_stock_set(a0, 2u, label, 0u, 0u, 0u, 0u, 0u);
                break;
            }
        }
    }
    uint64_t result = fx_z63_im_stock_bind(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (title && im_enabled(port) && im_strip_ours(port) &&
        im_ld64(IM_LABEL_LIST) == (uint64_t)(uintptr_t)port->item51.imenu_labels) {
        uint32_t cursor = im_ld32(IM_STRIP_REC + 8u);
        if (cursor >= FX_Z63_IMENU_STOCK && cursor < im_count(port) &&
            label == port->item51.imenu_labels[cursor]) {
            uint32_t slot = cursor - FX_Z63_IMENU_STOCK;
            (void)fx_z63_im_stock_text_store((uintptr_t)im_label(slot), im_slots[slot], 4u,
                                             0u, 0u, 0u, 0u, 0u);
            (void)fx_z63_im_stock_clear(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
            if ((fx_z63_im_stock_set(a0, 3u, im_slots[slot],
                                     0u, 0u, 0u, 0u, 0u) & 1u) == 0u) {
                (void)fx_z63_im_stock_clear(a0, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
                (void)fx_z63_im_stock_set(a0, 2u, label, 0u, 0u, 0u, 0u, 0u);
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

void fx_z63_imenu_prepare(FxZ63PortState *port) { (void)port; }
uint64_t fx_z63_imenu_strip(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_labels(uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_dial_cur(uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_prev(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_next(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_apply(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_match(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_bind0(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t) { return 0u; }
uint64_t fx_z63_imenu_bind1(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t) { return 0u; }

#endif
