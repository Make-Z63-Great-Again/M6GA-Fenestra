#ifndef FENESTRA_Z63_SDK_DEHAZE_H
#define FENESTRA_Z63_SDK_DEHAZE_H

#include "fenestra.h"
#include "fenestra_z63_sdk.h"

/*
 * z63.dehaze Port primitives. The WLM owns the arm/select/rollback state
 * machine, strength cycling and menu text; these functions only expose
 * C2.01 preimages and the single pinned stock setting.
 */
#define FX_Z63_DEHAZE_PICTURE_CONTROL_KEY UINT32_C(0x05000590)
#define FX_Z63_DEHAZE_STRENGTH_OFF 0u
#define FX_Z63_DEHAZE_STRENGTH_LOW 1u
#define FX_Z63_DEHAZE_STRENGTH_MEDIUM 2u
#define FX_Z63_DEHAZE_STRENGTH_HIGH 3u

FxResult fx_z63_dehaze_preimage_check(void);
FxResult z63_svc_dehaze_preimage_check(void);
int z63_svc_dehaze_setting_preimage_ok(void);
uint32_t z63_svc_dehaze_setting_get(void);
void z63_svc_dehaze_setting_write(uint32_t value,uint32_t *set_result,uint32_t *readback);
void z63_svc_dehaze_attach(void);
void z63_svc_dehaze_detach(void);
void z63_svc_dehaze_report(const FxZ63DehazeReport *);
uint32_t z63_svc_dehaze_take_toggle(void);
int fx_z63_dehaze_request_toggle(void);
uint32_t fx_z63_dehaze_strength(void);
const char *fx_z63_dehaze_route(void);
void fx_z63_dehaze_diag(int *preimage,int *provider,int *error,
                        uint32_t *strength,const char **route);
void fx_z63_dehaze_reset(void);

#endif
