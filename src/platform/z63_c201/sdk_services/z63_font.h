#ifndef FENESTRA_Z63_SDK_FONT_H
#define FENESTRA_Z63_SDK_FONT_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;
struct z63_font_status_info;

FxResult z63_svc_font_call(struct FxZ63PortState *port,
                           const FxServiceRequest *request,
                           FxServiceReply *reply);
int fx_z63_font_boot(struct FxZ63PortState *port);
int fx_z63_font_restore(struct FxZ63PortState *port);
int fx_z63_font_query(struct FxZ63PortState *port,
                      struct z63_font_status_info *out);

#endif
