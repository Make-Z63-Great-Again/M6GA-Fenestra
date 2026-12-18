#ifndef FENESTRA_Z63_PIXEL_SHIFT_MENU_H
#define FENESTRA_Z63_PIXEL_SHIFT_MENU_H

#include "fenestra_native_menu.h"
#include <stdint.h>

struct FxZ63PortState;

enum {
    FX_Z63_PIXEL_RETOUCH_PAGE = 0x33bu,
    FX_Z63_PIXEL_PAGE = 0x7020u,
    FX_Z63_PIXEL_FRAMES_PAGE = 0x7021u,
    FX_Z63_PIXEL_ROW_ID = 0x7f80u,
    FX_Z63_PIXEL_GROUP_ROW_BASE = 0x7f81u,
    FX_Z63_PIXEL_FRAME_ROW_BASE = 0x7f90u
};

typedef struct {
    FxNativeMenu group;
    FxNativeMenu frames;
    FxNativePage retouch_page;
    FxNativeDescriptor retouch_descriptor;
    FxNativeRow retouch_rows[12u];
    uintptr_t retouch_events[12u];
    FxNativeEvent retouch_handlers[FX_NATIVE_EVENTS];
    FxNativeEvent navigation[FX_NATIVE_EVENTS];
    FxNativeRow row_donor;
    uint32_t built;
} FxZ63PixelShiftMenu;

/* Pure layout helper used by the live builder and host regression. */
FxResult fx_z63_pixel_retouch_append(FxNativeRow rows[12u], uintptr_t events[12u],
                                     FxNativeEvent handler[FX_NATIVE_EVENTS],
                                     const FxNativeRow *stock_rows,
                                     const uintptr_t *stock_events,
                                     const FxNativeEvent *handler_source,
                                     uint32_t stock_count);

FxNativePage *fx_z63_pixel_menu_page(FxZ63PixelShiftMenu **slot,
                                     struct FxZ63PortState *owner,
                                     uint32_t page_id);

#endif
