/* Internal cross-TU interface for camera.motion.gyro v1 module service. */
#ifndef FX_Z63_GYRO_INTERNAL_H
#define FX_Z63_GYRO_INTERNAL_H

#include "services.h"
#include "recording_state.h"
#include "firmware.h"
#include "video_color_ready.h"
#include "gyro_addrs.h"
#include "port_gyro.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define FX_Z63_GYRO_RING_CAP 65536u
#define GYRO_MOTION_CAP 16384u
#define GYRO_RESULT_CAP 8192u
#else
#define FX_Z63_GYRO_RING_CAP 4096u
#define GYRO_MOTION_CAP 4096u
#define GYRO_RESULT_CAP 1024u
#endif

/* Keep the raw FIFO intact when a contiguous optional allocation fails.
 * The host fixture uses smaller full queues and scales the result fallback. */
#define GYRO_SMALL_MOTION 2048u
#define GYRO_SMALL_RESULTS (GYRO_RESULT_CAP > 1024u ? 1024u : 512u)
#define GYRO_POWER_OF_TWO(n) ((n) != 0u && !((n) & ((n) - 1u)))
_Static_assert(GYRO_POWER_OF_TWO(FX_Z63_GYRO_RING_CAP) && GYRO_POWER_OF_TWO(GYRO_MOTION_CAP) &&
               GYRO_POWER_OF_TWO(GYRO_RESULT_CAP) &&
               GYRO_POWER_OF_TWO(GYRO_SMALL_MOTION) && GYRO_POWER_OF_TWO(GYRO_SMALL_RESULTS),
               "gyro queue masks");
#undef GYRO_POWER_OF_TWO
#define GYRO_OPEN_FD_NONE     FX_Z63_GYRO_HANDLE_ANY
#define GYRO_CLIPS            8u
#define GYRO_CLIP_HAS_PATH    1u
#define GYRO_CLIP_HAS_SAMPLES 2u
#define GYRO_CLIP_SKIP        4u
#define GYRO_CLIP_SHIFT       3u
#define GYRO_CLIP_MASK        (UINT32_MAX >> GYRO_CLIP_SHIFT)
#define GYRO_TS_SECOND_FS     UINT64_C(1000000000000000)

typedef struct {
    uint64_t ticks;
    int16_t v[6];
    uint32_t clip;
} FxZ63GyroSample;
_Static_assert(sizeof(FxZ63GyroSample) == 24u, "gyro sample size");

/* Same heap reservation as the legacy six-channel ring. Packet indices
 * address 192-byte slots. The last 16 bytes are private to the Port. */
typedef struct {
    uint64_t ticks, stamp, previous;
    uint32_t sequence;
    uint8_t count, slot;
    uint16_t flags;
    uint8_t payload[144];
} GyroPacket;
typedef struct {
    GyroPacket wire;
    uint32_t clip;
    uint32_t reserved[3];
} GyroPacketSlot;
#define GYRO_PACKET_CAP (FX_Z63_GYRO_RING_CAP / 8u)
_Static_assert(sizeof(GyroPacket) == 176u, "GRAW v2 stride");
_Static_assert(sizeof(GyroPacketSlot) == 8u * sizeof(FxZ63GyroSample), "packet ring budget");
void fx_z63_gyro_packet_hook(void);
extern __attribute__((visibility("hidden"))) uint8_t fxi_gyro_bounce[FX_Z63_GYRO_DRAIN_ROWS * sizeof(GyroPacket)];

typedef struct {
    _Atomic uint32_t head, tail, dropped;
    _Atomic uint32_t packets; /* fixed for the lease, exclusive of EVR reads */
    FxZ63GyroSample *_Atomic items;
    /* Motion is always accessed under the nonblocking stream lock. */
    FxZ63GyroMotionWire *motion;
    uint32_t motion_head, motion_tail;
    uint64_t last_history;
    FxZ63GyroResultWire *results;
    uint32_t result_head, result_tail;
    _Atomic uint32_t result_enabled;
    uint32_t motion_mask, result_mask; /* allocated slots minus one, zero if absent */
} FxZ63GyroRing;

