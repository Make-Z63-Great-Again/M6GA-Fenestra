/* camera.video.orientation v1 (port_orientation.h), the part that is the same on every camera.
 *
 * A Port adds the binding, one place in its movie writer that asks fx_orientation_matrix() for the matrix of the
 * video track, and the two functions below. */
#ifndef FENESTRA_VIDEO_ORIENTATION_H
#define FENESTRA_VIDEO_ORIENTATION_H
#include "fenestra_platform.h"
#include "port_orientation.h"

enum { FX_ORIENTATION_MATRIX_BYTES = 36u };
/* Recording-start orientation lock per movie writer and full ISO/IEC 14496-12 /
 * QuickTime tkhd display matrix with (tx, ty) translation. */
void fx_orientation_sample(uint64_t writer);
void fx_orientation_close(uint64_t writer);
int fx_orientation_build_matrix(uint64_t writer, const uint8_t *from,
                                uint32_t width, uint32_t height,
                                uint8_t out[FX_ORIENTATION_MATRIX_BYTES]);
/* Legacy rotation-only lookup (kept for compatibility). */
const uint8_t *fx_orientation_matrix(void);
FxResult fx_orientation_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_orientation_stop(void);

/* From the Port. */
uint32_t fx_orientation_place(void);         /* ORIENTATION_READY, _TAKEN or _FAILED */
uint32_t fx_orientation_posture(void);       /* POSTURE_...; POSTURE_UNKNOWN when the camera cannot tell */
#endif
