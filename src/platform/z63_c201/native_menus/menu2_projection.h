#ifndef FENESTRA_Z63_MENU2_PROJECTION_H
#define FENESTRA_Z63_MENU2_PROJECTION_H

#include "../z63_features.h"

#define Z63_DYNAMIC_ROW_CAP 64u
#define Z63_DYNAMIC_EXTRA_MAX 8u

typedef struct Z63DynamicPage {
    Z63ProjectedPage projected;
    uintptr_t events[Z63_DYNAMIC_ROW_CAP];
    FxNativeRow rows[Z63_DYNAMIC_ROW_CAP];
} Z63DynamicPage;

FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t group, uint32_t id);
void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page);
void fx_z63_flush_pending_open(FxPortState *s);
int fx_z63_bind_tone_lut_own_page(FxZ63FeatureState *fs, const FxNativePage *cur);
int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled);
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot);

#endif
