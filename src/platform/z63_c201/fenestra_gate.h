#ifndef FENESTRA_Z63_FENESTRA_GATE_H
#define FENESTRA_Z63_FENESTRA_GATE_H

#include "port.h"

#define FX_Z63_MODULES_CFG_MAGIC "FXMC"
#define FX_Z63_MODULES_CFG_VERSION 1u
#define FX_Z63_MODULES_CFG_HEADER_BYTES 20u

int fx_z63_fenestra_gate_boot(FxZ63PortState *port);
int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *port);
int fx_z63_fenestra_gate_r3d_clear(FxZ63PortState *port);
int fx_z63_fenestra_gate_r3d_restore(FxZ63PortState *port);
int fx_z63_fenestra_gate_set_master(FxZ63PortState *port, int on);
int fx_z63_fenestra_gate_set_feature(FxZ63PortState *port, uint32_t id_code, int on);
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *port, uint32_t id_code);
int fx_z63_fenestra_gate_module_eligible(const FxZ63PortState *port, uint32_t id_code);
int fx_z63_fenestra_gate_restore_factory(FxZ63PortState *port);
int fx_z63_fenestra_gate_dispatch(FxZ63PortState *port, void *row_handle,
                                  uint32_t event, uint32_t value);
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id);

#endif
