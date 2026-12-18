#ifndef FX_Z63_CORE_REGION_H
#define FX_Z63_CORE_REGION_H
#include <stdint.h>
#include "fenestra_card_payload.h"
/* Shared Core and this Port only. Loader and the writable control page are outside. */
extern const uint8_t __fx_z63_exec_end[];
#define FX_Z63_CORE_BEGIN ((uintptr_t)FX_CARD_PAYLOAD_ADDRESS)
#define FX_Z63_CORE_END ((uintptr_t)__fx_z63_exec_end)
#endif
