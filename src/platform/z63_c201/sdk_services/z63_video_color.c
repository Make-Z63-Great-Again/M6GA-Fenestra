#include "z63_video_color.h"
#include "../port.h"
#include "../item51.h"
#include "h265_log3g10.h"
#include "../log_interlock.h"
#include "z63_log_curve.h"
#include "z63_tone.h"
#include "../log_pipeline.h"
#include "fenestra_memory.h"

#include <stdatomic.h>

extern z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *port);
extern void z63_svc_view_assist_invalidate(void) __attribute__((weak));

#define VA_NONE UINT32_C(0xffffffff)
#define DISPLAY_DATA_BYTES FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES
#define DISPLAY_ASSETS FX_Z63_VIDEO_LOG_DISPLAY_ASSETS

static _Atomic uint32_t s_lock;

/* camera.video.color transaction state (Port static storage, never exposed). */
static uintptr_t s_owner;
static uint64_t s_token;
static uint32_t s_attached;
static uint32_t s_generation = 1u;
static uint32_t s_committed;
static uint32_t s_fault;
static uint32_t s_curve_staged, s_va_staged;
static FxZ63VideoColorCurve s_curve;
static FxZ63VideoColorViewAssist s_va;
static z63_log_snapshot_t s_log_snapshot;
static uint32_t s_old_tone_key, s_old_tone, s_tone_generation;
static uint32_t s_old_va_active;
static uint32_t s_commit_log_type;
static uint32_t s_tone_applied;

/* Published View Assist record, double-buffered in Port RW storage. */
static uint8_t s_va_records[2][FX_Z63_VIDEO_COLOR_VA_BYTES];
static _Atomic uint32_t s_va_active = VA_NONE;
static _Atomic uint32_t s_va_generation = 1u;
static _Atomic uint32_t s_va_commits;
static _Atomic uint32_t s_no_va_commits;
static _Atomic uint32_t s_va_last_row0[3];
static _Atomic uint32_t s_va_last_en;

/* camera.video.photo_log published cache, double-buffered. */
static FxZ63PhotoLogCache s_photo_slots[2];
static _Atomic uint32_t s_photo_active = VA_NONE;
static _Atomic uint32_t s_photo_generation = 1u;
static uintptr_t s_photo_owner;
static uint64_t s_photo_token;
static uint32_t s_photo_attached;

/* camera.video.log_display staged and published generations. */
static FxZ63LogDisplayConfig s_display_config_staged;
static FxZ63LogDisplayConfig s_display_config_active;
static uint8_t s_display_data_staged[DISPLAY_ASSETS][DISPLAY_DATA_BYTES];
static uint8_t s_display_data_active[DISPLAY_ASSETS][DISPLAY_DATA_BYTES];
static uint32_t s_display_bytes_staged[DISPLAY_ASSETS];
static uint32_t s_display_bytes_active[DISPLAY_ASSETS];
static uint32_t s_display_config_valid, s_display_asset_mask;
static _Atomic uint32_t s_display_active_valid;
static _Atomic uint32_t s_display_generation = 1u;
static uintptr_t s_display_owner;
static uint64_t s_display_token;
static uint32_t s_display_attached;

#define UI_COMMANDS 8u
static FxZ63VideoColorView s_ui_view;
static uint32_t s_ui_sequence;
static FxZ63VideoColorCommand s_ui_commands[UI_COMMANDS];
static uint32_t s_ui_head, s_ui_tail;
static FxZ63VideoColorDiag s_ui_diag;
static uint32_t s_ui_diag_seq;
static char s_lut_list[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_LIST_MAX][64];
static uint32_t s_lut_list_count[FX_Z63_LOG_COUNT];
static uint32_t s_lut_list_seq[FX_Z63_LOG_COUNT];
static FxZ63VideoColorListMeta s_list_meta[2];
static uint32_t s_list_meta_mask;
static int32_t s_last_attach_rc;
static uint32_t s_attach_fails;

static int lock_acquire(void)
{
    uint32_t idle = 0u;
    return atomic_compare_exchange_strong_explicit(
        &s_lock, &idle, 1u, memory_order_acquire, memory_order_relaxed);
}

static void ui_clear_locked(void)
{
    memset(&s_ui_view, 0, sizeof(s_ui_view));
    memset(s_ui_commands, 0, sizeof(s_ui_commands));
    s_ui_sequence = 0u;
    s_ui_head = 0u;
    s_ui_tail = 0u;
    memset(s_lut_list, 0, sizeof(s_lut_list));
    memset(s_lut_list_count, 0, sizeof(s_lut_list_count));
    memset(s_list_meta, 0, sizeof(s_list_meta));
    s_list_meta_mask = 0u;
    for (uint32_t i = 0u; i < FX_Z63_LOG_COUNT; ++i)
        ++s_lut_list_seq[i];
}

static void lock_release(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
}

static int owner_matches(uintptr_t owner, uint64_t token,
                         uintptr_t want_owner, uint64_t want_token)
{
    return owner == want_owner &&
           !(token && want_token && token != want_token);
}

static FxResult log_result(int rc)
{
    if (rc == 0)
        return FX_OK;
    if (rc == Z63_LOG3G10_ERR_PREIMAGE)
        return FX_INTEGRITY;
    if (rc == Z63_LOG3G10_ERR_MAPPING)
        return FX_CAPABILITY;
    if (rc == Z63_LOG3G10_ERR_ROLLBACK)
        return FX_INTEGRITY;
    return FX_IO;
}

