/* camera.video.color v2 PIE-safe module service for Nikon Z6III C2.01.
 * Transaction state, log interlock, UI projection/mailbox, and service dispatch.
 * Curves/dual-cave backend lives in video_color_curves.c; route table, pipeline,
 * View Assist slots, and photo_log helper live in video_color_pipe.c.
 *
 * NOTE: Does NOT claim or conflict with mainline camera.photo.log in photo_finish.c. */
#include "video_color_internal.h"

/* ------------------------------------------------------------------ */
/* Log interlock matrix (mirrors log_interlock.h)                      */
/* ------------------------------------------------------------------ */

static uint32_t vc_log_tone_key(uint32_t file_type)
{
    if (file_type == FX_Z63_VIDEO_COLOR_FILE_H265_10)
        return FX_Z63_TONE_KEY_TONE_H265;
    if (file_type == FX_Z63_VIDEO_COLOR_FILE_PRORES)
        return FX_Z63_TONE_KEY_TONE_PRORES;
    return 0u;
}

static int vc_log_custom_supported(uint32_t file_type, uint32_t log_type)
{
    if (log_type == FX_Z63_LOG_CURVE_NLOG)
        return vc_log_tone_key(file_type) != 0u;
    return file_type == FX_Z63_VIDEO_COLOR_FILE_H265_10 &&
           (log_type == FX_Z63_LOG_CURVE_SLOG3 ||
            log_type == FX_Z63_LOG_CURVE_LOG3G10);
}

static int log_format_selected(uint32_t file_type)
{
    uint32_t current, tone;
    return video_feature_on(Z63_FEATURE_VIDEO_COLOR_LUT) &&
           fx_z63_tone_state(FX_Z63_TONE_KEY_FILE_TYPE, &current, 0) == FX_OK &&
           current == file_type &&
           fx_z63_tone_state(vc_log_tone_key(current), &tone, 0) == FX_OK &&
           tone == FX_Z63_VIDEO_COLOR_TONE_LOG;
}

/* The video menu can be configured in stills mode. Only a live video
 * pipeline may replace the shared image tables or viewfinder icon. */
int vc_i_log_format_active(uint32_t file_type)
{
    uint32_t context;
    return log_format_selected(file_type) &&
           fx_z63_tone_state(FX_Z63_TONE_KEY_PHOTO_CONTEXT, &context, 0) == FX_OK &&
           context == 1u;
}

/* ------------------------------------------------------------------ */
/* Transaction state & thin UI projection/mailbox                      */
/* ------------------------------------------------------------------ */

static _Atomic uint32_t s_lock;
static uint32_t s_generation = 1u;
static uint32_t s_committed;
static uint32_t s_fault;
static uint32_t s_curve_staged, s_va_staged;
static FxZ63VideoColorCurve s_curve;
static FxZ63VideoColorViewAssist s_va;
static FxZ63LogCurveSnapshot s_log_snapshot;
static uint32_t s_old_tone_key, s_old_tone, s_tone_generation;
static uint32_t s_old_va_active;
static uint32_t s_commit_log_type;
static uint32_t s_tone_applied;
static uint32_t s_use_hooks;

static FxZ63VideoColorView s_ui_view;
static uint32_t s_ui_sequence;
static FxZ63VideoColorCommand s_ui_commands[VC_UI_COMMANDS];
static uint32_t s_ui_head, s_ui_tail;
static FxZ63VideoColorDiag s_ui_diag;
static uint32_t s_ui_diag_seq;

int vc_i_lock_acquire(void)
{
    uint32_t idle = 0u;
    return atomic_compare_exchange_strong_explicit(
        &s_lock, &idle, 1u, memory_order_acquire, memory_order_relaxed);
}

void vc_i_lock_release(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
}

static void ui_clear_locked(void)
{
    memset(&s_ui_view, 0, sizeof(s_ui_view));
    memset(s_ui_commands, 0, sizeof(s_ui_commands));
    s_ui_sequence = 0u;
    s_ui_head = 0u;
    s_ui_tail = 0u;
}

static int has_nul(const uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; ++i) {
        if (data[i] == 0u)
            return 1;
    }
    return 0;
}

static FxResult log_result(int rc)
{
    if (rc == 0)
        return FX_OK;
    if (rc == FX_Z63_LOG_CURVE_ERR_PREIMAGE || rc == FX_Z63_LOG_CURVE_ERR_ROLLBACK)
        return FX_INTEGRITY;
    if (rc == FX_Z63_LOG_CURVE_ERR_MAPPING)
        return FX_CAPABILITY;
    return FX_IO;
}

