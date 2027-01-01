#ifndef FENESTRA_Z63_PHOTO_SDR_SLOT_H
#define FENESTRA_Z63_PHOTO_SDR_SLOT_H

#include "../z63_features.h"
#include "photo_native_pages.h"
#include "../module_services/port_abi/port_photo_tools.h"
#include "fenestra_memory.h"

/* Reduced menu-only builds have no photo service. */
#pragma weak fx_z63_photo_tools_sdr_input
#pragma weak fx_z63_photo_tools_sdr_detach
#pragma weak fx_z63_photo_tools_sdr_revoke
#pragma weak fx_z63_photo_sdr_refresh

static inline int fx_z63_photo_sdr_target(const FxNativePage *page) {
    if (!page) return 0;
    if (page->identity == ((Z63_PNP_PAGE_SDR_ID << 16) | 2u)) return 1;
    if (page->identity != Z63_PNP_IDENTITY_TONE) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    return d && d->rows && d->count &&
           ((const FxNativeRow *)d->rows)[0].word[0] == Z63_TEXT_PHOTO_NATIVE_BASE + 4u;
}

static inline int fx_z63_menu2_sdr_choice(const FxZ63Menu2Slot *sl) {
    return sl->place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE &&
           sl->control == FX_Z63_MENU2_CONTROL_CHOICE && (sl->option_count == 2u || sl->option_count == 3u) &&
           !memcmp(sl->id, "phototls.sdr", sizeof("phototls.sdr"));
}

static inline int fx_z63_photo_switch(const FxZ63Menu2Slot *sl) {
    return sl->place == FX_Z63_MENU_PLACE_CAT_PHOTO &&
           sl->control == FX_Z63_MENU2_CONTROL_TOGGLE &&
           !memcmp(sl->id, "phototls.gate", sizeof("phototls.gate"));
}

static inline int fx_z63_photo_event_locked(FxZ63Menu2Slot *sl, uint32_t value) {
    /* Off takes effect before the next WLM GATE_SET. */
    if (!value && fx_z63_photo_switch(sl) && fx_z63_photo_tools_sdr_revoke)
        fx_z63_photo_tools_sdr_revoke();
    if (!fx_z63_menu2_sdr_choice(sl)) return 1;
    if (!sl->visible || !sl->enabled || value >= sl->option_count) return 0;
    if (fx_z63_photo_tools_sdr_input) fx_z63_photo_tools_sdr_input(1);
    sl->event_head = sl->event_count = 0u; /* Only the latest absolute target survives. */
    return 1;
}

#endif
