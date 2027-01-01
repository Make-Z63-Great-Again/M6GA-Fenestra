/* z63.nlog_nr v2 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/thin-all-20261223 (sdk_services/z63_nlog_nr.c). */
#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "nlog_nr_addrs.h"
#include "../z63_ext_abi.h"
#include "video_color_ready.h"
#include "port_nlog_nr.h"
#include "port_video_color.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t stock_r115(uint32_t key)
{
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_NLOG_NR_STOCK_R115)(key);
}
static uint32_t stock_level(uint32_t key)
{
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_NLOG_NR_STOCK_LEVEL)(key);
}
static uint32_t stock_video_get(uint32_t key, uint32_t *value)
{
    return ((uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_NLOG_NR_VIDEO_GET)(key, value);
}
static uint32_t stock_video_set(uint32_t key, uint32_t value)
{
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_NLOG_NR_VIDEO_SET)(key, value);
}
#else
extern uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key);
extern uint32_t fx_z63_nlog_nr_stock_level(uint32_t key);
extern uint32_t fx_z63_nlog_nr_video_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_nlog_nr_video_set(uint32_t key, uint32_t value);

static uint32_t stock_r115(uint32_t key) { return fx_z63_nlog_nr_stock_r115(key); }
static uint32_t stock_level(uint32_t key) { return fx_z63_nlog_nr_stock_level(key); }
static uint32_t stock_video_get(uint32_t key, uint32_t *value) { return fx_z63_nlog_nr_video_get(key, value); }
static uint32_t stock_video_set(uint32_t key, uint32_t value) { return fx_z63_nlog_nr_video_set(key, value); }
#endif

typedef struct {
    _Atomic uint32_t owner, generation;
    _Atomic uint32_t active, rollback_level, rollback_valid, applied_level;
    _Atomic uint32_t mirror_allowed, mirror_selected, mirror_level;
} NlogNrPlanState;

static NlogNrPlanState s_plan;
static _Atomic uint32_t s_request;
static _Atomic uint32_t s_last_clear_result;

static const struct { uint64_t at; uint32_t stock; } k_nlog_nr_sites[] = {
    {Z63_NLOG_NR_R115_SITE, Z63_NLOG_NR_R115_STOCK},
    {Z63_NLOG_NR_FRAME_SITE, Z63_NLOG_NR_FRAME_STOCK},
};

static uint32_t plan_word(const _Atomic uint32_t *word)
{
    return atomic_load_explicit(word, memory_order_acquire);
}

static int plan_owned_by(const FxPlatformOwner *owner)
{
    return owner->owner == plan_word(&s_plan.owner) &&
           owner->generation == plan_word(&s_plan.generation);
}

static void remember_level(uint32_t saved, uint32_t applied)
{
    /* A later CONFIGURE can change or hide the UI mirror before the next write. */
    if (!plan_word(&s_plan.rollback_valid))
        atomic_store_explicit(&s_plan.rollback_level, saved, memory_order_release);
    atomic_store_explicit(&s_plan.applied_level, applied, memory_order_release);
    atomic_store_explicit(&s_plan.rollback_valid, 1u, memory_order_release);
}

static int record_busy(void)
{
    return fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE;
}

uint32_t fx_z63_nlog_nr_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_nlog_nr_sites / sizeof *k_nlog_nr_sites); ++i) {
        const uint32_t r = fw_route(k_nlog_nr_sites[i].at, k_nlog_nr_sites[i].stock);
        if (r == FW_ROUTE_READY) continue;
        if (detail) *detail = (int32_t)i + 1;
        return r;
    }
    if (detail) *detail = 0;
    return FW_ROUTE_READY;
}

static int nlog_context(void)
{
    uint32_t file, tone, key;
    if (fx_z63_log_pipeline_active_type() != FX_Z63_LOG_CURVE_NLOG ||
        stock_video_get(Z63_NLOG_NR_FILE_TYPE, &file) != 1u) return 0;
    if (file == FX_Z63_VIDEO_COLOR_FILE_H265_10) key = Z63_NLOG_NR_TONE_H265;
    else if (file == FX_Z63_VIDEO_COLOR_FILE_PRORES) key = Z63_NLOG_NR_TONE_PRORES;
    else return 0;
    return stock_video_get(key, &tone) == 1u && tone == FX_Z63_VIDEO_COLOR_TONE_LOG;
}

