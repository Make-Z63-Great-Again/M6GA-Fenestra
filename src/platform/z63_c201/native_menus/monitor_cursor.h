#ifndef FENESTRA_Z63_MONITOR_CURSOR_H
#define FENESTRA_Z63_MONITOR_CURSOR_H

#include "../z63_features.h"
#include "monitor_native_pages_addrs.h"
#include "fenestra_memory.h"

/* Setup navigation skips the Custom Settings header on wraparound. Keep the
 * projected select/back actions, but use the monitor's stock cursor events. */
static inline uintptr_t projected_events(FxZ63FeatureState *fs, uint32_t identity,
                                         const FxNativeDescriptor *d, uint32_t link) {
    const FxNativeEvent *src = fs->projection.handlers[link];
    if (identity != Z63_MNP_MONITOR_IDENTITY || !d->events || d->count < Z63_MNP_MONITOR_STOCK_ROWS ||
        ((const uintptr_t *)d->events)[Z63_MNP_VIEW_ASSIST_ROW] != Z63_MNP_MONITOR_ROW88_EVENTS)
        return (uintptr_t)src;
    static FxNativeEvent monitor[3][FX_NATIVE_EVENTS];
    FxNativeEvent *out = monitor[link];
    if (!out[0].event) {
        const FxNativeEvent *stock = (const FxNativeEvent *)(uintptr_t)Z63_MNP_MONITOR_ROW88_EVENTS;
        memcpy(out, src, sizeof(monitor[link]));
        for (uint32_t i = 0; i < FX_NATIVE_EVENTS && out[i].event != Z63_MNP_EV_TERMINAL; ++i) {
            uint32_t e = (uint32_t)out[i].event;
            if ((e == 0x2b0u || e == 0x2b1u || e == 0x2cau || e == 0x2cbu) && stock[i].event == e)
                out[i] = stock[i];
        }
    }
    return (uintptr_t)out;
}

static inline uint32_t monitor_cursor_id(const Z63ProjectedPage *p, uint32_t identity, uint32_t base_n) {
    if (identity != Z63_MNP_MONITOR_IDENTITY || p->page.identity != identity || !p->descriptor.rows) return 0u;
    uint32_t cursor = fx_native_page_row_index(&p->page);
    return cursor >= base_n && cursor < p->descriptor.count
        ? ((const FxNativeRow *)p->descriptor.rows)[cursor].word[6] : 0u;
}

/* A neighboring plugin can hide its row between visits. Keep the selected row by ID. */
static inline void restore_monitor_cursor(FxNativePage *page, uint32_t old_row, const FxNativeRow *rows,
                                          uint32_t base_n, uint32_t total) {
    if (!old_row || !base_n) return;
    uint32_t i = base_n;
    while (i < total && rows[i].word[6] != old_row) ++i;
    if (i == total) i = base_n - 1u;
    if ((uint16_t)page->tail > i) page->tail &= ~UINT64_C(0xffff);
    page->selected = (uint16_t)(i - (uint16_t)page->tail);
}

#endif
