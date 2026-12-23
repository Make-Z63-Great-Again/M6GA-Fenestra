#ifndef FENESTRA_Z63_VIDEO_PORT_H
#define FENESTRA_Z63_VIDEO_PORT_H

#include "fenestra_platform.h"

#define FX_Z63_VIDEO_DEVICE 2u
#define Z63_VIDEO_BINDING "camera.video.controls"
#define Z63_VIDEO_BINDING_VERSION 2u
#define Z63_VIDEO_MONITOR_MAX 30u

enum { Z63_VIDEO_STATUS, Z63_VIDEO_SET };
enum {
    Z63_VIDEO_RETIRED_0, /* number kept: the wire ABI counts from here */
    Z63_VIDEO_PRORES_422, Z63_VIDEO_NRAW_CROP,
    Z63_VIDEO_NRAW_BITRATE, Z63_VIDEO_RETIRED_CONTROL, Z63_VIDEO_R3D_NE,
    Z63_VIDEO_MONITOR_VOLUME, Z63_VIDEO_CONTROL_COUNT
};

/* Wire ABI shared with Z63-Ultra adapters/fenestra/video_controls.h. */
typedef struct {
    uint32_t revision, readable, writable;
    uint8_t value[Z63_VIDEO_CONTROL_COUNT];
    uint8_t reserved;
} Z63VideoStatus;

typedef struct { uint32_t expected_revision, control, value; } Z63VideoSet;

_Static_assert(sizeof(Z63VideoStatus) == 20u, "Z63 video status ABI");
_Static_assert(sizeof(Z63VideoSet) == 12u, "Z63 video set ABI");

FxResult fx_z63_video_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                               const FxServiceRequest *, FxServiceReply *);

#endif