static int has_nul(const uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; ++i)
        if (data[i] == 0u)
            return 1;
    return 0;
}

static FxResult rollback_log_snapshot(z63_assets_backend_t *backend)
{
    if (!backend)
        return FX_INTEGRITY;
    return z63_svc_log_curve_rollback(&backend->log, &s_log_snapshot) == 0
               ? FX_OK : FX_INTEGRITY;
}

static FxResult rollback_color_after_tone(FxZ63PortState *port,
                                          uint32_t tone_generation,
                                          int invalidate_va)
{
    FxResult overall = rollback_log_snapshot(fx_z63_assets_backend(port));
    if (s_tone_applied) {
        uint32_t restored_generation = 0u;
        if (z63_svc_tone_apply(s_old_tone_key, s_old_tone, tone_generation, 1,
                               &restored_generation) != FX_OK)
            overall = FX_INTEGRITY;
        else
            s_tone_applied = 0u;
    }
    atomic_store_explicit(&s_va_active, s_old_va_active, memory_order_release);
    atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
    if (invalidate_va && z63_svc_view_assist_invalidate)
        z63_svc_view_assist_invalidate();
    if (overall == FX_OK) {
        s_committed = 0u;
        s_fault = 0u;
        s_tone_applied = 0u;
        s_curve_staged = 0u;
        s_va_staged = 0u;
        fx_z63_log_pipeline_sync(0u);
        if (s_generation != UINT32_MAX)
            ++s_generation;
    } else {
        s_committed = 1u;
        s_fault = 1u;
        s_tone_generation = tone_generation;
        z63_assets_backend_t *backend = fx_z63_assets_backend(port);
        if (backend)
            (void)z63_svc_log_curve_restore(&backend->log, Z63_LOG_TYPE_NLOG);
        fx_z63_log_pipeline_sync(0u);
    }
    return overall;
}

static FxResult apply_color_curve_locked(z63_assets_backend_t *backend)
{
    if (s_commit_log_type == Z63_LOG_TYPE_NLOG) {
        return log_result(z63_svc_log_curve_restore(&backend->log,
                                                    Z63_LOG_TYPE_NLOG));
    }
    if (s_curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_STOCK) {
        return log_result(z63_svc_log_curve_apply(&backend->log,
                                                  s_commit_log_type));
    }
    uint16_t curve[FX_Z63_VIDEO_COLOR_POINTS];
    memcpy(curve, s_curve.curve, sizeof(curve));
    if (s_curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_STOCK)
        return log_result(z63_svc_log_curve_apply_named(
            &backend->log, s_commit_log_type, curve, 0));
    char name[12];
    memset(name, 0, sizeof(name));
    for (uint32_t i = 0u; i < 11u && s_curve.name[i]; ++i)
        name[i] = s_curve.name[i];
    if (!name[0]) {
        static const char k_default[] = "3D LUT";
        for (uint32_t i = 0u; i < sizeof(k_default); ++i)
            name[i] = k_default[i];
    }
    return log_result(z63_svc_log_curve_apply_named(
        &backend->log, s_commit_log_type, curve, name));
}

static uint32_t color_status_flags(void)
{
    uint32_t flags = 0u;
    if (s_committed)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_COMMITTED;
    if (s_attached)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_ATTACHED;
    if (s_curve_staged)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED;
    if (s_va_staged)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED;
    return flags;
}

static FxResult color_attach(FxZ63PortState *port, FxPlatformOwner *owner,
                             uint64_t token)
{
    if (!port || !owner || !fx_z63_port_admits_modules()) {
        s_last_attach_rc = (int32_t)FX_INTERRUPTED;
        ++s_attach_fails;
        return FX_INTERRUPTED;
    }
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire)) {
        s_last_attach_rc = (int32_t)FX_INTERRUPTED;
        ++s_attach_fails;
        return FX_INTERRUPTED;
    }
    if (!lock_acquire()) {
        s_last_attach_rc = (int32_t)FX_BUSY;
        ++s_attach_fails;
        return FX_BUSY;
    }
    FxResult result = FX_OK;
    if (s_attached &&
        !owner_matches((uintptr_t)owner, token, s_owner, s_token)) {
        result = FX_BUSY;
        ++s_attach_fails;
    } else {
        s_owner = (uintptr_t)owner;
        s_token = token;
        s_attached = 1u;
    }
    s_last_attach_rc = (int32_t)result;
    lock_release();
    return result;
}

static FxResult color_stage_curve(const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63VideoColorCurve))
        return FX_ARGUMENT;
    FxZ63VideoColorCurve curve;
    memcpy(&curve, q->data, sizeof(curve));
    if (curve.reserved || curve.type > Z63_LOG_TYPE_LOG3G10 ||
        curve.curve_kind > FX_Z63_VIDEO_COLOR_CURVE_STOCK ||
        curve.name_kind > FX_Z63_VIDEO_COLOR_NAME_STOCK)
        return FX_ARGUMENT;
    if (curve.type == Z63_LOG_TYPE_NLOG &&
        curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM)
        return FX_ARGUMENT;
    if (!has_nul((const uint8_t *)curve.name,
                 FX_Z63_VIDEO_COLOR_NAME_BYTES))
        return FX_ARGUMENT;
    if (curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM &&
        curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_LUT && !curve.name[0])
        return FX_ARGUMENT;
    s_curve = curve;
    s_curve_staged = 1u;
    return FX_OK;
}

