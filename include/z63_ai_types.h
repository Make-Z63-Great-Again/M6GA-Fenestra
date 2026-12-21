#ifndef FENESTRA_Z63_AI_TYPES_H
#define FENESTRA_Z63_AI_TYPES_H
#include <stdint.h>
#include <stdatomic.h>
#include "z63_ipu_types.h"
typedef struct FxZ63AiModels {
    _Atomic uint32_t subject;
    _Atomic uint32_t variants[Z63_IPU_SLOT_COUNT];
    _Atomic uint32_t active_mask;
    _Atomic uint32_t last_result;
    uint32_t last_detail;
} FxZ63AiModels;
#endif
