#ifndef FENESTRA_Z63_MENU2_PROJECTION_H
#define FENESTRA_Z63_MENU2_PROJECTION_H

#include "../z63_features.h"

FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t group, uint32_t id);
uint32_t fx_z63_category_slots(FxZ63FeatureState *fs, uint32_t place, FxZ63Menu2Slot **slots);
void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page);
void fx_z63_flush_pending_open(FxPortState *s);
int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled);
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot);

#endif
