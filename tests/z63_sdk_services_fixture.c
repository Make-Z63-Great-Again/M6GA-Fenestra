#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *fx_card_boot_allocate(void *c, uint32_t b) { (void)c; return calloc(1u, b ? b : 1u); }
int fx_card_boot_wait_ms(void *unused, uint32_t ms) { (void)unused; (void)ms; return 0; }

void fx_card_boot_release(void *c, void *p) { (void)c; free(p); }

#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/item51.h"
#include "../src/platform/z63_c201/item51_runtime.h"
#include "../src/platform/z63_c201/view_assist_runtime.h"
#include "../src/platform/z63_c201/lut3d.h"
#include "../src/platform/z63_c201/sdk_services/z63_log_curve.h"
#include "../src/platform/z63_c201/sdk_services/z63_view_assist.h"
#include "../include/z63_fw_addrs.h"
#include "../include/h265_log3g10.h"

extern const uint16_t fx_z63_log3g10_curve[229];

/* z63.log_curve mock memory: slots live in a code window, both 0x800 caves
 * plus the N-Log template the cave builder clones. */
#define MOCK_TPL_BASE Z63_VA_LOG3G10_TPL_NLOG
#define MOCK_TPL_BYTES 0x200u

typedef struct {
    uint64_t va;
    uint32_t value;
} mock_word_t;

#define MOCK_SLOT_COUNT 13u
static mock_word_t mock_slots[MOCK_SLOT_COUNT];
static uint8_t mock_caves[2][Z63_LOG3G10_CAVE_SIZE];
static uint8_t mock_tpl[MOCK_TPL_BYTES];
static int mock_fail_write;

static int in_range(uint64_t addr, uint64_t base, uint32_t bytes)
{
    return addr >= base && addr - base < bytes;
}

static uint32_t mock_read32(void *ctx, uint64_t addr)
{
    (void)ctx;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        if (mock_slots[i].va == addr)
            return mock_slots[i].value;
    if (in_range(addr, Z63_VA_LOG3G10_CAVE, 2u * Z63_LOG3G10_CAVE_SIZE)) {
        uint64_t o = addr - Z63_VA_LOG3G10_CAVE;
        uint32_t slot = (uint32_t)(o / Z63_LOG3G10_CAVE_SIZE);
        uint32_t off = (uint32_t)(o % Z63_LOG3G10_CAVE_SIZE);
        return (uint32_t)mock_caves[slot][off] |
               ((uint32_t)mock_caves[slot][off + 1u] << 8) |
               ((uint32_t)mock_caves[slot][off + 2u] << 16) |
               ((uint32_t)mock_caves[slot][off + 3u] << 24);
    }
    if (in_range(addr, MOCK_TPL_BASE, MOCK_TPL_BYTES)) {
        uint64_t o = addr - MOCK_TPL_BASE;
        return (uint32_t)mock_tpl[o] | ((uint32_t)mock_tpl[o + 1u] << 8) |
               ((uint32_t)mock_tpl[o + 2u] << 16) |
               ((uint32_t)mock_tpl[o + 3u] << 24);
    }
    return 0u;
}

static void mock_write32(void *ctx, uint64_t addr, uint32_t value)
{
    (void)ctx;
    if (mock_fail_write)
        return;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        if (mock_slots[i].va != addr)
            continue;
        mock_slots[i].value = value;
        return;
    }
    if (in_range(addr, Z63_VA_LOG3G10_CAVE, 2u * Z63_LOG3G10_CAVE_SIZE)) {
        uint64_t o = addr - Z63_VA_LOG3G10_CAVE;
        uint8_t *cave = mock_caves[o / Z63_LOG3G10_CAVE_SIZE];
        uint32_t off = (uint32_t)(o % Z63_LOG3G10_CAVE_SIZE);
        cave[off + 0u] = (uint8_t)value;
        cave[off + 1u] = (uint8_t)(value >> 8);
        cave[off + 2u] = (uint8_t)(value >> 16);
        cave[off + 3u] = (uint8_t)(value >> 24);
    }
}

static int32_t mock_patch32(void *ctx, uint64_t addr, uint32_t insn)
{
    if (mock_fail_write)
        return -1;
    mock_write32(ctx, addr, insn);
    return 0;
}

