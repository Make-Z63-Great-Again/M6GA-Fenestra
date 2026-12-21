#include "item51.h"
#include "port.h"
#include "record_session.h"

extern int fx_z63_worker_present(const FxZ63PortState *, const char *)
    __attribute__((weak));
extern FxResult fx_z63_worker_ui_route(FxZ63PortState *, const char *,
                                       uint32_t, uint32_t, uint32_t)
    __attribute__((weak));
extern int fx_z63_worker_action(FxZ63PortState *, const char *, uint32_t)
    __attribute__((weak));
extern int fx_z63_desq_plugin_rows(uint32_t, uint32_t *)
    __attribute__((weak));

#define FX_Z63_MOVIE_STATE_ADDRESS UINT64_C(0xa03d857e0)
#define FX_Z63_NRAW_DEFAULT (FX_Z63_NRAW_HIGH)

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
    if (record && atomic_load_explicit(&record->phase, memory_order_acquire) != FX_Z63_RECORD_IDLE)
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
        atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
        port->af_overlay_state.master_enabled = false;
        port->af_overlay_state.custom_active = false;
        port->af_overlay_reason = AFCG_OK;
        fx_z63_item51_clear_opengate(port);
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

static int worker_named(const FxZ63PortState *port, const char *primary,
                        const char *short_name) {
    if (!fx_z63_worker_present || !port) return 0;
    return fx_z63_worker_present(port, primary) ||
           (short_name && fx_z63_worker_present(port, short_name));
}

#ifdef FX_Z63_H265_QUALITY
static FxResult route_worker_ui(FxZ63PortState *port, const char *primary,
                                const char *short_name, uint32_t id,
                                uint32_t event, uint32_t value) {
    if (!fx_z63_worker_ui_route) return FX_CAPABILITY;
    FxResult result = fx_z63_worker_ui_route(port, primary, id, event, value);
    if (result == FX_EMPTY && short_name)
        result = fx_z63_worker_ui_route(port, short_name, id, event, value);
    return result;
}
#endif

static int route_worker_action(FxZ63PortState *port, const char *primary,
                               const char *short_name, uint32_t value) {
    if (!fx_z63_worker_action) return 0;
    return fx_z63_worker_action(port, primary, value) ||
           (short_name && fx_z63_worker_action(port, short_name, value));
}

int fx_z63_item51_select_h265(FxZ63PortState *port, uint32_t tier) {
    if (!selectable(port, "h265_quality") || tier >= Z63_H265_TIER_COUNT) return 0;
#ifdef FX_Z63_H265_QUALITY
    if (worker_named(port, "h265_quality", "h265q")) {
        return route_worker_ui(port, "h265_quality", "h265q", 2u,
                               FX_INPUT_CHANGE, tier) == FX_OK ? 1u : 0u;
    }
#endif
    atomic_store_explicit(&port->item51.h265_tier, tier, memory_order_release);
    atomic_store_explicit(&port->item51.h265_selected, 1u, memory_order_release);
    return 1;
}

int fx_z63_item51_select_nraw(FxZ63PortState *port, uint32_t tier) {
    if (!selectable(port, "nraw_tier") || tier > FX_Z63_NRAW_HIGH) return 0;
    atomic_store_explicit(&port->item51.nraw_tier, tier, memory_order_release);
    atomic_store_explicit(&port->item51.nraw_selected, 1u, memory_order_release);
    return 1;
}

int fx_z63_item51_select_desqueeze(FxZ63PortState *port, uint32_t ratio) {
    if (!selectable(port, "desqueeze") || ratio >= FX_Z63_DESQ_COUNT) {
        if (port) atomic_store_explicit(&port->desqueeze_error,
                                        (uint32_t)FX_BUSY, memory_order_release);
        return 0;
    }
    if (worker_named(port, "desqueeze", "desq")) {
        uint32_t action = ratio == FX_Z63_DESQ_OFF ? FX_Z63_DESQ_COUNT : ratio;
        int queued = route_worker_action(port, "desqueeze", "desq", action);
        atomic_store_explicit(&port->desqueeze_error,
                              queued ? 0u : (uint32_t)FX_BUSY, memory_order_release);
        return queued ? 1u : 0u;
    }
    atomic_store_explicit(&port->desqueeze_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.desqueeze, ratio, memory_order_release);
    atomic_store_explicit(&port->desqueeze_error, 0u, memory_order_release);
    return 1;
}

