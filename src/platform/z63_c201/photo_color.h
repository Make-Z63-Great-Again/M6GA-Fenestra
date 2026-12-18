#ifndef FENESTRA_Z63_PHOTO_COLOR_H
#define FENESTRA_Z63_PHOTO_COLOR_H

#include "fenestra_platform.h"

#define FX_Z63_PHOTO_COLOR "camera.photo.color"
#define FX_Z63_PHOTO_COLOR_VERSION 1u

/* Keys proven from the C2.01 DSID -> setting-ID table.  The previous
 * 0x05000590 value is Active D-Lighting (HIGH/NORM/LOW/OFF), and
 * 0x07000526 is flash TTL compensation; neither is Picture Control. */
#define FX_Z63_KEY_PICTURE_CONTROL UINT32_C(0x07000f12)
#define FX_Z63_KEY_WB_MODE         UINT32_C(0x07000510)
#define FX_Z63_KEY_WB_AUTO_TYPE    UINT32_C(0x07000f0a)
#define FX_Z63_KEY_WB_COLOR_TEMP   UINT32_C(0x0700051a)
#define FX_Z63_KEY_WB_FLUOR_TYPE   UINT32_C(0x07000515)
#define FX_Z63_KEY_PRESET_WB_INDEX UINT32_C(0x0700051c)

FxResult fx_z63_photo_color(uint32_t, const FxServiceRequest *, FxServiceReply *);

#endif
