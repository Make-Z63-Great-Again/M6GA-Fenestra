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
    FX_Z63_DESQ_OFF = 0u,
    FX_Z63_DESQ_125 = 1u,
    FX_Z63_DESQ_130 = 2u,
    FX_Z63_DESQ_133 = 3u,
    FX_Z63_DESQ_150 = 4u,
    FX_Z63_DESQ_160 = 5u,
    FX_Z63_DESQ_180 = 6u,
    FX_Z63_DESQ_200 = 7u,
    FX_Z63_DESQ_COUNT = 8u,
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
enum {
    FX_Z63_NRAW_OPENGATE_OFF = 0u,
    FX_Z63_H265_OPENGATE = 2u,
    FX_Z63_NRAW_OPENGATE_4K = 4u,
    FX_Z63_NRAW_OPENGATE_6K = 6u,
};
/* Movie file types that share the Open Gate sensor geometry. The latch keeps
 * the type it was raised for so a stale N-RAW latch cannot follow a ProRes
 * recording, or the other way round. */
enum {
    FX_Z63_OPENGATE_FILE_PRORES_422 = 4u,
    FX_Z63_OPENGATE_FILE_PRORES_RAW = 5u,
    FX_Z63_OPENGATE_FILE_NRAW = 6u,
    FX_Z63_OPENGATE_FILE_H265_8BIT = 2u,
    FX_Z63_OPENGATE_FILE_H265_10BIT = 3u,
};
enum {
    FX_Z63_NRAW_RATE_59_94 = 4u,
    FX_Z63_NRAW_RATE_50 = 5u,
    FX_Z63_NRAW_RATE_30 = 6u,
    FX_Z63_NRAW_RATE_25 = 7u,
    FX_Z63_NRAW_RATE_24 = 8u,
};
#define FX_Z63_ITEM51_OG_TEXT_BASE UINT32_C(3319)
#define FX_Z63_ITEM51_OG_TEXT_COUNT 8u
#define FX_Z63_IMENU_STOCK 17u
#define FX_Z63_IMENU_MAX 25u
#ifndef FX_Z63_OPEN_GATE_50P
#define FX_Z63_OPEN_GATE_50P 0
#endif

typedef struct {
    _Atomic uint32_t master;
    _Atomic uint32_t desqueeze;
    _Atomic uint32_t h265_tier, h265_selected;
    _Atomic uint32_t nraw_tier, nraw_selected;
    _Atomic uint32_t thermal_policy;
    _Atomic uint32_t allowed;
    _Atomic uint32_t nlog_nr, nlog_nr_selected;
    _Atomic uint32_t nlog_nr_saved, nlog_nr_saved_valid;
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
    /* 3:2 view state of an H.265 open-gate recording (see desqueeze.c). */
    _Atomic uint32_t h265_view;
    _Atomic uint32_t blacklevel_stills;
    _Atomic uint32_t af_overlay;
    _Atomic uint32_t opengate_kind, opengate_rate;
    _Atomic uint32_t opengate_file_type;
    /* DIAG counters: ProRes rate rows and sample descriptions rewritten. */
    _Atomic uint32_t prores_og_row_hits, prores_og_container_hits;
    _Atomic uint32_t opengate_50p_qualified;
    /* Plan latch: the kind every geometry reader uses. Written only where stock
     * re-plans (the live-view applier) or the plan post-fix lowers it, never from
     * the live menu choice. See opengate.c for the reader rule. */
    _Atomic uint32_t opengate_latch, opengate_plan_mode;
    _Atomic uint32_t imenu_cur, imenu_next, imenu_dir;
    uint32_t imenu_ready, imenu_count;
    uint16_t imenu_icons_high[FX_Z63_IMENU_MAX];
    uint16_t imenu_icons_normal[FX_Z63_IMENU_MAX];
    uint32_t imenu_conditions[FX_Z63_IMENU_MAX];
    uint32_t imenu_labels[FX_Z63_IMENU_MAX];
} FxZ63Item51;

