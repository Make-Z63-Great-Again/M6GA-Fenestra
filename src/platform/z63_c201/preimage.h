#ifndef FENESTRA_Z63_PREIMAGE_H
#define FENESTRA_Z63_PREIMAGE_H

#include "fenestra.h"
#include <stdint.h>

typedef struct {
    uint64_t address;
    uint32_t bytes, flags;
    uint8_t digest[32];
} FxZ63Preimage;

FxResult fx_z63_preimage_check_table(const FxZ63Preimage *table,
                                     int allow_firmware_text);

#endif