static FxResult color_stage_va(const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63VideoColorViewAssist))
        return FX_ARGUMENT;
    FxZ63VideoColorViewAssist record;
    memcpy(&record, q->data, sizeof(record));
    if (record.flags || record.reserved0 || record.reserved1 ||
        record.log_type > Z63_LOG_TYPE_LOG3G10 ||
        record.record[0] != 1u || record.record[1] != 1u)
        return FX_ARGUMENT;
    s_va = record;
    s_va_staged = 1u;
    return FX_OK;
}

static FxResult color_commit(FxZ63PortState *port, const FxServiceRequest *q,
                             FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63VideoColorCommit))
        return FX_ARGUMENT;
    FxZ63VideoColorCommit commit;
    memcpy(&commit, q->data, sizeof(commit));
    if (commit.flags || commit.reserved ||
        commit.log_type > Z63_LOG_TYPE_LOG3G10 ||
        commit.tone != FX_Z63_VIDEO_COLOR_TONE_LOG ||
        fx_z63_log_tone_key(commit.file_type) == 0u)
        return FX_ARGUMENT;
    if (!fx_z63_log_custom_supported(commit.file_type, commit.log_type))
        return FX_CAPABILITY;
    if (commit.expected_generation &&
        commit.expected_generation != s_generation)
        return FX_STALE;
    if (s_fault)
        return FX_INTEGRITY;
    if (s_committed)
        return FX_STATE;
    if (commit.log_type != Z63_LOG_TYPE_NLOG && !s_curve_staged)
        return FX_STATE;
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        !fx_z63_port_admits_modules())
        return FX_INTERRUPTED;
    if (fx_z63_item51_record_busy())
        return FX_BUSY;
    if (s_generation == UINT32_MAX)
        return FX_BUDGET;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return FX_CAPABILITY;
    int old_type = z63_svc_log_curve_detect(&backend->log);
    if (old_type < 0)
        return FX_INTEGRITY;
    if (z63_svc_log_curve_snapshot(&backend->log, &s_log_snapshot) != 0)
        return FX_INTEGRITY;
    const uint32_t tone_key = fx_z63_log_tone_key(commit.file_type);
    uint32_t old_tone = 0u, old_tone_generation = 0u;
    if (z63_svc_tone_state(tone_key, &old_tone, &old_tone_generation) != FX_OK)
        return FX_IO;
    const uint32_t old_va_active =
        atomic_load_explicit(&s_va_active, memory_order_acquire);
    s_commit_log_type = commit.log_type;
    s_old_tone_key = tone_key;
    s_old_tone = old_tone;
    s_old_va_active = old_va_active;
    s_tone_applied = 0u;

    FxResult result = apply_color_curve_locked(backend);
    if (result != FX_OK) {
        fx_z63_log_pipeline_trace(1u, commit.log_type, (int32_t)result, 16u);
        if (rollback_log_snapshot(backend) != FX_OK) {
            s_committed = 1u;
            s_fault = 1u;
            return FX_INTEGRITY;
        }
        s_committed = 0u;
        s_fault = 0u;
        return result;
    }
    uint32_t tone_generation = 0u;
    result = z63_svc_tone_apply(tone_key, FX_Z63_VIDEO_COLOR_TONE_LOG,
                                old_tone_generation, 1, &tone_generation);
    if (result != FX_OK) {
        fx_z63_log_pipeline_trace(6u, commit.log_type, (int32_t)result, 17u);
        if (rollback_log_snapshot(backend) != FX_OK) {
            s_committed = 1u;
            s_fault = 1u;
            s_tone_applied = 0u;
            return FX_INTEGRITY;
        }
        s_committed = 0u;
        s_fault = 0u;
        return result;
    }
    s_tone_applied = 1u;
    s_tone_generation = tone_generation;

    if (s_va_staged) {
        uint32_t target = old_va_active <= 1u ? (old_va_active ^ 1u) : 0u;
        memcpy(s_va_records[target], s_va.record,
               FX_Z63_VIDEO_COLOR_VA_BYTES);
        atomic_store_explicit(&s_va_last_en,
            ((uint32_t)s_va.record[0] << 8) | (uint32_t)s_va.record[1],
            memory_order_release);
        for (uint32_t c = 0u; c < 3u; ++c) {
            int16_t v = (int16_t)((uint16_t)s_va.record[2u + 2u * c] |
                                  ((uint16_t)s_va.record[3u + 2u * c] << 8));
            atomic_store_explicit(&s_va_last_row0[c], (uint32_t)(int32_t)v,
                                  memory_order_release);
        }
        atomic_fetch_add_explicit(&s_va_commits, 1u, memory_order_release);
        atomic_store_explicit(&s_va_active, target, memory_order_release);
        atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
    } else {
        atomic_fetch_add_explicit(&s_no_va_commits, 1u, memory_order_release);
        atomic_store_explicit(&s_va_active, VA_NONE, memory_order_release);
        atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
    }
    if (z63_svc_view_assist_invalidate)
        z63_svc_view_assist_invalidate();

    uint32_t observed_tone = 0u, observed_generation = 0u;
    int slots_ok =
        z63_svc_log_curve_verify_slots(&backend->log, commit.log_type) == 0;
    int tone_ok = z63_svc_tone_state(tone_key, &observed_tone,
                                     &observed_generation) == FX_OK &&
                  observed_tone == FX_Z63_VIDEO_COLOR_TONE_LOG &&
                  observed_generation == tone_generation;
    if (!slots_ok || !tone_ok) {
        fx_z63_log_pipeline_trace(5u, commit.log_type,
                                  (int32_t)((slots_ok ? 0 : 1) | (tone_ok ? 0 : 2)),
                                  18u);
        if (rollback_color_after_tone(port, tone_generation, 1) != FX_OK)
            return FX_INTEGRITY;
        return FX_INTEGRITY;
    }

    s_committed = 1u;
    s_fault = 0u;
    s_curve_staged = 0u;
    s_va_staged = 0u;
    fx_z63_log_pipeline_sync(commit.log_type);
    fx_z63_log_pipeline_trace(1u, commit.log_type, 0, 20u);
    ++s_generation;
    a->value[0] = s_generation;
    a->value[1] = commit.log_type;
    return FX_OK;
}