static inline void fx_z63_item51_init(FxZ63Item51 *state) {
    if (!state) return;
    state->imenu_ready = 0u;
    state->imenu_count = 0u;
    for (uint32_t i = 0u; i < FX_Z63_IMENU_MAX; ++i) {
        state->imenu_icons_high[i] = 0u;
        state->imenu_icons_normal[i] = 0u;
        state->imenu_conditions[i] = 0u;
        state->imenu_labels[i] = 0u;
    }
    atomic_init(&state->master, FX_Z63_MASTER_OFF);
    atomic_init(&state->desqueeze, FX_Z63_DESQ_OFF);
    atomic_init(&state->h265_tier, 0u);
    atomic_init(&state->h265_selected, 0u);
    atomic_init(&state->nraw_tier, 3u);
    atomic_init(&state->nraw_selected, 0u);
    atomic_init(&state->thermal_policy, FX_Z63_THERMAL_POLICY_STOCK);
    atomic_init(&state->allowed, 0u);
    atomic_init(&state->nlog_nr, FX_Z63_NLOG_NR_OFF);
    atomic_init(&state->nlog_nr_selected, 0u);
    atomic_init(&state->nlog_nr_saved, 0u);
    atomic_init(&state->nlog_nr_saved_valid, 0u);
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
    atomic_init(&state->last_mask_ratio, FX_Z63_DESQ_OFF);
    atomic_init(&state->window_rows, 0u);
    atomic_init(&state->h265_view, 0u);
    atomic_init(&state->blacklevel_stills, 0u);
    atomic_init(&state->af_overlay, 0u);
    atomic_init(&state->opengate_kind, FX_Z63_NRAW_OPENGATE_OFF);
    atomic_init(&state->opengate_rate, 0u);
    atomic_init(&state->opengate_file_type, FX_Z63_OPENGATE_FILE_NRAW);
    atomic_init(&state->prores_og_row_hits, 0u);
    atomic_init(&state->prores_og_container_hits, 0u);
    atomic_init(&state->opengate_50p_qualified, FX_Z63_OPEN_GATE_50P ? 1u : 0u);
    atomic_init(&state->opengate_latch, FX_Z63_NRAW_OPENGATE_OFF);
    atomic_init(&state->opengate_plan_mode, 0u);
    atomic_init(&state->imenu_cur, UINT32_MAX);
    atomic_init(&state->imenu_next, UINT32_MAX);
    atomic_init(&state->imenu_dir, 0u);
}
int fx_z63_item51_master(const FxZ63Item51 *);
int fx_z63_item51_feature_allowed(const FxZ63Item51 *, uint32_t);
int fx_z63_item51_record_busy(void);
int fx_z63_item51_toggle_master(struct FxZ63PortState *);
int fx_z63_item51_select_h265(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_nraw(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_select_desqueeze(struct FxZ63PortState *, uint32_t);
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
int fx_z63_item51_set_thermal_policy(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_cycle_thermal_policy(struct FxZ63PortState *);
void fx_z63_item51_reset_thermal_policy(struct FxZ63PortState *);
int fx_z63_item51_select_af_overlay(struct FxZ63PortState *, uint32_t);
int fx_z63_item51_qualify_opengate_50p(struct FxZ63PortState *, int);
int fx_z63_item51_opengate_available(const struct FxZ63PortState *, uint32_t file_type);
int fx_z63_opengate_file_supported(uint32_t file_type);
int fx_z63_item51_opengate_kind_allowed(uint32_t file_type, uint32_t kind);
int fx_z63_item51_opengate_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate);
int fx_z63_item51_select_opengate(struct FxZ63PortState *, uint32_t, uint32_t);
int fx_z63_item51_select_opengate_for_file(struct FxZ63PortState *, uint32_t, uint32_t,
                                           uint32_t);
int fx_z63_item51_choose_opengate_row(struct FxZ63PortState *, uint32_t, uint32_t);
void fx_z63_item51_clear_opengate(struct FxZ63PortState *);
int fx_z63_item51_h265_tier(const struct FxZ63PortState *, uint32_t *);
int fx_z63_item51_nraw_tier(const struct FxZ63PortState *, uint32_t *);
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
uint32_t fx_z63_item51_desq_ratio(const struct FxZ63PortState *);
uint32_t fx_z63_item51_blacklevel_stills(const struct FxZ63PortState *);
uint32_t fx_z63_item51_af_overlay(const struct FxZ63PortState *);
int fx_z63_item51_opengate(const struct FxZ63PortState *, uint32_t, uint32_t *, uint32_t *);
int fx_z63_item51_opengate_row_allowed(const struct FxZ63PortState *, uint32_t, uint32_t);
uint32_t fx_z63_item51_opengate_row_id(uint32_t, uint32_t);
uint32_t fx_z63_item51_opengate_imenu_slot(uint32_t, uint32_t);
int fx_z63_item51_opengate_from_imenu(uint32_t, uint32_t *, uint32_t *);
int fx_z63_imenu_build(FxZ63Item51 *, const uint16_t *, const uint16_t *,
                       const uint32_t *, const uint32_t *);

#endif
