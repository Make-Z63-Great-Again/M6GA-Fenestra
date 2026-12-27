#ifndef FENESTRA_Z63_MENU3_PROJECTION_H
#define FENESTRA_Z63_MENU3_PROJECTION_H

#include "../z63_features.h"
#include "menu3_registry.h"

uint32_t fx_z63_m3_proj_collect(uint32_t group, uint32_t page_id, uint32_t parent_row_id,
                                FxZ63Menu3RenderRow *out, uint32_t cap);
uint32_t fx_z63_m3_proj_bind_slot(uint32_t handle, uint32_t group, uint32_t page_id);
int fx_z63_m3_proj_grade_labels(FxNativeRow *rows, uint32_t group_key);
int fx_z63_m3_proj_is_row(uint32_t row_id);
int fx_z63_m3_proj_enabled(uint32_t row_id, int *enabled);
int fx_z63_m3_proj_action(uint32_t row_id);
int fx_z63_m3_proj_resolve_text(uint32_t off, uint32_t li,
                                const uint16_t **text, uint32_t *bytes);
void fx_z63_m3_proj_notify_page(uint32_t group, uint32_t page_id, int enter);
int fx_z63_m3_proj_has_content(uint32_t group, uint32_t page_id);
void fx_z63_m3_proj_apply_stock_state(FxNativePage *page, uint32_t group, uint32_t page_id);
uint32_t fx_z63_m3_proj_take_dirty(void);
uint32_t fx_z63_m3_proj_append_rows(uint32_t group, uint32_t id, const FxZ63Menu3Link *links,
                                    const FxNativeRow *tmpl, FxNativeRow *dst_rows,
                                    uintptr_t *dst_events, uintptr_t handler,
                                    uintptr_t subpage_handler, uint32_t cap);
uint32_t fx_z63_m3_proj_fill_own_row(const FxZ63Menu3RenderRow *m3_own, uint32_t idx,
                                     uint32_t count, uint32_t *help_out, int *visible_out);

#endif