static FxResult color_restore_locked(FxZ63PortState *port)
{
    if (!s_committed) {
        s_curve_staged = 0u;
        s_va_staged = 0u;
        s_fault = 0u;
        s_tone_applied = 0u;
        return FX_OK;
    }
    return rollback_color_after_tone(port, s_tone_generation, 0);
}

static FxResult color_release(FxZ63PortState *port, FxPlatformOwner *owner,
                              uint64_t token)
{
    if (!owner)
        return FX_ARGUMENT;
    if (!lock_acquire())
        return FX_BUSY;
    FxResult result = FX_OK;
    if (s_attached &&
        owner_matches((uintptr_t)owner, token, s_owner, s_token)) {
        if (s_committed)
            result = rollback_color_after_tone(port, s_tone_generation, 1);
        ui_clear_locked();
        s_attached = 0u;
        s_owner = 0u;
        s_token = 0u;
        s_curve_staged = 0u;
        s_va_staged = 0u;
    }
    lock_release();
    return result;
}

static FxResult color_call(FxZ63PortState *port, FxPlatformOwner *owner,
                           uint64_t token, const FxServiceRequest *q,
                           FxServiceReply *a)
{
    if (!port || !owner || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t subop = (uint32_t)q->arg[2];
    if (subop > FX_Z63_VIDEO_COLOR_UI_LIST_META)
        return FX_ARGUMENT;
    if (!lock_acquire())
        return FX_BUSY;
    FxResult result = FX_OK;
    a->bytes = 0u;
    if (!s_attached) {
        result = FX_STATE;
        goto done;
    }
    if (!owner_matches((uintptr_t)owner, token, s_owner, s_token)) {
        result = FX_BUSY;
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_STATUS) {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63VideoColorStatus status = {s_generation, color_status_flags()};
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_UI_VIEW) {
        FxZ63VideoColorView view;
        if (q->bytes != (uint32_t)sizeof(view))
            result = FX_ARGUMENT;
        else {
            memcpy(&view, q->data, sizeof(view));
            if (view.reserved[0] || view.reserved[1] ||
                view.log_type > Z63_LOG_TYPE_LOG3G10 ||
                view.va_mode >= FX_Z63_VIEW_ASSIST_COUNT ||
                view.lut_route >= FX_Z63_LUT3D_ROUTE_COUNT)
                result = FX_ARGUMENT;
            else {
                view.sequence = ++s_ui_sequence;
                s_ui_view = view;
            }
        }
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_UI_DIAG) {
        if (q->bytes != (uint32_t)sizeof(s_ui_diag))
            result = FX_ARGUMENT;
        else {
            memcpy(&s_ui_diag, q->data, sizeof(s_ui_diag));
            s_ui_diag.svc[sizeof(s_ui_diag.svc) - 1u] = '\0';
            ++s_ui_diag_seq;
        }
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_UI_LIST_META) {
        FxZ63VideoColorListMeta meta;
        if (q->bytes != (uint32_t)sizeof(meta)) {
            result = FX_ARGUMENT;
            goto done;
        }
        memcpy(&meta, q->data, sizeof(meta));
        if (meta.lang > 1u) {
            result = FX_ARGUMENT;
            goto done;
        }
        meta.title[15] = 0u;
        meta.off_label[7] = 0u;
        meta.settings_label[11] = 0u;
        meta.settings_title[15] = 0u;
        meta.row_prefix[11] = 0u;
        for (uint32_t i = 0u; i < 4u; ++i) meta.strength_labels[i][7] = 0u;
        for (uint32_t i = 0u; i < 2u; ++i) {
            meta.kind_labels[i][11] = 0u;
            meta.photo_labels[i][11] = 0u;
        }
        s_list_meta[meta.lang] = meta;
        s_list_meta_mask |= (1u << meta.lang);
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_UI_LUT_LIST) {
        FxZ63VideoColorLutList list;
        if (q->bytes != (uint32_t)sizeof(list)) {
            result = FX_ARGUMENT;
            goto done;
        }
        memcpy(&list, q->data, sizeof(list));
        if (list.log_type >= FX_Z63_LOG_COUNT ||
            list.count > FX_Z63_LUT3D_LIST_PAGE ||
            list.offset > FX_Z63_LUT3D_LIST_MAX ||
            list.total > FX_Z63_LUT3D_LIST_MAX) {
            result = FX_ARGUMENT;
            goto done;
        }
        uint32_t lt = list.log_type;
        if (list.offset == 0u) {
            memset(s_lut_list[lt], 0, sizeof(s_lut_list[lt]));
            s_lut_list_count[lt] = list.total;
        }
        for (uint32_t i = 0u; i < list.count && list.offset + i < FX_Z63_LUT3D_LIST_MAX; ++i) {
            memcpy(s_lut_list[lt][list.offset + i], list.names[i], 64u);
            s_lut_list[lt][list.offset + i][63] = '\0';
        }
        if (list.offset + list.count >= list.total)
            ++s_lut_list_seq[lt];
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_UI_POLL) {
        FxZ63VideoColorCommand command = {0u, 0u, 0u, 0u};
        if (q->bytes)
            result = FX_ARGUMENT;
        else if (s_ui_head != s_ui_tail) {
            command = s_ui_commands[s_ui_head];
            s_ui_head = (s_ui_head + 1u) % UI_COMMANDS;
            memcpy(a->data, &command, sizeof(command));
            a->bytes = (uint32_t)sizeof(command);
        } else {
            /* Return FX_EMPTY when idle so the worker sleeps instead of
             * hammering s_lock at 1 kHz. */
            result = FX_EMPTY;
        }
        goto done;
    }
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        !fx_z63_port_admits_modules()) {
        result = FX_INTERRUPTED;
        goto done;
    }
    if (subop == FX_Z63_VIDEO_COLOR_STAGE_CURVE) {
        if (s_fault) { result = FX_INTEGRITY; goto done; }
        result = color_stage_curve(q);
    } else if (subop == FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST) {
        if (s_fault) { result = FX_INTEGRITY; goto done; }
        result = color_stage_va(q);
    } else if (subop == FX_Z63_VIDEO_COLOR_COMMIT) {
        result = color_commit(port, q, a);
    } else {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        result = color_restore_locked(port);
        if (result == FX_OK)
            a->value[0] = s_generation;
    }
done:
    lock_release();
    return result;
}

