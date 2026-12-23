#ifndef FENESTRA_Z63_BURST_C40_H
#define FENESTRA_Z63_BURST_C40_H

#include <stdint.h>
#include "z63_platform.h"

/* Off by default (catalog entry burst_c40). See docs/z63-burst-c40.md. */

#define FX_Z63_BURST_C40_FEATURE_ID "burst_c40"

typedef enum {
    FX_Z63_C40_OFF = 0,        /* Divider and all counts are stock. */
    FX_Z63_C40_ACTIVE,         /* Divider and all counts are C40. */
    FX_Z63_C40_WAIT_IDLE,      /* A change is due once the burst has ended. */
    FX_Z63_C40_FOREIGN,        /* A count is not the stock value: nothing written. */
    FX_Z63_C40_NOT_WRITABLE,   /* Refused before the first write. */
    FX_Z63_C40_WRITE_FAILED,   /* Failed, every count is stock again. */
    FX_Z63_C40_RESTORE_FAILED, /* Some count may not be stock; retried. */
} FxZ63BurstC40State;

typedef struct {
    uint32_t requested;
    uint32_t state;    /* FxZ63BurstC40State after the last sync. */
    uint32_t kept;     /* C40 decisions that kept the frame. */
    uint32_t skipped;  /* C40 decisions that dropped the frame. */
    uint32_t stock;    /* C60 calls left to stock while active. */
    uint32_t last_base_index; /* Index stock passed in on the last C60 call. */
    uint32_t last_gap; /* Sensor frames between the last two kept frames. */
} FxZ63BurstC40Status;

/* Runtime request, off at boot. Takes effect in fx_z63_burst_c40_sync. */
void fx_z63_burst_c40_request(int on);

/* Port worker only, never from a stock callback. Moves the divider and the
 * pre/post-release counts together, or leaves both stock. `idle` must be 0
 * from half-press until the burst has ended; nothing is changed then. */
FxZ63BurstC40State fx_z63_burst_c40_sync(const z63_mem_io_t *io, int idle);
void fx_z63_burst_c40_status(FxZ63BurstC40Status *out);

/* Replaces both stock BLs to 0x40f6d8bc(base_index, burst_mode).
 * Nonzero means the caller drops this sensor frame. */
uint64_t fx_z63_burst_c40_skip(uint64_t base_index, uint64_t mode, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7);

struct FxZ63PortState;

/* 1 when no release source is active and the C15..C120 burst has finished. */
int fx_z63_burst_c40_idle(const z63_mem_io_t *io);
/* Settings worker, every tick: follows the feature switch. */
void fx_z63_burst_c40_tick(struct FxZ63PortState *port);
/* Power-off, after the settings worker has stopped. */
void fx_z63_burst_c40_shutdown(void);

#endif
