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

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind);
int fx_z63_opengate_fix_nraw_header(uintptr_t buffer, uint32_t kind);

#endif
