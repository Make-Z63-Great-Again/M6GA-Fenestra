#include "../nlog_nr_runtime.h"

#include "../item51.h"
#include "../port.h"
#include <stdatomic.h>

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
extern uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key);
extern uint32_t fx_z63_nlog_nr_stock_level(uint32_t key);

typedef struct {
    _Atomic uint32_t active, r115_stock_result, r115_key0, r115_key1;
    _Atomic uint32_t frame_tone, file_type_key, file_type0, file_type1;
    _Atomic uint32_t level_key, level_count, rollback_level, rollback_valid;
} NlogNrPlanState;

static NlogNrPlanState s_plan;
static _Atomic uint32_t s_request;

static uint32_t plan_word(const _Atomic uint32_t *word)
{
    return atomic_load_explicit(word, memory_order_acquire);
}

FxResult z63_svc_nlog_nr_configure(FxZ63PortState *port,
                                   const FxZ63NlogNrPlan *plan)
{
    if (!port || !plan || plan->reserved ||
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
    atomic_store_explicit(&s_plan.active, plan->active, memory_order_release);

    if (plan->mirror_allowed)
        atomic_fetch_or_explicit(&port->item51.allowed,
                                 FX_Z63_ITEM51_ALLOW_NLOG_NR,
                                 memory_order_release);
    else
        atomic_fetch_and_explicit(&port->item51.allowed,
                                  ~FX_Z63_ITEM51_ALLOW_NLOG_NR,
                                  memory_order_release);
    atomic_store_explicit(&port->item51.nlog_nr_selected,
                          plan->mirror_selected ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&port->item51.nlog_nr,
                          plan->mirror_selected ? plan->mirror_level
                                                : FX_Z63_NLOG_NR_OFF,
                          memory_order_release);
    return FX_OK;
}

FxResult z63_svc_nlog_nr_take_request(FxZ63PortState *port, uint32_t *level)
{
    if (!port || !level)
        return FX_ARGUMENT;
    if (fx_z63_item51_record_busy())
        return FX_BUSY;
    const uint32_t pending = atomic_exchange_explicit(&s_request, 0u,
                                                       memory_order_acq_rel);
    if (!pending)
        return FX_EMPTY;
    *level = pending - 1u;
    return FX_OK;
}

FxResult z63_svc_nlog_nr_clear(FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    const uint32_t was_active = plan_word(&s_plan.active);
    FxResult restore = FX_OK;
    if (was_active && plan_word(&s_plan.rollback_valid)) {
        const uint32_t key = plan_word(&s_plan.level_key);
        const uint32_t level = plan_word(&s_plan.rollback_level);
        uint32_t current = 0u;
        /* A level picked in the camera menu since then is the user's own. */
        const int picked =
            atomic_load_explicit(&port->item51.nlog_nr_selected, memory_order_acquire) &&
            fx_z63_video_native_get(key, &current) == 1u &&
            current != atomic_load_explicit(&port->item51.nlog_nr, memory_order_acquire);
        if (key && !picked)
            restore = fx_z63_video_native_set(key, level) == 1u
                ? FX_OK : FX_IO;
    }
    atomic_store_explicit(&s_plan.active, 0u, memory_order_release);
    atomic_store_explicit(&s_plan.rollback_valid, 0u, memory_order_release);
    atomic_fetch_and_explicit(&port->item51.allowed,
                              ~FX_Z63_ITEM51_ALLOW_NLOG_NR,
                              memory_order_release);
    atomic_store_explicit(&port->item51.nlog_nr_selected, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.nlog_nr, FX_Z63_NLOG_NR_OFF,
                          memory_order_release);
    return restore;
}

uint32_t fx_z63_nlog_nr_r115(uint32_t key)
{
    const uint32_t result = fx_z63_nlog_nr_stock_r115(key);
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
    if (!frame || !snap || !plan_word(&s_plan.active))
        return;
    if (*(const volatile uint32_t *)(uintptr_t)(snap + 0x70u) !=
        plan_word(&s_plan.frame_tone))
        return;
    uint32_t file_type = 0u;
    if (fx_z63_video_native_get(plan_word(&s_plan.file_type_key),
                                &file_type) != 1u ||
        (file_type != plan_word(&s_plan.file_type0) &&
         file_type != plan_word(&s_plan.file_type1)))
        return;
    uint32_t level = fx_z63_nlog_nr_stock_level(base + 0x201u);
    const uint32_t count = plan_word(&s_plan.level_count);
    if (!count || level >= count)
        level = 0u;
    *(volatile uint32_t *)(uintptr_t)(frame + 0x5c0u) = level;
    *(volatile uint8_t *)(uintptr_t)(frame + 0x5bcu) = (uint8_t)(level != 0u);
}

int fx_z63_nlog_nr_apply(FxZ63PortState *port, uint32_t level)
{
    const uint32_t count = plan_word(&s_plan.level_count);
    if (!port || !count || level >= count || fx_z63_item51_record_busy())
        return -1;
    atomic_store_explicit(&s_request, level + 1u, memory_order_release);
    return 0;
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int nlog_nr_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    FxResult r = z63_svc_nlog_nr_clear(port);
    if (op == Z63_GATE_OP_ROLLBACK && r != FX_OK)
        return -1;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(nlog_nr, {
    .id_code = Z63_FEATURE_NLOG_NR,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK,
    .control = nlog_nr_gate_ctrl,
});
