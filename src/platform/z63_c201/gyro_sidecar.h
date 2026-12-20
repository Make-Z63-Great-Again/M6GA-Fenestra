#ifndef FENESTRA_Z63_GYRO_SIDECAR_H
#define FENESTRA_Z63_GYRO_SIDECAR_H

#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

/* Gyroflow .gcsv sidecar recorder. The e-VR msg10 route gate pushes each
 * 6-axis sample into a single-producer ring from the e-VR task; the 33 ms
 * settings-worker tick commits the ring into "<video folder>/<video stem>.gcsv"
 * after the stock movie state leaves recording. */
#if defined(__aarch64__) || defined(FX_Z63_EMBEDDED)
#define FX_Z63_GYRO_RING_CAP 65536u
#else
/* Keep stack-based host fixtures small. The Port state is heap-backed and uses
 * the full capture window in the embedded build. */
#define FX_Z63_GYRO_RING_CAP 4096u
#endif
#define FX_Z63_GYRO_PATH_MAX 96u
#define FX_Z63_GYRO_STEM_MAX 16u
#define FX_Z63_GYRO_LINE_MAX 48u
#define FX_Z63_GYRO_BUF_BYTES 2048u
#define FX_Z63_GYRO_RESULT_NONE UINT32_C(0xffffffff)

typedef struct {
    uint64_t ticks;
    int16_t v[6];
} FxZ63GyroSample;

typedef struct {
    _Atomic uint32_t head, tail, dropped;
    FxZ63GyroSample items[FX_Z63_GYRO_RING_CAP];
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
    char path[FX_Z63_GYRO_PATH_MAX]; /* "<dir><stem>.gcsv", published by the open gate */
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
/* Publish the clip path captured by the exFAT open/create gate. */
void fx_z63_gyro_note_video_open(const char *path, int created);
/* 33 ms maintenance tick: drain the ring while recording. */
void fx_z63_gyro_tick(struct FxZ63PortState *port);
/* Startup (settings worker entry) and shutdown (worker exit). */
void fx_z63_gyro_init(struct FxZ63PortState *port);
void fx_z63_gyro_finish(struct FxZ63PortState *port);
/* Must be called by the Port only after FX_BOOT_APP_READY succeeds. */
void fx_z63_gyro_mark_app_ready(struct FxZ63PortState *port);
/* Feature arm/rollback: on = capture armed; off closes any open sidecar. */
void fx_z63_gyro_set_enabled(struct FxZ63PortState *port, int on);
int fx_z63_gyro_route_set(struct FxZ63PortState *port, int on);
/* camera.motion.gyro STATUS reply: clips_done, rows, recording, last_error. */
void fx_z63_gyro_status(struct FxZ63PortState *port, uint32_t out[4]);
/* QEMU/read-only diagnostics. out[0..15] is a stable scalar snapshot. */
void fx_z63_gyro_debug_snapshot(struct FxZ63PortState *port, uint32_t out[16]);

#endif
