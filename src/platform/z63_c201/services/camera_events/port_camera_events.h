#ifndef FX_Z63_PORT_CAMERA_EVENTS_H
#define FX_Z63_PORT_CAMERA_EVENTS_H
#include <stdint.h>

#define FX_Z63_EVENTS_BINDING "camera.events"
#define FX_Z63_EVENTS_VERSION 1u

/* Both commands take no payload. Snapshot starts a new read cursor for this binding. */
enum { FX_Z63_EVENTS_SNAPSHOT, FX_Z63_EVENTS_NEXT };
enum {
    FX_Z63_EV_PREPARE = 1, FX_Z63_EV_WRITER_OPEN, FX_Z63_EV_ACTIVE,
    FX_Z63_EV_REJECT, FX_Z63_EV_DRAIN, FX_Z63_EV_ABORT, FX_Z63_EV_IDLE,
    FX_Z63_EV_SETTING, FX_Z63_EV_FILE_CREATE, FX_Z63_EV_SPLIT,
    FX_Z63_EV_PHOTO_PASS, FX_Z63_EV_MEDIA, FX_Z63_EV_VIEW, FX_Z63_EV_SWITCH,
    FX_Z63_EV_FILE_OPEN, FX_Z63_EV_FILE_CLOSE, FX_Z63_EV_FILE_WRITE,
    FX_Z63_EV_SHUTTER_KEY, FX_Z63_EV_PHOTO_REQ, FX_Z63_EV_PRECAP, FX_Z63_EV_OUTPUT
};
enum { FX_Z63_TAKE_IDLE, FX_Z63_TAKE_PREPARE, FX_Z63_TAKE_ACTIVE, FX_Z63_TAKE_FINISHING };
enum { FX_Z63_MEDIA_LOST = 1u, FX_Z63_MEDIA_FORMAT_BUSY = 2u,
       FX_Z63_MEDIA_HOLD_FILES = 4u, FX_Z63_MEDIA_HOLD_SETTINGS = 8u };
enum { FX_Z63_VIEW_UNKNOWN, FX_Z63_VIEW_PHOTO, FX_Z63_VIEW_VIDEO };

typedef struct {
    uint64_t sequence;
    uint32_t session, phase, media_flags, capacity;
    uint32_t view, kinds_mask; /* Bit (1u << kind). */
} FxZ63CameraSnapshot;

typedef struct {
    uint64_t sequence;
    uint32_t kind, session, key, value;
} FxZ63CameraEvent;

_Static_assert(sizeof(FxZ63CameraSnapshot) == 32u, "camera.events snapshot v1");
_Static_assert(sizeof(FxZ63CameraEvent) == 24u, "camera.events event v1");
#endif