static FxResult rollback_color_after_tone(uint32_t tone_generation)
{
    vc_i_live_log_publish(0);
    FxResult overall = FX_OK;
    if (!s_use_hooks && fx_z63_log_curve_rollback(0, &s_log_snapshot) != 0)
        overall = FX_INTEGRITY;
    if (s_tone_applied) {
        uint32_t restored_gen = 0u;
        if (!video_recorder_ready() || fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE ||
            fx_z63_tone_apply(s_old_tone_key, s_old_tone, tone_generation, 1,
                              &restored_gen) != FX_OK)
            overall = FX_INTEGRITY;
        else
            s_tone_applied = 0u;
    }
    vc_i_va_restore_active(s_old_va_active);
    if (overall == FX_OK) {
        s_committed = 0u;
        s_fault = 0u;
        s_tone_applied = 0u;
        s_curve_staged = 0u;
        s_va_staged = 0u;
        fx_z63_log_pipeline_sync(FX_Z63_LOG_CURVE_NLOG, 0u);
        vc_i_pure_log_set(0u);
        if (s_generation != UINT32_MAX)
            ++s_generation;
    } else {
        s_committed = 1u;
        s_fault = 1u;
        s_tone_generation = tone_generation;
        if (!s_use_hooks)
            (void)fx_z63_log_curve_restore(0, FX_Z63_LOG_CURVE_NLOG);
        fx_z63_log_pipeline_sync(FX_Z63_LOG_CURVE_NLOG, 0u);
        vc_i_pure_log_set(0u);
    }
    return overall;
}

static FxResult rollback_curve_only(FxResult cause)
{
    if (!s_use_hooks && fx_z63_log_curve_rollback(0, &s_log_snapshot) != 0) {
        s_committed = 1u;
        s_fault = 1u;
        s_tone_applied = 0u;
        return FX_INTEGRITY;
    }
    s_committed = 0u;
    s_fault = 0u;
    return cause;
}

static FxResult apply_color_curve_locked(void)
{
    if (s_commit_log_type == FX_Z63_LOG_CURVE_NLOG)
        return log_result(fx_z63_log_curve_restore(0, FX_Z63_LOG_CURVE_NLOG));
    if (s_curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_STOCK)
        return log_result(fx_z63_log_curve_apply(0, s_commit_log_type));
    uint16_t curve[FX_Z63_VIDEO_COLOR_POINTS];
    memcpy(curve, s_curve.curve, sizeof(curve));
    if (s_curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_STOCK)
        return log_result(fx_z63_log_curve_apply_named(0, s_commit_log_type, curve, 0));
    char name[12];
    memset(name, 0, sizeof(name));
    for (uint32_t i = 0u; i < 11u && s_curve.name[i]; ++i)
        name[i] = s_curve.name[i];
    if (!name[0]) {
        static const char k_default[] = "3D LUT";
        memcpy(name, k_default, sizeof(k_default));
    }
    return log_result(fx_z63_log_curve_apply_named(0, s_commit_log_type, curve, name));
}

static uint32_t color_status_flags(void)
{
    uint32_t flags = FX_Z63_VIDEO_COLOR_STATUS_ATTACHED;
    if (s_committed)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_COMMITTED;
    if (s_curve_staged)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED;
    if (s_va_staged)
        flags |= FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED;
    return flags;
}

static FxResult color_stage_curve(const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63VideoColorCurve))
        return FX_ARGUMENT;
    FxZ63VideoColorCurve curve;
    memcpy(&curve, q->data, sizeof(curve));
    if (curve.reserved || curve.type > FX_Z63_LOG_CURVE_LOG3G10 ||
        curve.curve_kind > FX_Z63_VIDEO_COLOR_CURVE_STOCK ||
        curve.name_kind > FX_Z63_VIDEO_COLOR_NAME_STOCK)
        return FX_ARGUMENT;
    if (curve.type == FX_Z63_LOG_CURVE_NLOG &&
        curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM)
        return FX_ARGUMENT;
    if (!has_nul((const uint8_t *)curve.name, FX_Z63_VIDEO_COLOR_NAME_BYTES))
        return FX_ARGUMENT;
    if (curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM &&
        curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_LUT && !curve.name[0])
        return FX_ARGUMENT;
    if (curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM)
        for (unsigned i = 0; i < FX_Z63_VIDEO_COLOR_POINTS; ++i)
            if (curve.curve[i] > 0x7fffu)
                return FX_ARGUMENT;
    s_curve = curve;
    s_curve_staged = 1u;
    return FX_OK;
}

