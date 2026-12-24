/* The accepted setting and the recording that uses it, in one atomic word.
 *
 *   bits 0-6   percent, 0 = nothing set (stock)
 *   bit  7     CLOSED: the camera is shutting down, nothing can be set any more
 *   bits 8-13  formats
 *   bit  14    LEAVING: the setting ends with the recording that uses it
 *   bits 16-31 mark of the recording that uses the setting, 0 = none yet
 *
 * One word means a reader always has a whole setting. The first row read in a
 * recording puts that recording's mark in the word, so:
 *   - every later read in it gets the same setting;
 *   - a change that was prepared before the recording began finds the word
 *     different and fails.
 * Zero (cleared memory) is stock. */
#ifndef H265_QUALITY_STATE_H
#define H265_QUALITY_STATE_H
#include <stdatomic.h>
#include <stdint.h>

typedef _Atomic uint32_t RwhqState;

#define RWHQ_STATE_CLOSED (1u << 7)
#define RWHQ_STATE_LEAVING (1u << 14)
#define RWHQ_STATE_SETTING 0x3F7Fu       /* percent and formats */

static inline uint32_t rwhq_setting(uint32_t percent, uint32_t formats) { return percent | formats << 8; }
static inline uint32_t rwhq_setting_percent(uint32_t s) { return s & 0x7Fu; }
static inline uint32_t rwhq_setting_formats(uint32_t s) { return s >> 8 & 0x3Fu; }

/* The setting for a row read now. session = 0 outside a recording. */
uint32_t rwhq_state_use(RwhqState *state, uint32_t session);
/* The same answer for an observer: does not mark the word. */
uint32_t rwhq_state_look(uint32_t word, uint32_t session);
/* Replace the setting. `seen` must be loaded BEFORE the caller asks whether a
 * recording runs. 0 = the word changed since then, nothing was done. */
int rwhq_state_replace(RwhqState *state, uint32_t seen, uint32_t setting);
/* End the setting (flags = LEAVING, or LEAVING | CLOSED); a recording that already uses it keeps it. */
void rwhq_state_end(RwhqState *state, uint32_t flags);
#endif
