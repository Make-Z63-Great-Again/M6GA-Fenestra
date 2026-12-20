#ifndef FENESTRA_Z63_MOVIE_TRACE_H
#define FENESTRA_Z63_MOVIE_TRACE_H

#include <stdatomic.h>
#include <stdint.h>

#include "thermal_guard.h"
#include "write_watermark.h"

struct FxZ63PortState;

/* Stock C2.01 slot result codes the card guard translates after an exFAT
 * media change (-0x332/-0x333): bit 0 is the slot. */
#define FX_Z63_MEDIA_SUSPENDED UINT32_C(0x80005010)
#define FX_Z63_MOVIE_MAX_HANDLES 16u
/* Bounded fallback for a stalled writer/closer: 150 x 33 ms is about 5 s.
 * This is below the stock stop wait (0x2710 ms), leaving time for 0x40F8E518. */
#define FX_Z63_THERMAL_FLUSH_WATCHDOG_TICKS 150u

/* One active movie file handle, protected by FxZ63MovieTrace.handle_lock.
 * state is 0 free, 1 active; handle is the stock exFAT packed value
 * (volume<<16 | index). Handle 0 is valid, so it cannot double as "empty". */
typedef struct {
    _Atomic uint32_t state;
    _Atomic uint32_t handle;
} FxZ63MovieHandleSlot;

/* Initial sustained card write limits per recording tier, bytes/second.
 * These are nominal codec bitrates with margin, not card measurements; see
 * fx_z63_movie_watermark_limit. */
enum {
    FX_Z63_WM_NRAW_4K = 110u * 1024u * 1024u,
    FX_Z63_WM_NRAW_6K = 210u * 1024u * 1024u,
    FX_Z63_WM_PRORES_HQ = 125u * 1024u * 1024u,
    FX_Z63_WM_PRORES_422 = 95u * 1024u * 1024u,
    FX_Z63_WM_PRORES_LT = 65u * 1024u * 1024u,
    FX_Z63_WM_PRORES_PROXY = 25u * 1024u * 1024u,
};

/* Card-slot write counters. They are read by the debug bridge and by host
 * tests; nothing in the record path branches on them. */
typedef struct {
    _Atomic uint32_t writes, bytes_lo, errors, last_result;
    _Atomic uint32_t first_write_movie_state, write_while_recording;
    /* Fed by the stock sampler call site 0x4042892C (BL 0x4041237C) while
     * the Fenestra master switch is On and a recording is armed. */
    FxZ63ThermalGuard thermal;
    /* Safe-stop handoff from the 0x40F638C4 over-temperature event path. The
     * 33 ms settings-worker tick must not call the card-slot flush entry
     * 0x402E6318: it takes 0xA02FB6080 with an unbounded semaphore wait, so
     * a held lock would stall the settings worker. Tick only sets
     * thermal_flush_requested; the write gate or close gate flushes tracked
     * movie handles in its own file-service task context and sets
     * thermal_flush_done. Tick calls stock stop 0x40F8E518 once after done
     * or after the bounded watchdog expires. */
    _Atomic uint32_t thermal_stop_pending, thermal_stop_started;
    _Atomic uint32_t thermal_flush_requested, thermal_flush_claimed, thermal_flush_done;
    _Atomic uint32_t thermal_flush_tick, thermal_watchdog_fired;
    _Atomic uint32_t thermal_file_handle, thermal_flush_result, thermal_stop_result;
    /* Open/close hooks maintain the exact movie handle set. The spinlock is
     * only held for table operations, never across stock open/close/flush. */
    _Atomic uint32_t handle_lock, handle_count, handle_drops, session_epoch;
    FxZ63MovieHandleSlot handles[FX_Z63_MOVIE_MAX_HANDLES];
    /* Fed by the 33 ms settings-worker maintenance loop. */
    _Atomic uint32_t tick;
    /* Slot result code (FX_Z63_MEDIA_SUSPENDED | slot) latched by the media
     * suspend gate while the master switch was On; sticky until the next
     * recording starts. Advisory only: the stock suspend word is untouched. */
    _Atomic uint32_t suspended;
    FxZ63WriteWatermark watermark;
} FxZ63MovieTrace;

uint64_t fx_z63_movie_write_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
/* One maintenance period elapsed: advance the watermark clock. */
void fx_z63_movie_trace_tick(struct FxZ63PortState *port);
/* Arm the watermark for a recording with the given sustained card write
 * limit in bytes/second; 0 disarms. Returns 0 on a bad argument. */
int fx_z63_movie_watermark_arm(struct FxZ63PortState *port, uint32_t limit_Bps);
/* exFAT packed-handle gate for open/create 0x40905B48/0x40905DE0. The
 * create_flag is 0 for open and 1 for create; only a successfully opened
 * .MOV/.NEV under an active recording is added to the tracked handle set. */
uint64_t fx_z63_movie_open_gate(uint64_t path, uint64_t flags, uint64_t mode,
                                uint64_t create_flag);
/* Close wrapper 0x402E6240 gate. If Safe Stop is pending/started, flush a
 * tracked movie handle before stock close can invalidate it, then retire it
 * from the set on close success. */
uint64_t fx_z63_movie_close_gate(uint64_t handle);
/* Route gate for the card guard's result translation call (site 0x402E4168,
 * BL 0x402E4B84, reached only after a media change or a failed remount). */
uint64_t fx_z63_media_suspend_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_media_remount_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
/* Runtime media fail-closed wrappers for C2.01 card/journal calls. */
int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
uint32_t fx_z63_journal_native_remove(const char *);
uint32_t fx_z63_directory_open(const char *, int32_t *);
uint32_t fx_z63_directory_next(int32_t, void *);
uint32_t fx_z63_directory_close(int32_t);
uint32_t fx_z63_pixel_card_rename(const char *, const char *);
uint32_t fx_z63_card_mkdir(const char *);
uint32_t fx_z63_card_seek64(int32_t, int64_t, uint32_t, uint64_t *);
/* Sustained write limit for one recording tier. `file_type` is the stock
 * REC_FILE_TYPE word (2 H.265, 4 ProRes), `size` the stock REC_SIZE word
 * (2 UHD) and `tier` the selected N-RAW tier or ProRes grade. Returns 0 when
 * the combination has no calibrated tier, i.e. no watermark. */
uint32_t fx_z63_movie_watermark_limit(uint32_t file_type, uint32_t size, uint32_t tier);
/* Recording start/stop hooks. `started` is a no-op unless the Fenestra master
 * switch is On, so Off keeps the stock record path untouched; `stopped`
 * always disarms. */
void fx_z63_movie_record_started(struct FxZ63PortState *port);
void fx_z63_movie_record_stopped(struct FxZ63PortState *port);
/* Select the thermal profile explicitly (e.g. Open Gate from the Open Gate
 * branch). Requires the master switch; otherwise returns 0 untouched. */
int fx_z63_movie_thermal_arm(struct FxZ63PortState *port, uint32_t profile);
/* Route gate for the stock temperature sampler call (site 0x4042892C,
 * BL 0x4041237C). Transparent; samples only while master On and armed. */
uint64_t fx_z63_thermal_sample_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
/* Route gate for the stock over-temperature event call at 0x40F5C764
 * (BL 0x40F638C4). Returns the stock flags unchanged; Safe Stop only latches
 * the handoff when the stock event fires while the guarded recording is hot. */
uint64_t fx_z63_thermal_event_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);

#endif
