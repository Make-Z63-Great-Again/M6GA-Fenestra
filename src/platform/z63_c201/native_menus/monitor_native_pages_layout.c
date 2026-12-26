/* Reusable PIE-safe native-page row patch and layout helpers for Z6III C2.01.
 * Ported cleanly from 57fe7261 menu_layout.c without item51 coupling.
 * All raw firmware hex addresses reside in monitor_native_pages_addrs.h. */
#include "monitor_native_pages.h"
#include "fenestra_memory.h"

static FxResult copy_handler(FxNativeEvent *out,
                             const uintptr_t *stock_events,
                             uint32_t row,
                             uint64_t terminal,
                             uintptr_t action,
                             uint64_t page) {
    if (!stock_events || !stock_events[row] || !action || !page || !terminal)
        return FX_ARGUMENT;
    const uint64_t select_events[4] = {
        Z63_MNP_EV_SELECT_0, Z63_MNP_EV_SELECT_1,
        Z63_MNP_EV_SELECT_2, Z63_MNP_EV_SELECT_3,
    };
    const FxNativeEvent *source =
        (const FxNativeEvent *)(uintptr_t)stock_events[row];
    uint32_t count = 0u;
    while (count < FX_Z63_MENU_HANDLER_EVENTS &&
           (source[count].event & 0xffffu) != terminal)
        ++count;
    if (count == FX_Z63_MENU_HANDLER_EVENTS)
        return FX_INTEGRITY;
    ++count;
    memset(out, 0, FX_Z63_MENU_HANDLER_EVENTS * sizeof(*out));
    memcpy(out, source, count * sizeof(*out));
    uint32_t hits = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        for (uint32_t k = 0u; k < 4u; ++k) {
            if ((out[i].event & 0xffffu) == select_events[k]) {
                out[i].callback = action;
                out[i].condition = 0u;
                out[i].next = page;
                ++hits;
            }
        }
    }
    return hits ? FX_OK : FX_INTEGRITY;
}

static void place_row(FxNativeRow *row, const FxNativeRow *donor,
                      uint32_t text, uint32_t id) {
    *row = *donor;
    row->word[0] = text;
    row->word[2] = 0xffffu;
    /* Preserve clean menu-text rendering (avoid stock right-value slots). */
    row->word[4] = (donor->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
    row->word[5] = 0xffffu;
    row->word[6] = id;
}

FxResult fx_z63_native_page_apply(
    FxNativeRow *rows,
    uintptr_t *events,
    uint32_t out_cap,
    FxNativeEvent (*handlers)[FX_Z63_MENU_HANDLER_EVENTS],
    uint32_t handler_cap,
    const FxNativeRow *stock_rows,
    const uintptr_t *stock_events,
    uint32_t stock_count,
    uint64_t terminal,
    const FxZ63PageRowOp *ops,
    uint32_t op_count,
    uint32_t *out_count) {
    if (!rows || !events || !stock_rows || !stock_events || !out_count ||
        !stock_count || stock_count > out_cap || op_count > handler_cap ||
        (op_count && (!handlers || !ops || !terminal)))
        return FX_ARGUMENT;

    uint32_t inserts = 0u;
    for (uint32_t i = 0u; i < op_count; ++i) {
        const FxZ63PageRowOp *op = &ops[i];
        if (op->index >= stock_count || op->donor_index >= stock_count ||
            !op->action || !op->next_page || !op->row_id || !op->text_id ||
            !stock_events[op->donor_index])
            return FX_ARGUMENT;
        if (!op->replace)
            ++inserts;
    }
    if (stock_count + inserts > out_cap)
        return FX_BUDGET;

    for (uint32_t i = 0u; i < op_count; ++i) {
        const FxZ63PageRowOp *op = &ops[i];
        FxResult rc = copy_handler(handlers[i], stock_events, op->donor_index,
                                   terminal, op->action, op->next_page);
        if (rc != FX_OK)
            return rc;
    }

    memcpy(rows, stock_rows, stock_count * sizeof(*rows));
    memcpy(events, stock_events, stock_count * sizeof(*events));
    uint32_t count = stock_count;

    /* Apply in-place replacements first so stock indices stay stable. */
    for (uint32_t i = 0u; i < op_count; ++i) {
        const FxZ63PageRowOp *op = &ops[i];
        if (!op->replace)
            continue;
        place_row(&rows[op->index], &stock_rows[op->donor_index],
                  op->text_id, op->row_id);
        events[op->index] = (uintptr_t)handlers[i];
    }

    /* Apply insertions, tracking shift for earlier inserts at <= index. */
    for (uint32_t i = 0u; i < op_count; ++i) {
        const FxZ63PageRowOp *op = &ops[i];
        if (op->replace)
            continue;
        uint32_t shift = 0u;
        for (uint32_t j = 0u; j < i; ++j)
            if (!ops[j].replace && ops[j].index <= op->index)
                ++shift;
        uint32_t at = op->index + shift;
        if (at > count || count >= out_cap)
            return FX_BUDGET;
        if (at < count) {
            memmove(&rows[at + 1u], &rows[at], (count - at) * sizeof(*rows));
            memmove(&events[at + 1u], &events[at], (count - at) * sizeof(*events));
        }
        place_row(&rows[at], &stock_rows[op->donor_index],
                  op->text_id, op->row_id);
        events[at] = (uintptr_t)handlers[i];
        ++count;
    }

    *out_count = count;
    return FX_OK;
}

FxResult fx_z63_native_remap_rows(
    FxNativeRow *rows,
    uint32_t row_count,
    const FxZ63RowRemap *maps,
    uint32_t map_count) {
    if (!rows || (map_count && !maps))
        return FX_ARGUMENT;
    for (uint32_t i = 0u; i < map_count; ++i) {
        const FxZ63RowRemap *m = &maps[i];
        if (m->index >= row_count || m->twin_index >= row_count ||
            rows[m->index].word[6] != m->expected_id ||
            rows[m->twin_index].word[6] != m->twin_id)
            return FX_INTEGRITY;
    }
    for (uint32_t i = 0u; i < map_count; ++i) {
        const FxZ63RowRemap *m = &maps[i];
        rows[m->index].word[0] = m->text_id;
        rows[m->index].word[5] = rows[m->twin_index].word[5];
    }
    return FX_OK;
}

FxResult fx_z63_monitor_layout(
    uintptr_t events[FX_Z63_MONITOR_STOCK_ROWS],
    FxNativeEvent handler[FX_Z63_MENU_HANDLER_EVENTS],
    const uintptr_t *stock_events,
    const FxZ63MonitorLayout *layout) {
    if (!events || !handler || !stock_events || !layout ||
        layout->row >= FX_Z63_MONITOR_STOCK_ROWS)
        return FX_ARGUMENT;
    memcpy(events, stock_events,
           FX_Z63_MONITOR_STOCK_ROWS * sizeof(*events));
    if (!layout->enabled)
        return FX_OK;
    if (!layout->action || !layout->terminal || !layout->page)
        return FX_ARGUMENT;
    FxResult rc = copy_handler(handler, stock_events, layout->row,
                               layout->terminal, layout->action, layout->page);
    if (rc != FX_OK)
        return rc;
    events[layout->row] = (uintptr_t)handler;
    return FX_OK;
}
