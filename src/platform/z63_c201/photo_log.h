#ifndef FENESTRA_Z63_PHOTO_LOG_H
#define FENESTRA_Z63_PHOTO_LOG_H

#include <stdint.h>

struct FxZ63PortState;

#define FX_Z63_PHOTO_CONTEXT_KEY UINT32_C(0x06000016)
#define FX_Z63_PHOTO_TONE_KEY UINT32_C(0x07000593)

int fx_z63_photo_log_effective(const struct FxZ63PortState *port);
int fx_z63_photo_log_context_is_photo(void);
void fx_z63_photo_log_curve_c(void *ctx);

#endif