/* ------------------------------------------------------------------ */
/* camera.video.photo_log                                              */
/* ------------------------------------------------------------------ */

static void photo_log_clear_locked(uint32_t bump_generation)
{
    if (bump_generation &&
        atomic_load_explicit(&s_photo_generation, memory_order_acquire) !=
            UINT32_MAX)
        atomic_fetch_add_explicit(&s_photo_generation, 1u, memory_order_release);
    atomic_store_explicit(&s_photo_active, VA_NONE, memory_order_release);
}

static FxResult photo_log_call(FxPlatformOwner *owner, uint64_t token,
                               const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t subop = (uint32_t)q->arg[2];
    if (subop != FX_Z63_VIDEO_PHOTO_LOG_PUBLISH &&
        subop != FX_Z63_VIDEO_PHOTO_LOG_CLEAR)
        return FX_ARGUMENT;
    if (!lock_acquire())
        return FX_BUSY;
    FxResult result = FX_OK;
    a->bytes = 0u;
    if (!s_photo_attached) {
        result = FX_STATE;
        goto done;
    }
    if (!owner_matches((uintptr_t)owner, token, s_photo_owner,
                       s_photo_token)) {
        result = FX_BUSY;
        goto done;
    }
    FxZ63PortState *port = fx_z63_port_state();
    if (!port ||
        !atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        !fx_z63_port_admits_modules()) {
        result = FX_INTERRUPTED;
        goto done;
    }
    if (subop == FX_Z63_VIDEO_PHOTO_LOG_CLEAR) {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        photo_log_clear_locked(1u);
        a->value[0] =
            atomic_load_explicit(&s_photo_generation, memory_order_acquire);
        goto done;
    }
    if (q->bytes != (uint32_t)sizeof(FxZ63PhotoLogCache))
        { result = FX_ARGUMENT; goto done; }
    FxZ63PhotoLogCache cache;
    memcpy(&cache, q->data, sizeof(cache));
    if (cache.enable > 1u || cache.reserved0 || cache.reserved1) {
        result = FX_ARGUMENT;
        goto done;
    }
    uint32_t generation =
        atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    if (generation == UINT32_MAX) {
        result = FX_BUDGET;
        goto done;
    }
    uint32_t current =
        atomic_load_explicit(&s_photo_active, memory_order_acquire);
    uint32_t target = current <= 1u ? (current ^ 1u) : 0u;
    ++generation;
    cache.generation = generation;
    s_photo_slots[target] = cache;
    atomic_store_explicit(&s_photo_generation, generation,
                          memory_order_release);
    atomic_store_explicit(&s_photo_active, target, memory_order_release);
    a->value[0] = generation;
done:
    lock_release();
    return result;
}

FxResult z63_svc_photo_log_resource(uint32_t op, FxPlatformOwner *owner,
                                    uint64_t token,
                                    const FxServiceRequest *q,
                                    FxServiceReply *a)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (op == FX_RESOURCE_ATTACH) {
        if (!port || !owner || !fx_z63_port_admits_modules())
            return FX_INTERRUPTED;
        if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
            return FX_INTERRUPTED;
        if (!lock_acquire())
            return FX_BUSY;
        FxResult result = FX_OK;
        if (s_photo_attached &&
            !owner_matches((uintptr_t)owner, token, s_photo_owner,
                           s_photo_token))
            result = FX_BUSY;
        else {
            s_photo_owner = (uintptr_t)owner;
            s_photo_token = token;
            s_photo_attached = 1u;
        }
        lock_release();
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (!owner || !lock_acquire())
            return FX_OK;
        if (s_photo_attached &&
            owner_matches((uintptr_t)owner, token, s_photo_owner,
                          s_photo_token)) {
            photo_log_clear_locked(1u);
            s_photo_attached = 0u;
            s_photo_owner = 0u;
            s_photo_token = 0u;
        }
        lock_release();
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL)
        return FX_CAPABILITY;
    return photo_log_call(owner, token, q, a);
}

