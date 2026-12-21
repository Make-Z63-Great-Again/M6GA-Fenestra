#ifndef FENESTRA_Z63_OPEN_GATE_H
#define FENESTRA_Z63_OPEN_GATE_H

#include <stdint.h>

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
