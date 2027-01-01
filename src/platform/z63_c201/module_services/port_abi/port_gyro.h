/* "camera.motion.gyro" version 1 wire ABI for Nikon Z6III C2.01.
 *
 * Ops 0..13 are 100% layout- and size-compatible with
 * plugins/gyro_sidecar/include/fenestra_z63_sdk.h (origin/dev-all-features-20261224).
 * Ops 14..15 add backwards-compatible clip metadata and frame-rate/scale
 * reporting for .gcsv header generation without altering existing structs.
 *
 * All messages are little endian, integer-only, and contain no firmware
 * addresses or pointers. */
#ifndef PORT_GYRO_H
#define PORT_GYRO_H

#include <stdint.h>

#define FX_Z63_GYRO_BINDING          "camera.motion.gyro"
#define FX_Z63_GYRO_VERSION          1u

enum {
    FX_Z63_GYRO_STATUS        = 0u,  /* legacy 16-byte status */
    FX_Z63_GYRO_STATUS_V2     = 1u,  /* FxZ63GyroStatus (112 B) */
    FX_Z63_GYRO_SAMPLE_READ   = 2u,  /* FxZ63GyroReadRequest -> FxZ63GyroSampleWire[] */
    FX_Z63_GYRO_VIDEO_PATH    = 3u,  /* no data -> path[260], value[0]=seq */
    FX_Z63_GYRO_CLIP_DONE     = 4u,  /* no data: reset capture state */
    FX_Z63_GYRO_PUBLISH       = 5u,  /* FxZ63GyroPublish */
    FX_Z63_GYRO_FILE_OPEN     = 6u,  /* FxZ63GyroFileOpen -> value[0]=fd.
                                        .tmp -> .gcsv and .grt -> .graw or .gvt -> .gvr.
                                        CLOSE with ANY requires a single open fd. */
    FX_Z63_GYRO_FILE_WRITE    = 7u,  /* FxZ63GyroFileWrite -> value[0]=rc */
    FX_Z63_GYRO_FILE_CLOSE    = 8u,  /* FxZ63GyroFileHandle -> value[0]=rc */
    FX_Z63_GYRO_FILE_REMOVE   = 9u,  /* FxZ63GyroFilePath -> value[0]=rc */
    FX_Z63_GYRO_FILE_RENAME   = 10u, /* FxZ63GyroFileRename -> value[0]=rc */
    FX_Z63_GYRO_CLIP_GET      = 11u, /* empty for legacy, or {0,64} for live drain
                                        -> FxZ63GyroClip (288 B), value[0]=1/0
                                        value[1]=(fps_num<<32)|fps_den (0 if unknown),
                                        value[2]=gscale_ppb, value[3]=sample_rate_hz */
    FX_Z63_GYRO_CLIP_SAMPLES  = 12u, /* FxZ63GyroClipRequest -> FxZ63GyroSampleWire[] */
    FX_Z63_GYRO_CLIP_RELEASE  = 13u, /* FxZ63GyroClipRequest (max_samples=0) */
    /* Backwards-compatible extensions for .gcsv fps/scale reporting. */
    FX_Z63_GYRO_CLIP_META     = 14u, /* empty or FxZ63GyroClipRequest(max_samples=0)
                                        -> FxZ63GyroClipMeta (88 B), value[0]=1/0 */
    FX_Z63_GYRO_RATE_CONFIG   = 15u, /* empty to query, or FxZ63GyroRateConfig (24 B)
                                        to update fps/ref_fps/base_gscale_ppb */
    FX_Z63_GYRO_CLIP_RAW_SAMPLES = 16u, /* Like op 12, same cursor, FxZ63GyroRawWire[] */
    FX_Z63_GYRO_CLIP_TIMING      = 17u, /* timing; value[1..3] = motion revision, rows, lost rows */
    FX_Z63_GYRO_CLIP_MOTION      = 18u, /* independent cursor, FxZ63GyroMotionWire[] */
    FX_Z63_GYRO_CLIP_RESULTS     = 19u, /* independent cursor, FxZ63GyroResultWire[] */
    FX_Z63_GYRO_CLIP_PACKETS     = 20u, /* GRAW v2, one to four full publications */
    FX_Z63_GYRO_WRITE_PACKETS    = 21u  /* oldest closed clip -> its open .grt */
};

