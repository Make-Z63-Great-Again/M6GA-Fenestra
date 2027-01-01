#ifndef FENESTRA_Z63_MENU3_PROJECTION_H
#define FENESTRA_Z63_MENU3_PROJECTION_H

#include "../z63_features.h"
#include "menu3_registry.h"

uint32_t fx_z63_m3_proj_collect(uint32_t group, uint32_t page_id, uint32_t parent_row_id,
                                FxZ63Menu3RenderRow *out, uint32_t cap);
uint32_t fx_z63_m3_proj_bind_slot(uint32_t handle, uint32_t group, uint32_t page_id);
uint32_t fx_z63_m3_proj_bind_badge_slot(uint32_t group, uint32_t page_id, uint32_t row_id);
int fx_z63_m3_proj_grade_labels(FxNativeRow *rows, uint32_t group_key);
int fx_z63_m3_proj_bind_mutex_label(FxNativeRow *row, uint32_t page_id, const FxZ63Menu3MutexLabel *opt);
int fx_z63_m3_proj_mutex_label(FxNativeRow *row, uint32_t page_id,
                               uint32_t group_key, uint32_t option_id);
int fx_z63_m3_proj_is_row(uint32_t row_id);
int fx_z63_m3_proj_is_mutex_row(uint32_t row_id);
int fx_z63_m3_proj_is_mutex_active(uint32_t row_id);
uint32_t fx_z63_m3_proj_link(uint32_t row_id);
int fx_z63_m3_proj_enabled(uint32_t row_id, int *enabled);
int fx_z63_m3_proj_action(uint32_t row_id);
int fx_z63_m3_proj_resolve_text(uint32_t off, uint32_t li,
                                const uint16_t **text, uint32_t *bytes);
void fx_z63_m3_proj_notify_page(uint32_t group, uint32_t page_id, int enter);
void fx_z63_m3_proj_target(const FxZ63Menu3TargetQuery *r, FxZ63Menu3TargetInfo *out);
uint32_t fx_z63_m3_proj_slot_cap(uint32_t identity, uint32_t row);
int fx_z63_m3_proj_has_content(uint32_t group, uint32_t page_id);
int fx_z63_m3_proj_has_parent_cond(uint32_t group, uint32_t page_id);
uint32_t fx_z63_m3_proj_find_splice_pos(const FxZ63Menu3ProjectionRow *rr,
                                        const FxNativeRow *dst_rows,
                                        uint32_t total, int preserve_base);
uintptr_t fx_z63_m3_proj_radio_events(uint32_t g, uint32_t p, uintptr_t stock_ev,
                                      const FxNativeMenuProfile *profile, int no_back);
void fx_z63_m3_proj_apply_mutex_marks(FxNativePage *page, uint32_t group,
                                      uint32_t page_id, int move_cursor);
int fx_z63_m3_proj_has_stock_decor(FxNativePage *page, uint32_t group, uint32_t page_id);
void fx_z63_m3_proj_apply_stock_state(FxNativePage *page, uint32_t group, uint32_t page_id);
void fx_z63_m3_proj_restore_stock_badges(FxNativePage *page, uint32_t group, uint32_t page_id);
uint32_t fx_z63_m3_proj_stock_right(void *p);
void fx_z63_m3_proj_tick_shortcuts(uint8_t *prev);
uint32_t fx_z63_m3_proj_take_dirty(void);
uint32_t fx_z63_m3_proj_splice_rows(uint32_t group, uint32_t id,
                                    const FxNativeRow *tmpl, FxNativeRow *dst_rows,
                                    uintptr_t *dst_events, uint32_t *total_io, uint32_t cap,
                                    const FxNativeMenuProfile *profile, uintptr_t handlers[3],
                                    int preserve_base);
uint32_t fx_z63_m3_proj_fill_own_row(const FxZ63Menu3RenderRow *m3_own, uint32_t idx,
                                     uint32_t count, uint32_t *help_out, int *visible_out);
uint32_t fx_z63_m3_proj_list_label(uint32_t handle, uint32_t item, const uint16_t **text, uint32_t *bytes);
int fx_z63_m3_proj_list_meta(uint32_t handle, uint32_t *total, uint32_t *selected);
int fx_z63_m3_proj_list_pick(uint32_t handle, uint32_t item);

#endif
