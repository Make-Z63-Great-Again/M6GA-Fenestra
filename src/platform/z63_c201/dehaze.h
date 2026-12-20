#ifndef FENESTRA_Z63_C201_DEHAZE_H
#define FENESTRA_Z63_C201_DEHAZE_H

#include "fenestra.h"

struct FxZ63PortState;

#define FX_Z63_DEHAZE_FEATURE "dehaze"

FxResult fx_z63_dehaze_preimage_check(void);
FxResult fx_z63_dehaze_arm(struct FxZ63PortState *port);
int fx_z63_dehaze_allowed(const struct FxZ63PortState *port);
void fx_z63_dehaze_diag(int *preimage, int *provider, int *error);
void fx_z63_dehaze_reset(void);

#endif