#define FX_Z63_GYRO_HANDLE_ANY       UINT32_C(0xffffffff)
#define FX_Z63_GYRO_RESULT_NONE      UINT32_C(0xffffffff)
#define FX_Z63_GYRO_VIDEO_PATH_BYTES 260u
#define FX_Z63_GYRO_PATH_BYTES       96u
#define FX_Z63_GYRO_DRAIN_ROWS       64u
#define FX_Z63_GYRO_WRITE_BYTES      752u
#define FX_Z63_GYRO_MAX_READ_SAMPLES 48u
#define FX_Z63_GYRO_MAX_RAW_SAMPLES  32u
#define FX_Z63_GYRO_TIMING_VERSION   1u
#define FX_Z63_GYRO_TIMING_OPEN      1u
#define FX_Z63_GYRO_TIMING_SAMPLES   2u
#define FX_Z63_GYRO_TIMING_STOP      4u
#define FX_Z63_GYRO_META_VERSION     1u
#define FX_Z63_GYRO_BASE_GSCALE_PPB  1000000u /* 0.001 rad/s/LSB */
#define FX_Z63_GYRO_OPEN_FLAGS       0x302u

enum {
    FX_Z63_GYRO_FPS_SRC_UNKNOWN   = 0u,
    FX_Z63_GYRO_FPS_SRC_EXTERNAL  = 1u,
    FX_Z63_GYRO_FPS_SRC_MEASURED  = 2u,
    FX_Z63_GYRO_FPS_SRC_SETTING   = 3u /* selected rate, not measured frame timestamps */
};

enum {
    FX_Z63_GYRO_SCALE_BASE_ONLY     = 0u,
    FX_Z63_GYRO_SCALE_FPS_SCALED    = 1u,
    FX_Z63_GYRO_SCALE_MEASURED_RATE = 2u,
    FX_Z63_GYRO_SCALE_CALIBRATED    = 4u
};

typedef struct {
    uint64_t start_ticks;
    uint32_t revision, writable, enabled, app_ready, route_installed, hook_armed;
    uint32_t recording, clips_done, rows, last_error, movie_state;
    uint32_t samples, ring_dropped, ring_count, tick_hz;
    uint32_t path_sequence, video_start_events, video_end_events, path_captured;
    uint32_t open_rc, write_rc, close_rc, commit_rc, last_movie_state, last_live;
    uint32_t reserved;
} FxZ63GyroStatus;

typedef struct { uint64_t ticks; int16_t v[3]; } FxZ63GyroSampleWire;
typedef struct { uint32_t max_samples, reserved; } FxZ63GyroReadRequest;
/* EVR six-field block in firmware order. Physical units and axes unspecified. */
typedef struct { uint64_t ticks; int16_t v[6]; uint32_t reserved; } FxZ63GyroRawWire;
/* Separate motion FIFO. All fields are observations, not calibrated axes.
 * The last count of five triplets are eligible only with HISTORY and count 1..5.
 * Index joins one or more rows to the zero-based raw sample number. */
#define FX_Z63_GYRO_MAX_MOTION_SAMPLES 8u
#define FX_Z63_GYRO_MOTION_VERSION 1u
#define FX_Z63_GYRO_MOTION_WITH_RESULTS 2u
#define FX_Z63_GYRO_MAX_RESULTS 4u
enum {
    GYRO_M_PRIMARY = 1u, GYRO_M_HISTORY = 2u, GYRO_M_MATCH = 4u,
    GYRO_M_AUX = 8u, GYRO_M_GAP = 16u, GYRO_M_REPEAT = 32u,
    GYRO_M_PROFILE = 64u, GYRO_M_SNAPSHOT = 128u
};
typedef struct {
    uint64_t ticks, stamp, previous;
    uint32_t index, flags;
    int16_t v[6];
    int16_t history[5][3];
    int16_t aux[2];
    uint8_t weight, count;
    uint32_t mode, profile[3];
} FxZ63GyroMotionWire;
_Static_assert(sizeof(FxZ63GyroMotionWire) == 96u, "Z63 gyro motion ABI");
/* A result is a separate observation. observed is a count of accepted
 * samples at this time, never a frame ID. No firmware pointers are exported. */
typedef struct {
    uint64_t ticks;
    uint32_t observed;
    uint8_t kind, flags;
    uint16_t reserved;
    int16_t v[6];
    uint8_t context[16], data[132];
} FxZ63GyroResultWire;
_Static_assert(sizeof(FxZ63GyroResultWire) == 176u, "Z63 gyro result ABI");
/* Counter observations only, never video PTS. Missing anchors are zero;
 * flags (OPEN, SAMPLES, STOP) distinguish a valid counter value of zero. */
