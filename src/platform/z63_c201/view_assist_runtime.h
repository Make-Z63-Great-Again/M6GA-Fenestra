#ifndef FENESTRA_Z63_VIEW_ASSIST_RUNTIME_H
#define FENESTRA_Z63_VIEW_ASSIST_RUNTIME_H

#include <stdint.h>

struct FxZ63PortState;

#define FX_Z63_VIEW_ASSIST_KEY UINT32_C(0x06001862)

int fx_z63_item51_apply_view_assist(struct FxZ63PortState *port, uint32_t enabled);
int fx_z63_view_assist_restore(struct FxZ63PortState *port);
int fx_z63_view_assist_lut_sync(struct FxZ63PortState *port, uint32_t enabled);
int fx_z63_view_assist_lut_restore(struct FxZ63PortState *port);
uint64_t fx_z63_view_assist_matrix_table(void);
uint64_t fx_z63_view_assist_curve_table(void);
uint64_t fx_z63_view_assist_curve_a_table(void);
int fx_z63_view_assist_decode_curve33(uint32_t log_type, uint16_t out[33]);
void fx_z63_view_assist_lut_invalidate(void);

#endif
