#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/item51_runtime.h"
#include "../src/platform/z63_c201/nlog_nr_runtime.h"
#include "../src/platform/z63_c201/view_assist_runtime.h"
#include "h265_log3g10.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
uint8_t fx_test_z63_va_index;
uint32_t fx_test_z63_va_variant;
uint8_t fx_test_z63_va_cache_byte;
static uint32_t settings[2];

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (!value) return 0u;
    if (key == FX_Z63_NLOG_NR_LEVEL_KEY) { *value = settings[0]; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { *value = settings[1]; return 1u; }
    return 0u;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    if (key == FX_Z63_NLOG_NR_LEVEL_KEY) { settings[0] = value; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { settings[1] = value; return 1u; }
    return 0u;
}

uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key)
{
    return (key == FX_Z63_NLOG_NR_TONE_H265 ||
            key == FX_Z63_NLOG_NR_TONE_PRORES) ? 2u : 1u;
}

uint32_t fx_z63_nlog_nr_stock_level(uint32_t key)
{
    (void)key;
    return settings[0];
}

/* Minimal C2.01 H.265 Log3G10/S-Log3 slot + cave model for runtime apply. */
#define MOCK_CAVE_0 UINT64_C(0x416F1000)
#define MOCK_CAVE_1 UINT64_C(0x416F1800)
#define MOCK_CAVE_SIZE 0x800u
#define MOCK_TPL UINT64_C(0x441D4464)
#define MOCK_TPL_SIZE 0x110u
#define MOCK_SLOT_COUNT 10u

static const uint64_t mock_slot_va[MOCK_SLOT_COUNT] = {
    0x410A248CULL, 0x410A2490ULL, 0x410A47A0ULL, 0x410A1BE4ULL, 0x410A1BE8ULL,
    0x410A4084ULL, 0x410A2BE8ULL, 0x41127250ULL, 0x40CE95BCULL, 0x40CE9238ULL,
};
static const uint32_t mock_slot_stock[MOCK_SLOT_COUNT] = {
    0x7100091FU, 0x9A890179U, 0x12003C08U, 0x7107D41FU, 0x540000A1U,
    0x12003C08U, 0x12003C08U, 0xA9BD5FFEU, 0xB40000E0U, 0xF81E0FFEU,
};
static uint32_t mock_slots[MOCK_SLOT_COUNT];
static uint8_t mock_cave[2][MOCK_CAVE_SIZE];
static uint8_t mock_tpl[MOCK_TPL_SIZE];
static z63_assets_backend_t mock_backend;

static uint32_t load_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void store_le32(uint8_t *p, uint32_t w)
{
    p[0] = (uint8_t)w;
    p[1] = (uint8_t)(w >> 8);
    p[2] = (uint8_t)(w >> 16);
    p[3] = (uint8_t)(w >> 24);
}

static uint8_t *mock_range(uint64_t va, uint32_t len)
{
    if (va >= MOCK_CAVE_0 && va + len <= MOCK_CAVE_0 + MOCK_CAVE_SIZE)
        return mock_cave[0] + (va - MOCK_CAVE_0);
    if (va >= MOCK_CAVE_1 && va + len <= MOCK_CAVE_1 + MOCK_CAVE_SIZE)
        return mock_cave[1] + (va - MOCK_CAVE_1);
    if (va >= MOCK_TPL && va + len <= MOCK_TPL + MOCK_TPL_SIZE)
        return mock_tpl + (va - MOCK_TPL);
    return NULL;
}

static uint32_t mock_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    uint8_t *p = mock_range(va, 4u);
    if (p) return load_le32(p);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        if (va == mock_slot_va[i]) return mock_slots[i];
    assert(0);
    return 0u;
}

static int32_t mock_patch32(void *ctx, uint64_t va, uint32_t word)
{
    (void)ctx;
    uint8_t *p = mock_range(va, 4u);
    if (p) { store_le32(p, word); return 0; }
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        if (va == mock_slot_va[i]) { mock_slots[i] = word; return 0; }
    }
    return -1;
}

static int32_t mock_patch_block(void *ctx, uint64_t va, const void *src, uint32_t len)
{
    (void)ctx;
    uint8_t *p = mock_range(va, len);
    if (!p) return -1;
    memcpy(p, src, len);
    return 0;
}

static int mock_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    if (mock_range(va, len)) return 1;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        if (va == mock_slot_va[i] && len == 4u) return 1;
    return 0;
}

z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *port)
{
    return port ? &mock_backend : NULL;
}