typedef struct {
    _Atomic uint64_t start_ticks;
    _Atomic uint64_t last_ticks;
    uint64_t open_ticks, stop_ticks;
    uint64_t motion_stamp;
    uint32_t arrival_counts[21];
    uint32_t motion_rows, motion_read, motion_lost, motion_serial;
    uint32_t result_rows, result_read, result_lost;
    _Atomic uint32_t tick_hz, samples, dropped, session;
    _Atomic uint32_t fps_num, fps_den, fps_source;
    _Atomic uint32_t rec_size, rec_file_type;
    uint32_t base_ppb, ref_num, ref_den, calibrated, compensate_vr, media_epoch;
    char path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
} GyroClipSlot;

typedef struct {
    _Atomic uint32_t enabled;
    _Atomic uint32_t app_ready;
    _Atomic uint32_t capturing;
    _Atomic uint32_t recording;
    _Atomic uint32_t clips_done;
    _Atomic uint32_t last_result;
    _Atomic uint32_t open_rc;
    _Atomic uint32_t write_rc;
    _Atomic uint32_t close_rc;
    _Atomic uint32_t commit_rc;
    _Atomic uint32_t video_start_events;
    _Atomic uint32_t video_end_events;
    _Atomic uint32_t samples;
    _Atomic uint32_t path_captured;
    _Atomic uint32_t rows;
    _Atomic uint32_t tick_hz;
    _Atomic uint64_t start_ticks;
    _Atomic uint32_t route_installed;
    _Atomic uint32_t last_movie_state;
    _Atomic uint32_t last_live;
    FxZ63GyroRing ring;
} FxZ63GyroState;

/* Shared module-internal state defined in gyro.c (hidden visibility). */
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fx_z63_gyro_hook_armed;
extern __attribute__((visibility("hidden"))) FxZ63GyroState fxi_gyro;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_lock;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_bound;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_owner;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_generation;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_revision;
extern __attribute__((visibility("hidden"))) _Atomic uint64_t fxi_gyro_lease;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_video_path_seq;
extern __attribute__((visibility("hidden"))) char fxi_gyro_video_path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
extern __attribute__((visibility("hidden"))) GyroClipSlot fxi_gyro_clips[GYRO_CLIPS];
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_clip;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_clip_oldest;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_fps_num;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_fps_den;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_fps_source;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_base_gscale_ppb;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_ref_fps_num;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_ref_fps_den;
extern __attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_scale_calibrated;

/* Public Port functions implemented in gyro_hooks.c. */
uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj);
uint64_t fx_z63_gyro_evr_mode_hook(uint64_t evr_obj, uint32_t mode);
void fx_z63_gyro_note_video_open(const char *path, int created);
int fx_z63_gyro_set_video_fps(uint32_t fps_num, uint32_t fps_den);
int fx_z63_gyro_route_set(int on);
void fx_z63_gyro_mark_app_ready(void);
void fx_z63_gyro_set_enabled(int on);
void fx_z63_gyro_init(void);
void fx_z63_gyro_debug_snapshot(uint32_t out[16]);
void fx_z63_gyro_tick(void);
int fxi_gyro_allowed(void);
int fxi_gyro_routes_ready(void);
int fxi_gyro_stream_try(void);
void fxi_gyro_stream_give(void);
void fxi_gyro_shutdown(void);
void fxi_gyro_finish_file(void);
__attribute__((visibility("hidden"))) void fxi_gyro_finalize_pending(void);
__attribute__((visibility("hidden"))) FxResult fxi_gyro_release(
    const FxServiceRequest *request, FxServiceReply *reply);

