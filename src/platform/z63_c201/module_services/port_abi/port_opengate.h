/* "z63.opengate" version 2 ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/opengate/include/fenestra_opengate_service.h
 * and fenestra_z63_sdk.h byte-for-byte. No firmware address or pointer ever
 * crosses this wire ABI. */
#ifndef PORT_OPENGATE_H
#define PORT_OPENGATE_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_native_menu.h"

#define FX_Z63_OPENGATE_BINDING   "z63.opengate"
#define FX_Z63_OPENGATE_VERSION   2u

enum {
    FX_Z63_OPENGATE_STATUS         = 0u,
    FX_Z63_OPENGATE_SELECT         = 1u,
    FX_Z63_OPENGATE_CLEAR          = 2u,
    FX_Z63_OPENGATE_FILE_ALLOWED   = 3u,
    FX_Z63_OPENGATE_RECORD_HEIGHT  = 4u,
    FX_Z63_OPENGATE_PRORES_ROW_BPS = 5u,
    FX_Z63_OPENGATE_POLICY         = 6u
};

#define FX_Z63_OG_FILE_H265_8BIT  2u
#define FX_Z63_OG_FILE_H265_10BIT 3u
#define FX_Z63_OG_FILE_PRORES_422 4u
#define FX_Z63_OG_FILE_PRORES_RAW 5u
#define FX_Z63_OG_FILE_NRAW       6u

#define FX_Z63_OG_KIND_OFF        0u
#define FX_Z63_OG_KIND_H265       2u
#define FX_Z63_OG_KIND_4K         4u
#define FX_Z63_OG_KIND_6K         6u

#define FX_Z63_OG_RATE_59_94      4u
#define FX_Z63_OG_RATE_50         5u
#define FX_Z63_OG_RATE_30         6u
#define FX_Z63_OG_RATE_25         7u
#define FX_Z63_OG_RATE_24         8u

#define FX_Z63_OG_FRAME_ROWS      127u

typedef struct {
    uint16_t index, twin_index, expected_id, twin_id, text_id, pad;
} FxZ63OpenGateRowMap;

typedef struct {
    uint16_t w, h, x0, y0, x1, y1, ny0, ny1;
} FxZ63OpenGateAfBound;

typedef struct {
    uint32_t file_h265_8, file_h265_10;
    uint32_t file_prores_422, file_prores_raw, file_nraw;
    uint32_t movie_ready, pipe_running, pipe_class_first, pipe_class_last;
    uint32_t prores_422_base, prores_raw_base, prores_request_span;
    uint32_t plan_area, plan_6k_mask, plan_4k_mask;
    uint32_t select_always_mask, select_ext_mask, select_ext_min;
    uint32_t select_ext_areas_mask, select_noext_area4_mask;
    uint32_t select_area4_mask, select_area45_mask;
    uint32_t select_flags_mask, select_fallback_max_area;
    uint32_t classify_in0, classify_first, classify_last, classify_mode;
    uint32_t frame8_first, frame8_last, frame10_first, frame10_last, frame_add;
    uint32_t rate_nraw_6k_mask, rate_nraw_4k_mask;
    uint32_t rate_p422_6k_mask, rate_p422_4k_mask;
    uint32_t rate_praw_6k_mask, rate_praw_4k_mask;
    uint32_t rate_h265_mask;
    uint32_t prores_geom[4][3];
    uint32_t af_6k_mask, af_4k_mask;
    FxZ63OpenGateAfBound af_bounds[3];
    uint32_t frame_map_count;
    FxZ63OpenGateRowMap frame_maps[14];
    uint32_t reserved[4];
} FxZ63OpenGatePolicy;

typedef struct {
    uint32_t expected_revision;
    FxZ63OpenGatePolicy p;
} FxZ63OpenGatePolicySet;

typedef struct { uint32_t file_type, kind, rate, reserved; } FxZ63OpenGateSelect;
typedef struct { uint32_t file_type, kind, reserved, open_height; } FxZ63OpenGateHeight;
typedef struct { uint32_t file_type, kind; uint32_t bps[2]; } FxZ63OpenGateRowBps;
typedef struct {
    uint32_t file_type, allowed, kind, rate;
    uint32_t plan_kind, latched_file_type, reserved, revision;
} FxZ63OpenGateStatus;

