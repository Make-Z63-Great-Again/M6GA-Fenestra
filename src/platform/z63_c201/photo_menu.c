#include "photo_menu.h"
#include "fenestra_memory.h"
#include "photo_tools.h"
#include "port.h"

extern uint32_t fx_z63_photo_ui_stock_enter(FxNativePage *);

uint64_t fx_z63_photo_area_item(uint32_t setting) {
    switch (setting) {
    case FX_Z63_PHOTO_AREA_DX: return 0x2a28u;
    case FX_Z63_PHOTO_AREA_169: return 0x2ccfu;
    case FX_Z63_PHOTO_AREA_11: return 0x2c5au;
    case FX_Z63_PHOTO_AREA_FX:
    default: return 0x2c5bu;
    }
}

uint32_t fx_z63_photo_sdr_open(void *context) {
    (void)context;
    FxZ63PortState *port = fx_z63_port_state();
    return fx_z63_photo_tools_menu_allowed(port) ? 1u : 0u;
}

static uint32_t photo_sdr_choice(int heif) {
    FxZ63PortState *port = fx_z63_port_state();
    return fx_z63_photo_tools_select_sdr(port, heif) == FX_OK ? 1u : 0u;
}

uint32_t fx_z63_photo_select_jpeg(void *context) {
    (void)context;
    return photo_sdr_choice(0);
}

uint32_t fx_z63_photo_select_heif(void *context) {
    (void)context;
    return photo_sdr_choice(1);
}

uint32_t fx_z63_photo_area_enter(void *handle) {
    FxNativePage *page = (FxNativePage *)handle;
    if (!page) return 0u;
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t area = FX_Z63_PHOTO_AREA_FX;
    if (port && fx_z63_photo_tools_menu_allowed(port))
        (void)fx_z63_photo_tools_sync_area(port, &area);
    return fx_z63_photo_ui_stock_enter(page);
}

FxResult fx_z63_photo_image_area_layout(
    FxZ63PhotoImageAreaMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_alert_handlers,
    const uintptr_t *stock_callbacks, uint32_t raw_text, uint32_t raw_row) {
    (void)stock_callbacks;
    (void)raw_text;
    (void)raw_row;
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_alert_handlers)
        return FX_ARGUMENT;
    if (stock_page->identity != UINT32_C(0x002b0002) ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_desc->flags != UINT32_C(0x80001000) ||
        stock_desc->count != 2u || !stock_events[0] || !stock_events[1] ||
        stock_rows[0].word[6] != 0x2a27u || stock_rows[1].word[0] != 1785u ||
        stock_rows[1].word[6] != 0x2d89u)
        return FX_INTEGRITY;
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    out->rows[0] = stock_rows[0];
    out->rows[1] = stock_rows[1];
    out->events[0] = stock_events[0];
    out->events[1] = stock_events[1];
    /* RAW uncropped has no native writer yet; keep the stock two-row page. */
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    out->descriptor.count = 2u;
    out->page.descriptor = (uintptr_t)&out->descriptor;
    return FX_OK;
}

FxResult fx_z63_photo_area_layout(
    FxZ63PhotoAreaMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_handlers,
    const uintptr_t *stock_callbacks, uint32_t text_43, uint32_t text_239,
    uint32_t text_xpan) {
    (void)text_43;
    (void)text_239;
    (void)text_xpan;
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_handlers || !stock_callbacks || !text_43 || !text_239 || !text_xpan)
        return FX_ARGUMENT;
    static const uint32_t items[5] = {0x2c5bu, 0x2a28u, 0x2c59u, 0x2c5au, 0x2ccfu};
    if (stock_page->identity != UINT32_C(0x002c0002) ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_desc->flags != UINT32_C(0x80001008) ||
        stock_desc->rows != (uintptr_t)stock_rows ||
        stock_desc->events != (uintptr_t)stock_events ||
        stock_desc->count != 5u || stock_rows[2].word[0] != 1096u ||
        stock_rows[2].word[4] != UINT32_C(0x101000) || !stock_callbacks[2])
        return FX_INTEGRITY;
    for (uint32_t i = 0u; i < 5u; ++i)
        if (stock_rows[i].word[6] != items[i] || !stock_events[i])
            return FX_INTEGRITY;
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    memcpy(out->rows, stock_rows, 5u * sizeof(out->rows[0]));
    memcpy(out->events, stock_events, 5u * sizeof(out->events[0]));
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    out->descriptor.count = 5u;
    out->page.descriptor = (uintptr_t)&out->descriptor;
    out->page.callbacks = (uintptr_t)stock_callbacks;
    return FX_OK;
}

FxResult fx_z63_photo_tone_layout(
    FxZ63PhotoToneMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_sdr_handlers,
    uint32_t sdr_text, uint32_t sdr_page) {
    (void)stock_sdr_handlers;
    (void)sdr_text;
    (void)sdr_page;
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_sdr_handlers)
        return FX_ARGUMENT;
    if (stock_page->identity != UINT32_C(0x002d0002) ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_desc->flags != UINT32_C(0x80001008) ||
        stock_desc->count != 2u || stock_rows[0].word[6] != 0x2e18u ||
        stock_rows[1].word[6] != 0x2e19u || !stock_events[0] || !stock_events[1])
        return FX_INTEGRITY;
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    out->rows[0] = stock_rows[0];
    out->rows[1] = stock_rows[1];
    /* SDR HEIF has no encoder/file-route write; keep the stock tone page. */
    out->events[0] = stock_events[0];
    out->events[1] = stock_events[1];
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    out->descriptor.count = 2u;
    out->page.descriptor = (uintptr_t)&out->descriptor;
    return FX_OK;
}