/* Pure math & tracking helpers defined in gyro.c. */
__attribute__((visibility("hidden"))) uint64_t fxi_gyro_calc_tscale_fs(uint32_t tick_hz);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_calc_sample_rate_hz(uint32_t samples, uint64_t duration_ticks, uint32_t tick_hz);
__attribute__((visibility("hidden"))) int fxi_gyro_fps_pair_valid(uint32_t num, uint32_t den);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_calc_gscale_ppb(uint32_t base_ppb, uint32_t fps_num, uint32_t fps_den,
                                                                        uint32_t ref_num, uint32_t ref_den, uint32_t *out_scaled);
__attribute__((visibility("hidden"))) int fxi_gyro_take(void);
__attribute__((visibility("hidden"))) void fxi_gyro_give(void);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_clip_id(uint32_t word);
__attribute__((visibility("hidden"))) void fxi_gyro_clip_clear(uint32_t id);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_clip_observe(FxZ63RecordingSnapshot take);
static inline int fxi_gyro_other_session(uint32_t word, uint32_t session)
{
    if (!(word & (GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES))) return 0;
    const GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(word) % GYRO_CLIPS];
    return atomic_load_explicit(&slot->session, memory_order_relaxed) != session;
}
__attribute__((visibility("hidden"))) int fxi_gyro_clip_flag(uint32_t word, uint32_t flag);
__attribute__((visibility("hidden"))) int fxi_gyro_clip_finished(uint32_t *id);
__attribute__((visibility("hidden"))) void fxi_gyro_clips_reset(void);
__attribute__((visibility("hidden"))) int fxi_gyro_movie_name(const char *path);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_ring_push(FxZ63GyroRing *ring, const FxZ63GyroSample *sample);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_ring_pop_clip(FxZ63GyroRing *ring, uint32_t id, FxZ63GyroSample *out);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_ring_pop(FxZ63GyroRing *ring, FxZ63GyroSample *out);
__attribute__((visibility("hidden"))) void fxi_gyro_reset_capture(void);
__attribute__((visibility("hidden"))) void fxi_gyro_clear_video_path(void);
__attribute__((visibility("hidden"))) void fxi_gyro_copy_video_path(char out[FX_Z63_GYRO_VIDEO_PATH_BYTES], uint32_t *seq_out);

__attribute__((visibility("hidden"))) uint32_t fxi_gyro_clip_transition(uint32_t state, uint64_t ticks);
__attribute__((visibility("hidden"))) void fxi_gyro_pending_open(FxZ63RecordingSnapshot take);

/* Platform wrappers in gyro_hooks.c used by gyro_ops.c. */
__attribute__((visibility("hidden"))) FxZ63RecordingSnapshot fxi_gyro_movie_snapshot(void);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_movie_state(void);
__attribute__((visibility("hidden"))) void fxi_gyro_missed_sample(uint32_t word);
__attribute__((visibility("hidden"))) void fxi_gyro_missed_result(uint32_t word, uint32_t session);
__attribute__((visibility("hidden"))) void fxi_gyro_sync_unbound(uint32_t word, uint32_t session);
__attribute__((visibility("hidden"))) void fx_z63_gyro_result_hook(
    uint32_t kind, uint64_t source, const uint8_t *output, uint64_t alternate,
    uint32_t entry_clip, uint64_t entry_lease, uint32_t entry_ticket);
__attribute__((visibility("hidden"))) void fxi_gyro_clip_timing(uint32_t id, FxZ63GyroClipTiming *out);
__attribute__((visibility("hidden"))) int fxi_gyro_media_removed(void);
__attribute__((visibility("hidden"))) int32_t fxi_gyro_card_open(const char *path, uint32_t flags, uint32_t attr);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_card_write(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_card_close(int32_t fd);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_card_remove(const char *path);
__attribute__((visibility("hidden"))) uint32_t fxi_gyro_card_rename(const char *from, const char *to);

/* Command dispatcher in gyro_ops.c used by gyro.c. */
__attribute__((visibility("hidden"))) FxResult fxi_gyro_call(uint32_t command,
                                                             const FxServiceRequest *request,
                                                             FxServiceReply *reply);

#endif
