/* camera.system.language v1 (port_language.h), camera-agnostic part. */
#ifndef FENESTRA_LANGUAGE_SERVICE_H
#define FENESTRA_LANGUAGE_SERVICE_H
#include "fenestra_platform.h"
#include "port_language.h"
#include <stdatomic.h>

extern _Atomic uint32_t fx_lang_unlock_active;

FxResult fx_language_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_language_stop(void);

/* From the Port. */
uint32_t fx_language_place(void);
int fx_language_read_ram(uint32_t *prop, uint32_t *locale);
int fx_language_write_ram(uint32_t prop, uint32_t locale);
void fx_language_refresh(void);

#endif
