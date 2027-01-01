#ifndef FENESTRA_Z63_MENU2_PROJECTION_H
#define FENESTRA_Z63_MENU2_PROJECTION_H

#include "../z63_features.h"
#include "fenestra_memory.h"
#include "../module_services/rewrite_port.h"
#pragma weak fx_z63_video_menu_rate

#define Z63_DYNAMIC_ROW_CAP 64u
typedef struct Z63DynamicPage {
    Z63ProjectedPage projected;
    _Atomic uint32_t pixel_wait;
    uint16_t (*pixel_labels)[FX_Z63_MENU2_LIST_LABEL_UTF16];
    uintptr_t events[Z63_DYNAMIC_ROW_CAP];
    FxNativeRow rows[Z63_DYNAMIC_ROW_CAP];
} Z63DynamicPage;

static inline uint32_t z63_m2_slot_index(uint32_t text) {
    return (text - Z63_TEXT_M2_BASE) / Z63_TEXT_M2_STRIDE;
}

/* The H.265 list uses its first unused option ID for the right-aligned value. */
#define Z63_H265_VALUE 2u

/* LUT choices are asynchronous. Only LIST_SET from the plugin acknowledges a file. */
static inline int z63_lut_list(const FxZ63Menu2Slot *sl) {
    return sl->control == FX_Z63_MENU2_CONTROL_LIST &&
           sl->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
           (!memcmp(sl->id, "videocol.file", sizeof("videocol.file")) ||
            !memcmp(sl->id, "videocol.look", sizeof("videocol.look")));
}

/* Let Nikon scroll a complete LUT catalog whenever it fits the native descriptor. */
static inline uint32_t z63_list_span(const FxZ63Menu2Slot *sl) {
    return z63_lut_list(sl) && sl->list_total <= FX_NATIVE_ROWS ? FX_NATIVE_ROWS : Z63_LIST_PAGE_ITEMS;
}

/* Publish the selected rate before the GUI can report a successful pick. */
static inline int z63_list_commit(FxZ63Menu2Slot *sl, uint32_t item) {
    if (!sl->in_use || !sl->visible || !sl->enabled || item >= sl->list_total) return 0;
    if (sl->place != FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265 || !fx_z63_video_menu_rate) return 1;
    int rc = fx_z63_video_menu_rate(sl->owner, sl->generation, item);
    if (rc == FX_VIDEO_MENU_COMMITTED) sl->list_confirmed = 1u;
    return rc;
}

/* The native builder clears both cursor and first-row offset. Seed the cursor
 * on entry only. Refreshing the checkmark must leave user navigation alone. */
static inline uint16_t z63_h265_list_entry(const FxZ63Menu2State *m, uint32_t start, uint64_t *next) {
    if (m->list_m3_handle || !m->list_parent || m->list_slot_idx >= Z63_MENU2_SLOTS) return 0u;
    const FxZ63Menu2Slot *sl = &m->slots[m->list_slot_idx];
    if (sl->place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265) *next = m->list_parent;
    else if (!z63_lut_list(sl)) return 0u;
    uint32_t pick = sl->list_selected;
    if (pick >= sl->list_total || pick < start || pick - start >= z63_list_span(sl)) return 0u;
    return (uint16_t)(pick - start + (start != 0u)); /* Account for Previous on later pages. */
}

/* The catalog toggle has no options. Use two of its reserved text IDs. */
#define Z63_RETOUCH_ID UINT32_C(0x033b0002)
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
int fx_z63_flush_pending_open(FxPortState *s, int dirty);
int fx_z63_bind_tone_lut_own_page(FxZ63FeatureState *fs, const FxNativePage *cur);
int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled);
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot);

#endif
