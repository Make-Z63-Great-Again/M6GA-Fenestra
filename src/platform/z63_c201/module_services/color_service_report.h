#include "color_observe.h"
#if defined(FX_FREESTANDING) && defined(__aarch64__) && defined(FX_CARD_PORT_INPUTS)
static inline void co_publish(const FxZ63VideoColorView *v) {
        CO_SET(CO_FILE, co_hash(v->file_name));
        CO_SET(CO_ERR, (v->log_error & 65535u) | (v->lut_error << 16));
        CO_SET(CO_VIEW, v->log_type | (v->curve_type << 4) | (v->lut_active << 8) |
               (v->va_active << 9) | (v->lut_size << 12) | (v->format_type << 20));
}
static inline void co_stage(uint32_t op, FxResult result) {
    if (op == FX_Z63_VIDEO_COLOR_STAGE_CURVE || op == FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST)
        CO_SET(CO_STAGE, (op << 16) | (unsigned)result);
}
static inline void co_active(const FxZ63VideoColorCommit *commit) {
    CO_SET(CO_ACTIVE, 256u | commit->log_type | (commit->log_type << 4));
}
#else
#define co_publish(v) ((void)0)
#define co_stage(op, result) ((void)0)
#define co_active(c) ((void)0)
#endif
