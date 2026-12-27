#ifndef FENESTRA_Z63_MENU2_PROJECTION_H
#define FENESTRA_Z63_MENU2_PROJECTION_H

#include "../z63_features.h"
#include "fenestra_memory.h"

/* The catalog toggle has no options. Use two of its reserved text IDs. */
#define Z63_RETOUCH_ID UINT32_C(0x033b0002)
#define Z63_PIXEL_TITLE 2u
#define Z63_PIXEL_HELP 3u
static inline uint32_t z63_pixel_list(FxZ63FeatureState *fs) {
    uint32_t owner = atomic_load(&fs->pixel_slot);
    for (uint32_t i = fs->menu2.catalog_count; owner && i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (sl->in_use && sl->owner == owner && sl->visible && sl->enabled && sl->list_total &&
            sl->place == FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x33bu) && sl->control == FX_Z63_MENU2_CONTROL_LIST &&
            !memcmp(sl->id, "pxshift.retouch", sizeof("pxshift.retouch"))) return i;
    }
    return Z63_MENU2_SLOTS;
}

FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t group, uint32_t id);
void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page);
void fx_z63_flush_pending_open(FxPortState *s);
int fx_z63_bind_tone_lut_own_page(FxZ63FeatureState *fs, const FxNativePage *cur);
int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled);
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot);

#endif
