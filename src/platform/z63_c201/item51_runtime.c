#include "item51_runtime.h"
#include "item51.h"
#include "port.h"
#include "h265_log3g10.h"
#include "view_assist_runtime.h"

int fx_z63_item51_apply_log_type(FxZ63PortState *port, uint32_t type)
{
    if (!port || type >= FX_Z63_LOG_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LOG_TYPE) ||
        fx_z63_item51_record_busy())
        return -1;
    uint32_t old = Z63_LOG_TYPE_NLOG;
    if (fx_z63_item51_log_type(port, &old))
        old = old == FX_Z63_LOG_SLOG3 ? Z63_LOG_TYPE_SLOG3 :
              old == FX_Z63_LOG_LOG3G10 ? Z63_LOG_TYPE_LOG3G10 :
                                         Z63_LOG_TYPE_NLOG;
    else
        old = Z63_LOG_TYPE_NLOG;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return -1;
    if (z63_log_type_apply_io(&backend->log, type) != 0)
        return -1;
    if (!fx_z63_item51_select_log_type(port, type)) {
        (void)z63_log_type_apply_io(&backend->log, old);
        return -1;
    }
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

int fx_z63_item51_log_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return -1;
    if (z63_log_type_apply_io(&backend->log, Z63_LOG_TYPE_NLOG) != 0)
        return -1;
    fx_z63_view_assist_lut_invalidate();
    return 0;
}
