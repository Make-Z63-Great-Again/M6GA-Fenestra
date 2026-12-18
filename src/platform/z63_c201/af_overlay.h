#ifndef FENESTRA_Z63_AF_OVERLAY_H
#define FENESTRA_Z63_AF_OVERLAY_H

#include <stdint.h>
#include "af_codec_gate_core.h"

struct FxZ63PortState;

#define FX_Z63_AF_OVERLAY_FEATURE_ID "af_subject_overlay"

int fx_z63_af_overlay_allowed(const struct FxZ63PortState *);
int fx_z63_af_overlay_active(const struct FxZ63PortState *);
int fx_z63_af_overlay_select(struct FxZ63PortState *, uint32_t on);
void fx_z63_af_overlay_rollback(struct FxZ63PortState *);
afcg_result fx_z63_af_overlay_apply(struct FxZ63PortState *,
                                    const afcg_request *, const afcg_evidence *);
afcg_result fx_z63_af_overlay_refresh(struct FxZ63PortState *,
                                      const afcg_evidence *);
afcg_reason fx_z63_af_overlay_reason(const struct FxZ63PortState *);
uint32_t fx_z63_af_overlay_gate_context(uint32_t focus_mode, void *out);

/* C2.01 stock tails, supplied by defsym stubs on target and host fixtures. */
uint32_t fx_z63_af_overlay_stock_context(uint32_t focus_mode, void *out);
uint32_t fx_z63_af_overlay_stock_setting_get(uint32_t key);

#endif
