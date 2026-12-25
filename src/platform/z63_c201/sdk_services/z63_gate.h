#ifndef FENESTRA_Z63_SDK_GATE_H
#define FENESTRA_Z63_SDK_GATE_H

#include "../port.h"
#include "../save_diag.h"
#include "z63_gate_ops.h"
#include <stddef.h>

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
void z63_svc_gate_publish_setting(uint32_t key, uint32_t value);
int z63_svc_gate_take_event(uint32_t *sequence, uint32_t *kind,
                            uint32_t *key, uint32_t *value);

#define Z63_GATE_RECORD_BYTES 24u
/* GATE.CFG bits follow z63_feature_catalog registration order. Developer Mode
 * (debug_bridge + card_write) is strictly session-only and never restored on boot. */
#define Z63_GATE_BIT_DEBUG_BRIDGE (UINT64_C(1) << 21)
#define Z63_GATE_BIT_CARD_WRITE (UINT64_C(1) << 30)
#define Z63_GATE_VOLATILE_DEV_MASK (Z63_GATE_BIT_DEBUG_BRIDGE | Z63_GATE_BIT_CARD_WRITE)
int z63_gate_record_encode(int master_on, uint64_t enabled_mask,
                           uint8_t out[Z63_GATE_RECORD_BYTES]);
int z63_gate_record_decode(const uint8_t *raw, size_t bytes,
                           int *out_master_on, uint64_t *out_enabled_mask);
void z63_gate_sync_port_mirrors(FxZ63PortState *port);
void z63_gate_diag_set(uint32_t step, uint32_t rc, uint32_t bytes);
FxZ63SaveDiag *z63_gate_diag_record(void);

#endif
