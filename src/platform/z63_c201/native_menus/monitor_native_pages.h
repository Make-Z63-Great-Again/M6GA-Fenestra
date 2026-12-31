/* PIE-safe Monitor/View-Assist/Blacklevel native page projection and reusable
 * native-page row patch helpers for Nikon Z6III C2.01:
 *   - Page 0x193:  Monitor menu (row 88 / 0x33D1 View Assist redirect,
 *                                row 29 / 0x3487 Blacklevel redirect)
 *   - Page 0x700B: View Assist option subpage (for video_color_lut)
 *   - Page 0x700C: Blacklevel option subpage (for blacklevel)
 *
 * Also exposes generic fx_z63_native_page_apply / fx_z63_native_remap_rows /
 * fx_z63_monitor_layout helpers (ported from 57fe7261 menu_layout.{h,c}) so
 * other native-menu modules can reuse them cleanly. */
#ifndef FENESTRA_Z63_MONITOR_NATIVE_PAGES_H
#define FENESTRA_Z63_MONITOR_NATIVE_PAGES_H

#include "fenestra_native_menu.h"
#include "monitor_native_pages_addrs.h"
#include <stdint.h>

#define FX_Z63_MONITOR_PAGE_ID            Z63_MNP_MONITOR_PAGE_ID
#define FX_Z63_VA_OPTION_PAGE_ID          Z63_MNP_VA_OPTION_PAGE_ID
#define FX_Z63_BL_OPTION_PAGE_ID          Z63_MNP_BL_OPTION_PAGE_ID

#define FX_Z63_MONITOR_STOCK_ROWS         Z63_MNP_MONITOR_STOCK_ROWS
#define FX_Z63_MONITOR_VIEW_ASSIST_ROW    Z63_MNP_VIEW_ASSIST_ROW
#define FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID Z63_MNP_VIEW_ASSIST_ROW_ID
#define FX_Z63_MONITOR_BL_ROW             Z63_MNP_BL_ROW
#define FX_Z63_MONITOR_BL_ROW_ID          Z63_MNP_BL_ROW_ID
#define FX_Z63_MONITOR_BL_EVENT_COUNT     Z63_MNP_BL_EVENT_COUNT

#define FX_Z63_MENU_HANDLER_EVENTS        45u
#define FX_Z63_MENU_HANDLERS              8u
#define FX_Z63_MONITOR_OPT_MAX            4u

#define FX_Z63_MONITOR_MASK_VA            1u
#define FX_Z63_MONITOR_MASK_BL            2u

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

/* Generic hidden-row twin remap descriptor: validates word[6] against
 * expected_id and twin_id, then copies word[5] from twin_index and assigns
 * text_id to word[0]. */
typedef struct {
    uint32_t index;
    uint32_t twin_index;
    uint32_t expected_id;
    uint32_t twin_id;
    uint32_t text_id;
} FxZ63RowRemap;

typedef struct {
    uint32_t row;
    uint64_t terminal;
    uint64_t page;
    uintptr_t action;
    int enabled;
} FxZ63MonitorLayout;

/* Option subpage specification filled by the caller's callbacks. */
typedef struct {
    uint32_t row_text;         /* Optional row-29 title override (BL only; 0 leaves stock). */
    uint32_t title_text;       /* Subpage title text ID (required). */
    uint32_t option_texts[FX_Z63_MONITOR_OPT_MAX];
    uint32_t option_count;     /* 1..4 for choice, or 2 for toggle. */
    uint32_t selected;         /* Current active option index. */
    uint32_t is_toggle;        /* 1 uses Z63_MNP_TOGGLE_ROW_BASE IDs. */
    uint64_t subpage_override; /* 0 defaults to 0x700B (VA) / 0x700C (BL). */
} FxZ63MonitorOptSpec;

/* Optional callbacks decoupling Monitor native menus from feature/plugin state.
 * Every field may be NULL (safe no-op / fail-closed stock fallback). */
typedef struct {
    int (*master_allowed)(void *owner);
    int (*va_enabled)(void *owner);
    int (*bl_enabled)(void *owner);
    int (*get_va_options)(void *owner, FxZ63MonitorOptSpec *out);
    int (*get_bl_options)(void *owner, FxZ63MonitorOptSpec *out);
    int (*on_va_select)(void *owner, uint32_t index);
    int (*on_bl_select)(void *owner, uint32_t index);
    int (*on_va_open)(void *owner);
    int (*on_bl_open)(void *owner);
    const FxNativePage *(*current_page)(void);
    void (*refresh_page)(FxNativePage *page);
    uintptr_t page_close_cb;         /* 0 defaults to Z63_MNP_PAGE_CLOSE_CB. */
    const FxNativeEvent *nav_events; /* NULL defaults to Z63_MNP_NAV_EVENTS_ADDR on HW. */
    uintptr_t noop_cb;
} FxZ63MonitorNativeCallbacks;

/* Generic reusable native-page helpers. */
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

FxResult fx_z63_native_remap_rows(
    FxNativeRow *rows,
    uint32_t row_count,
    const FxZ63RowRemap *maps,
    uint32_t map_count);

FxResult fx_z63_monitor_layout(
    uintptr_t events[FX_Z63_MONITOR_STOCK_ROWS],
    FxNativeEvent handler[FX_Z63_MENU_HANDLER_EVENTS],
    const uintptr_t *stock_events,
    const FxZ63MonitorLayout *layout);

/* Lifecycle, sync, and page-override registration. */
int fx_z63_monitor_native_init(const FxZ63MonitorNativeCallbacks *cbs);
void fx_z63_monitor_native_set_callbacks(const FxZ63MonitorNativeCallbacks *cbs);
int fx_z63_monitor_native_sync(void *owner);
void fx_z63_monitor_native_stop(void);
FxNativePage *fx_z63_monitor_native_project(void *owner, uint32_t page_id);

/* Check whether the projected monitor menu descriptor is active on `window`. */
int fx_z63_monitor_page_active(uint64_t window);

int fx_z63_monitor_native_installed(void);
uint32_t fx_z63_monitor_native_feature_mask(void);

#endif
