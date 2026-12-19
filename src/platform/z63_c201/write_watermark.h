#ifndef FENESTRA_Z63_WRITE_WATERMARK_H
#define FENESTRA_Z63_WRITE_WATERMARK_H

#include <stdbool.h>
#include <stdint.h>

/* Real-time bitrate watermark for the card-slot write path. Advisory only:
 * the caller owns all state and the route gate never changes what the stock
 * write does. A sustained write demand above the card's write limit is the
 * condition checked by this model. */

enum {
    FX_Z63_WM_OK = 0,
    FX_Z63_WM_STARVED,     /* Windows elapsed without any completed write. */
    FX_Z63_WM_OVER_DEMAND, /* Demand stayed above the sustained write limit. */
    FX_Z63_WM_ERRORS,      /* Too many failing writes inside one window. */
};

typedef struct {
    uint32_t window_bytes;   /* Demand charged per completed write (bytes). */
    uint32_t window_ticks;   /* Caller tick units elapsed in the window. */
    uint32_t writes, errors; /* Completed / failed writes in the window. */
} FxZ63WmWindow;

typedef struct {
    /* Static configuration. */
    uint32_t window_ticks;     /* Window length in caller ticks; nonzero. */
    uint32_t sustain_windows;  /* Consecutive bad windows before an alarm. */
    uint32_t max_errors;       /* Failing writes tolerated per window. */
    uint32_t limit_Bps;        /* Sustained card write limit, bytes/second. */
    uint32_t ticks_per_second; /* Tick rate; nonzero. */
    uint32_t headroom_pct;     /* Demand margin over the limit, 0..100. */
    /* Rolling state. */
    FxZ63WmWindow current;
    uint32_t window_start_tick;
    uint32_t bad_windows;
    uint32_t alarm;            /* FX_Z63_WM_*; sticky until the caller clears. */
} FxZ63WriteWatermark;

void fx_z63_write_watermark_sample(FxZ63WriteWatermark *wm, uint32_t tick,
                                   uint32_t bytes, bool failed);
void fx_z63_write_watermark_poll(FxZ63WriteWatermark *wm, uint32_t tick);
void fx_z63_write_watermark_reset(FxZ63WriteWatermark *wm, uint32_t tick);
void fx_z63_write_watermark_clear_alarm(FxZ63WriteWatermark *wm);

#endif
