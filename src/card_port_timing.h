#ifndef FX_CARD_PORT_TIMING_H
#define FX_CARD_PORT_TIMING_H

#include <stdint.h>

/* Port-private counter ticks. No loader-owned memory or public ABI fields. */
typedef struct FxZ63InstallTiming {
    uint64_t install, claim, claimed, routes, attach;
} FxZ63InstallTiming;

const FxZ63InstallTiming *fx_z63_install_timing(uint64_t loader_start);

#endif
