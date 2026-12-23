#ifndef FENESTRA_Z63_MENU_LAYOUT_H
#define FENESTRA_Z63_MENU_LAYOUT_H

#include "fenestra_native_menu.h"
#include <stdint.h>

#define FX_Z63_VIDEO_STOCK_ROWS 45u
#define FX_Z63_VIDEO_ROWS 50u
#define FX_Z63_MONITOR_STOCK_ROWS 97u
#define FX_Z63_MENU_HANDLER_EVENTS 45u
#define FX_Z63_MENU_HANDLERS 8u
#define FX_Z63_VIDEO_NRAW_STOCK_ROW_ID 0x31B5u
#define FX_Z63_VIDEO_ISO_STOCK_ROW_ID 0x3006u
#define FX_Z63_MONITOR_VIEW_ASSIST_ROW 88u
#define FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID 0x33D1u

/* Generic native-page row patch descriptor: zero feature names live here.
 * replace=1 overwrites stock row at `index` in place; replace=0 inserts a
 * new row after `index` (multiple insertions at the same index preserve
 * order). donor_index selects the stock row/event template to clone. */
typedef struct {
    uint32_t index;
    uint32_t replace;
    uint32_t donor_index;
    uint32_t row_id;
    uint32_t text_id;
    uint64_t next_page;
    uintptr_t action;
} FxZ63PageRowOp;

typedef struct {
    uint32_t row;
    uint64_t terminal, page;
    uintptr_t action;
    int enabled;
} FxZ63MonitorLayout;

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
    uint32_t *out_count);

FxResult fx_z63_monitor_layout(
    uintptr_t events[FX_Z63_MONITOR_STOCK_ROWS],
    FxNativeEvent handler[FX_Z63_MENU_HANDLER_EVENTS],
    const uintptr_t *stock_events,
    const FxZ63MonitorLayout *layout);

#endif
