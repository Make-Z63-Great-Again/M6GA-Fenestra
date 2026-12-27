/* Internal cross-TU interface for camera.video.r3d_ne v1 module service. */
#ifndef FX_Z63_R3D_NE_INTERNAL_H
#define FX_Z63_R3D_NE_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "r3d_ne_addrs.h"
#include "port_r3d_ne.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

int fxi_r3d_destination_available(const char *name);
uint32_t fx_z63_r3d_prepare(uint32_t writers, uint32_t mode);
uint32_t fx_z63_r3d_describe(uintptr_t object);
uint32_t fx_z63_r3d_create_path(uint32_t id, uintptr_t path);
uint32_t fx_z63_r3d_split_path(uintptr_t object, uintptr_t old_path, uintptr_t file);

#endif
