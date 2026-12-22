#ifndef FENESTRA_Z63_OPEN_GATE_H
#define FENESTRA_Z63_OPEN_GATE_H

#include "fenestra_opengate_service.h"
#include "fenestra_platform.h"
#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

/* Appended at the tail of FxZ63PortState: the single validated Open Gate
 * policy published once by the opengate WLM. One seqlock covers the whole
 * compact policy so a hook reads either a complete policy or fails closed. */
typedef struct {
    _Atomic uint32_t sequence, valid, revision;
    _Atomic uint32_t owner, generation, detached;
    _Atomic uint64_t lease;
    _Atomic uint32_t words[sizeof(FxZ63OpenGatePolicy) / sizeof(uint32_t)];
} FxZ63OpenGateHook;

FxResult fx_z63_opengate_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                  const FxServiceRequest *, FxServiceReply *);
uint32_t fx_z63_opengate_policy_revision(struct FxZ63PortState *);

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
void fx_z63_opengate_classify_diag(uint32_t out[5]);

/* Read-only Open Gate trace for DIAG.TXT: the latched plan, the live stock
 * words it was raised against, the ten geometry table words, the sensor and
 * record copies, the classifier inputs/outputs and the adapter hit counts.
 * All fields are sampled atomically or from the fixed stock words; nothing
 * here writes camera state. */
typedef struct {
    uint32_t policy_revision, policy_ready;
    uint32_t latch, latch_file, plan_mode, rate;
    uint32_t file_type, size_slot, rate_slot;
    uint32_t movie_word, pipe_state, pipe_class;
    uint16_t sync[10];
    uint16_t sens_copy1_w, sens_copy1_rows;
    uint16_t sens_copy2_w, sens_copy2_rows, sens_copy2_rows58;
    uint16_t rec6_w, rec6_row0, rec6_row19e, rec6_row1f4;
    uint16_t rec6_blk0, rec6_blk1, rec4_blk0, rec4_blk1;
    uint32_t cls_in0, cls_in4, cls_stock, cls_out, cls_hits;
    uint32_t cls5_in0, cls5_in4, cls5_stock, cls5_out, cls5_hits;
    uint32_t cls_act_in0, cls_act_in4, cls_act_stock, cls_act_out;
    uint32_t cls_calls, cls_type5, cls_active;
    uint32_t fix_plan, fix_header, fix_sens, fix_dims;
    uint32_t prores_rows, prores_samples;
} FxZ63OpenGateDiag;

void fx_z63_opengate_diag(FxZ63OpenGateDiag *out);
uint64_t fx_z63_opengate_diag_sig(void);

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind);
int fx_z63_opengate_fix_nraw_header(uintptr_t buffer, uint32_t kind);
int fx_z63_opengate_sync(uint32_t kind);
uint32_t fx_z63_opengate_plan_kind(void);
int fx_z63_opengate_slots_allow(uint32_t kind);
uint32_t fx_z63_opengate_latched_file_type(void);
int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num, uint64_t *den);
int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height);
uint64_t fx_z63_opengate_value(uint32_t stock, uint32_t open, uint32_t size);
/* opengate_af.c: AF, zoom, display size and lit points under the latched
 * N-RAW open-gate plan. */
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
/* Non-zero only in host fixtures: redirects the fixed stock span
 * 0xA02980000..0xA04B00000 into a private buffer at
 * base + (address - 0xA02980000). */
extern uintptr_t fx_z63_opengate_host_base;

#endif
