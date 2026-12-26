/* Pure PIE-safe native Photo menu layout builders for Nikon Z6III C2.01.
 * All raw firmware hex addresses reside in photo_native_pages_addrs.h. */
#include "photo_native_pages_internal.h"
#include "fenestra_memory.h"

static int is_commit_event(uint32_t event) {
    return event == Z63_PNP_EV_SELECT_0 ||
           event == Z63_PNP_EV_SELECT_1 ||
           event == Z63_PNP_EV_SELECT_3;
}

static void clone_handlers(FxNativeEvent out[FX_Z63_PHOTO_HANDLER_EVENTS],
                           const FxNativeEvent original[FX_Z63_PHOTO_HANDLER_EVENTS],
                           uintptr_t action) {
    uint32_t end = FX_Z63_PHOTO_HANDLER_EVENTS;
    memset(out, 0, FX_Z63_PHOTO_HANDLER_EVENTS * sizeof(out[0]));
    for (uint32_t i = 0u; i < FX_Z63_PHOTO_HANDLER_EVENTS; ++i) {
        out[i] = original[i];
        uint32_t ev = (uint32_t)original[i].event & 0xffffu;
        if (is_commit_event(ev)) {
            out[i].callback = action;
            out[i].condition = 0u;
        }
        if (ev == Z63_PNP_EV_TERMINAL) {
            end = i + 1u;
            break;
        }
    }
    (void)end;
}

FxResult fx_z63_photo_image_area_layout(
    FxZ63PhotoImageAreaMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_alert_handlers,
    const uintptr_t *stock_callbacks, uint32_t raw_text, uint32_t raw_row) {
    (void)stock_callbacks;
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_alert_handlers || !raw_text || !raw_row)
        return FX_ARGUMENT;
    if (stock_page->identity != Z63_PNP_IDENTITY_IMAGE ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_desc->flags != Z63_PNP_IMAGE_DESC_FLAGS ||
        stock_desc->count != Z63_PNP_IMAGE_STOCK_COUNT ||
        !stock_events[0] || !stock_events[1] ||
        stock_rows[0].word[6] != Z63_PNP_IMAGE_ROW0_ID ||
        stock_rows[1].word[0] != Z63_PNP_IMAGE_ROW1_TEXT ||
        stock_rows[1].word[6] != Z63_PNP_IMAGE_ROW1_ID)
        return FX_INTEGRITY;
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    out->rows[0] = stock_rows[0];
    out->rows[1] = stock_rows[1];
    out->rows[2] = stock_rows[1];
    out->rows[2].word[0] = raw_text;
    out->rows[2].word[2] = 0xffffu;
    out->rows[2].word[6] = raw_row;
    out->events[0] = stock_events[0];
    out->events[1] = stock_events[1];
    clone_handlers(out->handlers[0], stock_alert_handlers,
                   (uintptr_t)fxi_pnp_toggle_raw);
    out->events[2] = (uintptr_t)out->handlers[0];
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    out->descriptor.count = 3u;
    out->page.descriptor = (uintptr_t)&out->descriptor;
    return FX_OK;
}