/* ------------------------------------------------------------------ */
/* camera.video.log_display                                            */
/* ------------------------------------------------------------------ */

static void log_display_clear_locked(uint32_t bump_generation)
{
    if (bump_generation &&
        atomic_load_explicit(&s_display_generation, memory_order_acquire) !=
            UINT32_MAX)
        atomic_fetch_add_explicit(&s_display_generation, 1u,
                                  memory_order_release);
    atomic_store_explicit(&s_display_active_valid, 0u, memory_order_release);
    s_display_config_valid = 0u;
    s_display_asset_mask = 0u;
}

static FxResult log_display_call(FxZ63PortState *port, FxPlatformOwner *owner,
                                 uint64_t token, const FxServiceRequest *q,
                                 FxServiceReply *a)
{
    if (!owner || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t subop = (uint32_t)q->arg[2];
    if (subop > FX_Z63_VIDEO_LOG_DISPLAY_STATUS)
        return FX_ARGUMENT;
    if (!lock_acquire())
        return FX_BUSY;
    FxResult result = FX_OK;
    a->bytes = 0u;
    if (!s_display_attached) {
        result = FX_STATE;
        goto done;
    }
    if (!owner_matches((uintptr_t)owner, token, s_display_owner,
                       s_display_token)) {
        result = FX_BUSY;
        goto done;
    }
    if (subop == FX_Z63_VIDEO_LOG_DISPLAY_STATUS) {
        if (q->bytes) { result = FX_ARGUMENT; goto done; }
        FxZ63LogDisplayStatus status;
        status.generation =
            atomic_load_explicit(&s_display_generation, memory_order_acquire);
        status.flags = (atomic_load_explicit(&s_display_active_valid,
                                             memory_order_acquire) ? 1u : 0u) |
                       (s_display_config_valid ? 2u : 0u) |
                       ((s_display_asset_mask & 0xfu) << 2);
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
        goto done;
    }
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        !fx_z63_port_admits_modules()) {
        result = FX_INTERRUPTED;
        goto done;
    }
    if (subop == FX_Z63_VIDEO_LOG_DISPLAY_CONFIG) {
        if (q->bytes != (uint32_t)sizeof(FxZ63LogDisplayConfig)) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63LogDisplayConfig config;
        memcpy(&config, q->data, sizeof(config));
        if (config.flags || config.reserved || config.fill > 0xffffu ||
            config.selected > Z63_LOG_TYPE_LOG3G10 ||
            !has_nul(config.label[0], FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES) ||
            !has_nul(config.label[1], FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES)) {
            result = FX_ARGUMENT;
            goto done;
        }
        s_display_config_staged = config;
        s_display_config_valid = 1u;
    } else if (subop == FX_Z63_VIDEO_LOG_DISPLAY_ASSET) {
        if (q->bytes != (uint32_t)sizeof(FxZ63LogDisplayAsset)) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63LogDisplayAsset asset;
        memcpy(&asset, q->data, sizeof(asset));
        if (asset.reserved || asset.index >= DISPLAY_ASSETS ||
            !asset.bytes || asset.bytes > DISPLAY_DATA_BYTES) {
            result = FX_ARGUMENT;
            goto done;
        }
        memset(s_display_data_staged[asset.index], 0, DISPLAY_DATA_BYTES);
        memcpy(s_display_data_staged[asset.index], asset.data, asset.bytes);
        s_display_bytes_staged[asset.index] = asset.bytes;
        s_display_asset_mask |= 1u << asset.index;
    } else if (subop == FX_Z63_VIDEO_LOG_DISPLAY_COMMIT) {
        if (q->bytes) { result = FX_ARGUMENT; goto done; }
        if (!s_display_config_valid ||
            s_display_asset_mask != (1u << DISPLAY_ASSETS) - 1u) {
            result = FX_STATE;
            goto done;
        }
        uint32_t generation =
            atomic_load_explicit(&s_display_generation, memory_order_acquire);
        if (generation == UINT32_MAX) {
            result = FX_BUDGET;
            goto done;
        }
        ++generation;
        s_display_config_active = s_display_config_staged;
        memcpy(s_display_data_active, s_display_data_staged,
               sizeof(s_display_data_active));
        memcpy(s_display_bytes_active, s_display_bytes_staged,
               sizeof(s_display_bytes_active));
        s_display_config_valid = 0u;
        s_display_asset_mask = 0u;
        atomic_store_explicit(&s_display_generation, generation,
                              memory_order_release);
        atomic_store_explicit(&s_display_active_valid, 1u,
                              memory_order_release);
        a->value[0] = generation;
    } else {
        if (q->bytes) { result = FX_ARGUMENT; goto done; }
        log_display_clear_locked(1u);
        if (!s_committed && z63_svc_view_assist_invalidate)
            z63_svc_view_assist_invalidate();
        a->value[0] =
            atomic_load_explicit(&s_display_generation, memory_order_acquire);
    }
done:
    lock_release();
    return result;
}