int fx_z63_item51_apply_desqueeze_rows(FxZ63PortState *port, uint32_t packed) {
    if (!port) return 0;
    if (!fx_z63_desq_plugin_rows) {
        atomic_store_explicit(&port->desqueeze_error,
                              (uint32_t)FX_CAPABILITY, memory_order_release);
        return 0;
    }
    if (!fx_z63_item51_master(&port->item51) || fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->desqueeze_error,
                              (uint32_t)FX_BUSY, memory_order_release);
        return 0;
    }
    uint32_t ratio = FX_Z63_DESQ_OFF;
    if (!fx_z63_desq_plugin_rows(packed, &ratio) || ratio >= FX_Z63_DESQ_COUNT) {
        atomic_store_explicit(&port->desqueeze_error,
                              (uint32_t)FX_ARGUMENT, memory_order_release);
        return 0;
    }
    if (ratio != FX_Z63_DESQ_OFF && !feature_allowed(port, "desqueeze")) {
        atomic_store_explicit(&port->desqueeze_error,
                              (uint32_t)FX_CAPABILITY, memory_order_release);
        return 0;
    }
    atomic_store_explicit(&port->item51.desqueeze, ratio, memory_order_release);
    atomic_store_explicit(&port->desqueeze_rows,
                          ratio == FX_Z63_DESQ_OFF ? 0u : packed,
                          memory_order_release);
    atomic_store_explicit(&port->desqueeze_error, 0u, memory_order_release);
    return 1;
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

static int opengate_rate_allowed(const FxZ63Item51 *state, uint32_t rate) {
    /* 30/25/24p only. Full-height readout is 4040 rows against the 3432 the
     * sensor does at 6K 60p; at 50p that leaves under 2% of line rate and no
     * margin on the 12-bit link, and 60p needs 17.7% more than stock ever
     * reads out. Neither is offered until a camera trace shows them safe. */
    if (rate >= FX_Z63_NRAW_RATE_30 && rate <= FX_Z63_NRAW_RATE_24)
        return 1;
    (void)state;
    return 0;
}

static uint32_t row_rate(uint32_t row) {
    if (row >= 0x3190u && row <= 0x3194u) return FX_Z63_NRAW_RATE_59_94 + row - 0x3190u;
    if (row >= 0x3197u && row <= 0x319bu) return FX_Z63_NRAW_RATE_59_94 + row - 0x3197u;
    return 0u;
}

static uint32_t row_kind(uint32_t row) {
    if (row >= 0x3190u && row <= 0x3194u) return FX_Z63_NRAW_OPENGATE_6K;
    if (row >= 0x3197u && row <= 0x319bu) return FX_Z63_NRAW_OPENGATE_4K;
    return 0u;
}

int fx_z63_item51_qualify_opengate_50p(FxZ63PortState *port, int allowed) {
    if (!port) return 0;
    atomic_store_explicit(&port->item51.opengate_50p_qualified,
                          allowed ? 1u : 0u, memory_order_release);
    if (port->item51.imenu_ready)
        port->item51.imenu_count = FX_Z63_IMENU_STOCK + 6u + (allowed ? 2u : 0u);
    if (!allowed && atomic_load_explicit(&port->item51.opengate_rate,
                                         memory_order_acquire) == FX_Z63_NRAW_RATE_50)
        fx_z63_item51_clear_opengate(port);
    return 1;
}

int fx_z63_item51_select_opengate(FxZ63PortState *port, uint32_t kind, uint32_t rate) {
    if (!fx_z63_item51_opengate_available(port, 6u) ||
        fx_z63_item51_record_busy() ||
        (kind != FX_Z63_NRAW_OPENGATE_4K && kind != FX_Z63_NRAW_OPENGATE_6K) ||
        !opengate_rate_allowed(&port->item51, rate))
        return 0;
    atomic_store_explicit(&port->item51.opengate_rate, rate, memory_order_release);
    atomic_store_explicit(&port->item51.opengate_kind, kind, memory_order_release);
    return 1;
}

void fx_z63_item51_clear_opengate(FxZ63PortState *port) {
    if (!port) return;
    atomic_store_explicit(&port->item51.opengate_kind, FX_Z63_NRAW_OPENGATE_OFF,
                          memory_order_release);
    atomic_store_explicit(&port->item51.opengate_rate, 0u, memory_order_release);
}

