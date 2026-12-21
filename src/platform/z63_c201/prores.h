#ifndef FENESTRA_Z63_PRO_RES_H
#define FENESTRA_Z63_PRO_RES_H

#include "fenestra_platform.h"
#include "port.h"

#define FX_Z63_PRO_RES_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define FX_Z63_PRO_RES_TONE_KEY      UINT32_C(0x06000f3d)
#define FX_Z63_PRO_RES_TYPE          UINT32_C(4)

/* The four ProRes 422 grades share Nikon file type 4. HQ is the stock type and
 * tone path. 422/LT/Proxy additionally need the G4 writer hooks that rewrite the
 * start-block type, the MOV sample description and the NCTG class. Those hooks
 * are not linked into this Port, so only HQ may be enabled until the external
 * writer path is proven consistent on the exact C2.01 image. */
#ifndef FX_Z63_PRO_RES_WRITER
#define FX_Z63_PRO_RES_WRITER 0
#endif

enum {
    FX_Z63_PRO_RES_HQ,
    FX_Z63_PRO_RES_422,
    FX_Z63_PRO_RES_LT,
    FX_Z63_PRO_RES_PROXY
};

int fx_z63_prores_read(FxZ63PortState *, uint32_t *value, uint32_t *readable,
                       uint32_t *writable, uint32_t movie, int admitted);
FxResult fx_z63_prores_apply(FxZ63PortState *, uint32_t value, uint32_t movie, int admitted);
uint64_t fx_z63_prores_row_bps(const volatile uint64_t *row, uint64_t stock_bps);
FxResult fx_z63_prores_restore(FxZ63PortState *, uint32_t movie);
uint32_t fx_z63_prores_movie_state(void);
void fx_z63_prores_master_off(FxZ63PortState *);
void fx_z63_prores_stop_drained(FxZ63PortState *, uint32_t movie);
void fx_z63_prores_service(FxZ63PortState *);
void fx_z63_prores_service_locked(FxZ63PortState *);
int fx_z63_prores_retire_queue(FxZ63PortState *, FxPlatformOwner *, uint64_t token);

#endif