static int32_t mock_patch_block(void *ctx, uint64_t addr, const void *bytes,
                                uint32_t len)
{
    (void)ctx;
    if (mock_fail_write)
        return -1;
    if (in_range(addr, Z63_VA_LOG3G10_CAVE, 2u * Z63_LOG3G10_CAVE_SIZE) &&
        addr - Z63_VA_LOG3G10_CAVE + len <= 2u * Z63_LOG3G10_CAVE_SIZE) {
        uint64_t o = addr - Z63_VA_LOG3G10_CAVE;
        memcpy(&mock_caves[o / Z63_LOG3G10_CAVE_SIZE][o % Z63_LOG3G10_CAVE_SIZE],
               bytes, len);
        return 0;
    }
    return -1;
}

static int mock_writable(void *ctx, uint64_t addr, uint32_t len)
{
    (void)ctx;
    (void)addr;
    (void)len;
    return 1;
}

static z63_mem_io_t mock_io = {
    NULL, NULL, mock_read32, mock_write32, mock_patch32, mock_patch_block,
    NULL, NULL, NULL, mock_writable,
};

static void mock_log_reset(void)
{
    /* C2.01 stock words at the thirteen Log sites (checked against the local
     * EG image by test_z63_item51's slot-preimage assertion). */
    static const uint32_t k_stock_words[MOCK_SLOT_COUNT] = {
        0x7100091Fu, 0x9A890179u, 0x12003C08u, 0x7107D41Fu, 0x540000A1u,
        0x12003C08u, 0x12003C08u, 0x941450BCu, 0x941467C3u, 0x9414573Bu,
        0xB40000E0u, 0xF81E0FFEu, 0xF2E0000Du
    };
    static const uint64_t k_slot_va[MOCK_SLOT_COUNT] = {
        Z63_VA_LOG3G10_TONE_SITE + 0u, Z63_VA_LOG3G10_TONE_SITE + 4u,
        Z63_VA_LOG3G10_MAP_ENTRY,
        Z63_VA_LOG3G10_TPL_SITE + 0u, Z63_VA_LOG3G10_TPL_SITE + 4u,
        Z63_VA_LOG3G10_E4084_ENTRY, Z63_VA_LOG3G10_E2BE8_ENTRY,
        Z63_VA_LOG3G10_RGB_COPY,
        Z63_VA_LOG3G10_NLG_A_ENTRY, Z63_VA_LOG3G10_NLG_B_ENTRY,
        Z63_VA_LOG3G10_COLR_LEN, Z63_VA_LOG3G10_COLR_PAY,
        Z63_VA_LOG3G10_GAMUT_ENTRY
    };
    memset(mock_caves, 0, sizeof(mock_caves));
    memset(mock_tpl, 0, sizeof(mock_tpl));
    mock_fail_write = 0;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        mock_slots[i].va = k_slot_va[i];
        mock_slots[i].value = k_stock_words[i];
    }
    /* Minimal N-Log template prefix the cave builder validates. */
    mock_tpl[0] = 0x01u;
    mock_tpl[1] = 0x80u;
    mock_tpl[8] = 'N';
}

/* z63.view_assist host doubles for the stock cache byte/variant registers. */
uint8_t fx_test_z63_va_index;
uint32_t fx_test_z63_va_variant;
uint8_t fx_test_z63_va_cache_byte;

static FxZ63PortState host_port;
static uint32_t settings_view_assist;

/* Host doubles for port/record/card-boot symbols pulled in transitively. */
uint32_t fx_test_z63_movie_state;
static FxZ63RecordSession host_record;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode)
{
    (void)ctx; (void)path; (void)mode;
    return -1;
}
int32_t fx_card_boot_close(void *ctx, int32_t handle)
{
    (void)ctx; (void)handle;
    return -1;
}
int32_t fx_card_boot_read_native(void *ctx, int32_t handle, uint64_t offset,
                                 void *dst, uint32_t bytes)
{
    (void)ctx; (void)handle; (void)offset; (void)dst; (void)bytes;
    return -1;
}
void fx_z63_timing_begin(void) {}
void fx_z63_timing_end(void) {}

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (key != FX_Z63_VIEW_ASSIST_KEY || !value)
        return 0u;
    *value = settings_view_assist;
    return 1u;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    if (key != FX_Z63_VIEW_ASSIST_KEY)
        return 0u;
    settings_view_assist = value;
    return 1u;
}

