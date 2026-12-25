#ifndef FENESTRA_Z63_SDK_MENU_INTERNAL_H
#define FENESTRA_Z63_SDK_MENU_INTERNAL_H

#include "z63_menu_ids.h"

typedef struct {
    FxZ63PortState *owner;
    uint16_t *status_buf;
    uint16_t (*category_buf)[CATEGORY_BUF_CHARS];
} FxZ63MenuTextState;

int fx_z63_menu_ready_state(FxZ63MenuTextState *out);
uint32_t fx_z63_menu_declared_count(const FxZ63PortState *owner);
void fx_z63_menu_plugin_counts(const FxZ63PortState *owner, uint32_t *loaded_out, uint32_t *failed_out);
uint32_t fx_z63_menu_dev_mode_enabled(const FxZ63PortState *owner);

#endif
