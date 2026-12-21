#include "z63_nlog_nr.h"

#include "fenestra_z63_sdk.h"
#include "../nlog_nr_runtime.h"

FxResult z63_svc_nlog_nr_apply(struct FxZ63PortState *port, uint32_t level)
{
    if (!port || level > FX_Z63_NLOG_NR_LEVEL_HIGH)
        return FX_ARGUMENT;
    return fx_z63_nlog_nr_apply(port, level) == 0 ? FX_OK : FX_CAPABILITY;
}

FxResult z63_svc_nlog_nr_restore(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return fx_z63_nlog_nr_restore(port) == 0 ? FX_OK : FX_CAPABILITY;
}
