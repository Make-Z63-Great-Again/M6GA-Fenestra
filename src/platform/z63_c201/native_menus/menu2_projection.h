#ifndef FENESTRA_Z63_MENU2_PROJECTION_H
#define FENESTRA_Z63_MENU2_PROJECTION_H

#include "../z63_features.h"
#include "fenestra_memory.h"

#define Z63_DYNAMIC_ROW_CAP 64u
typedef struct Z63DynamicPage {
    Z63ProjectedPage projected;
    _Atomic uint32_t pixel_wait;
    FxNativeEvent *pixel_i_events;
    uint16_t (*pixel_labels)[FX_Z63_MENU2_LIST_LABEL_UTF16];
    uintptr_t events[Z63_DYNAMIC_ROW_CAP];
    FxNativeRow rows[Z63_DYNAMIC_ROW_CAP];
} Z63DynamicPage;

/* One pxshift.retouch LIST serves Retouch and the playback photo i menu. */
#define Z63_RETOUCH_ID UINT32_C(0x033b0002)
#define Z63_RETOUCH_I_ID UINT32_C(0x060e0003)
static inline int z63_pixel_retouch(uint32_t identity) {
    return identity == Z63_RETOUCH_ID || identity == Z63_RETOUCH_I_ID;
}

/* The catalog toggle has no options. Use two of its reserved text IDs. */
#define Z63_PIXEL_TITLE 2u
#define Z63_PIXEL_HELP 3u
/* pxshift.retouch sends PXID in UPDATE.value only when a normal STOP is safe. */
#define Z63_PIXEL_IDLE_ACK UINT32_C(0x50584944)
static inline int z63_pixel_list_row(const FxZ63Menu2Slot *sl, uint32_t owner) {
    return owner && sl->owner == owner && sl->place == FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x33bu) &&
           sl->control == FX_Z63_MENU2_CONTROL_LIST && !memcmp(sl->id, "pxshift.retouch", sizeof("pxshift.retouch"));
}

static inline uint32_t z63_pixel_list(FxZ63FeatureState *fs) {
    if ((fs->pixel_ticket & 3u) != PX_STARTED || fs->pixel_timeout) return Z63_MENU2_SLOTS;
    uint32_t owner = atomic_load(&fs->pixel_slot);
    for (uint32_t i = fs->menu2.catalog_count; owner && i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (sl->in_use && sl->visible && sl->enabled && sl->list_total && z63_pixel_list_row(sl, owner)) return i;
    }
    return Z63_MENU2_SLOTS;
}

/* Nonblocking snapshot. The loader must exclude new work before committing STOP. */
int fx_z63_pixel_idle(FxPortState *s);
FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t group, uint32_t id);
void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page);
void fx_z63_flush_pending_open(FxPortState *s);
int fx_z63_bind_tone_lut_own_page(FxZ63FeatureState *fs, const FxNativePage *cur);
int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled);
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot);

#endif
