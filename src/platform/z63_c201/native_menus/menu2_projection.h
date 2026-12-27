#ifndef FENESTRA_Z63_MENU2_PROJECTION_H
#define FENESTRA_Z63_MENU2_PROJECTION_H

#include "../z63_features.h"

FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t group, uint32_t id);
int fx_z63_is_projection_of(const FxNativePage *page, const FxNativePage *source);
void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page);
void fx_z63_flush_pending_open(FxPortState *s);
int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled);
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot);

#endif
