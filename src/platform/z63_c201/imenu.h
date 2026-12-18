#ifndef FENESTRA_Z63_IMENU_H
#define FENESTRA_Z63_IMENU_H

#include <stdint.h>

struct FxZ63PortState;

void fx_z63_imenu_prepare(struct FxZ63PortState *);
uint64_t fx_z63_imenu_strip(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_labels(uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_dial_cur(uint64_t, uint64_t);
uint64_t fx_z63_imenu_prev(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_next(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_apply(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_match(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_bind0(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_imenu_bind1(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);

#endif
