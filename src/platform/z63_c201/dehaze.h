#ifndef FENESTRA_Z63_C201_DEHAZE_H
#define FENESTRA_Z63_C201_DEHAZE_H

#include "fenestra.h"

struct FxZ63PortState;

#define FX_Z63_DEHAZE_FEATURE "dehaze"
#define FX_Z63_DEHAZE_PICTURE_CONTROL_KEY UINT32_C(0x05000590)
#define FX_Z63_DEHAZE_STRENGTH_OFF 0u
#define FX_Z63_DEHAZE_STRENGTH_LOW 1u
#define FX_Z63_DEHAZE_STRENGTH_MEDIUM 2u
#define FX_Z63_DEHAZE_STRENGTH_HIGH 3u
#define FX_Z63_DEHAZE_STRENGTH_COUNT 4u

FxResult fx_z63_dehaze_preimage_check(void);
FxResult fx_z63_dehaze_arm(struct FxZ63PortState *port);
FxResult fx_z63_dehaze_select(struct FxZ63PortState *port, uint32_t strength);
uint32_t fx_z63_dehaze_strength(void);
const char *fx_z63_dehaze_route(void);
FxResult fx_z63_dehaze_rollback(struct FxZ63PortState *port);
int fx_z63_dehaze_allowed(const struct FxZ63PortState *port);
void fx_z63_dehaze_diag(int *preimage, int *provider, int *error,
                        uint32_t *strength, const char **route);
void fx_z63_dehaze_reset(void);

#endif