FxResult z63_svc_log_display_resource(uint32_t op, FxPlatformOwner *owner,
                                      uint64_t token,
                                      const FxServiceRequest *q,
                                      FxServiceReply *a)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (op == FX_RESOURCE_ATTACH) {
        if (!port || !owner || !fx_z63_port_admits_modules())
            return FX_INTERRUPTED;
        if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
            return FX_INTERRUPTED;
        if (!lock_acquire())
            return FX_BUSY;
        FxResult result = FX_OK;
        if (s_display_attached &&
            !owner_matches((uintptr_t)owner, token, s_display_owner,
                           s_display_token))
            result = FX_BUSY;
        else {
            s_display_owner = (uintptr_t)owner;
            s_display_token = token;
            s_display_attached = 1u;
        }
        lock_release();
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (!owner || !lock_acquire())
            return FX_OK;
        if (s_display_attached &&
            owner_matches((uintptr_t)owner, token, s_display_owner,
                          s_display_token)) {
            log_display_clear_locked(1u);
            s_display_attached = 0u;
            s_display_owner = 0u;
            s_display_token = 0u;
        }
        lock_release();
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL)
        return FX_CAPABILITY;
    return log_display_call(port, owner, token, q, a);
}

/* ------------------------------------------------------------------ */
/* Public resource entry and internal readback                        */
/* ------------------------------------------------------------------ */

FxResult z63_svc_video_color_resource(uint32_t op, FxPlatformOwner *owner,
                                      uint64_t token,
                                      const FxServiceRequest *q,
                                      FxServiceReply *a)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (op == FX_RESOURCE_ATTACH)
        return color_attach(port, owner, token);
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
        return color_release(port, owner, token);
    if (op != FX_RESOURCE_CALL)
        return FX_CAPABILITY;
    return color_call(port, owner, token, q, a);
}

void z63_svc_video_color_disable(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (lock_acquire()) {
        if (s_committed)
            (void)rollback_color_after_tone(port, s_tone_generation, 1);
        s_attached = 0u;
        s_owner = 0u;
        s_token = 0u;
        s_curve_staged = 0u;
        s_va_staged = 0u;
        atomic_store_explicit(&s_va_active, VA_NONE, memory_order_release);
        photo_log_clear_locked(1u);
        s_photo_attached = 0u;
        s_photo_owner = 0u;
        s_photo_token = 0u;
        log_display_clear_locked(1u);
        s_display_attached = 0u;
        s_display_owner = 0u;
        s_display_token = 0u;
        ui_clear_locked();
        lock_release();
    }
}

void z63_svc_video_color_reset(void)
{
    if (!lock_acquire())
        return;
    s_owner = 0u;
    s_token = 0u;
    s_attached = 0u;
    s_generation = 1u;
    s_committed = 0u;
    s_fault = 0u;
    s_curve_staged = 0u;
    s_va_staged = 0u;
    memset(&s_curve, 0, sizeof(s_curve));
    memset(&s_va, 0, sizeof(s_va));
    memset(&s_log_snapshot, 0, sizeof(s_log_snapshot));
    s_old_tone_key = 0u;
    s_old_tone = 0u;
    s_tone_generation = 0u;
    s_old_va_active = VA_NONE;
    s_commit_log_type = 0u;
    s_tone_applied = 0u;
    memset(s_va_records, 0, sizeof(s_va_records));
    atomic_store_explicit(&s_va_active, VA_NONE, memory_order_release);
    atomic_store_explicit(&s_va_generation, 1u, memory_order_release);
    atomic_store_explicit(&s_va_commits, 0u, memory_order_release);
    atomic_store_explicit(&s_no_va_commits, 0u, memory_order_release);
    atomic_store_explicit(&s_va_last_en, 0u, memory_order_release);
    for (uint32_t c = 0u; c < 3u; ++c)
        atomic_store_explicit(&s_va_last_row0[c], 0u, memory_order_release);
    memset(s_photo_slots, 0, sizeof(s_photo_slots));
    atomic_store_explicit(&s_photo_active, VA_NONE, memory_order_release);
    atomic_store_explicit(&s_photo_generation, 1u, memory_order_release);
    s_photo_owner = 0u;
    s_photo_token = 0u;
    s_photo_attached = 0u;
    memset(&s_display_config_staged, 0, sizeof(s_display_config_staged));
    memset(&s_display_config_active, 0, sizeof(s_display_config_active));
    memset(s_display_data_staged, 0, sizeof(s_display_data_staged));
    memset(s_display_data_active, 0, sizeof(s_display_data_active));
    memset(s_display_bytes_staged, 0, sizeof(s_display_bytes_staged));
    memset(s_display_bytes_active, 0, sizeof(s_display_bytes_active));
    s_display_config_valid = 0u;
    s_display_asset_mask = 0u;
    atomic_store_explicit(&s_display_active_valid, 0u, memory_order_release);
    atomic_store_explicit(&s_display_generation, 1u, memory_order_release);
    s_display_owner = 0u;
    s_display_token = 0u;
    s_display_attached = 0u;
    ui_clear_locked();
    lock_release();
}

const uint8_t *z63_svc_video_color_view_assist_record(uint32_t *bytes,
                                                      uint32_t *generation)
{
    if (bytes)
        *bytes = FX_Z63_VIDEO_COLOR_VA_BYTES;
    if (generation)
        *generation = atomic_load_explicit(&s_va_generation,
                                           memory_order_acquire);
    uint32_t active = atomic_load_explicit(&s_va_active, memory_order_acquire);
    return active <= 1u ? s_va_records[active] : 0;
}

