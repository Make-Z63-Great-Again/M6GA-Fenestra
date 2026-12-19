#ifndef FENESTRA_Z63_PHOTO_ENHANCE_MENU_H
#define FENESTRA_Z63_PHOTO_ENHANCE_MENU_H

#include "fenestra_native_menu.h"
#include <stdint.h>

#define FX_Z63_PHOTO_ENHANCE_STOCK_ROWS 48u
#define FX_Z63_PHOTO_ENHANCE_ROWS 50u
#define FX_Z63_PHOTO_ENHANCE_HANDLER_EVENTS 16u
#define FX_Z63_PHOTO_ENHANCE_HANDLER_BYTES (FX_Z63_PHOTO_ENHANCE_HANDLER_EVENTS * 32u)

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[FX_Z63_PHOTO_ENHANCE_ROWS];
    uintptr_t events[FX_Z63_PHOTO_ENHANCE_ROWS];
    FxNativeEvent handlers[2][FX_Z63_PHOTO_ENHANCE_HANDLER_EVENTS];
} FxZ63PhotoEnhanceMenu;

FxResult fx_z63_photo_enhance_layout(
    FxZ63PhotoEnhanceMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_handlers,
    uint32_t flicker_text, uint32_t flicker_row,
    uint32_t dark_text, uint32_t dark_row, uintptr_t flicker_action,
    uintptr_t dark_action, uint64_t next_page);

#endif
