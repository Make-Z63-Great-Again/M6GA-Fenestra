#ifndef FENESTRA_Z63_RECORD_SESSION_H
#define FENESTRA_Z63_RECORD_SESSION_H

#include "fenestra_platform.h"
#include "fenestra_record_service.h"
#include <stdatomic.h>
#include <stdint.h>

#define Z63_RECORD_BINDING FX_Z63_RECORD_BINDING
#define Z63_RECORD_BINDING_VERSION FX_Z63_RECORD_VERSION

/* Read by the services that must not change settings during a session. */
typedef struct {
    _Atomic uint32_t phase, requested, bound;
    uint32_t cfg_lo, cfg_hi;
} FxZ63RecordSession;

typedef FxZ63RecordStatus Z63RecordStatus;

_Static_assert(sizeof(Z63RecordStatus) == 48u, "record status ABI");

typedef struct {
    _Atomic uint32_t revision;
} FxZ63RecordHook;

int fx_z63_record_active(void);
FxZ63RecordSession *fx_z63_record_session_state(void);
void fx_z63_record_session_init(FxZ63RecordSession *);
FxResult fx_z63_record_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                const FxServiceRequest *, FxServiceReply *);
uint64_t fx_z63_record_release(uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t);

#endif
