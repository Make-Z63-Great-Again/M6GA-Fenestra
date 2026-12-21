#ifndef FENESTRA_Z63_PRO_RES_WRITER_ROUTES_H
#define FENESTRA_Z63_PRO_RES_WRITER_ROUTES_H

#include "fenestra_prores_service.h"
#include "fenestra_platform.h"
#include <stdint.h>

struct FxZ63PortState;

uint32_t fx_z63_prores_writer_slot(const struct FxZ63PortState *);
void fx_z63_prores_writer_probe(struct FxZ63PortState *);
FxResult fx_z63_prores_writer_install(struct FxZ63PortState *);
void fx_z63_prores_writer_restore(struct FxZ63PortState *);
int fx_z63_prores_writer_route_available(const struct FxZ63PortState *);

uint64_t fx_z63_prores_type_route(uint64_t, uint64_t, uint64_t, uint64_t,
                                  uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_prores_template_route(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_prores_fourcc_route(uint64_t);
uint64_t fx_z63_prores_type_route_frame(const uint64_t *);
uint64_t fx_z63_prores_fourcc_route_frame(const uint64_t *);
uint64_t fx_z63_prores_nctg_route(uint64_t, uint64_t);

#endif
