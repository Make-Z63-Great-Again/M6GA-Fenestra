#ifndef FX_Z63_CAMERA_EVENTS_H
#define FX_Z63_CAMERA_EVENTS_H
#include "../services/camera_events/port_camera_events.h"

/* The prelink and standalone service fixtures omit directory providers. */
#if FX_Z63_SERVICE_COUNT
extern void fx_z63_events_publish(uint32_t, uint32_t, uint32_t, uint32_t) __attribute__((weak));
#define FX_Z63_NOTIFY(kind, session, key, value) do { \
    if (fx_z63_events_publish) fx_z63_events_publish((kind), (session), (key), (value)); \
} while (0)
#else
#define FX_Z63_NOTIFY(kind, session, key, value) ((void)0)
#endif
#endif
