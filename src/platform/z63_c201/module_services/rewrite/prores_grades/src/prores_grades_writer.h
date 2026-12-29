/* Writer side: makes the encoder, the MOV description and the rate use one grade
 * per recording.
 *
 *   selection  what the next recording will use. Only set at idle, revoked on loss of capability.
 *   recording  copy of the selection taken when the encoder is started. It stays
 *              through the final drain of that take, including a pending disable.
 *   verdict    whether our grade is what the encoder works with. Decided once per
 *              start, at its first description; no new label is written without it. */
#ifndef RWPR_WRITER_H
#define RWPR_WRITER_H
#include "../../common/rw_base.h"
#include "../record.h"

/* Same numbers as FX_Z63_PRO_RES_SLOT_*. */
typedef enum { RWPR_FIELD_STOCK, RWPR_FIELD_OWN, RWPR_FIELD_FOREIGN } RwprFieldState;
typedef struct {
    bool ready;            /* non-HQ grades can be used: "still available" */
    bool active;           /* a non-HQ grade is selected and ready */
    uint32_t grade;        /* selected grade */
    RwprFieldState field;  /* who owns the value in the encoder grade field */
} RwprWriterState;

/* Read only. The native menu must not publish a linked setting if the
 * encoder field already belongs to somebody else. */
RwprFieldState rwpr_writer_field_state(void);

/* The four capabilities for the lease layer. Callers are serialized (service
 * layer). All can be called again at any time.
 *
 * precheck: FX_OK, FX_CAPABILITY (a fact gate is closed), FX_INTEGRITY (stock
 *   content or a route differs), FX_STATE (a label could not be written or the
 *   encoder lost our grade; cleared by disable). Changes nothing.
 * enable: selects a grade. HQ is the same as disable. FX_ARGUMENT for a bad
 *   record or grade, FX_BUSY while a recording is open; then nothing changes.
 * disable: back to stock and puts back the encoder field. FX_BUSY while a
 *   recording is open: call again when idle.
 * state: also puts the encoder field back to its stock value once a recording is
 *   over, so the block looks stock to whatever format is recorded next. If a
 *   recording starts on another core in just that moment it is a stock HQ one. */
FxResult rwpr_writer_precheck(void);
FxResult rwpr_writer_enable(const RwprPolicyRecord *policy, uint32_t grade);
FxResult rwpr_writer_disable(void);
RwprWriterState rwpr_writer_state(void);

/* For the place where stock code hands out its rate row, so that all users change
 * together (remaining time, start check, longest time): the rate that matches what
 * is being recorded, or what the next recording will use. Any task, never waits. */
uint64_t rwpr_current_rate(uint64_t stock);

/* Display-only remaining-time estimate: scales stock byte/s by the selected (idle)
 * or confirmed recording grade's rate_weight. Never touches start checks or stop limits. */
uint64_t rwpr_display_rate(uint64_t stock);

/* ---- entered from patched stock code ---- */
void rwpr_on_encoder_start(RwRegs *regs);
void rwpr_start_stub(void);
uint32_t rwpr_on_describe(uint64_t object);
#endif
