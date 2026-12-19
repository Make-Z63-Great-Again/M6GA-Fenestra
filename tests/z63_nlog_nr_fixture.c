#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/item51.h"
#include "../src/platform/z63_c201/nlog_nr_runtime.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;

static uint32_t level_value;
static uint32_t file_type_value;
static uint32_t h265_tone_value;
static uint32_t prores_tone_value;
static uint32_t nraw_key_value;
static uint32_t r3d_key_value;
static uint32_t stock_level_key;
static uint32_t stock_r115_calls;
static uint32_t level_get_calls;
static uint32_t level_set_calls;
static int level_get_fail;
static int level_set_fail;
static int file_type_get_fail;
static int wrong_readback_once;
static int wrong_readback_after_set;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (!value) return 0u;
    if (key == FX_Z63_NLOG_NR_LEVEL_KEY) {
        ++level_get_calls;
        if (level_get_fail) return 0u;
        if (wrong_readback_after_set) {
            wrong_readback_after_set = 0;
            *value = level_value ^ 1u;
            return 1u;
        }
        *value = level_value;
        return 1u;
    }
    if (key == FX_Z63_NLOG_NR_FILE_TYPE_KEY) {
        if (file_type_get_fail) return 0u;
        *value = file_type_value;
        return 1u;
    }
    return 0u;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    if (key != FX_Z63_NLOG_NR_LEVEL_KEY) return 0u;
    ++level_set_calls;
    if (level_set_fail) return 0u;
    level_value = value;
    if (wrong_readback_once) {
        wrong_readback_once = 0;
        wrong_readback_after_set = 1;
    }
    return 1u;
}

uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key)
{
    ++stock_r115_calls;
    if (key == FX_Z63_NLOG_NR_TONE_H265) return h265_tone_value;
    if (key == FX_Z63_NLOG_NR_TONE_PRORES) return prores_tone_value;
    if (key == UINT32_C(0x40000f4d)) return nraw_key_value;
    if (key == UINT32_C(0x40000f4c)) return r3d_key_value;
    return 0u;
}

uint32_t fx_z63_nlog_nr_stock_level(uint32_t key)
{
    stock_level_key = key;
    return level_value;
}

static void reset_state(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_NLOG_NR,
                          memory_order_release);
    level_value = FX_Z63_NLOG_NR_LOW;
    file_type_value = FX_Z63_NLOG_NR_FILE_H265;
    h265_tone_value = 2u;
    prores_tone_value = 2u;
    nraw_key_value = 2u;
    r3d_key_value = 2u;
    stock_level_key = 0u;
    stock_r115_calls = 0u;
    level_get_calls = 0u;
    level_set_calls = 0u;
    level_get_fail = 0;
    level_set_fail = 0;
    file_type_get_fail = 0;
    wrong_readback_once = 0;
    wrong_readback_after_set = 0;
}

static void prep_frame(uint8_t frame[0x600], uint8_t snap[0x80],
                       uint32_t tone)
{
    memset(frame, 0xAA, 0x600u);
    memset(snap, 0, 0x80u);
    *(uint32_t *)(void *)(snap + 0x70u) = tone;
}

static void test_menu_unlock_and_frame_slice(void)
{
    uint8_t frame[0x600];
    uint8_t snap[0x80];
    reset_state();
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_selected,
                                memory_order_acquire) == 0u);
    /* Enabling the feature unlocks reason 115 before any menu pick. */
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 0u);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_PRORES) == 0u);
    assert(stock_r115_calls == 2u);
    /* Non-N-Log tones and N-RAW/R3D keys pass the stock result through. */
    h265_tone_value = 1u;
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 1u);
    assert(fx_z63_nlog_nr_r115(UINT32_C(0x40000f4d)) == 2u);
    assert(fx_z63_nlog_nr_r115(UINT32_C(0x40000f4c)) == 2u);
    assert(fx_z63_nlog_nr_r115(UINT32_C(0x12345678)) == 0u);
    h265_tone_value = 2u;

    prep_frame(frame, snap, 2u);
    file_type_value = FX_Z63_NLOG_NR_FILE_H265;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(stock_level_key == UINT32_C(0x40000301));
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == FX_Z63_NLOG_NR_LOW);
    assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 1u);

    /* ProRes and OFF still overwrite stale frame bytes with exact values. */
    prep_frame(frame, snap, 2u);
    file_type_value = FX_Z63_NLOG_NR_FILE_PRORES;
    level_value = FX_Z63_NLOG_NR_OFF;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 0u);
    assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 0u);

    /* Fail-closed: N-RAW/R3D and unknown file types stay untouched. */
    for (uint32_t ft = 5u; ft <= 7u; ++ft) {
        prep_frame(frame, snap, 2u);
        file_type_value = ft;
        fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                               (uint64_t)(uintptr_t)snap, 0x40000100u);
        assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
        assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 0xAAu);
    }
    file_type_value = FX_Z63_NLOG_NR_FILE_H265;
    file_type_get_fail = 1;
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
    file_type_get_fail = 0;

    prep_frame(frame, snap, 0u);
    level_value = FX_Z63_NLOG_NR_HIGH;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
    prep_frame(frame, snap, 1u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
    fx_z63_nlog_nr_frame_c(0u, (uint64_t)(uintptr_t)snap, 0x40000100u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, 0u, 0x40000100u);

    /* An out-of-range native value fails closed to Off/zero. */
    prep_frame(frame, snap, 2u);
    level_value = 4u;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 0u);
    assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 0u);
}

