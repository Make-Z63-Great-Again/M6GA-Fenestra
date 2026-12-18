#include "af_overlay.h"
#include "fenestra_gate.h"
#include "item51.h"
#include "port.h"

int fx_z63_af_overlay_allowed(const FxZ63PortState *port)
{
    return port && fx_z63_item51_master(&port->item51) &&
           fx_z63_fenestra_feature_allowed(port, FX_Z63_AF_OVERLAY_FEATURE_ID);
}

static int overlay_enabled(const FxZ63PortState *port)
{
    return fx_z63_af_overlay_allowed(port) &&
           fx_z63_item51_af_overlay(port) != 0u;
}

int fx_z63_af_overlay_active(const FxZ63PortState *port)
{
    if (!overlay_enabled(port) || !port->af_overlay_state.custom_active)
        return 0;
    return port->af_overlay_state.effective.af == AFCG_AF_SINGLE_POINT &&
           port->af_overlay_state.effective.subject_overlay;
}

int fx_z63_af_overlay_select(FxZ63PortState *port, uint32_t on)
{
    if (!fx_z63_af_overlay_allowed(port) ||
        !fx_z63_item51_select_af_overlay(port, on))
        return 0;
    if (on == 0u || !overlay_enabled(port)) {
        (void)afcg_apply(&port->af_overlay_state, false, 0, 0);
        port->af_overlay_reason = AFCG_OK;
    } else {
        port->af_overlay_state.master_enabled = true;
        port->af_overlay_state.custom_active = false;
        port->af_overlay_reason = AFCG_EVIDENCE_UNKNOWN;
    }
    return 1;
}

void fx_z63_af_overlay_rollback(FxZ63PortState *port)
{
    if (!port)
        return;
    (void)afcg_apply(&port->af_overlay_state, false, 0, 0);
    port->af_overlay_reason = AFCG_OK;
    atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
}

afcg_result fx_z63_af_overlay_apply(FxZ63PortState *port,
                                    const afcg_request *request,
                                    const afcg_evidence *evidence)
{
    if (!port) {
        const afcg_result bad = { AFCG_BAD_ARGUMENT, AFCG_OK };
        return bad;
    }
    const afcg_result result =
        afcg_apply(&port->af_overlay_state, overlay_enabled(port) != 0,
                   request, evidence);
    if (result.request_reason != AFCG_OK)
        port->af_overlay_reason = result.request_reason;
    else if (result.fallback_reason != AFCG_OK)
        port->af_overlay_reason = result.fallback_reason;
    else
        port->af_overlay_reason = AFCG_OK;
    return result;
}

afcg_result fx_z63_af_overlay_refresh(FxZ63PortState *port,
                                      const afcg_evidence *evidence)
{
    if (!port) {
        const afcg_result bad = { AFCG_BAD_ARGUMENT, AFCG_OK };
        return bad;
    }
    const afcg_result result = afcg_refresh(&port->af_overlay_state, evidence);
    if (result.fallback_reason != AFCG_OK)
        port->af_overlay_reason = result.fallback_reason;
    else if (result.request_reason == AFCG_OK &&
             port->af_overlay_state.custom_active)
        port->af_overlay_reason = AFCG_OK;
    return result;
}

afcg_reason fx_z63_af_overlay_reason(const FxZ63PortState *port)
{
    return port ? port->af_overlay_reason : AFCG_BAD_ARGUMENT;
}

/*
 * Both stock photo/video gate call sites call 0x40509BDC with focus mode in
 * w0 (1 AF-S, 2 AF-C). Keep the stock call and its return untouched, record
 * the single-point/subject settings, and fail closed when no validated
 * telemetry is available to the policy core.
 */
uint32_t fx_z63_af_overlay_gate_context(uint32_t focus_mode, void *out)
{
    const uint32_t result = fx_z63_af_overlay_stock_context(focus_mode, out);
    FxZ63PortState *port = fx_z63_port_state();
    if (port && fx_z63_item51_master(&port->item51)) {
        port->af_overlay_focus_mode = focus_mode;
        port->af_overlay_af_area =
            fx_z63_af_overlay_stock_setting_get(UINT32_C(0x0600056D));
        port->af_overlay_subject =
            fx_z63_af_overlay_stock_setting_get(UINT32_C(0x0600058D));
        (void)fx_z63_af_overlay_refresh(port, 0);
    }
    return result;
}