static FxResult validate_plan(const FxZ63NlogNrPlan *plan)
{
    if (!plan || plan->reserved ||
        plan->active > 1u || plan->rollback_valid > 1u ||
        plan->mirror_allowed > 1u || plan->mirror_selected > 1u)
        return FX_ARGUMENT;
    if (plan->level_count > FX_Z63_NLOG_NR_COUNT ||
        (plan->level_key && plan->level_key != Z63_NLOG_NR_LEVEL))
        return FX_ARGUMENT;
    if (plan->active &&
        (plan->r115_stock_result != FX_Z63_VIDEO_COLOR_TONE_LOG ||
         plan->frame_tone != FX_Z63_VIDEO_COLOR_TONE_LOG ||
         plan->r115_key0 != Z63_NLOG_NR_TONE_H265 || plan->r115_key1 != Z63_NLOG_NR_TONE_PRORES ||
         plan->file_type_key != Z63_NLOG_NR_FILE_TYPE || plan->file_type0 != FX_Z63_VIDEO_COLOR_FILE_H265_10 ||
         plan->file_type1 != FX_Z63_VIDEO_COLOR_FILE_PRORES ||
         plan->level_key != Z63_NLOG_NR_LEVEL || plan->level_count != FX_Z63_NLOG_NR_COUNT))
        return FX_ARGUMENT;
    if (plan->rollback_valid &&
        (plan->rollback_level >= plan->level_count || !plan->level_key))
        return FX_ARGUMENT;
    if (plan->mirror_selected &&
        (!plan->mirror_allowed || plan->mirror_level >= plan->level_count))
        return FX_ARGUMENT;
    return FX_OK;
}

static FxResult nlog_nr_configure(const FxPlatformOwner *owner, const FxZ63NlogNrPlan *plan)
{
    if (!owner || validate_plan(plan) != FX_OK)
        return FX_ARGUMENT;
    if (plan->active && (!video_feature_on(Z63_FEATURE_NLOG_NR) ||
        !video_recorder_ready() || fx_z63_nlog_nr_routes_check(0) != FW_ROUTE_READY || !nlog_context()))
        return FX_CAPABILITY;
    if (plan->active && record_busy())
        return FX_BUSY;
    if (plan_word(&s_plan.rollback_valid) && plan_word(&s_last_clear_result) == FX_IO &&
        fx_z63_nlog_nr_clear() != FX_OK) return FX_IO;
    if (plan_word(&s_plan.rollback_valid) && (!plan_owned_by(owner) || plan_word(&s_last_clear_result)))
        return FX_BUSY;

    atomic_store_explicit(&s_plan.active, 0u, memory_order_release);
    if (!plan->active || !plan_owned_by(owner))
        atomic_store_explicit(&s_request, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.owner, owner->owner, memory_order_release);
    atomic_store_explicit(&s_plan.generation, owner->generation, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_allowed, plan->mirror_allowed,
                          memory_order_release);
    atomic_store_explicit(&s_plan.mirror_selected,
                          plan->mirror_selected ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_level,
                          plan->mirror_selected ? plan->mirror_level
                                                : FX_Z63_NLOG_NR_OFF,
                          memory_order_release);
    atomic_store_explicit(&s_plan.active, plan->active, memory_order_release);
    fx_z63_nlog_nr_menu_changed();
    return FX_OK;
}

static FxResult nlog_nr_take_request(uint32_t *level)
{
    if (!level)
        return FX_ARGUMENT;
    if (!plan_word(&s_plan.active) || !video_feature_on(Z63_FEATURE_NLOG_NR) ||
        !video_recorder_ready() || !nlog_context()) {
        atomic_store_explicit(&s_request, 0u, memory_order_release);
        return FX_CAPABILITY;
    }
    if (record_busy())
        return FX_BUSY;
    const uint32_t pending = atomic_exchange_explicit(&s_request, 0u,
                                                      memory_order_acq_rel);
    if (!pending)
        return FX_EMPTY;
    *level = pending - 1u;
    return FX_OK;
}

static FxResult restore_level(void)
{
    if (!plan_word(&s_plan.rollback_valid))
        return FX_OK;
    if (!video_recorder_ready() || record_busy())
        return FX_BUSY;
    const uint32_t level = plan_word(&s_plan.rollback_level);
    uint32_t current;
    if (stock_video_get(Z63_NLOG_NR_LEVEL, &current) != 1u || current >= FX_Z63_NLOG_NR_COUNT)
        return FX_IO;
    /* Both SET(saved) and detach must preserve a later native selection. */
    if (current == plan_word(&s_plan.applied_level) && current != level) {
        if (record_busy())
            return FX_BUSY;
        if (stock_video_set(Z63_NLOG_NR_LEVEL, level) != 1u ||
            stock_video_get(Z63_NLOG_NR_LEVEL, &current) != 1u || current != level)
            return FX_IO;
    }
    atomic_store_explicit(&s_plan.rollback_valid, 0u, memory_order_release);
    return FX_OK;
}

