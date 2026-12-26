/* z63.nlog_nr v2 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/thin-all-20261223 (sdk_services/z63_nlog_nr.c). */
#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "nlog_nr_addrs.h"
#include "port_nlog_nr.h"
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
    _Atomic uint32_t active, r115_stock_result, r115_key0, r115_key1;
    _Atomic uint32_t frame_tone, file_type_key, file_type0, file_type1;
    _Atomic uint32_t level_key, level_count, rollback_level, rollback_valid;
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

static FxResult nlog_nr_configure(const FxZ63NlogNrPlan *plan)
{
    if (!plan || plan->reserved ||
        plan->active > 1u || plan->rollback_valid > 1u ||
        plan->mirror_allowed > 1u || plan->mirror_selected > 1u)
        return FX_ARGUMENT;
    if (plan->level_count > 16u)
        return FX_ARGUMENT;
    if (plan->active &&
        (!plan->r115_stock_result || !plan->r115_key0 || !plan->r115_key1 ||
         !plan->file_type_key || plan->file_type0 == plan->file_type1 ||
         !plan->level_key || !plan->level_count))
        return FX_ARGUMENT;
    if (plan->rollback_valid &&
        (plan->rollback_level >= plan->level_count || !plan->level_key))
        return FX_ARGUMENT;
    if (plan->mirror_selected &&
        (!plan->mirror_allowed || plan->mirror_level >= plan->level_count))
        return FX_ARGUMENT;

    atomic_store_explicit(&s_plan.r115_stock_result,
                          plan->r115_stock_result, memory_order_release);
    atomic_store_explicit(&s_plan.r115_key0, plan->r115_key0, memory_order_release);
    atomic_store_explicit(&s_plan.r115_key1, plan->r115_key1, memory_order_release);
    atomic_store_explicit(&s_plan.frame_tone, plan->frame_tone, memory_order_release);
    atomic_store_explicit(&s_plan.file_type_key, plan->file_type_key,
                          memory_order_release);
    atomic_store_explicit(&s_plan.file_type0, plan->file_type0, memory_order_release);
    atomic_store_explicit(&s_plan.file_type1, plan->file_type1, memory_order_release);
    atomic_store_explicit(&s_plan.level_key, plan->level_key, memory_order_release);
    atomic_store_explicit(&s_plan.level_count, plan->level_count,
                          memory_order_release);
    atomic_store_explicit(&s_plan.rollback_level, plan->rollback_level,
                          memory_order_release);
    atomic_store_explicit(&s_plan.rollback_valid, plan->rollback_valid,
                          memory_order_release);
    atomic_store_explicit(&s_plan.mirror_allowed, plan->mirror_allowed,
                          memory_order_release);
    atomic_store_explicit(&s_plan.mirror_selected,
                          plan->mirror_selected ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_level,
                          plan->mirror_selected ? plan->mirror_level
                                                : FX_Z63_NLOG_NR_OFF,
                          memory_order_release);
    atomic_store_explicit(&s_plan.active, plan->active, memory_order_release);
    return FX_OK;
}

static FxResult nlog_nr_take_request(uint32_t *level)
{
    if (!level)
        return FX_ARGUMENT;
    if (record_busy())
        return FX_BUSY;
    const uint32_t pending = atomic_exchange_explicit(&s_request, 0u,
                                                      memory_order_acq_rel);
    if (!pending)
        return FX_EMPTY;
    *level = pending - 1u;
    return FX_OK;
}

FxResult fx_z63_nlog_nr_clear(void)
{
    const uint32_t was_active = plan_word(&s_plan.active);
    FxResult restore = FX_OK;
    if (was_active && plan_word(&s_plan.rollback_valid)) {
        const uint32_t key = plan_word(&s_plan.level_key);
        const uint32_t level = plan_word(&s_plan.rollback_level);
        if (key)
            restore = stock_video_set(key, level) == 1u ? FX_OK : FX_IO;
    }
    atomic_store_explicit(&s_plan.active, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.rollback_valid, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_allowed, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_selected, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.mirror_level, FX_Z63_NLOG_NR_OFF,
                          memory_order_release);
    atomic_store_explicit(&s_request, 0u, memory_order_release);
    atomic_store_explicit(&s_last_clear_result, (uint32_t)restore, memory_order_release);
    return restore;
}

void fx_z63_nlog_nr_mirror_state(FxZ63NlogNrMirror *out)
{
    if (!out) return;
    out->allowed = plan_word(&s_plan.mirror_allowed);
    out->selected = plan_word(&s_plan.mirror_selected);
    out->level = plan_word(&s_plan.mirror_level);
}

uint32_t fx_z63_nlog_nr_r115(uint32_t key)
{
    const uint32_t result = stock_r115(key);
    if (!fx_z63_service_master_allowed())
        return result;
    const uint32_t stock_shared = plan_word(&s_plan.r115_stock_result);
    const uint32_t key0 = plan_word(&s_plan.r115_key0);
    const uint32_t key1 = plan_word(&s_plan.r115_key1);
    if (plan_word(&s_plan.active) && stock_shared &&
        result == stock_shared && (key == key0 || key == key1))
        return 0u;
    return result;
}

void fx_z63_nlog_nr_frame_c(uint64_t frame, uint64_t snap, uint32_t base)
{
    if (!frame || !snap || !fx_z63_service_master_allowed() || !plan_word(&s_plan.active))
        return;
    if (*(const volatile uint32_t *)(uintptr_t)(snap + 0x70u) !=
        plan_word(&s_plan.frame_tone))
        return;
    uint32_t file_type = 0u;
    if (stock_video_get(plan_word(&s_plan.file_type_key), &file_type) != 1u ||
        (file_type != plan_word(&s_plan.file_type0) &&
         file_type != plan_word(&s_plan.file_type1)))
        return;
    uint32_t level = stock_level(base + 0x201u);
    const uint32_t count = plan_word(&s_plan.level_count);
    if (!count || level >= count)
        level = 0u;
    *(volatile uint32_t *)(uintptr_t)(frame + 0x5c0u) = level;
    *(volatile uint8_t *)(uintptr_t)(frame + 0x5bcu) = (uint8_t)(level != 0u);
}

int fx_z63_nlog_nr_apply(uint32_t level)
{
    const uint32_t count = plan_word(&s_plan.level_count);
    if (!fx_z63_service_master_allowed() || !count || level >= count || record_busy())
        return -1;
    atomic_store_explicit(&s_request, level + 1u, memory_order_release);
    return 0;
}

static FxResult nlog_nr_call(FxPlatformOwner *owner, uint32_t op,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (op == FX_Z63_NLOG_NR_CONFIGURE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63NlogNrPlan))
            return FX_ARGUMENT;
        FxZ63NlogNrPlan plan;
        memcpy(&plan, q->data, sizeof(plan));
        return nlog_nr_configure(&plan);
    }
    if (op == FX_Z63_NLOG_NR_TAKE_REQUEST) {
        if (q->bytes)
            return FX_ARGUMENT;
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
