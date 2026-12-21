#ifndef FENESTRA_Z63_SDK_MENU_INTERNAL_H
#define FENESTRA_Z63_SDK_MENU_INTERNAL_H

#include "z63_menu_ids.h"

typedef struct {
    FxZ63PortState *owner;
    uint16_t *status_buf;
    uint16_t (*category_buf)[CATEGORY_BUF_CHARS];
} FxZ63MenuTextState;

int fx_z63_menu_ready_state(FxZ63MenuTextState *out);
int fx_z63_menu_feature_has_category_row(uint32_t id_code);

#endif
