#ifndef FENESTRA_Z63_ITEM51_H
#define FENESTRA_Z63_ITEM51_H

#include <stdatomic.h>
#include <stdint.h>
#include "lut3d.h"

struct FxZ63PortState;

enum {
    FX_Z63_THERMAL_POLICY_STOCK = 0u,
    FX_Z63_THERMAL_POLICY_WARN_ONLY = 1u,
    FX_Z63_THERMAL_POLICY_SAFE_STOP = 2u,
    FX_Z63_THERMAL_POLICY_COUNT = 3u,
};
enum {
    FX_Z63_MASTER_OFF = 0u,
    FX_Z63_MASTER_ON = 1u,
};
enum {
    FX_Z63_NLOG_NR_OFF = 0u,
    FX_Z63_NLOG_NR_LOW = 1u,
    FX_Z63_NLOG_NR_NORMAL = 2u,
    FX_Z63_NLOG_NR_HIGH = 3u,
    FX_Z63_NLOG_NR_COUNT = 4u,
};
enum {
    FX_Z63_LOG_NLOG = 0u,
    FX_Z63_LOG_SLOG3 = 1u,
    FX_Z63_LOG_LOG3G10 = 2u,
    FX_Z63_LOG_COUNT = 3u,
};
enum {
    FX_Z63_VIEW_ASSIST_OFF = 0u,
    FX_Z63_VIEW_ASSIST_ON = 1u,
    FX_Z63_VIEW_ASSIST_COUNT = 2u,
};
enum {
    FX_Z63_ITEM51_ALLOW_NLOG_NR = 1u << 0,
    FX_Z63_ITEM51_ALLOW_LOG_TYPE = 1u << 1,
    FX_Z63_ITEM51_ALLOW_VIEW_ASSIST = 1u << 2,
    FX_Z63_ITEM51_ALLOW_LUT3D = 1u << 3,
    FX_Z63_ITEM51_ALLOW_LOG_ALL = FX_Z63_ITEM51_ALLOW_NLOG_NR |
                                 FX_Z63_ITEM51_ALLOW_LOG_TYPE |
                                 FX_Z63_ITEM51_ALLOW_VIEW_ASSIST |
                                 FX_Z63_ITEM51_ALLOW_LUT3D,
};
typedef struct {
    _Atomic uint32_t master;
    _Atomic uint32_t desqueeze;
    _Atomic uint32_t nraw_tier;
    _Atomic uint32_t thermal_policy;
    _Atomic uint32_t allowed;
    _Atomic uint32_t nlog_nr, nlog_nr_selected;
    _Atomic uint32_t log_type, log_type_selected;
    _Atomic uint32_t view_assist, view_assist_selected;
    _Atomic uint32_t view_assist_saved, view_assist_saved_valid;
    _Atomic uint32_t view_assist_lut_saved, view_assist_lut_saved_valid;
    _Atomic uint32_t lut3d_slot, lut3d_selected, lut3d_name_count;
    _Atomic uint32_t lut3d_file_count, lut3d_page;
    _Atomic uint32_t lut3d_slots[FX_Z63_LOG_COUNT];
    _Atomic uint32_t lut3d_file_idx[FX_Z63_LOG_COUNT];
    _Atomic uint32_t lut3d_kind_mask;
    _Atomic uint32_t lut3d_strength, lut3d_route;
    _Atomic uint32_t lut3d_photo_log;
    char lut3d_name[FX_Z63_LUT3D_SLOTS][FX_Z63_LUT3D_NAME_MAX];
    uint8_t lut3d_file_src[FX_Z63_LUT3D_MAX_FILES];
    char lut3d_file_name[FX_Z63_LUT3D_MAX_FILES][FX_Z63_LUT3D_FILE_NAME_MAX];
    _Atomic uint32_t last_mask_ratio;
    _Atomic uint64_t window_rows;
    _Atomic uint32_t blacklevel_stills;
    _Atomic uint32_t af_overlay;
} FxZ63Item51;