FxResult fx_z63_nlog_nr_clear(void)
{
    atomic_store_explicit(&s_plan.active, 0u, memory_order_release);
    const FxResult restore = restore_level();
    atomic_store_explicit(&s_plan.mirror_allowed, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_selected, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_level, FX_Z63_NLOG_NR_OFF,
                          memory_order_release);
    atomic_store_explicit(&s_request, 0u, memory_order_release);
    atomic_store_explicit(&s_last_clear_result, (uint32_t)restore, memory_order_release);
    fx_z63_nlog_nr_menu_changed();
    return restore;
}

void fx_z63_nlog_nr_tick(void)
{
    /* Detach can arrive during recording. Retry the guarded restore once idle. */
    if (plan_word(&s_last_clear_result) == FX_BUSY && !plan_word(&s_plan.active) &&
        !record_busy() && video_recorder_ready())
        (void)fx_z63_nlog_nr_clear();
}

void fx_z63_nlog_nr_mirror_state(FxZ63NlogNrMirror *out)
{
    if (!out) return;
    out->allowed = plan_word(&s_plan.mirror_allowed);
    out->selected = plan_word(&s_plan.mirror_selected);
    out->level = plan_word(&s_plan.mirror_level);
}

int fx_z63_nlog_nr_menu_level(uint32_t owner, uint32_t generation, uint32_t *level)
{
    if (!owner || !level || !plan_word(&s_plan.active) || !video_feature_on(Z63_FEATURE_NLOG_NR) ||
        owner != plan_word(&s_plan.owner) || generation != plan_word(&s_plan.generation))
        return 0;
    FxZ63NlogNrMirror mirror;
    fx_z63_nlog_nr_mirror_state(&mirror);
    if (!mirror.allowed || !mirror.selected || mirror.level >= FX_Z63_NLOG_NR_COUNT)
        return 0;
    *level = mirror.level;
    return 1;
}

uint32_t fx_z63_nlog_nr_r115(uint32_t key)
{
    const uint32_t result = stock_r115(key);
    if (!plan_word(&s_plan.active) || !video_feature_on(Z63_FEATURE_NLOG_NR))
        return result;
    if (result == FX_Z63_VIDEO_COLOR_TONE_LOG &&
        fx_z63_log_pipeline_active_type() == FX_Z63_LOG_CURVE_NLOG &&
        (key == Z63_NLOG_NR_TONE_H265 || key == Z63_NLOG_NR_TONE_PRORES))
        return 0u;
    return result;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
/* Count frame callbacks independently of the selected recording format. */
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_frame_callbacks;
#endif

void fx_z63_nlog_nr_frame_c(uint64_t frame, uint64_t snap, uint32_t base)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    atomic_fetch_add_explicit(&fxi_gyro_frame_callbacks, 1u, memory_order_relaxed);
#endif
    if (!frame || !snap || !plan_word(&s_plan.active) || !video_feature_on(Z63_FEATURE_NLOG_NR))
        return;
    if (fx_z63_log_pipeline_active_type() != FX_Z63_LOG_CURVE_NLOG ||
        *(const volatile uint32_t *)(uintptr_t)(snap + 0x70u) !=
        FX_Z63_VIDEO_COLOR_TONE_LOG)
        return;
    uint32_t file_type = 0u;
    if (stock_video_get(Z63_NLOG_NR_FILE_TYPE, &file_type) != 1u ||
        (file_type != FX_Z63_VIDEO_COLOR_FILE_H265_10 && file_type != FX_Z63_VIDEO_COLOR_FILE_PRORES))
        return;
    if (base + 0x201u != Z63_NLOG_NR_LEVEL)
        return;
    /* The C2.01 getter is a leaf table lookup for both tone keys and file type. */
    const uint32_t tone_key = file_type == FX_Z63_VIDEO_COLOR_FILE_PRORES ?
        Z63_NLOG_NR_TONE_PRORES : Z63_NLOG_NR_TONE_H265;
    uint32_t tone;
    if (stock_video_get(tone_key, &tone) != 1u || tone != FX_Z63_VIDEO_COLOR_TONE_LOG)
        return;
    uint32_t level = stock_level(base + 0x201u);
    if (level >= FX_Z63_NLOG_NR_COUNT)
        return;
    *(volatile uint32_t *)(uintptr_t)(frame + 0x5c0u) = level;
    *(volatile uint8_t *)(uintptr_t)(frame + 0x5bcu) = (uint8_t)(level != 0u);
}

int fx_z63_nlog_nr_apply(uint32_t level)
{
    if (!plan_word(&s_plan.active) || !video_feature_on(Z63_FEATURE_NLOG_NR) ||
        !video_recorder_ready() || level >= FX_Z63_NLOG_NR_COUNT || record_busy() || !nlog_context() ||
        fx_z63_nlog_nr_routes_check(0) != FW_ROUTE_READY)
        return -1;
    atomic_store_explicit(&s_request, level + 1u, memory_order_release);
    return 0;
}

