#ifndef FENESTRA_Z63_MOVIE_TRACE_BRIDGE_H
#define FENESTRA_Z63_MOVIE_TRACE_BRIDGE_H

#include <stdatomic.h>
#include <stdint.h>
#include <stdbool.h>

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

#define FX_Z63_MEDIA_SUSPENDED UINT32_C(0x80005010)
#define FX_Z63_MOVIE_MAX_HANDLES 16u
#define FX_Z63_THERMAL_FLUSH_WATCHDOG_TICKS 150u

/* Compatibility layout fields remain inside FxZ63PortState so no existing
 * field offset moves. The plugin owns their policy and publishes mirrors
 * only for diagnostics; the Port never evaluates these thresholds. */
enum {
    FX_Z63_THERMAL_OK = 0,
    FX_Z63_THERMAL_WARN = 1,
    FX_Z63_THERMAL_CRITICAL = 2,
};
enum {
    FX_Z63_THERMAL_PROFILE_NRAW = 0,
    FX_Z63_THERMAL_PROFILE_PRORES_HQ,
    FX_Z63_THERMAL_PROFILE_PRORES_422,
    FX_Z63_THERMAL_PROFILE_OPEN_GATE,
    FX_Z63_THERMAL_PROFILE_COUNT,
};
typedef struct {
    uint32_t armed;
    uint32_t profile;
    uint32_t state;
    uint32_t samples;
    uint32_t alarms;
    int16_t peak_c;
    int16_t last_c;
} FxZ63ThermalGuard;
enum {
    FX_Z63_WM_OK = 0,
    FX_Z63_WM_STARVED,
    FX_Z63_WM_OVER_DEMAND,
    FX_Z63_WM_ERRORS,
};
typedef struct {
    uint32_t window_bytes;
    uint32_t window_ticks;
    uint32_t writes, errors;
} FxZ63WmWindow;
typedef struct {
    uint32_t window_ticks;
    uint32_t sustain_windows;
    uint32_t max_errors;
    uint32_t limit_Bps;
    uint32_t ticks_per_second;
    uint32_t headroom_pct;
    FxZ63WmWindow current;
    uint32_t window_start_tick;
    uint32_t bad_windows;
    uint32_t alarm;
} FxZ63WriteWatermark;
typedef struct {
    _Atomic uint32_t state;
    _Atomic uint32_t handle;
} FxZ63MovieHandleSlot;
typedef struct {
    _Atomic uint32_t writes, bytes_lo, errors, last_result;
    _Atomic uint32_t first_write_movie_state, write_while_recording;
    FxZ63ThermalGuard thermal;
    _Atomic uint32_t thermal_stop_pending, thermal_stop_started;
    _Atomic uint32_t thermal_flush_requested, thermal_flush_claimed, thermal_flush_done;
    _Atomic uint32_t thermal_flush_tick, thermal_watchdog_fired;
    _Atomic uint32_t thermal_file_handle, thermal_flush_result, thermal_stop_result;
    _Atomic uint32_t handle_lock, handle_count, handle_drops, session_epoch;
    FxZ63MovieHandleSlot handles[FX_Z63_MOVIE_MAX_HANDLES];
    _Atomic uint32_t tick;
    _Atomic uint32_t suspended;
    FxZ63WriteWatermark watermark;
} FxZ63MovieTrace;
_Static_assert(sizeof(FxZ63ThermalGuard)==24u,"thermal mirror layout");
_Static_assert(sizeof(FxZ63WriteWatermark)==52u,"watermark mirror layout");
_Static_assert(sizeof(FxZ63MovieTrace)==292u,"movie trace bridge layout");

uint64_t fx_z63_movie_write_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
void fx_z63_movie_trace_tick(struct FxZ63PortState *port);
uint64_t fx_z63_movie_open_gate(uint64_t path, uint64_t flags, uint64_t mode,
                                uint64_t create_flag);
uint64_t fx_z63_movie_close_gate(uint64_t handle);
uint64_t fx_z63_media_suspend_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_media_remount_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
uint32_t fx_z63_journal_native_remove(const char *);
uint32_t fx_z63_directory_open(const char *, int32_t *);
uint32_t fx_z63_directory_next(int32_t, void *);
uint32_t fx_z63_directory_close(int32_t);
uint32_t fx_z63_pixel_card_rename(const char *, const char *);
uint32_t fx_z63_card_mkdir(const char *);
uint32_t fx_z63_card_seek64(int32_t, int64_t, uint32_t, uint64_t *);
void fx_z63_movie_record_started(struct FxZ63PortState *port);
void fx_z63_movie_record_stopped(struct FxZ63PortState *port);
uint64_t fx_z63_thermal_sample_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_thermal_event_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);

FxResult fx_z63_movie_trace_resource(uint32_t op, FxPlatformOwner *owner,
                                     uint64_t token, uint64_t *cookie,
                                     const FxServiceRequest *request,
                                     FxServiceReply *reply);
void fx_z63_movie_trace_clear_policy(void);

#endif
