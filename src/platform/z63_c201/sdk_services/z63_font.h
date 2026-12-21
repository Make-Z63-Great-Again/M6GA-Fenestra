#ifndef FENESTRA_Z63_SDK_FONT_H
#define FENESTRA_Z63_SDK_FONT_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"
#include "zh_font_loader.h"

struct FxZ63PortState;
struct z63_font_status_info;

FxResult z63_svc_font_call(struct FxZ63PortState *port,
                           const FxServiceRequest *request,
                           FxServiceReply *reply);
int fx_z63_font_boot(struct FxZ63PortState *port);
int fx_z63_font_restore(struct FxZ63PortState *port);
int fx_z63_font_query(struct FxZ63PortState *port,
                      struct z63_font_status_info *out);

/* Plugin ACKs use the Z63_FONT_* codes; transport FxResult errors are all > 2. */
static inline int fx_z63_font_callback_result(FxResult result)
{
    if (result == FX_CAPABILITY)
        return Z63_FONT_ERR_NOT_ACTIVE;
    int rc = (int)result;
    if (rc > Z63_FONT_OK_REUSED_CACHE)
        return Z63_FONT_ERR_INVALID_ARG;
    return rc;
}

#endif
