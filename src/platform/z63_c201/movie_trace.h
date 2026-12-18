#ifndef FENESTRA_Z63_MOVIE_TRACE_H
#define FENESTRA_Z63_MOVIE_TRACE_H

#include <stdatomic.h>
#include <stdint.h>

/* Card-slot write counters. They are read by the debug bridge and by host
 * tests; nothing in the record path branches on them. */
typedef struct {
    _Atomic uint32_t writes, bytes_lo, errors, last_result;
    _Atomic uint32_t first_write_movie_state, write_while_recording;
} FxZ63MovieTrace;

uint64_t fx_z63_movie_write_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);

#endif
