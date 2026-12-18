#ifndef GCSV_CODEC_H
#define GCSV_CODEC_H
#include <stdint.h>
#include <stddef.h>

/* Pure Gyroflow .gcsv row formatting; no firmware state, no I/O. */
typedef struct z63_evr_sample {
    uint64_t ts_ticks;
    int16_t  v[6];
    uint16_t evr_mode;
    uint8_t  msg7_flags[2];
    uint32_t param32;
    uint64_t param64;
} z63_evr_sample_t;

/* Format one .gcsv sample row: ts_ticks,v0,v1,v2. Returns byte count or -1. */
int z63_gcsv_format_sample(char *out, size_t cap, const z63_evr_sample_t *s);
#endif