typedef struct {
    uint64_t open_ticks, first_ticks, last_ticks, stop_ticks;
    uint32_t version, id, tick_hz, flags;
} FxZ63GyroClipTiming;
_Static_assert(sizeof(FxZ63GyroRawWire) == 24u, "Z63 gyro raw ABI");
_Static_assert(sizeof(FxZ63GyroClipTiming) == 48u, "Z63 gyro timing ABI");

typedef struct {
    uint32_t clips_done, rows, recording, last_error;
    uint32_t open_rc, write_rc, close_rc, commit_rc;
    uint32_t video_start_events, video_end_events, path_captured;
    uint32_t last_movie_state, last_live, route_installed;
} FxZ63GyroPublish;

typedef struct {
    char path[FX_Z63_GYRO_PATH_BYTES];
    uint32_t flags, attributes;
} FxZ63GyroFileOpen;

typedef struct {
    uint32_t handle, bytes;
    uint8_t data[FX_Z63_GYRO_WRITE_BYTES];
} FxZ63GyroFileWrite;

typedef struct { uint32_t handle, reserved; } FxZ63GyroFileHandle;
typedef struct { char path[FX_Z63_GYRO_PATH_BYTES]; } FxZ63GyroFilePath;

typedef struct {
    char from[FX_Z63_GYRO_PATH_BYTES], to[FX_Z63_GYRO_PATH_BYTES];
} FxZ63GyroFileRename;

typedef struct {
    uint64_t start_ticks;
    uint32_t id, tick_hz, samples;
    uint32_t dropped;
    char path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
    uint32_t reserved;
} FxZ63GyroClip;

typedef struct { uint32_t id, max_samples; } FxZ63GyroClipRequest;

typedef struct {
    uint64_t start_ticks;
    uint64_t duration_ticks;
    uint64_t tscale_fs;        /* round(1e15 / tick_hz); formats .gcsv tscale */
    uint32_t version;          /* FX_Z63_GYRO_META_VERSION */
    uint32_t id;
    uint32_t tick_hz;
    uint32_t samples;
    uint32_t dropped;
    uint32_t sample_rate_hz;   /* round((samples - 1) * tick_hz / duration_ticks) */
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t fps_source;       /* FX_Z63_GYRO_FPS_SRC_* */
    uint32_t gscale_ppb;       /* rad/s/LSB * 1e9 (1000000 == 0.001) */
    uint32_t ref_fps_num;
    uint32_t ref_fps_den;
    uint32_t rec_size;         /* raw snapshot of firmware rec_size */
    uint32_t rec_file_type;    /* raw snapshot of firmware rec_file_type */
    uint32_t scale_flags;      /* FX_Z63_GYRO_SCALE_* */
    uint32_t reserved;
} FxZ63GyroClipMeta;

typedef struct {
    uint32_t fps_num;          /* 0 = unknown/clear */
    uint32_t fps_den;          /* > 0 when fps_num > 0 */
    uint32_t base_gscale_ppb;  /* 0 = keep current (default 1000000) */
    uint32_t ref_fps_num;      /* 0 = disable fps ratio scaling */
    uint32_t ref_fps_den;      /* > 0 when ref_fps_num > 0 */
    uint32_t calibrated;       /* 0 or 1 */
} FxZ63GyroRateConfig;

_Static_assert(sizeof(FxZ63GyroStatus) == 112u, "Z63 gyro status ABI");
_Static_assert(sizeof(FxZ63GyroSampleWire) == 16u, "Z63 gyro sample ABI");
_Static_assert(sizeof(FxZ63GyroPublish) == 56u, "Z63 gyro publish ABI");
_Static_assert(sizeof(FxZ63GyroFileOpen) == 104u, "Z63 gyro file open ABI");
_Static_assert(sizeof(FxZ63GyroFileWrite) == 760u, "Z63 gyro file write ABI");
_Static_assert(sizeof(FxZ63GyroFileHandle) == 8u, "Z63 gyro file handle ABI");
_Static_assert(sizeof(FxZ63GyroFilePath) == 96u, "Z63 gyro file path ABI");
_Static_assert(sizeof(FxZ63GyroFileRename) == 192u, "Z63 gyro file rename ABI");
_Static_assert(sizeof(FxZ63GyroClip) == 288u, "Z63 gyro clip ABI");
_Static_assert(sizeof(FxZ63GyroClipRequest) == 8u, "Z63 gyro clip request ABI");
_Static_assert(sizeof(FxZ63GyroClipMeta) == 88u, "Z63 gyro clip meta ABI");
_Static_assert(sizeof(FxZ63GyroRateConfig) == 24u, "Z63 gyro rate config ABI");

#endif
