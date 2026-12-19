#ifndef FENESTRA_Z63_ITEM51_RUNTIME_H
#define FENESTRA_Z63_ITEM51_RUNTIME_H

#include <stdint.h>
#include "lut3d.h"

struct FxZ63PortState;

#define FX_Z63_LUT3D_CFG_PATH "A:\\FENESTRA\\LUT.CFG"
#define FX_Z63_LUT3D_CFG_BYTES 152u
#define FX_Z63_LUT3D_CFG_V1_BYTES 88u

int fx_z63_item51_apply_log_type(struct FxZ63PortState *port, uint32_t type);
int fx_z63_item51_log_restore(struct FxZ63PortState *port);
int fx_z63_lut3d_scan(struct FxZ63PortState *port);
const char *fx_z63_lut3d_slot_name(const struct FxZ63PortState *port, uint32_t slot);
int fx_z63_lut3d_apply(struct FxZ63PortState *port, uint32_t slot);
int fx_z63_lut3d_apply_strength(struct FxZ63PortState *port, uint32_t strength);
int fx_z63_lut3d_apply_route(struct FxZ63PortState *port, uint32_t route);
int fx_z63_lut3d_apply_kind(struct FxZ63PortState *port, uint32_t kind);
int fx_z63_lut3d_restore(struct FxZ63PortState *port);
int fx_z63_lut3d_config_save(struct FxZ63PortState *port);
int fx_z63_lut3d_config_boot(struct FxZ63PortState *port);
int fx_z63_lut3d_pipeline_sample_q16(struct FxZ63PortState *port,
                                     uint16_t r, uint16_t g, uint16_t b,
                                     uint16_t out[3]);
int fx_z63_lut3d_preview_sample_q16(struct FxZ63PortState *port,
                                    uint16_t r, uint16_t g, uint16_t b,
                                    uint16_t out[3]);
int fx_z63_lut3d_record_sample_q16(struct FxZ63PortState *port,
                                   uint16_t r, uint16_t g, uint16_t b,
                                   uint16_t out[3]);

#endif