static inline void fx_z63_item51_init(FxZ63Item51 *state) {
    if (!state) return;
    atomic_init(&state->master, FX_Z63_MASTER_OFF);
    atomic_init(&state->desqueeze, 0u);
    atomic_init(&state->nraw_tier, 3u);
    atomic_init(&state->thermal_policy, FX_Z63_THERMAL_POLICY_STOCK);
    atomic_init(&state->allowed, 0u);
    atomic_init(&state->nlog_nr, FX_Z63_NLOG_NR_OFF);
    atomic_init(&state->nlog_nr_selected, 0u);
    atomic_init(&state->log_type, FX_Z63_LOG_NLOG);
    atomic_init(&state->log_type_selected, 0u);
    atomic_init(&state->view_assist, FX_Z63_VIEW_ASSIST_OFF);
    atomic_init(&state->view_assist_selected, 0u);
    atomic_init(&state->view_assist_saved, 0u);
    atomic_init(&state->view_assist_saved_valid, 0u);
    atomic_init(&state->view_assist_lut_saved, 0u);
    atomic_init(&state->view_assist_lut_saved_valid, 0u);
    atomic_init(&state->lut3d_slot, FX_Z63_LUT3D_OFF);
    atomic_init(&state->lut3d_selected, 0u);
    atomic_init(&state->lut3d_name_count, 0u);
    atomic_init(&state->lut3d_file_count, 0u);
    atomic_init(&state->lut3d_page, 0u);
    for (uint32_t i = 0u; i < FX_Z63_LOG_COUNT; i++) {
        atomic_init(&state->lut3d_slots[i], FX_Z63_LUT3D_OFF);
        atomic_init(&state->lut3d_file_idx[i], FX_Z63_LUT3D_FILE_OFF);
    }
    atomic_init(&state->lut3d_kind_mask, 0u);
    atomic_init(&state->lut3d_strength, FX_Z63_LUT3D_STRENGTH_DEFAULT);
    atomic_init(&state->lut3d_route, FX_Z63_LUT3D_ROUTE_DEFAULT);
    atomic_init(&state->lut3d_photo_log, 0u);
    for (uint32_t i = 0u; i < FX_Z63_LUT3D_SLOTS; i++)
        for (uint32_t j = 0u; j < FX_Z63_LUT3D_NAME_MAX; j++)
            state->lut3d_name[i][j] = '\0';
    for (uint32_t i = 0u; i < FX_Z63_LUT3D_MAX_FILES; i++) {
        state->lut3d_file_src[i] = 0u;
        state->lut3d_file_name[i][0] = '\0';
    }
    atomic_init(&state->last_mask_ratio, 0u);
    atomic_init(&state->window_rows, 0u);
    atomic_init(&state->blacklevel_stills, 0u);
    atomic_init(&state->af_overlay, 0u);
}
int fx_z63_item51_master(const FxZ63Item51 *);
int fx_z63_item51_feature_allowed(const FxZ63Item51 *, uint32_t);
int fx_z63_item51_record_busy(void);
int fx_z63_item51_toggle_master(struct FxZ63PortState *);

int fx_z63_item51_select_nlog_nr(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_log_type(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_view_assist(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_lut3d(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_lut3d_for_log(struct FxZ63PortState *, uint32_t, uint32_t);
int fx_z63_item51_select_lut3d_strength(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_lut3d_route(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_lut3d_kind(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_lut3d_photo_log(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_blacklevel(struct FxZ63PortState *, uint32_t);
uint32_t fx_z63_item51_thermal_policy(const struct FxZ63PortState *);
int fx_z63_item51_select_af_overlay(struct FxZ63PortState *, uint32_t);

int fx_z63_item51_nlog_nr(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_log_type(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_view_assist(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_lut3d_slot(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_lut3d_slot_for_log(const struct FxZ63PortState *, uint32_t, uint32_t *);
int fx_z63_item51_lut3d_strength(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_lut3d_route(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_lut3d_kind(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_lut3d_kind_for_log(const struct FxZ63PortState *, uint32_t, uint32_t *);
int fx_z63_item51_lut3d_photo_log(const struct FxZ63PortState *, uint32_t *);
#include "menu_layout.h"

uint32_t fx_z63_item51_blacklevel_stills(const struct FxZ63PortState *);
uint32_t fx_z63_item51_af_overlay(const struct FxZ63PortState *);

#endif
