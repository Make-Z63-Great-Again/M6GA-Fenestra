/* camera.exposure.highlight v1 (port_highlight_metering.h), the part that is the same on every camera.
 *
 * A Port adds the binding, one place where its metering takes over the fine-tuning of highlight-weighted metering
 * and passes that value through fx_highlight_value(), and the functions of the last section. */
#ifndef FENESTRA_HIGHLIGHT_METERING_H
#define FENESTRA_HIGHLIGHT_METERING_H
#include "fenestra_platform.h"
#include "port_highlight_metering.h"

/* The value to meter with instead of the camera's own. Both in 1/(6 * per_sixth) EV, so any finer unit of a camera
 * works. Any task; does not wait. */
int32_t fx_highlight_value(int32_t camera, int32_t per_sixth);
FxResult fx_highlight_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_highlight_stop(void);

/* From the Port. */
typedef struct { int32_t extra_max, total_max; } FxHighlightLimits;     /* sixths of an EV */
extern const FxHighlightLimits fx_highlight_limits;
uint32_t fx_highlight_place(void);                                      /* HIGHLIGHT_READY, _TAKEN or _FAILED */
void fx_highlight_selected(uint32_t *photo, uint32_t *video);           /* HIGHLIGHT_NO, _YES or _UNKNOWN */
#endif
