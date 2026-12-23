#ifndef FENESTRA_RECORD_SERVICE_H
#define FENESTRA_RECORD_SERVICE_H

#include <stdint.h>

/* camera.video.record_session v2. It carried the 3:2 recording policy, which
 * this Port no longer has. STATUS answers; POLICY is accepted when size and
 * revision match and then ignored; BEGIN returns FX_CAPABILITY. The layouts
 * stay as they were so that existing plugins still attach. */
#define FX_Z63_RECORD_BINDING "camera.video.record_session"
#define FX_Z63_RECORD_VERSION 2u
#define FX_Z63_RECORD_REG_RULES 2u
#define FX_Z63_RECORD_SIZE_RULES 2u
#define FX_Z63_RECORD_HALF_RULES 4u

enum {
    FX_Z63_RECORD_STATUS = 0u,
    FX_Z63_RECORD_BEGIN = 1u,
    FX_Z63_RECORD_STOP = 2u,
    FX_Z63_RECORD_POLICY = 3u,
};
enum {
    FX_Z63_RECORD_IDLE = 0u,
    FX_Z63_RECORD_ARMED,
    FX_Z63_RECORD_ACTIVE,
    FX_Z63_RECORD_STOPPING,
    FX_Z63_RECORD_FAULT,
};
enum {
    FX_Z63_RECORD_KIND_NONE = 0u,
    FX_Z63_RECORD_KIND_H265,
    FX_Z63_RECORD_KIND_NRAW,
};

typedef struct {
    uint32_t expected_revision;
    uint32_t stock_slot, open_slot, stock_count, open_count;
    uint32_t stock_header, handle_tag, handle_index_max;
    uint32_t file_type_h265, file_type_h26510, uhd_size, rate_first, rate_last;
    uint32_t mode_explicit, opengate_kind, auto_enabled, stage_reject, kind_h265;
    uint32_t pair_key, pair_open[2];
    uint32_t reg_in_size[FX_Z63_RECORD_REG_RULES];
    uint32_t reg_in_half[FX_Z63_RECORD_REG_RULES];
    uint32_t reg_in_rows[FX_Z63_RECORD_REG_RULES];
    uint32_t reg_out_size[FX_Z63_RECORD_REG_RULES];
    uint32_t reg_out_half[FX_Z63_RECORD_REG_RULES];
    uint32_t reg_out_rows[FX_Z63_RECORD_REG_RULES];
    uint32_t bld_rows_low[2], bld_rows_high;
    uint32_t bld_size_in[FX_Z63_RECORD_SIZE_RULES];
    uint32_t bld_size_out[FX_Z63_RECORD_SIZE_RULES];
    uint32_t bld_half_in[FX_Z63_RECORD_HALF_RULES];
    uint32_t bld_half_out[FX_Z63_RECORD_HALF_RULES];
    uint32_t bld_rows_out, bld_rows_out_low, bld_extra_in, bld_extra_out;
    uint32_t stop_open_arg, stop_stock_arg, stop_surface_rows;
    uint32_t geom_width, geom_height_in, geom_height_out;
    uint32_t geom_sel_idx, geom_default_idx;
    uint32_t rate_k0, rate_k1_max, rate_k2, rate_in_rows, rate_out_rows;
    uint32_t nctg_mode, nctg_proxy, nctg_in, nctg_out;
    uint32_t reserved[4];
} FxZ63RecordPolicySet;

typedef struct {
    uint32_t phase, token, handle, slot, count, cfg_lo, cfg_hi, result;
    uint32_t revision, bound, active, reserved;
} FxZ63RecordStatus;

_Static_assert(sizeof(FxZ63RecordPolicySet) == 292u,
               "Z63 record policy ABI");
_Static_assert(sizeof(FxZ63RecordStatus) == 48u, "Z63 record status ABI");

#endif
