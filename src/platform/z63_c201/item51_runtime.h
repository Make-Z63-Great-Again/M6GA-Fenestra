#ifndef FENESTRA_Z63_ITEM51_RUNTIME_H
#define FENESTRA_Z63_ITEM51_RUNTIME_H

#include <stdint.h>
#include "lut3d.h"

struct FxZ63PortState;

#define FX_Z63_LUT3D_CFG_PATH "A:\\FENESTRA\\LUT.CFG"
/* FXLUT3 widened the per-Log name from 31 to 63 bytes so long RED cube names
 * (e.g. RED_FilmBias_to_Rec709_BT1886.cube) persist across reboot. */
#define FX_Z63_LUT3D_CFG_NAME_MAX 64u
#define FX_Z63_LUT3D_CFG_BYTES 248u
#define FX_Z63_LUT3D_CFG_V1_BYTES 88u
#define FX_Z63_LUT3D_CFG_V2_BYTES 152u

int fx_z63_item51_apply_log_type(struct FxZ63PortState *port, uint32_t type);
int fx_z63_item51_log_restore(struct FxZ63PortState *port);
/* Last apply_log_type failure reason: 0 ok, -1 arg/busy, -2 backend,
 * -3 LUT load, -4 curve write, -5 tone write/readback, -6 LUT select,
 * -7 unsupported video format. */
int fx_z63_item51_log_last_error(void);
int fx_z63_lut3d_scan(struct FxZ63PortState *port);
uint32_t fx_z63_lut3d_file_count(const struct FxZ63PortState *port);
uint32_t fx_z63_lut3d_file_selected(const struct FxZ63PortState *port);
uint32_t fx_z63_lut3d_file_src(const struct FxZ63PortState *port, uint32_t index);
const char *fx_z63_lut3d_file_name(const struct FxZ63PortState *port, uint32_t index);
uint32_t fx_z63_lut3d_page(const struct FxZ63PortState *port);
uint32_t fx_z63_lut3d_page_count(const struct FxZ63PortState *port);
void fx_z63_lut3d_page_step(struct FxZ63PortState *port, int delta);
int fx_z63_lut3d_apply_file(struct FxZ63PortState *port, uint32_t index);
const char *fx_z63_lut3d_slot_name(const struct FxZ63PortState *port, uint32_t slot);
int fx_z63_lut3d_apply(struct FxZ63PortState *port, uint32_t slot);
int fx_z63_lut3d_apply_strength(struct FxZ63PortState *port, uint32_t strength);
int fx_z63_lut3d_apply_route(struct FxZ63PortState *port, uint32_t route);
int fx_z63_lut3d_apply_kind(struct FxZ63PortState *port, uint32_t kind);
int fx_z63_lut3d_apply_photo_log(struct FxZ63PortState *port, uint32_t on);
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