static FxResult nlog_nr_call(FxPlatformOwner *owner, uint32_t op,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (op == FX_Z63_NLOG_NR_CONFIGURE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63NlogNrPlan))
            return FX_ARGUMENT;
        FxZ63NlogNrPlan plan;
        memcpy(&plan, q->data, sizeof(plan));
        return nlog_nr_configure(owner, &plan);
    }
    if (op == FX_Z63_NLOG_NR_TAKE_REQUEST) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (!owner || !plan_owned_by(owner)) return FX_CAPABILITY;
        uint32_t level = 0u;
        const FxResult result = nlog_nr_take_request(&level);
        if (result == FX_OK)
            a->value[0] = level;
        return result;
    }
    return FX_ARGUMENT;
}

static void nlog_nr_stop(void)
{
    (void)fx_z63_nlog_nr_clear();
}

const FxZ63ModuleService fx_z63_nlog_nr_service = {
    .call = nlog_nr_call,
    .stop = nlog_nr_stop,
};

static FxResult nr_set_level(uint32_t level)
{
    uint32_t old, observed;
    if (stock_video_get(Z63_NLOG_NR_LEVEL, &old) != 1u || old >= FX_Z63_NLOG_NR_COUNT)
        return FX_IO;
    if (plan_word(&s_plan.rollback_valid) && old != plan_word(&s_plan.applied_level))
        atomic_store_explicit(&s_plan.rollback_valid, 0u, memory_order_release);
    if (old == level)
        return FX_OK;
    if (record_busy())
        return FX_BUSY;
    if (stock_video_set(Z63_NLOG_NR_LEVEL, level) != 1u)
        return FX_IO;
    /* Only an observed SET creates a rollback obligation, never a supplied plan. */
    remember_level(old, level);
    atomic_store_explicit(&s_last_clear_result, FX_OK, memory_order_release);
    if (stock_video_get(Z63_NLOG_NR_LEVEL, &observed) != 1u || observed != level) {
        (void)restore_level();
        return FX_INTEGRITY;
    }
    atomic_store_explicit(&s_plan.mirror_level, level, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_selected, 1u, memory_order_release);
    fx_z63_nlog_nr_menu_changed();
    return FX_OK;
}

/* z63.tone v1 replies with one word. The v2 color plugin holds its own tone lease. */
static FxResult legacy_tone_call(FxPlatformOwner *owner, uint32_t op,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    FxZ63VideoToneRequest req;
    if (!owner || !q || !a || q->bytes != sizeof(req) || op > FX_Z63_TONE_SET)
        return FX_ARGUMENT;
    memcpy(&req, q->data, sizeof(req));
    a->bytes = 0u;
    if (!fx_z63_app_ready() || !fx_z63_service_master_allowed())
        return FX_CAPABILITY;
    if (op == FX_Z63_TONE_SET && (!video_recorder_ready() || record_busy()))
        return FX_BUSY;
    if (req.key != Z63_NLOG_NR_LEVEL)
        return fx_z63_tone_compat_call(op, q, a);
    if (req.value >= FX_Z63_NLOG_NR_COUNT || (op == FX_Z63_TONE_GET && req.value))
        return FX_ARGUMENT;
    const int enabled = video_feature_on(Z63_FEATURE_NLOG_NR);
    if (op == FX_Z63_TONE_SET) {
        if (!plan_owned_by(owner))
            return FX_CAPABILITY;
        const int restoring = plan_word(&s_plan.rollback_valid) &&
                              req.value == plan_word(&s_plan.rollback_level);
        if (!enabled || !plan_word(&s_plan.active) || !nlog_context())
            return restoring ? fx_z63_nlog_nr_clear() : FX_CAPABILITY;
        if (fx_z63_nlog_nr_routes_check(0) != FW_ROUTE_READY)
            return FX_CAPABILITY;
        return restoring ? restore_level() : nr_set_level(req.value);
    }
    /* Allow the same owner to verify restoration after the gate went off. */
    if (!enabled && !plan_owned_by(owner))
        return FX_CAPABILITY;
    uint32_t value = 0u;
    if (stock_video_get(Z63_NLOG_NR_LEVEL, &value) != 1u || value >= FX_Z63_NLOG_NR_COUNT)
        return FX_IO;
    memcpy(a->data, &value, sizeof(value));
    a->bytes = sizeof(value);
    return FX_OK;
}

static void legacy_tone_stop(void) { /* The NR plan owns rollback. */ }

const FxZ63ModuleService fx_z63_legacy_tone_service = {
    .call = legacy_tone_call, .stop = legacy_tone_stop,
};
