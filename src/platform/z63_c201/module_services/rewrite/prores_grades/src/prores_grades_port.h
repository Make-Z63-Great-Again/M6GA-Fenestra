/* Functions supplied by the maintainers of the Port. */
#ifndef RWPR_PORT_H
#define RWPR_PORT_H

/* Phase of the video recording session, any codec. IDLE only when every file of
 * the last recording is closed, so after its last video description write. Do not
 * derive it from the stock word 0xA03D857E0: that stays 0 when a recording is
 * started with the camera's own button. "A movie file is being written" ends at
 * the right time but begins too late: the file is not waited for before the encoder
 * is set up (0x40D20584 is followed at once by 0x40D205B4) [high]. Early enough:
 * byte 0xA048BB378, set at 0x407565A8 and cleared by 0x407580BC [high; that it
 * stays 1 through a recording started with the button: medium], and 0x40D20944,
 * where the whole ProRes setup arrives [high].
 * It should have left IDLE, visibly to every core, before stock code reaches the
 * encoder start hook: disable relies on that to notice a recording that is just
 * starting (fact phase-start). If it leaves IDLE later, a state query in between
 * can turn that one recording into a stock HQ one (encoder and label agree), and
 * disable can answer FX_OK while it still runs; keep the routes until it is over.
 * Must not wait. */
typedef enum { RWPR_PHASE_IDLE, RWPR_PHASE_PREPARE, RWPR_PHASE_RECORDING, RWPR_PHASE_FINISHING } RwprPhase;
RwprPhase rwpr_port_recording_phase(void);
int rwpr_port_can_start(void);
#endif