void z63_svc_video_color_va_commit_diag(uint32_t *va_commits,
                                        uint32_t *no_va_commits,
                                        uint32_t *last_en,
                                        int32_t row0[3])
{
    if (va_commits)
        *va_commits = atomic_load_explicit(&s_va_commits, memory_order_acquire);
    if (no_va_commits)
        *no_va_commits = atomic_load_explicit(&s_no_va_commits, memory_order_acquire);
    if (last_en)
        *last_en = atomic_load_explicit(&s_va_last_en, memory_order_acquire);
    if (row0) {
        for (uint32_t c = 0u; c < 3u; ++c)
            row0[c] = (int32_t)atomic_load_explicit(&s_va_last_row0[c],
                                                    memory_order_acquire);
    }
}

const FxZ63PhotoLogCache *z63_svc_video_color_photo_log_active(
    uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_photo_generation,
                                           memory_order_acquire);
    uint32_t active = atomic_load_explicit(&s_photo_active,
                                           memory_order_acquire);
    return active <= 1u ? &s_photo_slots[active] : 0;
}

const FxZ63LogDisplayConfig *z63_svc_video_color_log_display_config(
    uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_display_generation,
                                           memory_order_acquire);
    return atomic_load_explicit(&s_display_active_valid, memory_order_acquire)
               ? &s_display_config_active : 0;
}

const uint8_t *z63_svc_video_color_log_display_asset(uint32_t index,
                                                     uint32_t *bytes,
                                                     uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_display_generation,
                                           memory_order_acquire);
    if (!atomic_load_explicit(&s_display_active_valid, memory_order_acquire) ||
        index >= DISPLAY_ASSETS)
        return 0;
    if (bytes)
        *bytes = s_display_bytes_active[index];
    return s_display_data_active[index];
}

int z63_svc_video_color_ui_view(FxZ63VideoColorView *out)
{
    if (!out || !lock_acquire())
        return 0;
    *out = s_ui_view;
    lock_release();
    return 1;
}

int z63_svc_video_color_ui_command(uint32_t op, uint32_t arg0)
{
    if (!op)
        return 0;
    int locked = 0;
    for (uint32_t tries = 0u; tries < 1024u; ++tries) {
        if (lock_acquire()) {
            locked = 1;
            break;
        }
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    if (!locked)
        return 0;
    /* Coalesce queued UI_SCAN requests so repeated menu opens cannot flood
     * the 8-slot mailbox and drop subsequent user selections. */
    if (op == FX_Z63_VIDEO_COLOR_UI_SCAN) {
        for (uint32_t idx = s_ui_head; idx != s_ui_tail;
             idx = (idx + 1u) % UI_COMMANDS) {
            if (s_ui_commands[idx].op == FX_Z63_VIDEO_COLOR_UI_SCAN) {
                s_ui_commands[idx].arg0 = arg0;
                lock_release();
                return 1;
            }
        }
    }
    uint32_t next = (s_ui_tail + 1u) % UI_COMMANDS;
    if (next == s_ui_head) {
        lock_release();
        return 0;
    }
    s_ui_commands[s_ui_tail] = (FxZ63VideoColorCommand){op, arg0, 0u, 0u};
    s_ui_tail = next;
    lock_release();
    return 1;
}

void z63_svc_video_color_ui_queue_stats(uint32_t *head, uint32_t *tail)
{
    if (head) *head = s_ui_head;
    if (tail) *tail = s_ui_tail;
}

void z63_svc_video_color_ui_clear(void)
{
    if (!lock_acquire())
        return;
    ui_clear_locked();
    lock_release();
}

int z63_svc_video_color_diag(FxZ63VideoColorDiag *out, uint32_t *out_seq,
                             int32_t *out_attach_rc, uint32_t *out_attach_fails)
{
    if (out_attach_rc) *out_attach_rc = s_last_attach_rc;
    if (out_attach_fails) *out_attach_fails = s_attach_fails;
    if (!out || !lock_acquire())
        return 0;
    *out = s_ui_diag;
    if (out_seq) *out_seq = s_ui_diag_seq;
    lock_release();
    return 1;
}

uint32_t z63_svc_video_color_ui_seq(void)
{
    return s_ui_sequence;
}

uint32_t z63_svc_video_color_lut_list_seq(uint32_t log_type)
{
    return log_type < FX_Z63_LOG_COUNT ? s_lut_list_seq[log_type] : 0u;
}

int z63_svc_video_color_lut_list(uint32_t log_type, uint32_t *out_count,
                                 uint32_t *out_seq,
                                 char out_names[FX_Z63_LUT3D_LIST_MAX][64])
{
    if (log_type >= FX_Z63_LOG_COUNT || !lock_acquire())
        return 0;
    if (out_count) *out_count = s_lut_list_count[log_type];
    if (out_seq) *out_seq = s_lut_list_seq[log_type];
    if (out_names) memcpy(out_names, s_lut_list[log_type], sizeof(s_lut_list[log_type]));
    lock_release();
    return 1;
}

int z63_svc_video_color_list_meta_ready(void)
{
    return s_list_meta_mask != 0u;
}

int z63_svc_video_color_list_meta(uint32_t lang, FxZ63VideoColorListMeta *out)
{
    if (!out || lang > 1u || !lock_acquire())
        return 0;
    uint32_t use = (s_list_meta_mask & (1u << lang)) ? lang
                 : (s_list_meta_mask & 1u) ? 0u : 1u;
    int ok = (s_list_meta_mask & (1u << use)) != 0u;
    if (ok)
        *out = s_list_meta[use];
    lock_release();
    return ok;
}