static FxResult color_stage_va(const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63VideoColorViewAssist))
        return FX_ARGUMENT;
    FxZ63VideoColorViewAssist rec;
    memcpy(&rec, q->data, sizeof(rec));
    if (rec.flags || rec.reserved0 || rec.reserved1 ||
        rec.log_type > FX_Z63_LOG_CURVE_LOG3G10 ||
        rec.record[0] != 1u || rec.record[1] != 1u)
        return FX_ARGUMENT;
    s_va = rec;
    s_va_staged = 1u;
    return FX_OK;
}

static FxResult color_commit_validate(const FxServiceRequest *q, FxZ63VideoColorCommit *out)
{
    if (q->bytes != (uint32_t)sizeof(*out))
        return FX_ARGUMENT;
    memcpy(out, q->data, sizeof(*out));
    if (out->flags || out->reserved ||
        out->log_type > FX_Z63_LOG_CURVE_LOG3G10 ||
        out->tone != FX_Z63_VIDEO_COLOR_TONE_LOG ||
        vc_log_tone_key(out->file_type) == 0u)
        return FX_ARGUMENT;
    if (!vc_log_custom_supported(out->file_type, out->log_type))
        return FX_CAPABILITY;
    if (out->expected_generation && out->expected_generation != s_generation)
        return FX_STALE;
    if (s_fault)
        return FX_INTEGRITY;
    if (s_committed)
        return FX_STATE;
    if (out->log_type != FX_Z63_LOG_CURVE_NLOG && !s_curve_staged)
        return FX_STATE;
    if (s_curve_staged && s_curve.type != out->log_type)
        return FX_ARGUMENT;
    /* The plugin uses the S-Log3 slot for a derived N-Log recording LUT. */
    if (s_va_staged && s_va.log_type != out->log_type &&
        !(s_va.log_type == FX_Z63_LOG_CURVE_NLOG && out->log_type == FX_Z63_LOG_CURVE_SLOG3 &&
          s_curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM &&
          s_curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_LUT))
        return FX_ARGUMENT;
    if (fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE)
        return FX_BUSY;
    if (s_generation == UINT32_MAX)
        return FX_BUDGET;
    if (!video_feature_on(Z63_FEATURE_VIDEO_COLOR_LUT) || !video_recorder_ready() ||
        (!vc_i_log_io_valid() && !vc_i_log_hooks_ready()))
        return FX_CAPABILITY;
    return FX_OK;
}

static FxResult color_commit_apply(const FxZ63VideoColorCommit *commit, uint32_t tone_key,
                                   uint32_t old_tone, uint32_t old_tone_gen, FxServiceReply *a)
{
    s_commit_log_type = commit->log_type;
    s_old_tone_key = tone_key;
    s_old_tone = old_tone;
    s_old_va_active = vc_i_va_active_get();
    s_tone_applied = 0u;

    FxResult result = s_use_hooks ? FX_OK : apply_color_curve_locked();
    if (result != FX_OK)
        return rollback_curve_only(result);

    uint32_t tone_gen = 0u;
    result = fx_z63_tone_apply(tone_key, FX_Z63_VIDEO_COLOR_TONE_LOG,
                               old_tone_gen, 1, &tone_gen);
    if (result != FX_OK)
        return rollback_curve_only(result);
    s_tone_applied = 1u;
    s_tone_generation = tone_gen;

    uint32_t obs_tone = 0u, obs_gen = 0u;
    const int slots_ok = s_use_hooks ? vc_i_log_hooks_ready() :
        fx_z63_log_curve_verify_slots(0, commit->log_type) == 0;
    const int tone_ok = fx_z63_tone_state(tone_key, &obs_tone, &obs_gen) == FX_OK &&
                        obs_tone == FX_Z63_VIDEO_COLOR_TONE_LOG &&
                        obs_gen == tone_gen;
    if (!slots_ok || !tone_ok || !log_format_selected(commit->file_type)) {
        (void)rollback_color_after_tone(tone_gen);
        return FX_INTEGRITY;
    }

    if (s_va_staged)
        vc_i_va_publish_staged(commit->file_type, s_va.record);
    else
        vc_i_va_clear_active();
    s_committed = 1u;
    s_fault = 0u;
    s_curve_staged = 0u;
    s_va_staged = 0u;
    const uint32_t pure_log_type =
        s_curve.curve_kind == FX_Z63_VIDEO_COLOR_CURVE_CUSTOM &&
        s_curve.name_kind == FX_Z63_VIDEO_COLOR_NAME_LUT ? FX_Z63_LOG_CURVE_NLOG : commit->log_type;
    if (s_use_hooks)
        vc_i_live_log_publish(commit->log_type ? &s_curve : 0);
    fx_z63_log_pipeline_sync(pure_log_type, commit->file_type);
    vc_i_pure_log_set(pure_log_type);
    ++s_generation;
    a->value[0] = s_generation;
    a->value[1] = commit->log_type;
    return FX_OK;
}

