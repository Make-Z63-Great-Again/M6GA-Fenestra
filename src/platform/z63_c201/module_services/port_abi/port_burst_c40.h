/* C40 burst policy types for Nikon Z6III C2.01 (module_services).
 * Replaces the stock C60 divider decision and scales C60 pre/post counts to 2/3
 * while active. Default OFF at boot. */
#ifndef PORT_BURST_C40_H
#define PORT_BURST_C40_H

#include <stdint.h>

#define BURST_C40_FEATURE_ID "burst_c40"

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
    uint32_t state;           /* FxZ63BurstC40State after the last sync. */
    uint32_t kept;            /* C40 decisions that kept the frame. */
    uint32_t skipped;         /* C40 decisions that dropped the frame. */
    uint32_t stock;           /* C60 calls left to stock while active. */
    uint32_t last_base_index; /* Index stock passed in on the last C60 call. */
    uint32_t last_gap;        /* Sensor frames between the last two kept frames. */
} FxZ63BurstC40Status;

typedef struct {
    void *ctx;
    uint32_t (*read32)(void *ctx, uint64_t va);
    int32_t (*patch32)(void *ctx, uint64_t va, uint32_t value);
    int (*writable)(void *ctx, uint64_t va, uint32_t len);
} FxBurstC40Io;

void fx_z63_burst_c40_request(int on);
FxZ63BurstC40State fx_z63_burst_c40_sync(const FxBurstC40Io *io, int idle);
void fx_z63_burst_c40_status(FxZ63BurstC40Status *out);
int fx_z63_burst_c40_idle(const FxBurstC40Io *io);
void fx_z63_burst_c40_tick(int enabled);
void fx_z63_burst_c40_shutdown(void);

uint64_t fx_z63_burst_c40_skip(uint64_t base_index, uint64_t mode, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7);

#endif