uint32_t fx_z63_item51_thermal_policy(const FxZ63PortState *port) {
    if (!port || !fx_z63_item51_master(&port->item51))
        return FX_Z63_THERMAL_POLICY_STOCK;
    uint32_t policy = atomic_load_explicit(&port->item51.thermal_policy,
                                           memory_order_acquire);
    return policy < FX_Z63_THERMAL_POLICY_COUNT ? policy : FX_Z63_THERMAL_POLICY_STOCK;
}

int fx_z63_item51_set_thermal_policy(FxZ63PortState *port, uint32_t policy) {
    if (!port || !fx_z63_item51_master(&port->item51) ||
        policy >= FX_Z63_THERMAL_POLICY_COUNT)
        return 0;
    atomic_store_explicit(&port->item51.thermal_policy, policy, memory_order_release);
    return 1;
}

int fx_z63_item51_cycle_thermal_policy(FxZ63PortState *port) {
    uint32_t current = fx_z63_item51_thermal_policy(port);
    if (!port || !fx_z63_item51_master(&port->item51)) return 0;
    return fx_z63_item51_set_thermal_policy(port, (current + 1u) % FX_Z63_THERMAL_POLICY_COUNT);
}

void fx_z63_item51_reset_thermal_policy(FxZ63PortState *port) {
    if (port)
        atomic_store_explicit(&port->item51.thermal_policy,
                              FX_Z63_THERMAL_POLICY_STOCK, memory_order_release);
}

int fx_z63_item51_choose_opengate_row(FxZ63PortState *port, uint32_t file_type,
                                      uint32_t row) {
    if (!fx_z63_item51_opengate_available(port, file_type) ||
        fx_z63_item51_record_busy())
        return 0;
    uint32_t kind = row_kind(row), rate = row_rate(row);
    if (!kind || !opengate_rate_allowed(&port->item51, rate)) {
        fx_z63_item51_clear_opengate(port);
        return 1;
    }
    return fx_z63_item51_select_opengate(port, kind, rate);
}

int fx_z63_item51_opengate(const FxZ63PortState *port, uint32_t file_type,
                           uint32_t *kind, uint32_t *rate) {
    if (!fx_z63_item51_opengate_available(port, file_type))
        return 0;
    uint32_t k = atomic_load_explicit(&port->item51.opengate_kind, memory_order_acquire);
    uint32_t r = atomic_load_explicit(&port->item51.opengate_rate, memory_order_acquire);
    if ((k != FX_Z63_NRAW_OPENGATE_4K && k != FX_Z63_NRAW_OPENGATE_6K) ||
        !opengate_rate_allowed(&port->item51, r))
        return 0;
    if (kind) *kind = k;
    if (rate) *rate = r;
    return 1;
}

int fx_z63_item51_opengate_row_allowed(const FxZ63PortState *port, uint32_t file_type,
                                       uint32_t row) {
    if (!fx_z63_item51_opengate_available(port, file_type))
        return 0;
    uint32_t kind = row_kind(row), rate = row_rate(row);
    return kind && opengate_rate_allowed(&port->item51, rate);
}

int fx_z63_item51_opengate_available(const FxZ63PortState *port, uint32_t file_type) {
    if (!port || file_type != 6u || !fx_z63_item51_master(&port->item51))
        return 0;
    if (!feature_allowed(port, "nraw_opengate")) return 0;
#if !defined(__aarch64__)
    return 1;
#else
    extern int fx_card_port_attachment_ready(void);
    extern int fx_card_port_boot_aborted(void);
    return fx_card_port_attachment_ready() && !fx_card_port_boot_aborted();
#endif
}

uint32_t fx_z63_item51_opengate_row_id(uint32_t kind, uint32_t rate) {
    if (rate < FX_Z63_NRAW_RATE_59_94 || rate > FX_Z63_NRAW_RATE_24)
        return 0u;
    if (kind == FX_Z63_NRAW_OPENGATE_6K) return 0x3190u + rate - FX_Z63_NRAW_RATE_59_94;
    if (kind == FX_Z63_NRAW_OPENGATE_4K) return 0x3197u + rate - FX_Z63_NRAW_RATE_59_94;
    return 0u;
}

