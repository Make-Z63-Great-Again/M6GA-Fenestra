#ifndef FENESTRA_Z63_RECORD_SESSION_H
#define FENESTRA_Z63_RECORD_SESSION_H

#include "fenestra_platform.h"
#include <stdatomic.h>
#include <stdint.h>

enum {
    FX_Z63_RECORD_IDLE = 0u,
    FX_Z63_RECORD_ARMED,
    FX_Z63_RECORD_ACTIVE,
};

/* Read by the services that must not change settings during a session. */
typedef struct {
    _Atomic uint32_t phase, requested, bound;
    uint32_t cfg_lo, cfg_hi;
} FxZ63RecordSession;

int fx_z63_record_active(void);
FxZ63RecordSession *fx_z63_record_session_state(void);
void fx_z63_record_session_init(FxZ63RecordSession *);
uint64_t fx_z63_record_release(uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t);

#endif
