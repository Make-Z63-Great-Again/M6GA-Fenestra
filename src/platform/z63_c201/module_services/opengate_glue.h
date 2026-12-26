#ifndef FX_Z63_OPENGATE_GLUE_H
#define FX_Z63_OPENGATE_GLUE_H

struct FxZ63FeatureState;
void fx_z63_opengate_init(struct FxZ63FeatureState *fs);
void fx_z63_opengate_tick(void);
int fx_z63_opengate_can_toggle(void);
int fxi_nraw_open_ready(void);

#endif
