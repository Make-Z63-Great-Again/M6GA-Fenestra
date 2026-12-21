#ifndef FENESTRA_Z63_RECORD_SESSION_H
#define FENESTRA_Z63_RECORD_SESSION_H

#include "fenestra_platform.h"
#include <stddef.h>
#include <stdint.h>

#define Z63_RECORD_BINDING "camera.video.record_session"
#define Z63_RECORD_BINDING_VERSION 1u

enum { Z63_RECORD_STATUS, Z63_RECORD_BEGIN, Z63_RECORD_STOP };
enum {
    FX_Z63_RECORD_IDLE, FX_Z63_RECORD_ARMED, FX_Z63_RECORD_ACTIVE,
    FX_Z63_RECORD_STOPPING, FX_Z63_RECORD_FAULT,
};
enum {
    FX_Z63_RECORD_KIND_NONE, FX_Z63_RECORD_KIND_H265, FX_Z63_RECORD_KIND_NRAW,
};

/* The session word consumed by the route gates: phase at +0, token at +4. */
typedef struct {
    _Atomic uint32_t phase, token;
    _Atomic uint32_t handle, requested, result;
    uint32_t cfg_lo, cfg_hi;
    uint32_t stock_slot, open_slot, stock_count, open_count;
    /* `bound` is read by the video service while this module writes it, so it
     * is atomic; the offset is unchanged. */
    uint32_t owner, generation;
    _Atomic uint32_t bound;
    uint32_t reserved_owner;
    uint64_t lease;
    uint32_t kind;
    _Atomic uint32_t auto_active;
    _Atomic uint32_t h265_open;
} FxZ63RecordSession;

typedef struct {
    uint32_t phase, token, handle, slot, count, cfg_lo, cfg_hi, result;
} Z63RecordStatus;

_Static_assert(offsetof(FxZ63RecordSession, token) == 4u, "record session gate ABI");
_Static_assert(sizeof(Z63RecordStatus) == 32u, "record status ABI");

int fx_z63_record_active(void);
int fx_z63_record_h265_active(void);
FxZ63RecordSession *fx_z63_record_session_state(void);
void fx_z63_record_session_init(FxZ63RecordSession *);
FxResult fx_z63_record_session_begin(FxPlatformOwner *, uint64_t);
FxResult fx_z63_record_session_stop(FxPlatformOwner *, uint64_t);
FxResult fx_z63_record_session_status(Z63RecordStatus *);
FxResult fx_z63_record_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                const FxServiceRequest *, FxServiceReply *);
uint64_t fx_z63_record_release(uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t);

#endif
