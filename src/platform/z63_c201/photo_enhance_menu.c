#include "photo_enhance_menu.h"
#include "fenestra_memory.h"

static const uint64_t select_events[4] = {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu};

static int rewrite_page(FxNativeEvent *events, uintptr_t action, uint64_t next) {
    if (!events || !action || !next)
        return 0;
    uint32_t seen = 0u;
    for (uint32_t i = 0u; i < FX_Z63_PHOTO_ENHANCE_HANDLER_EVENTS; ++i) {
        for (uint32_t k = 0u; k < 4u; ++k) {
            if (events[i].event != select_events[k]) continue;
            events[i].callback = action;
            events[i].condition = 0u;
            events[i].next = next;
            if (events[i].event == 0x2b3u) seen |= 1u;
            if (events[i].event == 0x2b8u) seen |= 2u;
        }
    }
    return (seen & 3u) == 3u;
}

static void place_row(FxNativeRow *row, const FxNativeRow *donor,
                      uint32_t text, uint32_t id) {
    *row = *donor;
    row->word[0] = text;
    row->word[2] = 0xffffu;
    row->word[4] = (donor->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
    row->word[5] = 0xffffu;
    row->word[6] = id;
}

FxResult fx_z63_photo_enhance_layout(
    FxZ63PhotoEnhanceMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_handlers,
    uint32_t flicker_text, uint32_t flicker_row,
    uint32_t dark_text, uint32_t dark_row, uintptr_t flicker_action,
    uintptr_t dark_action, uint64_t next_page) {
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_handlers || !flicker_text || !flicker_row || !dark_text || !dark_row ||
        !flicker_action || !dark_action || !next_page ||
        stock_page->identity != UINT32_C(0x001b0002) ||
        stock_desc->flags != UINT32_C(0x80001003) ||
        stock_desc->count != FX_Z63_PHOTO_ENHANCE_STOCK_ROWS ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_rows[0].word[6] != 0x2d8bu || !stock_events[0])
        return FX_INTEGRITY;
#if defined(__aarch64__)
    if (stock_desc->header != UINT64_C(0x43ea8bb8) ||
        stock_desc->rows != UINT64_C(0x43ea8cc8) ||
        stock_desc->events != UINT64_C(0x43ea9508) ||
        stock_page->callbacks != UINT64_C(0xa028f3060))
        return FX_INTEGRITY;
#endif
    if (stock_handlers[0].event != 0x2abu ||
        stock_handlers[FX_Z63_PHOTO_ENHANCE_HANDLER_EVENTS - 1u].event != 0x141u)
        return FX_INTEGRITY;
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    memcpy(out->rows, stock_rows, FX_Z63_PHOTO_ENHANCE_STOCK_ROWS * sizeof(*out->rows));
    memcpy(out->events, stock_events, FX_Z63_PHOTO_ENHANCE_STOCK_ROWS * sizeof(*out->events));
    memmove(&out->rows[2], &out->rows[0],
            FX_Z63_PHOTO_ENHANCE_STOCK_ROWS * sizeof(*out->rows));
    memmove(&out->events[2], &out->events[0],
            FX_Z63_PHOTO_ENHANCE_STOCK_ROWS * sizeof(*out->events));
    place_row(&out->rows[0], &stock_rows[0], flicker_text, flicker_row);
    place_row(&out->rows[1], &stock_rows[0], dark_text, dark_row);
    for (uint32_t i = 0u; i < 2u; ++i) {
        memcpy(out->handlers[i], stock_handlers, sizeof(out->handlers[i]));
        if (!rewrite_page(out->handlers[i],
                          i == 0u ? flicker_action : dark_action, next_page))
            return FX_INTEGRITY;
        out->events[i] = (uintptr_t)out->handlers[i];
    }
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    out->descriptor.count = FX_Z63_PHOTO_ENHANCE_ROWS;
    out->page.descriptor = (uintptr_t)&out->descriptor;
    return FX_OK;
}
