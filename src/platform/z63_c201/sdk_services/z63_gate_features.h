#ifndef FENESTRA_Z63_GATE_FEATURES_H
#define FENESTRA_Z63_GATE_FEATURES_H

#include "../port.h"
#include "z63_extension_gate.h"

/*
 * Privileged per-feature arm/rollback/reset callbacks used behind the
 * z63.gate adapter. Switch policy/defaults/config linkage live in the
 * M6GA-Plugins cfgmenu policy layer; this layer only executes the Port
 * hardware-safe side effects selected by the fixed-payload gate boundary.
 */
int z63_gate_feature_arm(void *ctx, const z63_extension_desc_t *desc);
int z63_gate_feature_rollback(void *ctx, const z63_extension_desc_t *desc);
int z63_gate_feature_reset(void *ctx, const z63_extension_desc_t *desc);
int z63_gate_r3d_apply(FxZ63PortState *port, int enable);

#endif /* FENESTRA_Z63_GATE_FEATURES_H */
