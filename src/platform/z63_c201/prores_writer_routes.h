#ifndef FENESTRA_Z63_PRO_RES_WRITER_ROUTES_H
#define FENESTRA_Z63_PRO_RES_WRITER_ROUTES_H

#include "fenestra_platform.h"
#include "port.h"

uint64_t fx_z63_prores_type_route(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7,
                                  uint64_t x8);
uint64_t fx_z63_prores_template_route(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_prores_fourcc_route(uint64_t a0);
uint64_t fx_z63_prores_nctg_route(uint64_t a0, uint64_t a1);
uint64_t fx_z63_prores_type_route_frame(const uint64_t *frame);
uint64_t fx_z63_prores_fourcc_route_frame(const uint64_t *frame);

FxResult fx_z63_prores_writer_install(FxZ63PortState *);
void fx_z63_prores_writer_probe(FxZ63PortState *);
void fx_z63_prores_writer_restore(FxZ63PortState *);
int fx_z63_prores_writer_route_available(FxZ63PortState *);

#endif
