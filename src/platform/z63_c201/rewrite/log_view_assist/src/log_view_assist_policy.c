/* Which display set to use. No addresses, no state. */
#include "log_view_assist.h"

const RwvaSet *rwva_find(uint32_t log_type, uint32_t screen) {
    if (screen >= RWVA_SCREENS) return 0;
    switch (log_type) {
    case RWVA_LOG_SLOG3:   return &rwva_tables[screen][0];
    case RWVA_LOG_LOG3G10: return &rwva_tables[screen][1];
    default:               return 0;
    }
}

const void *rwva_record(const RwvaSet *set, uint32_t kind) {
    if (!set) return 0;
    switch (kind) {
    case RWVA_MATRIX:  return &set->matrix;
    case RWVA_CURVE_A: return &set->curve_a;
    case RWVA_CURVE_B: return &set->curve_b;
    default:           return 0;
    }
}

const void *rwva_select(uint32_t log_type, uint32_t screen, uint32_t kind) {
    return rwva_record(rwva_find(log_type, screen), kind);
}

const RwvaSet *rwva_choose(const RwvaInputs *in) {
    if (in->scene == RWVA_SCENE_PHOTO) return in->user;      /* never our tables in photo view */
    if (in->scene != RWVA_SCENE_VIDEO || in->view_assist != 1u) return 0;
    if (in->user) return in->user;
    return in->enabled == 1u ? rwva_find(in->log_type, in->screen) : 0;
}