static void reset_mock_log(void)
{
    memset(mock_cave, 0, sizeof(mock_cave));
    memset(mock_tpl, 0, sizeof(mock_tpl));
    memcpy(mock_slots, mock_slot_stock, sizeof(mock_slots));
    mock_tpl[0] = 0x01u;
    mock_tpl[1] = 0x80u;
    mock_tpl[8] = 'N';
    memset(&mock_backend, 0, sizeof(mock_backend));
    mock_backend.log.ctx = &mock_backend;
    mock_backend.log.read32 = mock_read32;
    mock_backend.log.patch32 = mock_patch32;
    mock_backend.log.patch_block = mock_patch_block;
    mock_backend.log.writable = mock_writable;
}

static void reset_va_cache(void)
{
    fx_test_z63_va_index = 0u;
    fx_test_z63_va_variant = 0u;
    fx_test_z63_va_cache_byte = 0u;
}

int main(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    settings[0] = FX_Z63_NLOG_NR_LOW;
    settings[1] = FX_Z63_VIEW_ASSIST_ON;

    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_NORMAL) == 0);
    uint32_t value = 0u;
    assert(settings[0] == FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_item51_nlog_nr(&host_port, &value) == 1 &&
           value == FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 0u);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_PRORES) == 0u);
    assert(fx_z63_nlog_nr_r115(0x06000f3cu) == 1u);

    uint8_t frame[0x600];
    uint8_t snap[0x80];
    memset(frame, 0, sizeof(frame));
    memset(snap, 0, sizeof(snap));
    *(uint32_t *)(snap + 0x70u) = 2u;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)snap,
                           0x40000100u);
    assert(*(uint32_t *)(frame + 0x5c0u) == FX_Z63_NLOG_NR_NORMAL);
    assert(*(uint8_t *)(frame + 0x5bcu) == 1u);
    assert(fx_z63_nlog_nr_restore(&host_port) == 0);
    assert(settings[0] == FX_Z63_NLOG_NR_LOW);

    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_OFF) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_OFF);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    reset_va_cache();
    assert(fx_z63_view_assist_restore(&host_port) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    uint64_t slo3_m = fx_z63_view_assist_matrix_table();
    uint64_t slo3_c = fx_z63_view_assist_curve_table();
    assert(slo3_m != 0u);
    assert(slo3_c != 0u);
    assert(fx_z63_view_assist_matrix_table() == slo3_m);
    assert(fx_z63_view_assist_curve_table() == slo3_c);
    fx_test_z63_va_index = 2u;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    fx_test_z63_va_index = 0u;
    fx_test_z63_va_variant = 2u;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    reset_va_cache();
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_LOG3G10) == 1);
    uint64_t lg10_m = fx_z63_view_assist_matrix_table();
    uint64_t lg10_c = fx_z63_view_assist_curve_table();
    assert(lg10_m == slo3_m + 0x20u);
    assert(lg10_c == slo3_c + 0x20u);
    assert(fx_z63_view_assist_matrix_table() == lg10_m);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_NLOG) == 1);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);

    /* Runtime Log type apply/restore over the mocked C2.01 slots. */
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == 0);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_SLOG3);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_SLOG3);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_view_assist_matrix_table() == slo3_m);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_LOG3G10) == 0);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_LOG3G10);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    uint32_t saved_slots[MOCK_SLOT_COUNT];
    memcpy(saved_slots, mock_slots, sizeof(saved_slots));
    mock_slots[3] ^= 0xFFFFFFFFu;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_LOG3G10);
    memcpy(mock_slots, saved_slots, sizeof(saved_slots));
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_NLOG) == 0);
    assert(z63_log_type_detect_io(&mock_backend.log) == 0);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_NLOG);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* Master OFF: every runtime hook must fall back to the stock path at
     * once, even if selection/allowed bits are still set. */
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_HIGH) == 0);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(fx_z63_view_assist_matrix_table() != 0u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    memset(frame, 0, sizeof(frame));
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)snap,
                           0x40000100u);
    assert(*(uint32_t *)(frame + 0x5c0u) == 0u);
    assert(*(uint8_t *)(frame + 0x5bcu) == 0u);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    assert(fx_z63_nlog_nr_apply(&host_port, FX_Z63_NLOG_NR_LOW) == -1);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_OFF) == -1);
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_LOG3G10) == -1);
    assert(fx_z63_item51_log_restore(&host_port) == 0);
    assert(fx_z63_nlog_nr_restore(&host_port) == 0);
    assert(fx_z63_view_assist_restore(&host_port) == 0);
    assert(settings[0] == FX_Z63_NLOG_NR_LOW);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);

    /* Feature gate OFF with master ON also keeps the stock consumer. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, 0u, memory_order_release);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_OFF) == -1);
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);

    /* Uninitialised menu state still follows the native View Assist key. */
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    atomic_store_explicit(&host_port.item51.view_assist_selected, 0u,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    assert(fx_z63_view_assist_matrix_table() != 0u);
    settings[1] = FX_Z63_VIEW_ASSIST_OFF;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    return 0;
}
