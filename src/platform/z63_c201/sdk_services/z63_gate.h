#ifndef FENESTRA_Z63_SDK_GATE_H
#define FENESTRA_Z63_SDK_GATE_H

#include "../port.h"

/*
 * z63.gate SDK service: GET/SET/PERSIST/RESTORE_FACTORY wrappers around
 * fenestra_gate. Callers pass a FxZ63PortState plus feature id codes; no
 * bare addresses are exposed to EL0. PERSIST (fx_z63_fenestra_gate_boot's
 * GATE.CFG re-save path runs only from boot; the service-level PERSIST
 * entry is the only write trigger modules can reach) is rejected before
 * APP_READY per the hard rule "no card I/O before APP_READY".
 */
int z63_svc_gate_get(FxZ63PortState *port, uint32_t id_code);
int z63_svc_gate_set(FxZ63PortState *port, uint32_t id_code, int on);
int z63_svc_gate_persist(FxZ63PortState *port);
int z63_svc_gate_restore_factory(FxZ63PortState *port);

#endif
