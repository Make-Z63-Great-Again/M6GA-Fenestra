#include "item51.h"
#include "port.h"
#include "record_session.h"
#include "sdk_services/z63_af_overlay.h"
#include "fenestra_weak.h"

FX_WEAK_DECL(void, fx_z63_af_overlay_port_reset, (FxZ63PortState *));

#define FX_Z63_MOVIE_STATE_ADDRESS UINT64_C(0xa03d857e0)

FX_WEAK_DECL(void, fx_z63_blacklevel_clear_policy, (void));

#if defined(__aarch64__)
static uint32_t movie_state(void) {
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_MOVIE_STATE_ADDRESS;
}
#else
extern uint32_t fx_test_z63_movie_state;
static uint32_t movie_state(void) { return fx_test_z63_movie_state; }
#endif

int fx_z63_item51_master(const FxZ63Item51 *state) {
    return state &&
        atomic_load_explicit(&state->master, memory_order_acquire) == FX_Z63_MASTER_ON;
}

int fx_z63_item51_feature_allowed(const FxZ63Item51 *state, uint32_t feature) {
    return fx_z63_item51_master(state) && feature &&
        (atomic_load_explicit(&state->allowed, memory_order_acquire) & feature) == feature;
}

int fx_z63_item51_record_busy(void) {
    FxZ63RecordSession *record = fx_z63_record_session_state();
    if (record &&
        atomic_load_explicit(&record->phase, memory_order_acquire) != FX_Z63_RECORD_IDLE)
        return 1;
    return movie_state() != 0u;
}

int fx_z63_item51_toggle_master(FxZ63PortState *port) {
    if (!port || fx_z63_item51_record_busy()) return 0;
    uint32_t current = atomic_load_explicit(&port->item51.master, memory_order_acquire);
    atomic_store_explicit(&port->item51.master,
                          current == FX_Z63_MASTER_ON ? FX_Z63_MASTER_OFF : FX_Z63_MASTER_ON,
                          memory_order_release);
    if (current == FX_Z63_MASTER_ON) {
        atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_blacklevel_clear_policy))
            fx_z63_blacklevel_clear_policy();
        if (FX_WEAK_HOOK_PRESENT(fx_z63_af_overlay_port_reset))
            fx_z63_af_overlay_port_reset(port);
        else
            atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
    }
    return 1;
}

static int feature_allowed(const FxZ63PortState *port, const char *feature) {
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return port->fenestra_allowed_fn &&
        port->fenestra_allowed_fn(&port->fenestra_adapter, feature);
}

static int selectable(FxZ63PortState *port, const char *feature) {
    return port && fx_z63_item51_master(&port->item51) &&
        feature_allowed(port, feature) &&
        !fx_z63_item51_record_busy();
}

static int feature_selectable(FxZ63PortState *port, uint32_t feature) {
    return port && fx_z63_item51_feature_allowed(&port->item51, feature) &&
        !fx_z63_item51_record_busy();
}


int fx_z63_item51_select_nlog_nr(FxZ63PortState *port, uint32_t level) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_NLOG_NR) ||
        level >= FX_Z63_NLOG_NR_COUNT) return 0;
    atomic_store_explicit(&port->item51.nlog_nr, level, memory_order_release);
    atomic_store_explicit(&port->item51.nlog_nr_selected, 1u, memory_order_release);
    return 1;
}

int fx_z63_item51_select_log_type(FxZ63PortState *port, uint32_t type) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_LOG_TYPE) ||
        type >= FX_Z63_LOG_COUNT) return 0;
    atomic_store_explicit(&port->item51.log_type, type, memory_order_release);
    atomic_store_explicit(&port->item51.log_type_selected, 1u, memory_order_release);
    return 1;
}

int fx_z63_item51_select_view_assist(FxZ63PortState *port, uint32_t state) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) ||
        state >= FX_Z63_VIEW_ASSIST_COUNT) return 0;
    atomic_store_explicit(&port->item51.view_assist, state, memory_order_release);
    atomic_store_explicit(&port->item51.view_assist_selected, 1u, memory_order_release);
    return 1;
}

static uint32_t lut3d_current_log(const FxZ63PortState *port) {
    uint32_t type = FX_Z63_LOG_NLOG;
    if (port && fx_z63_item51_log_type(port, &type) && type < FX_Z63_LOG_COUNT)
        return type;
    return FX_Z63_LOG_NLOG;
}

