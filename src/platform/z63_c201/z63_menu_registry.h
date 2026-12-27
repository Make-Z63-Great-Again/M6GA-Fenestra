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

#endif
