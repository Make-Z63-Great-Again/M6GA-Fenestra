/* camera.video.orientation v1 (port_orientation.h), the part that is the same on every camera.
 *
 * A Port adds the binding, one place in its movie writer that asks fx_orientation_matrix() for the matrix of the
 * video track, and the two functions below. */
#ifndef FENESTRA_VIDEO_ORIENTATION_H
#define FENESTRA_VIDEO_ORIENTATION_H
#include "fenestra_platform.h"
#include "port_orientation.h"

enum { FX_ORIENTATION_MATRIX_BYTES = 36u };
/* The tkhd matrix to write instead of the camera's own, or 0: keep that one. Any task; does not wait. */
const uint8_t *fx_orientation_matrix(void);
FxResult fx_orientation_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_orientation_stop(void);

/* From the Port. */
uint32_t fx_orientation_place(void);         /* ORIENTATION_READY, _TAKEN or _FAILED */
uint32_t fx_orientation_posture(void);       /* POSTURE_...; POSTURE_UNKNOWN when the camera cannot tell */
#endif