uint32_t fx_z63_item51_opengate_imenu_slot(uint32_t kind, uint32_t rate) {
    if (kind == FX_Z63_NRAW_OPENGATE_6K && rate >= FX_Z63_NRAW_RATE_30 && rate <= FX_Z63_NRAW_RATE_24)
        return rate - FX_Z63_NRAW_RATE_30;
    if (kind == FX_Z63_NRAW_OPENGATE_4K && rate >= FX_Z63_NRAW_RATE_30 && rate <= FX_Z63_NRAW_RATE_24)
        return 3u + rate - FX_Z63_NRAW_RATE_30;
    if (kind == FX_Z63_NRAW_OPENGATE_6K && rate == FX_Z63_NRAW_RATE_50) return 6u;
    if (kind == FX_Z63_NRAW_OPENGATE_4K && rate == FX_Z63_NRAW_RATE_50) return 7u;
    return UINT32_MAX;
}

int fx_z63_item51_opengate_from_imenu(uint32_t slot, uint32_t *kind, uint32_t *rate) {
    if (!kind || !rate) return 0;
    if (slot < 3u) {
        *kind = FX_Z63_NRAW_OPENGATE_6K;
        *rate = FX_Z63_NRAW_RATE_30 + slot;
        return 1;
    }
    if (slot < 6u) {
        *kind = FX_Z63_NRAW_OPENGATE_4K;
        *rate = FX_Z63_NRAW_RATE_30 + (slot - 3u);
        return 1;
    }
    if (slot == 6u) {
        *kind = FX_Z63_NRAW_OPENGATE_6K;
        *rate = FX_Z63_NRAW_RATE_50;
        return 1;
    }
    if (slot == 7u) {
        *kind = FX_Z63_NRAW_OPENGATE_4K;
        *rate = FX_Z63_NRAW_RATE_50;
        return 1;
    }
    return 0;
}

int fx_z63_imenu_build(FxZ63Item51 *state, const uint16_t *icons_high,
                       const uint16_t *icons_normal, const uint32_t *conditions,
                       const uint32_t *labels) {
    static const uint32_t twin[8] = {2u, 3u, 4u, 7u, 8u, 9u, 1u, 6u};
    if (!state || !icons_high || !icons_normal || !conditions || !labels)
        return 0;
    for (uint32_t i = 0u; i < FX_Z63_IMENU_STOCK; ++i) {
        state->imenu_icons_high[i] = icons_high[i];
        state->imenu_icons_normal[i] = icons_normal[i];
        state->imenu_conditions[i] = conditions[i];
        state->imenu_labels[i] = labels[i];
    }
    for (uint32_t i = 0u; i < 8u; ++i) {
        uint32_t to = FX_Z63_IMENU_STOCK + i;
        uint32_t from = twin[i];
        state->imenu_icons_high[to] = icons_high[from];
        state->imenu_icons_normal[to] = icons_normal[from];
        state->imenu_conditions[to] = conditions[from];
        state->imenu_labels[to] = labels[from];
    }
    state->imenu_count = FX_Z63_IMENU_STOCK + 6u +
        (atomic_load_explicit(&state->opengate_50p_qualified, memory_order_acquire) ? 2u : 0u);
    state->imenu_ready = 1u;
    return 1;
}

int fx_z63_item51_h265_tier(const FxZ63PortState *port, uint32_t *tier) {
    if (!port || !tier || !fx_z63_item51_master(&port->item51) ||
        !feature_allowed(port, "h265_quality") ||
        !atomic_load_explicit(&port->item51.h265_selected, memory_order_acquire))
        return 0;
#ifdef FX_Z63_H265_QUALITY
    if (atomic_load_explicit(&port->h265.bound, memory_order_acquire))
        return 0;
#endif
    uint32_t value = atomic_load_explicit(&port->item51.h265_tier, memory_order_acquire);
    if (value >= Z63_H265_TIER_COUNT) return 0;
    *tier = value;
    return 1;
}

int fx_z63_item51_nraw_tier(const FxZ63PortState *port, uint32_t *tier) {
    if (!port || !tier || !fx_z63_item51_master(&port->item51) ||
        !feature_allowed(port, "nraw_tier") ||
        !atomic_load_explicit(&port->item51.nraw_selected, memory_order_acquire))
        return 0;
    uint32_t value = atomic_load_explicit(&port->item51.nraw_tier, memory_order_acquire);
    if (value > FX_Z63_NRAW_HIGH) return 0;
    *tier = value;
    return 1;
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

uint32_t fx_z63_item51_desq_ratio(const FxZ63PortState *port) {
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !feature_allowed(port, "desqueeze")) return FX_Z63_DESQ_OFF;
    uint32_t value = atomic_load_explicit(&port->item51.desqueeze, memory_order_acquire);
    return value < FX_Z63_DESQ_COUNT ? value : FX_Z63_DESQ_OFF;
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