int fx_z63_item51_select_lut3d_for_log(FxZ63PortState *port, uint32_t log,
                                       uint32_t slot) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_LUT3D) ||
        log >= FX_Z63_LOG_COUNT || slot > FX_Z63_LUT3D_OFF) return 0;
    atomic_store_explicit(&port->item51.lut3d_slots[log], slot, memory_order_release);
    if (log == lut3d_current_log(port))
        atomic_store_explicit(&port->item51.lut3d_slot, slot, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_selected, 1u, memory_order_release);
    return 1;
}

int fx_z63_item51_select_lut3d(FxZ63PortState *port, uint32_t slot) {
    return fx_z63_item51_select_lut3d_for_log(port, lut3d_current_log(port), slot);
}

int fx_z63_item51_select_lut3d_strength(FxZ63PortState *port, uint32_t strength) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_LUT3D) ||
        (strength != FX_Z63_LUT3D_STRENGTH_100 &&
         strength != FX_Z63_LUT3D_STRENGTH_75 &&
         strength != FX_Z63_LUT3D_STRENGTH_50 &&
         strength != FX_Z63_LUT3D_STRENGTH_25))
        return 0;
    atomic_store_explicit(&port->item51.lut3d_strength, strength, memory_order_release);
    return 1;
}

int fx_z63_item51_select_lut3d_route(FxZ63PortState *port, uint32_t route) {
    if ((!feature_selectable(port, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) &&
         !feature_selectable(port, FX_Z63_ITEM51_ALLOW_LUT3D)) ||
        route >= FX_Z63_LUT3D_ROUTE_COUNT) return 0;
    atomic_store_explicit(&port->item51.lut3d_route, route, memory_order_release);
    return 1;
}

int fx_z63_item51_select_lut3d_kind(FxZ63PortState *port, uint32_t kind) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_LUT3D) ||
        kind >= FX_Z63_LUT3D_KIND_COUNT) return 0;
    uint32_t log = lut3d_current_log(port);
    uint32_t mask = atomic_load_explicit(&port->item51.lut3d_kind_mask,
                                         memory_order_acquire);
    mask &= ~(UINT32_C(1) << log);
    if (kind == FX_Z63_LUT3D_KIND_PASSTHROUGH)
        mask |= UINT32_C(1) << log;
    atomic_store_explicit(&port->item51.lut3d_kind_mask, mask, memory_order_release);
    return 1;
}

int fx_z63_item51_select_lut3d_photo_log(FxZ63PortState *port, uint32_t on) {
    if (!feature_selectable(port, FX_Z63_ITEM51_ALLOW_LUT3D) || on > 1u)
        return 0;
    atomic_store_explicit(&port->item51.lut3d_photo_log, on, memory_order_release);
    return 1;
}

int fx_z63_item51_select_blacklevel(FxZ63PortState *port, uint32_t on) {
    if (!selectable(port, "black_level") || on > 1u)
        return 0;
    atomic_store_explicit(&port->item51.blacklevel_stills, on, memory_order_release);
    return 1;
}

int fx_z63_item51_select_af_overlay(FxZ63PortState *port, uint32_t on) {
    if (!selectable(port, "af_subject_overlay") || on > 1u) return 0;
    atomic_store_explicit(&port->item51.af_overlay, on, memory_order_release);
    return 1;
}

uint32_t fx_z63_item51_thermal_policy(const FxZ63PortState *port) {
    if (!port || !fx_z63_item51_master(&port->item51))
        return FX_Z63_THERMAL_POLICY_STOCK;
    uint32_t policy = atomic_load_explicit(&port->item51.thermal_policy,
                                           memory_order_acquire);
    return policy < FX_Z63_THERMAL_POLICY_COUNT ? policy : FX_Z63_THERMAL_POLICY_STOCK;
}

static void item51_reset_thermal_policy(FxZ63PortState *port) {
    if (port)
        atomic_store_explicit(&port->item51.thermal_policy,
                              FX_Z63_THERMAL_POLICY_STOCK, memory_order_release);
}

int fx_z63_item51_nlog_nr(const FxZ63PortState *port, uint32_t *level) {
    if (!port || !level ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_NLOG_NR) ||
        !atomic_load_explicit(&port->item51.nlog_nr_selected, memory_order_acquire))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.nlog_nr, memory_order_acquire);
    if (value >= FX_Z63_NLOG_NR_COUNT) return 0;
    *level = value;
    return 1;
}

