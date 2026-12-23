#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/item51.h"
#include "../src/platform/z63_c201/nlog_nr_runtime.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
static uint32_t level_value, file_type_value;
static uint32_t level_set_calls, level_set_key, level_set_value;
static int level_set_fail, record_busy;

int fx_z63_item51_record_busy(void) { return record_busy; }

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (!value) return 0u;
    if (key == 0x40000301u) {
        *value = level_value;
        return 1u;
    }
    if (key == 0x06000f06u) {
        *value = file_type_value;
        return 1u;
    }
    return 0u;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    ++level_set_calls;
    level_set_key = key;
    level_set_value = value;
    if (level_set_fail) return 0u;
    level_value = value;
    return 1u;
}

uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key)
{
    if (key == 0x06000f3eu) return 2u;
    if (key == 0x06000f3du) return 2u;
    if (key == 0x06000f3cu) return 1u;
    return 0u;
}

uint32_t fx_z63_nlog_nr_stock_level(uint32_t key)
{
    assert(key == 0x40000301u);
    return level_value;
}

static FxZ63NlogNrPlan valid_plan(void)
{
    FxZ63NlogNrPlan plan;
    memset(&plan, 0, sizeof(plan));
    plan.active = 1u;
    plan.r115_stock_result = 2u;
    plan.r115_key0 = 0x06000f3eu;
    plan.r115_key1 = 0x06000f3du;
    plan.frame_tone = 2u;
    plan.file_type_key = 0x06000f06u;
    plan.file_type0 = 3u;
    plan.file_type1 = 4u;
    plan.level_key = 0x40000301u;
    plan.level_count = 4u;
    plan.rollback_level = 1u;
    plan.rollback_valid = 1u;
    plan.mirror_allowed = 1u;
    plan.mirror_selected = 1u;
    plan.mirror_level = 2u;
    return plan;
}

static void reset_state(void)
{
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    level_value = 2u;
    file_type_value = 3u;
    level_set_calls = level_set_key = level_set_value = 0u;
    level_set_fail = 0;
    record_busy = 0;
    const FxZ63NlogNrPlan zero = {0};
    assert(z63_svc_nlog_nr_configure(&host_port, &zero) == FX_OK);
    uint32_t discarded = 0u;
    (void)z63_svc_nlog_nr_take_request(&host_port, &discarded);
}

static void prep_frame(uint8_t frame[0x600], uint8_t snap[0x80], uint32_t tone)
{
    memset(frame, 0xAA, 0x600u);
    memset(snap, 0, 0x80u);
    *(uint32_t *)(void *)(snap + 0x70u) = tone;
}

static void test_plan_and_request(void)
{
    FxZ63NlogNrPlan plan = valid_plan();
    assert(z63_svc_nlog_nr_configure(NULL, &plan) == FX_ARGUMENT);
    assert(z63_svc_nlog_nr_configure(&host_port, NULL) == FX_ARGUMENT);
    plan.reserved = 1u;
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_ARGUMENT);
    plan = valid_plan();
    plan.rollback_level = plan.level_count;
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_ARGUMENT);
    plan = valid_plan();
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(atomic_load_explicit(&host_port.item51.allowed, memory_order_acquire) &
           FX_Z63_ITEM51_ALLOW_NLOG_NR);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_selected,
                                memory_order_acquire) == 1u);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr,
                                memory_order_acquire) == 2u);
    uint32_t level = 99u;
    assert(z63_svc_nlog_nr_take_request(NULL, &level) == FX_ARGUMENT);
    assert(z63_svc_nlog_nr_take_request(&host_port, NULL) == FX_ARGUMENT);
    assert(z63_svc_nlog_nr_take_request(&host_port, &level) == FX_EMPTY);
    assert(fx_z63_nlog_nr_apply(NULL, 2u) == -1);
    assert(fx_z63_nlog_nr_apply(&host_port, 4u) == -1);
    assert(fx_z63_nlog_nr_apply(&host_port, 2u) == 0);
    assert(z63_svc_nlog_nr_take_request(&host_port, &level) == FX_OK && level == 2u);
    assert(z63_svc_nlog_nr_take_request(&host_port, &level) == FX_EMPTY);
    /* Recording-busy guard: apply and take_request must refuse while recording. */
    assert(fx_z63_nlog_nr_apply(&host_port, 1u) == 0);
    record_busy = 1;
    assert(fx_z63_nlog_nr_apply(&host_port, 2u) == -1);
    assert(z63_svc_nlog_nr_take_request(&host_port, &level) == FX_BUSY);
    record_busy = 0;
    assert(z63_svc_nlog_nr_take_request(&host_port, &level) == FX_OK && level == 1u);
}

static void test_r115_and_frame_hooks(void)
{
    uint8_t frame[0x600], snap[0x80];
    const FxZ63NlogNrPlan plan = valid_plan();
    reset_state();
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(fx_z63_nlog_nr_r115(0x06000f3eu) == 0u);
    assert(fx_z63_nlog_nr_r115(0x06000f3du) == 0u);
    assert(fx_z63_nlog_nr_r115(0x06000f3cu) == 1u);
    assert(fx_z63_nlog_nr_r115(0x12345678u) == 0u);

    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 2u);
    assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 1u);

    prep_frame(frame, snap, 1u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 0xAAAAAAAAu);

    prep_frame(frame, snap, 2u);
    file_type_value = 4u;
    level_value = 4u;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 0u);
    assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 0u);

    file_type_value = 1u;
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 0xAAAAAAAAu);
    fx_z63_nlog_nr_frame_c(0u, (uint64_t)(uintptr_t)snap, 0x40000100u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, 0u, 0x40000100u);
}

static void test_clear_rollback(void)
{
    FxZ63NlogNrPlan plan = valid_plan();
    reset_state();
    level_value = 2u;
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(z63_svc_nlog_nr_clear(NULL) == FX_ARGUMENT);
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_OK);
    assert(level_set_calls == 1u && level_set_key == 0x40000301u &&
           level_set_value == 1u && level_value == 1u);
    assert(fx_z63_nlog_nr_r115(0x06000f3eu) == 2u);
    assert(!(atomic_load_explicit(&host_port.item51.allowed,
                                  memory_order_acquire) &
             FX_Z63_ITEM51_ALLOW_NLOG_NR));
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_OK);
    assert(level_set_calls == 1u);

    /* The camera menu picked another level after the plugin wrote its own. */
    reset_state();
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    level_value = 3u;
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_OK);
    assert(level_set_calls == 0u && level_value == 3u);

    reset_state();
    plan = valid_plan();
    plan.rollback_valid = 0u;
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_OK);
    assert(level_set_calls == 0u);
    reset_state();
    plan = valid_plan();
    level_set_fail = 1;
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_IO);
    assert(fx_z63_nlog_nr_r115(0x06000f3eu) == 2u);
}

int main(void)
{
    test_plan_and_request();
    test_r115_and_frame_hooks();
    test_clear_rollback();
    return 0;
}