_Static_assert(sizeof(FxZ63OpenGatePolicySet) <= 768u,
               "Z63 Open Gate policy fits one exchange");
_Static_assert(sizeof(FxZ63OpenGateSelect) == 16u, "Z63 Open Gate select ABI");
_Static_assert(sizeof(FxZ63OpenGateHeight) == 16u, "Z63 Open Gate height ABI");
_Static_assert(sizeof(FxZ63OpenGateRowBps) == 16u, "Z63 Open Gate row ABI");
_Static_assert(sizeof(FxZ63OpenGateStatus) == 32u, "Z63 Open Gate status ABI");

/* Optional callbacks decoupling z63.opengate from nraw_tier, prores,
 * record_hook and native menu registration. Every field is optional; NULL
 * selects a safe default (no H.265 open-gate active, recording busy via
 * recording_state, no menu page override). */
typedef FxNativePage *(*FxZ63OpenGatePageOverrideFn)(uint32_t page_id);

typedef struct {
    int (*record_h265_active)(void);
    int (*record_busy)(void);
    uint32_t (*menu_file_type)(void);
    int (*feature_allowed)(uint32_t file_type);
    int (*register_page_override)(uint32_t page_id, FxZ63OpenGatePageOverrideFn fn);
    FxNativePage *(*page_original)(uint32_t group, uint32_t page_id);
    void *(*alloc)(uint32_t bytes);
    void (*prores_row_notify)(uint32_t file_type, uint32_t kind,
                              uint64_t num, uint64_t den);
} FxZ63OpenGateCallbacks;

typedef struct {
    uint32_t prores_row_hits;
    uint32_t prores_container_hits;
    uint32_t revision;
    uint32_t policy_valid;
    uint32_t policy_detached;
    uint32_t latched_kind;
    uint32_t latched_file_type;
    uint32_t plan_mode;
} FxZ63OpenGateDiag;

void fx_z63_opengate_set_callbacks(const FxZ63OpenGateCallbacks *cbs);
void fx_z63_opengate_diag(FxZ63OpenGateDiag *out);
void fx_z63_opengate_classify_diag(uint32_t out[5]);

uint32_t fx_z63_opengate_routes_check(int32_t *detail);
uint32_t fx_z63_opengate_policy_revision(void);
int fx_z63_opengate_policy_snapshot(FxZ63OpenGatePolicy *out);
int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate);

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind);
int fx_z63_opengate_fix_nraw_header(uintptr_t buffer, uint32_t kind);
int fx_z63_opengate_fix_nraw_header_bytes(uintptr_t buffer, uint32_t bytes, uint32_t kind);
int fx_z63_opengate_sync(uint32_t kind);
uint32_t fx_z63_opengate_plan_kind(void);
int fx_z63_opengate_slots_allow(uint32_t kind);
uint32_t fx_z63_opengate_latched_file_type(void);
int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num, uint64_t *den);
int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height);
uint64_t fx_z63_opengate_value(uint32_t stock, uint32_t open, uint32_t size);

/* Frame menu & geometry route targets (opengate_svc.c). */
uint64_t fx_z63_frame_row_state(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_frame_cursor(uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_frame_mark(uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_frame_select(uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_plan(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_nraw_header(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_prores_container(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_prores_raw_container(uint64_t, uint64_t, uint64_t, uint64_t,
                                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_replan(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_dims(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_sens(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_eb40(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_ebc0(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_ec38(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_leaf_ee00(uint64_t, uint64_t, uint64_t, uint64_t,
                                   uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_opengate_classify(uint64_t, uint64_t, uint64_t, uint64_t,
                                  uint64_t, uint64_t, uint64_t, uint64_t);

/* AF / zoom / display / lit route targets (opengate_af.c). */
uint64_t fx_z63_af_family(uint64_t, uint64_t, uint64_t, uint64_t,
                          uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_area(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_grid(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_zoom(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_bounds(uint64_t, uint64_t, uint64_t, uint64_t,
                          uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_disp(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_af_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                       uint64_t, uint64_t, uint64_t, uint64_t);

/* Host-fixture redirection base (always 0 on target). */
extern uintptr_t fx_z63_opengate_host_base;

#endif
