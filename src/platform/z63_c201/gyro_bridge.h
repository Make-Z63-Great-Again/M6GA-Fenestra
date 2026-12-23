#ifndef FENESTRA_Z63_GYRO_BRIDGE_H
#define FENESTRA_Z63_GYRO_BRIDGE_H

#include <stdatomic.h>
#include <stdint.h>

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* Port-side mechanical storage for the plugin-owned Gyroflow recorder.
 * Layout stays unchanged in legacy FxZ63GyroSidecar offsets; policy lives in
 * the gyro_sidecar WLM and crosses camera.motion.gyro v1. */
#if defined(__aarch64__) || defined(FX_Z63_EMBEDDED)
#define FX_Z63_GYRO_RING_CAP 65536u
#else
/* Keep stack-based host fixtures small. The Port state is heap-backed and uses
 * the full capture window in the embedded build. */
#define FX_Z63_GYRO_RING_CAP 4096u
#endif
#define FX_Z63_GYRO_PATH_MAX 96u
#define FX_Z63_GYRO_BUF_BYTES 2048u
#define FX_Z63_GYRO_RESULT_NONE UINT32_C(0xffffffff)

typedef struct {
    uint64_t ticks;
    int16_t v[6];
    uint32_t clip;   /* the recording it belongs to */
} FxZ63GyroSample;
_Static_assert(sizeof(FxZ63GyroSample) == 24u, "gyro sample size");

typedef struct {
    _Atomic uint32_t head, tail, dropped;
    /* FX_Z63_GYRO_RING_CAP samples (1.5 MiB). Taken from the stock heap when the
     * recorder is switched on for the first time and kept from then on, because
     * the e-VR hook may still be in it when the recorder is switched off. */
    FxZ63GyroSample *_Atomic items;
} FxZ63GyroRing;

typedef struct {
    _Atomic uint32_t enabled;        /* gyro_gcsv feature armed */
    _Atomic uint32_t app_ready;      /* set only after FX_BOOT_APP_READY */
    _Atomic uint32_t capturing;      /* samples accepted into the ring */
    _Atomic uint32_t recording;      /* sidecar file open */
    _Atomic uint32_t clips_done;     /* completed clips since boot */
    _Atomic uint32_t last_result;    /* 0 OK, else stock open/write/close error */
    _Atomic uint32_t open_rc;        /* current/last clip, RESULT_NONE if untried */
    _Atomic uint32_t write_rc;       /* current/last clip, RESULT_NONE if untried */
    _Atomic uint32_t close_rc;       /* current/last clip, RESULT_NONE if untried */
    _Atomic uint32_t commit_rc;      /* temp-to-final rename result */
    _Atomic uint32_t video_start_events;
    _Atomic uint32_t video_end_events;
    _Atomic uint32_t samples;        /* samples accepted into the ring since boot */
    _Atomic uint32_t path_captured;  /* clip paths published by the open gate */
    _Atomic uint32_t rows;           /* rows written to the current/last clip */
    _Atomic uint32_t tick_hz;        /* cntfrq_el0 at the first sample */
    _Atomic uint64_t start_ticks;    /* tick the stock movie state entered live */
    _Atomic uint32_t path_seq;       /* seqlock: odd = path publish in progress */
    _Atomic uint32_t route_installed; /* static veneer verified after APP_READY */
    _Atomic uint32_t last_movie_state;
    _Atomic uint32_t last_live;
    char path[FX_Z63_GYRO_PATH_MAX]; /* legacy storage; plugin owns derived path */
    FxZ63GyroRing ring;
    int32_t fd;
    uint32_t used;
    _Alignas(8) char buf[FX_Z63_GYRO_BUF_BYTES];
} FxZ63GyroSidecar;

/* The generated Port gate reads this flag before it can enter the e-VR hook.
 * It is set only after APP_READY and a verified static veneer route. */
extern _Atomic uint32_t fx_z63_gyro_hook_armed;

/* Route gate body for stock 0x41025464 (b 0x41025488 after msg10 copied
 * the 6-axis block). `evr_obj` is x19; returns the resume address. */
uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj);
/* Capture the raw created movie path for the plugin. */
void fx_z63_gyro_note_video_open(const char *path, int created);
/* A file the camera opened itself, successful or not. It keeps the name of a
 * new video, whichever of its two ways the camera makes the file, and what the
 * status record needs. */
void fx_z63_gyro_video_opened(const char *path, uint32_t flags, int stream,
                              uint32_t result);
/* The camera closed a file of its own. The recording ends with its last one. */
void fx_z63_gyro_video_closed(uint32_t handle);

/* Startup (settings worker entry) and shutdown (worker exit). */
void fx_z63_gyro_init(struct FxZ63PortState *port);
void fx_z63_gyro_finish(struct FxZ63PortState *port);
/* Must be called by the Port only after FX_BOOT_APP_READY succeeds. */
void fx_z63_gyro_mark_app_ready(struct FxZ63PortState *port);
/* Feature arm/rollback: on = capture armed; off closes any open sidecar. It
 * stays off when there is no memory for the samples. */
void fx_z63_gyro_set_enabled(struct FxZ63PortState *port, int on);
int fx_z63_gyro_route_set(struct FxZ63PortState *port, int on);
/* QEMU/read-only diagnostics. out[0..15] is a stable scalar snapshot. */
void fx_z63_gyro_debug_snapshot(struct FxZ63PortState *port, uint32_t out[16]);
FxResult fx_z63_gyro_resource(void *context, uint32_t op, const FxNamedBinding *binding,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *request, FxServiceReply *reply);

#endif
