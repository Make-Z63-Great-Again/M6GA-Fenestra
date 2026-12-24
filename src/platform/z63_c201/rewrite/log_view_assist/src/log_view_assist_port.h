/* Supplied by the maintainers. All are called from a Port task and from the stock display task, so they
 * must only read: no waits, locks, card access, floating point or SIMD, no call into stock code (the hook
 * places save the general registers only), and they must be safe in both. */
#ifndef LOG_VIEW_ASSIST_PORT_H
#define LOG_VIEW_ASSIST_PORT_H
#include "log_view_assist.h"

/* Log pipeline: the curve really in use now. 0 = N-Log or no custom Log (also SDR, HLG), 1 = S-Log3,
 * 2 = Log3G10. A choice that is only stored in the menu does not count. */
uint32_t rwva_port_log_type(void);
/* Mode tracking: RWVA_SCENE_VIDEO for the live movie picture (stand-by and recording),
 * RWVA_SCENE_PHOTO for the live photo picture, RWVA_SCENE_OTHER for everything else and when unsure.
 * Do not decide this from the scene word 0xA03D42108 alone: in the emulator it stayed at 10 after the switch
 * went from movie back to photo, and our movie tables would then stay on the photo picture. Item 0x02000003
 * (word 0xA03F20F04, 1 = movie side) did follow the switch there: answer VIDEO only while it is 1. */
uint32_t rwva_port_scene(void);
/* z63.tone: the present value of key 0x06001862 (FX_Z63_TONE_KEY_VIEW_ASSIST). Not FX_OK = unknown. Stock code
 * decides from the same item whether a picture record gets a View Assist mark, +0x3C (PC round 4 [high]). */
FxResult rwva_port_view_assist(uint32_t *value);

/* User LUT (the maintainers' own code): the record to show now, or 0. In movie view this feature
 * itself adds "only while View Assist is on"; in photo view the answer is used as it is, so today's
 * photo behaviour is decided by the maintainers alone. `generation` changes with every publication.
 * A record must not change from its publication until it is no longer returned here and rwva_in_use() has
 * been false for one second. */
typedef struct { const RwvaSet *record; uint32_t generation; } RwvaUserLut;
RwvaUserLut rwva_port_user_lut(void);
#endif