FxResult fx_z63_photo_area_layout(
    FxZ63PhotoAreaMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_handlers,
    const uintptr_t *stock_callbacks, uint32_t text_43, uint32_t text_239,
    uint32_t text_6524, uint32_t enable_wide_rows, uint32_t remap_43_label) {
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_handlers || !stock_callbacks || !text_43 || !text_239 || !text_6524)
        return FX_ARGUMENT;
    const uint32_t items[5] = {
        Z63_PNP_AREA_ROW0_ID, Z63_PNP_AREA_ROW1_ID, Z63_PNP_AREA_ROW2_ID,
        Z63_PNP_AREA_ROW3_ID, Z63_PNP_AREA_ROW4_ID,
    };
    if (stock_page->identity != Z63_PNP_IDENTITY_AREA ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_desc->flags != Z63_PNP_AREA_DESC_FLAGS ||
        stock_desc->rows != (uintptr_t)stock_rows ||
        stock_desc->events != (uintptr_t)stock_events ||
        stock_desc->count != Z63_PNP_AREA_STOCK_COUNT ||
        stock_rows[2].word[0] != Z63_PNP_AREA_ROW2_TEXT ||
        stock_rows[2].word[4] != Z63_PNP_AREA_ROW2_WORD4 ||
        !stock_callbacks[2])
        return FX_INTEGRITY;
    for (uint32_t i = 0u; i < Z63_PNP_AREA_STOCK_COUNT; ++i) {
        if (stock_rows[i].word[6] != items[i] || !stock_events[i])
            return FX_INTEGRITY;
    }
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    memcpy(out->rows, stock_rows, Z63_PNP_AREA_STOCK_COUNT * sizeof(out->rows[0]));
    memcpy(out->events, stock_events, Z63_PNP_AREA_STOCK_COUNT * sizeof(out->events[0]));
    if (remap_43_label) {
        out->rows[2].word[0] = text_43;
        out->rows[2].word[2] = 0xffffu;
    }
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    if (enable_wide_rows) {
        const FxNativeEvent *donor =
            (const FxNativeEvent *)(uintptr_t)stock_events[4];
        out->rows[5] = stock_rows[4];
        out->rows[5].word[0] = text_239;
        out->rows[5].word[2] = 0xffffu;
        out->rows[5].word[6] = FX_Z63_PHOTO_AREA_239_ROW_ID;
        out->rows[6] = stock_rows[4];
        out->rows[6].word[0] = text_6524;
        out->rows[6].word[2] = 0xffffu;
        out->rows[6].word[6] = FX_Z63_PHOTO_AREA_6524_ROW_ID;
        clone_handlers(out->handlers[0], donor, (uintptr_t)fxi_pnp_select_239);
        clone_handlers(out->handlers[1], donor, (uintptr_t)fxi_pnp_select_6524);
        out->events[5] = (uintptr_t)out->handlers[0];
        out->events[6] = (uintptr_t)out->handlers[1];
        out->descriptor.count = 7u;
    } else {
        out->descriptor.count = Z63_PNP_AREA_STOCK_COUNT;
    }
    out->page.descriptor = (uintptr_t)&out->descriptor;
    out->page.callbacks = (uintptr_t)stock_callbacks;
    return FX_OK;
}

FxResult fx_z63_photo_tone_layout(
    FxZ63PhotoToneMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_sdr_handlers,
    uint32_t sdr_text, uint32_t sdr_page) {
    if (!out || !stock_page || !stock_desc || !stock_rows || !stock_events ||
        !stock_sdr_handlers || !sdr_text || !sdr_page)
        return FX_ARGUMENT;
    if (stock_page->identity != Z63_PNP_IDENTITY_TONE ||
        stock_page->descriptor != (uintptr_t)stock_desc ||
        stock_desc->flags != Z63_PNP_TONE_DESC_FLAGS ||
        stock_desc->count != Z63_PNP_TONE_STOCK_COUNT ||
        stock_rows[0].word[6] != Z63_PNP_TONE_ROW0_ID ||
        stock_rows[1].word[6] != Z63_PNP_TONE_ROW1_ID ||
        !stock_events[0] || !stock_events[1])
        return FX_INTEGRITY;
    out->page = *stock_page;
    out->descriptor = *stock_desc;
    out->rows[0] = stock_rows[0];
    out->rows[1] = stock_rows[1];
    out->rows[0].word[0] = sdr_text;
    out->rows[0].word[2] = 0xffffu;
    out->events[1] = stock_events[1];

    uint32_t handler_count = 0u;
    uint32_t found_end = 0u;
    for (uint32_t i = 0u; i < FX_Z63_PHOTO_HANDLER_EVENTS; ++i) {
        uint32_t event = (uint32_t)stock_sdr_handlers[i].event & 0xffffu;
        if (event == Z63_PNP_EV_TERMINAL) {
            handler_count = i;
            found_end = 1u;
            break;
        }
        if (event != 0u)
            handler_count = i + 1u;
    }
    if (!found_end || handler_count >= FX_Z63_PHOTO_HANDLER_EVENTS)
        return FX_INTEGRITY;
    memset(out->handlers[0], 0, sizeof(out->handlers[0]));
    memcpy(out->handlers[0], stock_sdr_handlers,
           (handler_count + 1u) * sizeof(out->handlers[0][0]));
    for (uint32_t i = 0u; i <= handler_count; ++i) {
        uint32_t event = (uint32_t)out->handlers[0][i].event & 0xffffu;
        if (event == Z63_PNP_EV_SELECT_0 || event == Z63_PNP_EV_SELECT_1 ||
            event == Z63_PNP_EV_SELECT_2 || event == Z63_PNP_EV_SELECT_3) {
            out->handlers[0][i].callback = (uintptr_t)fx_z63_photo_sdr_open;
            out->handlers[0][i].condition = 0u;
            out->handlers[0][i].next = sdr_page;
        }
    }
    out->events[0] = (uintptr_t)out->handlers[0];
    out->descriptor.rows = (uintptr_t)out->rows;
    out->descriptor.events = (uintptr_t)out->events;
    out->descriptor.count = Z63_PNP_TONE_STOCK_COUNT;
    out->page.descriptor = (uintptr_t)&out->descriptor;
    return FX_OK;
}
