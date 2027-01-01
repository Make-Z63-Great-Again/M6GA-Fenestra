/* H.265 rate: Port side. First what the maintainers supply, then what they call. */
#ifndef H265_QUALITY_PORT_H
#define H265_QUALITY_PORT_H
#include "../../common/rw_base.h"
#include "../h265_quality_record.h"
#include "h265_quality_rule.h"

/* ---- Supplied by the maintainers ---- */

/* From the recording session service. 0 = no movie recording. From the start of
 * preparation to the end of finishing it returns one unchanging non-zero number,
 * and the next recording returns a different one (a counter of recordings is
 * enough; the low 15 bits of two consecutive numbers must differ). It must already be non-zero when the encoder is set up for the
 * recording. Called on stock tasks: must be one atomic read of one variable, no lock or wait.
 * Do not derive it from the stock word 0xA03D857E0: that stays 0 when the recording was
 * started with the camera's own button. "A movie file is being written" ends at the right
 * time but starts too late: the file is asked for only after rows have been read
 * (0x40D0B5F0 before 0x40D0B8C8), and in parallel with the encoder setup [high]. Places
 * that are early enough: byte 0xA048BB378, set at 0x407565A8 and cleared by 0x407580BC
 * [high; that it stays 1 through a recording started with the button: medium], and
 * 0x40D072E8, where the whole H.26x setup arrives [high]. The file table 0xA048C5828
 * can be filled while idle, so it is no sign of a recording.
 * It must be 0 while a recorded file is played back: that is what keeps lower rates away from
 * the playback decoder (RWHQ_FACT_IDLE_ROWS_VERIFIED). */
uint32_t rwhq_port_recording_session(void);

/* From the route installer: 1 while the route of this feature is in place. */
uint32_t rwhq_port_hook_installed(void);

/* The stock memory copy function, resolved by the build. */
/* stock memory copy is called via ms_addrs.h typed function pointer inside h265_quality_port.c */

/* ---- Called by the maintainers ---- */

/* Route handler for the last instruction of the row selector. */
void *rwhq_copy_row(void *to, const void *from, uint64_t bytes);
/* Remaining-time display helper: scales stock byte/s with the active H.265 setting for the
 * exact rate-table row selected by the display arguments. Never touches stop limits. */
uint32_t rwhq_display_rate(uint32_t stock_byte_rate, uint32_t w0, uint32_t w1, uint32_t w3);
uint32_t rwhq_scale_display_bps(const RwhqRow *row, uint32_t stock_byte_rate, uint32_t percent,
                               uint32_t formats);

/* The same with the return address given, for tests. */
void *rwhq_copy_row_for(void *to, const void *from, uint64_t bytes, uint64_t return_address);

/* Service shell of camera.video.quality. Calls must be serialized. `lease` is a
 * non-zero number that is unique for each opened binding.
 * DETACH, and PANIC, both use rwhq_detach. FX_BUSY from it means that a running
 * recording still uses the lower rate: call again later with the same lease.
 * Without another call the rate still goes back to stock after that recording. */
FxResult rwhq_attach(uint64_t lease);
FxResult rwhq_detach(uint64_t lease);
void rwhq_recheck(void);
/* `reply` is always filled, also when the request is refused. */
FxResult rwhq_call(uint64_t lease, uint32_t operation, const void *data, uint32_t bytes, RwhqStatus *reply);

/* Read-only, lease-scoped diagnostics. Serialized like rwhq_call. */
uint32_t rwhq_copy_count(void);
uint32_t rwhq_copy_contention(void);
FxResult rwhq_copies(uint64_t lease, uint32_t after, RwhqCopies *out);

/* Close from any task. Only an explicit gate-on or successful warm restart reopens. */
void rwhq_shutdown(void);
void rwhq_resume(void);
#endif