static FxResult color_commit(const FxServiceRequest *q, FxServiceReply *a)
{
    FxZ63VideoColorCommit commit;
    FxResult result = color_commit_validate(q, &commit);
    if (result != FX_OK)
        return result;
    uint32_t file_type;
    if (fx_z63_tone_state(FX_Z63_TONE_KEY_FILE_TYPE, &file_type, 0) != FX_OK)
        return FX_IO;
    if (file_type != commit.file_type)
        return FX_STALE;
    s_use_hooks = !vc_i_log_io_valid();
    if (!s_use_hooks && (fx_z63_log_curve_detect(0) < 0 ||
                         fx_z63_log_curve_snapshot(0, &s_log_snapshot) != 0))
        return FX_INTEGRITY;
    const uint32_t tone_key = vc_log_tone_key(commit.file_type);
    uint32_t old_tone = 0u, old_tone_gen = 0u;
    if (fx_z63_tone_state(tone_key, &old_tone, &old_tone_gen) != FX_OK ||
        old_tone > FX_Z63_VIDEO_COLOR_TONE_LOG)
        return FX_IO;
    return color_commit_apply(&commit, tone_key, old_tone, old_tone_gen, a);
}

static FxResult color_restore_locked(void)
{
    if (!s_committed) {
        s_curve_staged = 0u;
        s_va_staged = 0u;
        s_fault = 0u;
        s_tone_applied = 0u;
        return FX_OK;
    }
    if (!video_recorder_ready() || fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE)
        return FX_BUSY;
    return rollback_color_after_tone(s_tone_generation);
}

static FxResult color_handle_ui_op(uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_Z63_VIDEO_COLOR_UI_VIEW) {
        FxZ63VideoColorView view;
        if (q->bytes != (uint32_t)sizeof(view))
            return FX_ARGUMENT;
        memcpy(&view, q->data, sizeof(view));
        if (view.reserved[0] || view.reserved[1] ||
            view.log_type > FX_Z63_LOG_CURVE_LOG3G10 ||
            view.va_mode >= FX_Z63_VIDEO_COLOR_VA_MODES ||
            view.lut_route >= FX_Z63_VIDEO_COLOR_VA_MODES)
            return FX_ARGUMENT;
        view.sequence = ++s_ui_sequence;
        s_ui_view = view;
        return FX_OK;
    }
    if (op == FX_Z63_VIDEO_COLOR_UI_DIAG) {
        if (q->bytes != (uint32_t)sizeof(s_ui_diag))
            return FX_ARGUMENT;
        memcpy(&s_ui_diag, q->data, sizeof(s_ui_diag));
        s_ui_diag.svc[sizeof(s_ui_diag.svc) - 1u] = '\0';
        ++s_ui_diag_seq;
        return FX_OK;
    }
    if (q->bytes)
        return FX_ARGUMENT;
    if (s_ui_head == s_ui_tail)
        return FX_EMPTY;
    FxZ63VideoColorCommand cmd = s_ui_commands[s_ui_head];
    s_ui_head = (s_ui_head + 1u) % VC_UI_COMMANDS;
    memcpy(a->data, &cmd, sizeof(cmd));
    a->bytes = (uint32_t)sizeof(cmd);
    return FX_OK;
}

