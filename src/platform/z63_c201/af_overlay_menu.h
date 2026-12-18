#ifndef FENESTRA_Z63_AF_OVERLAY_MENU_H
#define FENESTRA_Z63_AF_OVERLAY_MENU_H

#include "fenestra_native_menu.h"
#include <stdint.h>

struct FxZ63PortState;

enum {
    FX_Z63_AF_OVERLAY_PAGE = 0x7011u,
    FX_Z63_AF_OVERLAY_ROW_ID = 0x7f88u,
    FX_Z63_AF_OVERLAY_TEXT_BASE = 3424u,
    FX_Z63_AF_OVERLAY_TEXT_COUNT = 5u,
};

struct FxZ63AfOverlayMenu;

FxNativePage *fx_z63_af_overlay_menu_page(struct FxZ63PortState *, uint32_t page_id);
int fx_z63_af_overlay_menu_text(int32_t language, int32_t id,
                                const uint16_t **text, uint32_t *bytes);

#endif