static void va_setup(uint32_t log_type)
{
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.view_assist_selected, 1u,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type, log_type,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type_selected, 1u,
                          memory_order_release);
    settings_view_assist = FX_Z63_VIEW_ASSIST_ON;
    fx_test_z63_va_index = 0u;
    fx_test_z63_va_variant = 0u;
    fx_test_z63_va_cache_byte = 0u;
    fx_z63_lut3d_clear();
    z63_svc_view_assist_restore();
}

static void test_log_curve_service(void)
{
    mock_log_reset();
    assert(z63_svc_log_curve_detect(&mock_io) == (int)Z63_LOG_TYPE_NLOG);

    /* apply S-Log3 through the service: cave staged, slots switched. */
    assert(z63_svc_log_curve_apply(&mock_io, Z63_LOG_TYPE_SLOG3) == 0);
    assert(z63_svc_log_curve_detect(&mock_io) == (int)Z63_LOG_TYPE_SLOG3);
    assert(mock_caves[1][0x600u] != 0u || mock_caves[1][0x602u] != 0u);

    /* custom curve on Log3G10, then restore the stock curve for that type. */
    uint16_t custom[229];
    for (uint32_t i = 0u; i < 229u; i++)
        custom[i] = (uint16_t)(0x400u + i);
    assert(z63_svc_log_curve_apply_custom(&mock_io, Z63_LOG_TYPE_LOG3G10,
                                          custom) == 0);
    assert(((uint32_t)mock_caves[0][0x600u + 2u * 7u] |
            ((uint32_t)mock_caves[0][0x600u + 2u * 7u + 1u] << 8)) ==
           (uint32_t)custom[7]);
    assert(z63_svc_log_curve_restore(&mock_io, Z63_LOG_TYPE_LOG3G10) == 0);
    assert(((uint32_t)mock_caves[0][0x600u + 2u * 7u] |
            ((uint32_t)mock_caves[0][0x600u + 2u * 7u + 1u] << 8)) ==
           (uint32_t)fx_z63_log3g10_curve[7]);

    /* back to N-Log: slots restored, both caves zeroed. */
    assert(z63_svc_log_curve_apply(&mock_io, Z63_LOG_TYPE_NLOG) == 0);
    assert(z63_svc_log_curve_detect(&mock_io) == (int)Z63_LOG_TYPE_NLOG);
    for (uint32_t c = 0u; c < 2u; c++)
        for (uint32_t i = 0u; i < Z63_LOG3G10_CAVE_SIZE; i++)
            assert(mock_caves[c][i] == 0u);

    /* write failure mid-apply rolls back to a detectable stock state. */
    mock_log_reset();
    mock_fail_write = 1;
    assert(z63_svc_log_curve_apply(&mock_io, Z63_LOG_TYPE_SLOG3) != 0);
    mock_fail_write = 0;
    assert(z63_svc_log_curve_detect(&mock_io) == (int)Z63_LOG_TYPE_NLOG);
}

static void test_view_assist_service(void)
{
    /* N-Log without a LUT never redirects the stock tables. */
    va_setup(FX_Z63_LOG_NLOG);
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_MATRIX) == 0u);
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_CURVE_A) == 0u);
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_CURVE_B) == 0u);

    /* S-Log3 selects the stock service matrix/curve-B tables; curve A only
     * exists for a custom LUT. */
    va_setup(FX_Z63_LOG_SLOG3);
    uint64_t m = z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_MATRIX);
    uint64_t b = z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_CURVE_B);
    assert(m != 0u && b != 0u);
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_CURVE_A) == 0u);

    /* invalidate forces the stock cache byte. */
    fx_test_z63_va_cache_byte = 0u;
    z63_svc_view_assist_invalidate();
    assert(fx_test_z63_va_cache_byte == 0xFFu);

    /* restore drops a published custom record back to stock. */
    z63_svc_view_assist_sync(&host_port, FX_Z63_LOG_SLOG3);
    z63_svc_view_assist_restore();
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_MATRIX) == m);

    /* inactive (View Assist off) reads stay on stock. */
    va_setup(FX_Z63_LOG_SLOG3);
    settings_view_assist = 0u;
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_MATRIX) == 0u);

    /* bad table selector / null port are rejected. */
    assert(z63_svc_view_assist_table(&host_port, Z63_SVC_VA_TABLE_COUNT) == 0u);
    assert(z63_svc_view_assist_table(NULL, Z63_SVC_VA_TABLE_MATRIX) == 0u);
}

int main(void)
{
    test_log_curve_service();
    test_view_assist_service();
    puts("z63_sdk_services_fixture: PASS");
    return 0;
}