static FxResult video_color_call(FxPlatformOwner *owner, uint32_t op,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a || op > FX_Z63_VIDEO_COLOR_UI_DIAG)
        return FX_ARGUMENT;
    if (!vc_i_lock_acquire())
        return FX_BUSY;

    FxResult result = FX_OK;
    a->bytes = 0u;
    if (op == FX_Z63_VIDEO_COLOR_STATUS) {
        if (q->bytes) {
            result = FX_ARGUMENT;
        } else {
            FxZ63VideoColorStatus st = {s_generation, color_status_flags()};
            memcpy(a->data, &st, sizeof(st));
            a->bytes = (uint32_t)sizeof(st);
        }
    } else if (op == FX_Z63_VIDEO_COLOR_UI_VIEW ||
               op == FX_Z63_VIDEO_COLOR_UI_DIAG ||
               op == FX_Z63_VIDEO_COLOR_UI_POLL) {
        result = color_handle_ui_op(op, q, a);
    } else if (!fx_z63_service_master_allowed()) {
        result = FX_INTERRUPTED;
    } else if (op == FX_Z63_VIDEO_COLOR_STAGE_CURVE) {
        result = s_fault ? FX_INTEGRITY : color_stage_curve(q);
    } else if (op == FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST) {
        result = s_fault ? FX_INTEGRITY : color_stage_va(q);
    } else if (op == FX_Z63_VIDEO_COLOR_COMMIT) {
        result = color_commit(q, a);
    } else if (q->bytes) {
        result = FX_ARGUMENT;
    } else {
        result = color_restore_locked();
        if (result == FX_OK)
            a->value[0] = s_generation;
    }
    vc_i_lock_release();
    return result;
}

static void video_color_stop(void)
{
    if (!vc_i_lock_acquire())
        return;
    if (s_committed)
        (void)rollback_color_after_tone(s_tone_generation);
    s_curve_staged = 0u;
    s_va_staged = 0u;
    vc_i_va_clear_active();
    vc_i_photo_log_stop();
    fx_z63_log_pipeline_sync(FX_Z63_LOG_CURVE_NLOG, 0u);
    ui_clear_locked();
    vc_i_lock_release();
}

/* ------------------------------------------------------------------ */
/* Thin UI mailbox & test reset APIs                                   */
/* ------------------------------------------------------------------ */

int fx_z63_video_color_ui_view(FxZ63VideoColorView *out)
{
    if (!out || !vc_i_lock_acquire())
        return 0;
    *out = s_ui_view;
    vc_i_lock_release();
    return 1;
}

int fx_z63_video_color_ui_command(uint32_t op, uint32_t arg0)
{
    if (!op || !vc_i_lock_acquire())
        return 0;
    if (op == FX_Z63_VIDEO_COLOR_UI_SCAN) {
        for (uint32_t idx = s_ui_head; idx != s_ui_tail; idx = (idx + 1u) % VC_UI_COMMANDS) {
            if (s_ui_commands[idx].op == FX_Z63_VIDEO_COLOR_UI_SCAN) {
                s_ui_commands[idx].arg0 = arg0;
                vc_i_lock_release();
                return 1;
            }
        }
    }
    const uint32_t next = (s_ui_tail + 1u) % VC_UI_COMMANDS;
    if (next == s_ui_head) {
        vc_i_lock_release();
        return 0;
    }
    s_ui_commands[s_ui_tail] = (FxZ63VideoColorCommand){op, arg0, 0u, 0u};
    s_ui_tail = next;
    vc_i_lock_release();
    return 1;
}

void fx_z63_video_color_ui_clear(void)
{
    if (!vc_i_lock_acquire())
        return;
    ui_clear_locked();
    vc_i_lock_release();
}

int fx_z63_video_color_diag(FxZ63VideoColorDiag *out, uint32_t *out_seq)
{
    if (!out || !vc_i_lock_acquire())
        return 0;
    *out = s_ui_diag;
    if (out_seq)
        *out_seq = s_ui_diag_seq;
    vc_i_lock_release();
    return 1;
}

uint32_t fx_z63_video_color_ui_seq(void)
{
    return s_ui_sequence;
}

void fx_z63_video_color_reset(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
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
    s_old_va_active = VC_VA_NONE;
    s_commit_log_type = 0u;
    s_use_hooks = 0u;
    vc_i_live_log_publish(0);
    s_tone_applied = 0u;
    vc_i_va_reset();
    vc_i_photo_log_reset();
    vc_i_pipe_reset();
    memset(&s_ui_diag, 0, sizeof(s_ui_diag));
    s_ui_diag_seq = 0u;
    ui_clear_locked();
    vc_i_log_io_reset();
}

const FxZ63ModuleService fx_z63_video_color_service = {
    .call = video_color_call,
    .stop = video_color_stop,
};
