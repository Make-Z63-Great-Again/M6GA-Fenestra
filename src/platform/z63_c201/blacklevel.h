#ifndef FENESTRA_Z63_BLACKLEVEL_H
#define FENESTRA_Z63_BLACKLEVEL_H

#include <stdint.h>

uint32_t fx_z63_blacklevel_gain(uint32_t type, uint64_t ctx);
uint32_t fx_z63_blacklevel_publish(uint32_t sel, uint32_t flags);
uint32_t fx_z63_blacklevel_pass(void);
uint32_t fx_z63_blacklevel_start(uint32_t type, uint64_t ctx);
uint32_t fx_z63_blacklevel_capture(uint32_t type, uint64_t ctx);

#endif