int fx_z63_item51_log_type(const FxZ63PortState *port, uint32_t *type) {
    if (!port || !type ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LOG_TYPE) ||
        !atomic_load_explicit(&port->item51.log_type_selected, memory_order_acquire))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.log_type, memory_order_acquire);
    if (value >= FX_Z63_LOG_COUNT) return 0;
    *type = value;
    return 1;
}

int fx_z63_item51_view_assist(const FxZ63PortState *port, uint32_t *state) {
    if (!port || !state ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) ||
        !atomic_load_explicit(&port->item51.view_assist_selected, memory_order_acquire))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.view_assist, memory_order_acquire);
    if (value >= FX_Z63_VIEW_ASSIST_COUNT) return 0;
    *state = value;
    return 1;
}

int fx_z63_item51_lut3d_slot_for_log(const FxZ63PortState *port, uint32_t log,
                                     uint32_t *slot) {
    if (!port || !slot || log >= FX_Z63_LOG_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.lut3d_slots[log],
                                          memory_order_acquire);
    if (value > FX_Z63_LUT3D_OFF) return 0;
    *slot = value;
    return 1;
}

int fx_z63_item51_lut3d_slot(const FxZ63PortState *port, uint32_t *slot) {
    if (!port || !slot ||
        !atomic_load_explicit(&port->item51.lut3d_selected, memory_order_acquire))
        return 0;
    return fx_z63_item51_lut3d_slot_for_log(port, lut3d_current_log(port), slot);
}

int fx_z63_item51_lut3d_strength(const FxZ63PortState *port, uint32_t *strength) {
    if (!port || !strength ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.lut3d_strength, memory_order_acquire);
    if (value != FX_Z63_LUT3D_STRENGTH_100 &&
        value != FX_Z63_LUT3D_STRENGTH_75 &&
        value != FX_Z63_LUT3D_STRENGTH_50 &&
        value != FX_Z63_LUT3D_STRENGTH_25)
        return 0;
    *strength = value;
    return 1;
}

int fx_z63_item51_lut3d_route(const FxZ63PortState *port, uint32_t *route) {
    if (!port || !route ||
        (!fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) &&
         !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D)))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.lut3d_route, memory_order_acquire);
    if (value >= FX_Z63_LUT3D_ROUTE_COUNT) return 0;
    *route = value;
    return 1;
}

int fx_z63_item51_lut3d_kind(const FxZ63PortState *port, uint32_t *kind) {
    return fx_z63_item51_lut3d_kind_for_log(port, lut3d_current_log(port), kind);
}

int fx_z63_item51_lut3d_kind_for_log(const FxZ63PortState *port, uint32_t log,
                                     uint32_t *kind) {
    if (!port || !kind || log >= FX_Z63_LOG_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
    uint32_t mask = atomic_load_explicit(&port->item51.lut3d_kind_mask,
                                         memory_order_acquire);
    *kind = (mask & (UINT32_C(1) << log)) ? FX_Z63_LUT3D_KIND_PASSTHROUGH :
                                            FX_Z63_LUT3D_KIND_CREATIVE;
    return 1;
}

int fx_z63_item51_lut3d_photo_log(const FxZ63PortState *port, uint32_t *on) {
    if (!port || !on ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.lut3d_photo_log,
                                          memory_order_acquire);
    if (value > 1u)
        return 0;
    *on = value;
    return 1;
}

uint32_t fx_z63_item51_blacklevel_stills(const FxZ63PortState *port) {
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !feature_allowed(port, "black_level"))
        return 0u;
    uint32_t value = atomic_load_explicit(&port->item51.blacklevel_stills, memory_order_acquire);
    return value <= 1u ? value : 0u;
}

uint32_t fx_z63_item51_af_overlay(const FxZ63PortState *port) {
    if (!port || !fx_z63_item51_master(&port->item51)) return 0u;
    uint32_t value = atomic_load_explicit(&port->item51.af_overlay, memory_order_acquire);
    return value <= 1u ? value : 0u;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int thermal_stop_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    (void)op;
    item51_reset_thermal_policy(port);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(thermal_stop, {
    .id_code = Z63_FEATURE_THERMAL_STOP,
    .ops_mask = Z63_GATE_HAS_RESET,
    .control = thermal_stop_gate_ctrl,
});