static void test_feature_master_and_log_interlock(void)
{
    uint8_t frame[0x600];
    uint8_t snap[0x80];
    reset_state();
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);

    reset_state();
    atomic_store_explicit(&host_port.item51.allowed, 0u, memory_order_release);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);

    /* Log type interlock: S-Log3/Log3G10 keep the stock N-Log block. */
    reset_state();
    atomic_fetch_or_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                             memory_order_release);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_PRORES) == 2u);
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(level_set_calls == 0u);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_LOG3G10) == 1);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_NLOG) == 1);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 0u);
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == 0);
    assert(level_value == FX_Z63_NLOG_NR_NORMAL);
}

static void test_apply_restore_lifecycle(void)
{
    uint8_t frame[0x600];
    uint8_t snap[0x80];
    uint32_t value = 0u;
    reset_state();
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == 0);
    assert(level_value == FX_Z63_NLOG_NR_NORMAL);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 1u);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved,
                                memory_order_acquire) == FX_Z63_NLOG_NR_LOW);
    assert(fx_z63_item51_nlog_nr(&host_port, &value) == 1);
    assert(value == FX_Z63_NLOG_NR_NORMAL);

    /* A second change keeps the original pre-feature value for rollback. */
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_HIGH) == 0);
    assert(level_value == FX_Z63_NLOG_NR_HIGH);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved,
                                memory_order_acquire) == FX_Z63_NLOG_NR_LOW);
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_OFF) == 0);
    assert(level_value == FX_Z63_NLOG_NR_OFF);
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == 0u);
    assert(*(uint8_t *)(void *)(frame + 0x5bcu) == 0u);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 0u);

    assert(fx_z63_nlog_nr_restore(&host_port) == 0);
    assert(level_value == FX_Z63_NLOG_NR_LOW);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 0u);
    uint32_t sets = level_set_calls;
    assert(fx_z63_nlog_nr_restore(&host_port) == 0);
    assert(level_set_calls == sets);
    assert(fx_z63_nlog_nr_restore(0) == -1);
    assert(fx_z63_nlog_nr_apply(0, FX_Z63_NLOG_NR_NORMAL) == -1);
}

static void test_apply_and_restore_fail_closed(void)
{
    uint8_t frame[0x600];
    uint8_t snap[0x80];
    reset_state();
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_COUNT) == -1);
    assert(level_set_calls == 0u);
    fx_test_z63_movie_state = 1u;
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(level_set_calls == 0u);
    fx_test_z63_movie_state = 0u;
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ARMED,
                          memory_order_release);
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(level_set_calls == 0u);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE,
                          memory_order_release);

    level_get_fail = 1;
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(level_get_calls >= 1u);
    assert(level_set_calls == 0u);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 0u);
    level_get_fail = 0;

    reset_state();
    level_set_fail = 1;
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(level_value == FX_Z63_NLOG_NR_LOW);
    assert(level_set_calls >= 2u);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 0u);
    assert(fx_z63_item51_nlog_nr(&host_port, &(uint32_t){0u}) == 0);

    reset_state();
    wrong_readback_once = 1;
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == -1);
    assert(level_value == FX_Z63_NLOG_NR_LOW);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 0u);
    assert(fx_z63_item51_nlog_nr(&host_port, &(uint32_t){0u}) == 0);

    reset_state();
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == 0);
    level_set_fail = 1;
    assert(fx_z63_nlog_nr_restore(&host_port) == -1);
    assert(level_value == FX_Z63_NLOG_NR_NORMAL);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 1u);
    level_set_fail = 0;
    level_get_fail = 1;
    assert(fx_z63_nlog_nr_restore(&host_port) == -1);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 1u);
    level_get_fail = 0;
    wrong_readback_once = 1;
    assert(fx_z63_nlog_nr_restore(&host_port) == -1);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 1u);
    assert(fx_z63_nlog_nr_restore(&host_port) == 0);
    assert(level_value == FX_Z63_NLOG_NR_LOW);
    assert(atomic_load_explicit(&host_port.item51.nlog_nr_saved_valid,
                                memory_order_acquire) == 0u);

    /* Once restore succeeds, the hooks fall back or resume from clean state. */
    reset_state();
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    prep_frame(frame, snap, 2u);
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame,
                           (uint64_t)(uintptr_t)snap, 0x40000100u);
    assert(*(uint32_t *)(void *)(frame + 0x5c0u) == UINT32_C(0xAAAAAAAA));
}

int main(void)
{
    test_menu_unlock_and_frame_slice();
    test_feature_master_and_log_interlock();
    test_apply_restore_lifecycle();
    test_apply_and_restore_fail_closed();
    return 0;
}
