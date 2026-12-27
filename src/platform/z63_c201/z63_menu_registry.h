#ifndef Z63_MENU_REGISTRY_H
#define Z63_MENU_REGISTRY_H
#include "z63_features.h"

static inline int id_eq(const char *a, const char *b) {
    for (uint32_t i = 0u; i < FX_Z63_MENU2_ID_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static inline int category(uint32_t place) {
    return (place >= FX_Z63_MENU_PLACE_CAT_PHOTO && place <= FX_Z63_MENU_PLACE_CAT_SYSTEM) ||
           (place >= FX_Z63_MENU_PLACE_CAT_ASSIST && place <= FX_Z63_MENU_PLACE_CAT_OTHER);
}

static inline int menu2_lock(FxZ63Menu2State *m, uint32_t spins) {
    for (uint32_t i = 0u; i < spins; ++i) {
        uint32_t zero = 0u;
        if (atomic_compare_exchange_strong_explicit(&m->lock, &zero, 1u,
                memory_order_acquire, memory_order_relaxed))
            return 1;
#ifdef FX_FREESTANDING
        (void)FX_PORT_FN(FX_PORT_TASK_DELAY, int32_t (*)(uint32_t))(1u);
#endif
    }
    return 0;
}

static inline void menu2_unlock(FxZ63Menu2State *m) {
    atomic_store_explicit(&m->lock, 0u, memory_order_release);
}

#define Z63_MENU2_SUPPORTED_PLACES ( \
    (1u << FX_Z63_MENU_PLACE_CAT_PHOTO) | \
    (1u << FX_Z63_MENU_PLACE_CAT_VIDEO) | \
    (1u << FX_Z63_MENU_PLACE_CAT_FOCUS) | \
    (1u << FX_Z63_MENU_PLACE_CAT_SYSTEM) | \
    (1u << FX_Z63_MENU_PLACE_OWN_PAGE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_SETUP) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST) | \
    (1u << FX_Z63_MENU_PLACE_RETIRED_12) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_AF_ROW) | \
    (1u << FX_Z63_MENU_PLACE_CAT_ASSIST) | \
    (1u << FX_Z63_MENU_PLACE_CAT_DEBUG) | \
    (1u << FX_Z63_MENU_PLACE_CAT_OTHER))

static inline int place_ok(const FxZ63Menu2Row *row) {
    uint32_t place = row->place;
    if (id_eq(row->id, "phototls.sdr"))
        return place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE &&
               row->control == FX_Z63_MENU2_CONTROL_CHOICE && row->option_count == 2u && row->value <= 1u;
    if (FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(place)) {
        uint32_t group = FX_Z63_MENU_PLACE_PAGE_GROUP(place);
        return group >= 1u && group <= 15u && FX_Z63_MENU_PLACE_PAGE_ID(place) != 0u;
    }
    return place > 0u && place < 32u && ((Z63_MENU2_SUPPORTED_PLACES >> place) & 1u) != 0u;
}

#endif
