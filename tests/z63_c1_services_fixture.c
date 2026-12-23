#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *fx_card_boot_allocate(void *c, uint32_t b) { (void)c; return calloc(1u, b ? b : 1u); }
int fx_card_boot_wait_ms(void *unused, uint32_t ms) { (void)unused; (void)ms; return 0; }

void fx_card_boot_release(void *c, void *p) { (void)c; free(p); }

#include "../include/fenestra_z63_sdk.h"
#include "../include/fenestra_text.h"
#include "../include/h265_log3g10.h"
#include "../include/z63_a64_emit.h"
#include "../include/z63_fw_addrs.h"
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/item51.h"
#include "../src/platform/z63_c201/item51_runtime.h"
#include "../src/platform/z63_c201/lut3d.h"
#include "../src/platform/z63_c201/view_assist_runtime.h"
#include "../src/platform/z63_c201/sdk_services/z63_log_curve.h"
#include "../src/platform/z63_c201/sdk_services/z63_tone.h"
#include "../src/platform/z63_c201/sdk_services/z63_video_color.h"
#include "../src/platform/z63_c201/sdk_services/z63_card_config.h"

/* ------------------------------------------------------------------ */
/* Mock C2.01 Log slot/cave memory                                     */
/* ------------------------------------------------------------------ */

#define MOCK_TPL_BASE Z63_VA_LOG3G10_TPL_NLOG
#define MOCK_TPL_BYTES 0x200u
#define MOCK_SLOT_COUNT 13u

typedef struct { uint64_t va; uint32_t value; } mock_word_t;

static mock_word_t mock_slots[MOCK_SLOT_COUNT];
static uint8_t mock_caves[2][Z63_LOG3G10_CAVE_SIZE];
static uint8_t mock_tpl[MOCK_TPL_BYTES];
static int mock_fail_write;
static int mock_ignore_write;
static int mock_fail_mapping;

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
    if (mock_fail_write || mock_ignore_write)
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
    if (mock_ignore_write)
        return 0;
    mock_write32(ctx, addr, insn);
    return 0;
}

static int32_t mock_patch_block(void *ctx, uint64_t addr, const void *bytes,
                                uint32_t len)
{
    (void)ctx;
    if (mock_fail_write)
        return -1;
    if (mock_ignore_write)
        return 0;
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
    return mock_fail_mapping ? 0 : 1;
}

static z63_mem_io_t mock_io = {
    NULL, NULL, mock_read32, mock_write32, mock_patch32, mock_patch_block,
    NULL, NULL, NULL, mock_writable,
};

static z63_assets_backend_t mock_backend;

static void mock_log_reset(void)
{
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
    mock_tpl[0] = 0x01u;
    mock_tpl[1] = 0x80u;
    mock_tpl[8] = 'N';
    mock_fail_write = 0;
    mock_ignore_write = 0;
    mock_fail_mapping = 0;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        mock_slots[i].va = k_slot_va[i];
        mock_slots[i].value = k_stock_words[i];
    }
}

/* ------------------------------------------------------------------ */
/* Mock tone storage, Port state and View Assist host registers        */
/* ------------------------------------------------------------------ */

uint8_t fx_test_z63_va_index;
uint32_t fx_test_z63_va_variant;
uint8_t fx_test_z63_va_cache_byte;

uint32_t fx_test_z63_movie_state;
static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
static int mock_admits = 1;

static const uint32_t mock_tone_keys[] = {
    FX_Z63_TONE_KEY_FILE_TYPE,
    FX_Z63_TONE_KEY_TONE_PRORES,
    FX_Z63_TONE_KEY_TONE_H265,
    FX_Z63_TONE_KEY_VIEW_ASSIST,
    FX_Z63_TONE_KEY_MONITOR_VOLUME,
    FX_Z63_TONE_KEY_NRAW_QUALITY,
    FX_Z63_TONE_KEY_NLOG_NR_LEVEL,
    FX_Z63_TONE_KEY_PHOTO_CONTEXT,
    FX_Z63_TONE_KEY_PHOTO_TONE,
};
#define MOCK_TONE_COUNT ((uint32_t)(sizeof(mock_tone_keys) / sizeof(mock_tone_keys[0])))
static uint32_t mock_tone_values[MOCK_TONE_COUNT];
static int mock_tone_fail_get;
static int mock_tone_fail_set;
static int mock_tone_ignore_set;

static int mock_tone_index(uint32_t key)
{
    for (uint32_t i = 0u; i < MOCK_TONE_COUNT; ++i)
        if (mock_tone_keys[i] == key)
            return (int)i;
    return -1;
}

static void mock_tone_reset(void)
{
    memset(mock_tone_values, 0, sizeof(mock_tone_values));
    mock_tone_fail_get = 0;
    mock_tone_fail_set = 0;
    mock_tone_ignore_set = 0;
}

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (!value || mock_tone_fail_get)
        return 0u;
    int index = mock_tone_index(key);
    if (index < 0)
        return 0u;
    *value = mock_tone_values[index];
    return 1u;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    if (mock_tone_fail_set)
        return 0u;
    int index = mock_tone_index(key);
    if (index < 0)
        return 0u;
    if (!mock_tone_ignore_set)
        mock_tone_values[index] = value;
    return 1u;
}

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
int fx_z63_port_admits_modules(void) { return mock_admits; }
void fx_z63_timing_begin(void) {}
void fx_z63_timing_end(void) {}
z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *port)
{
    (void)port;
    return &mock_backend;
}

static FxPlatformOwner owner1, owner2;

static void owner_init(FxPlatformOwner *o, uint32_t id)
{
    memset(o, 0, sizeof(*o));
    o->owner = id;
    o->capabilities = FX_SDK_BINDING;
    atomic_store_explicit(&o->phase, FX_OWNER_RUNNING, memory_order_release);
}

static void setup_env(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE,
                          memory_order_release);
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&host_port.item51);
    mock_admits = 1;
    memset(&mock_backend, 0, sizeof(mock_backend));
    mock_backend.log = mock_io;
    mock_log_reset();
    mock_tone_reset();
    fx_test_z63_va_index = 0u;
    fx_test_z63_va_variant = 0u;
    fx_test_z63_va_cache_byte = 0u;
    fx_z63_lut3d_clear();
    z63_svc_video_color_reset();
    owner_init(&owner1, 1u);
    owner_init(&owner2, 2u);
}

static FxResult svc_call(FxResult (*handler)(uint32_t, FxPlatformOwner *,
                                             uint64_t, const FxServiceRequest *,
                                             FxServiceReply *),
                         FxPlatformOwner *owner, uint64_t token, uint32_t op,
                         const void *data, uint32_t bytes, FxServiceReply *reply)
{
    FxServiceRequest q;
    memset(&q, 0, sizeof(q));
    q.operation = FX_S_PLATFORM;
    q.arg[0] = FX_BIND_CALL;
    q.arg[2] = op;
    q.bytes = bytes;
    if (bytes && data)
        memcpy(q.data, data, bytes);
    FxServiceReply local;
    memset(&local, 0, sizeof(local));
    FxServiceReply *out = reply ? reply : &local;
    memset(out, 0, sizeof(*out));
    FxResult result = handler(FX_RESOURCE_CALL, owner, token, &q, out);
    out->result = (uint32_t)result;
    return result;
}

static uint32_t make_curve(FxZ63VideoColorCurve *curve, uint32_t type,
                           uint32_t curve_kind, uint32_t name_kind,
                           const char *name, uint16_t base, uint16_t step)
{
    memset(curve, 0, sizeof(*curve));
    curve->type = type;
    curve->curve_kind = curve_kind;
    curve->name_kind = name_kind;
    for (uint32_t i = 0u; i < FX_Z63_VIDEO_COLOR_POINTS; ++i)
        curve->curve[i] = (uint16_t)(base + i * step);
    if (name) {
        for (uint32_t i = 0u; i + 1u < FX_Z63_VIDEO_COLOR_NAME_BYTES &&
                               name[i]; ++i)
            curve->name[i] = name[i];
    }
    return (uint32_t)sizeof(*curve);
}

static uint32_t make_va(FxZ63VideoColorViewAssist *va, uint32_t log_type,
                        uint8_t marker)
{
    memset(va, 0, sizeof(*va));
    va->log_type = log_type;
    va->record[0] = 1u;
    va->record[1] = 1u;
    for (uint32_t i = 2u; i < FX_Z63_VIDEO_COLOR_VA_BYTES; ++i)
        va->record[i] = (uint8_t)(marker + i);
    return (uint32_t)sizeof(*va);
}

static uint32_t make_commit(FxZ63VideoColorCommit *commit, uint32_t file_type,
                            uint32_t log_type, uint32_t tone,
                            uint32_t expected_generation)
{
    memset(commit, 0, sizeof(*commit));
    commit->file_type = file_type;
    commit->log_type = log_type;
    commit->tone = tone;
    commit->expected_generation = expected_generation;
    return (uint32_t)sizeof(*commit);
}

static uint32_t cave_curve_at(uint32_t cave, uint32_t index)
{
    return (uint32_t)mock_caves[cave][0x600u + 2u * index] |
           ((uint32_t)mock_caves[cave][0x600u + 2u * index + 1u] << 8);
}

static uint32_t cave_word_at(uint32_t cave, uint32_t off)
{
    return (uint32_t)mock_caves[cave][off] |
           ((uint32_t)mock_caves[cave][off + 1u] << 8) |
           ((uint32_t)mock_caves[cave][off + 2u] << 16) |
           ((uint32_t)mock_caves[cave][off + 3u] << 24);
}

static void assert_stock_log(void)
{
    assert(z63_svc_log_curve_detect(&mock_io) == 0);
    for (uint32_t c = 0u; c < 2u; ++c)
        for (uint32_t i = 0u; i < Z63_LOG3G10_CAVE_SIZE; ++i)
            assert(mock_caves[c][i] == 0u);
    assert(mock_slots[12].value == 0xF2E0000Du);
}

/* ------------------------------------------------------------------ */
/* camera.video.color v2                                               */
/* ------------------------------------------------------------------ */

static void test_color_lifecycle_and_commit(void)
{
    setup_env();
    atomic_store_explicit(&host_port.app_ready, 0u, memory_order_release);
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_INTERRUPTED);
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    mock_admits = 0;
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_INTERRUPTED);
    mock_admits = 1;
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner2, 22u, 0, 0)
           == FX_BUSY);

    FxServiceReply reply;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STATUS, 0, 0u, &reply) == FX_OK);
    FxZ63VideoColorStatus status;
    assert(fx_sdk_z63_video_color_take_status(&reply, &status) == FX_OK);
    assert(status.generation == 1u &&
           (status.flags & FX_Z63_VIDEO_COLOR_STATUS_ATTACHED) &&
           !(status.flags & FX_Z63_VIDEO_COLOR_STATUS_COMMITTED));

    FxZ63VideoColorCurve curve;
    uint32_t curve_bytes = make_curve(&curve, FX_Z63_LOG_SLOG3,
                                      FX_Z63_VIDEO_COLOR_CURVE_CUSTOM,
                                      FX_Z63_VIDEO_COLOR_NAME_LUT,
                                      "C1CURVE", 0x0400u, 4u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve,
                    curve_bytes - 1u, 0) == FX_ARGUMENT);
    curve.curve_kind = 2u;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve,
                    curve_bytes, 0) == FX_ARGUMENT);
    curve.curve_kind = FX_Z63_VIDEO_COLOR_CURVE_CUSTOM;
    curve.type = FX_Z63_LOG_NLOG;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve,
                    curve_bytes, 0) == FX_ARGUMENT);
    curve.type = FX_Z63_LOG_SLOG3;
    memset(curve.name, 'A', sizeof(curve.name));
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve,
                    curve_bytes, 0) == FX_ARGUMENT);
    curve_bytes = make_curve(&curve, FX_Z63_LOG_SLOG3,
                             FX_Z63_VIDEO_COLOR_CURVE_CUSTOM,
                             FX_Z63_VIDEO_COLOR_NAME_LUT,
                             "C1CURVE", 0x0400u, 4u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve,
                    curve_bytes, 0) == FX_OK);

    FxZ63VideoColorViewAssist va;
    uint32_t va_bytes = make_va(&va, FX_Z63_LOG_SLOG3, 0x20u);
    va.record[1] = 0u;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST, &va,
                    va_bytes, 0) == FX_ARGUMENT);
    va_bytes = make_va(&va, FX_Z63_LOG_SLOG3, 0x20u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST, &va,
                    va_bytes, 0) == FX_OK);

    mock_tone_values[0] = 3u; /* movie file type */
    mock_tone_values[1] = 1u; /* ProRes old tone = HLG */
    mock_tone_values[2] = 1u; /* H.265 old tone = HLG */

    FxZ63VideoColorCommit commit;
    uint32_t commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                                        FX_Z63_LOG_SLOG3, 3u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_ARGUMENT);
    commit_bytes = make_commit(&commit, 6u, FX_Z63_LOG_SLOG3, 2u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_ARGUMENT);
    commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                               FX_Z63_LOG_SLOG3, 2u, 99u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_STALE);
    assert(mock_tone_values[2] == 1u && mock_caves[1][0x600] == 0u);

    commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                               FX_Z63_LOG_SLOG3, 2u, 1u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, &reply)
           == FX_OK);
    assert(reply.value[0] > 1u && mock_tone_values[2] == 2u);
    assert(mock_tone_values[1] == 1u);
    assert(z63_svc_log_curve_verify_slots(&mock_io, FX_Z63_LOG_SLOG3) == 0);
    for (uint32_t i = 0u; i < FX_Z63_VIDEO_COLOR_POINTS; ++i)
        assert(cave_curve_at(1u, i) == curve.curve[i]);
    {
        const uint64_t base = Z63_VA_LOG3G10_CAVE + 0x800ULL;
        assert((mock_slots[7].value >> 26) == 0x25u);
        assert((mock_slots[8].value >> 26) == 0x25u);
        assert((mock_slots[9].value >> 26) == 0x25u);
        assert(mock_slots[7].value ==
               a64_bl(Z63_VA_LOG3G10_RGB_COPY, base + 0x180ULL));
        assert(mock_slots[8].value ==
               a64_bl(Z63_VA_LOG3G10_NLG_A_ENTRY, base + 0x280ULL));
        assert(mock_slots[9].value ==
               a64_bl(Z63_VA_LOG3G10_NLG_B_ENTRY, base + 0x2C0ULL));
        assert(cave_word_at(1u, 0x1bcu) ==
               a64_b(base + 0x1bcu, Z63_VA_LOG3G10_MEMCPY));
        assert(cave_word_at(1u, 0x290u) ==
               a64_b(base + 0x290u, Z63_VA_LOG3G10_MEMCPY));
        assert(cave_word_at(1u, 0x2d0u) ==
               a64_b(base + 0x2d0u, Z63_VA_LOG3G10_MEMCPY));
        assert(mock_slots[0].value == 0x7100091Fu);
        assert(mock_slots[10].value == 0xB40000E0u);
        assert(mock_slots[11].value == 0xF81E0FFEu);
    }
    assert(mock_slots[12].value == 0xF2E0000Du);
    uint32_t va_record_bytes = 0u, va_generation = 0u;
    const uint8_t *published = z63_svc_video_color_view_assist_record(
        &va_record_bytes, &va_generation);
    assert(published && va_record_bytes == FX_Z63_VIDEO_COLOR_VA_BYTES);
    assert(memcmp(published, va.record, FX_Z63_VIDEO_COLOR_VA_BYTES) == 0);

    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STATUS, 0, 0u, &reply) == FX_OK);
    assert(fx_sdk_z63_video_color_take_status(&reply, &status) == FX_OK);
    assert((status.flags & FX_Z63_VIDEO_COLOR_STATUS_COMMITTED) != 0u);
    assert((status.flags & FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED) == 0u);
    assert((status.flags & FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED) == 0u);
    commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                               FX_Z63_LOG_SLOG3, 2u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_STATE);

    assert(svc_call(z63_svc_video_color_resource, &owner2, 22u,
                    FX_Z63_VIDEO_COLOR_RESTORE, 0, 0u, 0) == FX_BUSY);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_RESTORE, 0, 0u, &reply) == FX_OK);
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);
    published = z63_svc_video_color_view_assist_record(0, 0);
    assert(published == 0);

    /* Custom Log10 on ProRes is refused before any state is touched. */
    curve_bytes = make_curve(&curve, FX_Z63_LOG_LOG3G10,
                             FX_Z63_VIDEO_COLOR_CURVE_STOCK,
                             FX_Z63_VIDEO_COLOR_NAME_STOCK, 0, 0u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_OK);
    commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_PRORES,
                               FX_Z63_LOG_LOG3G10, 2u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, &reply)
           == FX_CAPABILITY);
    assert(z63_svc_log_curve_detect(&mock_io) == 0);
    assert(mock_tone_values[1] == 1u);
    assert(mock_tone_values[2] == 1u);
    /* The same staged curve commits on the supported H.265 carrier. */
    commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                               FX_Z63_LOG_LOG3G10, 2u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, &reply)
           == FX_OK);
    assert(z63_svc_log_curve_detect(&mock_io) == (int)FX_Z63_LOG_LOG3G10);
    assert(mock_tone_values[1] == 1u);
    assert(mock_tone_values[2] == 2u);
    assert(z63_svc_video_color_view_assist_record(0, 0) == 0);
    assert(mock_slots[12].value == 0xF2E0000Du);
    assert(z63_svc_video_color_resource(FX_RESOURCE_PANIC, &owner1, 11u, 0, 0)
           == FX_OK);
    assert_stock_log();
    assert(mock_tone_values[1] == 1u);
    assert(mock_tone_values[2] == 1u);
    assert(mock_slots[12].value == 0xF2E0000Du);

    /* A non-owner detach must not disturb the active owner or state. */
    assert(z63_svc_video_color_resource(FX_RESOURCE_DETACH, &owner2, 22u, 0, 0)
           == FX_OK);
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner2, 22u, 0, 0)
           == FX_OK);
}

static void test_color_preconditions_and_busy(void)
{
    setup_env();
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63VideoColorCurve curve;
    uint32_t curve_bytes = make_curve(&curve, FX_Z63_LOG_LOG3G10,
                                      FX_Z63_VIDEO_COLOR_CURVE_CUSTOM,
                                      FX_Z63_VIDEO_COLOR_NAME_LUT,
                                      "STEP1", 0x0400u, 2u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_OK);
    mock_tone_values[1] = 1u;
    mock_tone_values[2] = 1u;

    /* Slot preimage mismatch fails closed before tone is touched. */
    mock_slots[7].value ^= 1u;
    FxZ63VideoColorCommit commit;
    uint32_t commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                                        FX_Z63_LOG_LOG3G10, 2u, 0u);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_INTEGRITY);
    assert(mock_tone_values[2] == 1u);
    mock_slots[7].value ^= 1u;

    /* APP_READY and module admission gate every write. */
    atomic_store_explicit(&host_port.app_ready, 0u, memory_order_release);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_INTERRUPTED);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_INTERRUPTED);
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    mock_admits = 0;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_INTERRUPTED);
    mock_admits = 1;

    /* Recording busy refuses the commit and writes nothing. */
    fx_test_z63_movie_state = 1u;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_BUSY);
    assert(mock_tone_values[2] == 1u && mock_caves[0][0x600] == 0u);
    fx_test_z63_movie_state = 0u;
    atomic_store_explicit(&host_record.phase, (uint32_t)FX_Z63_RECORD_ACTIVE,
                          memory_order_release);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_BUSY);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE,
                          memory_order_release);

    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_OK);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_RESTORE, 0, 0u, 0) == FX_OK);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_OK);
    commit.expected_generation = 1u;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_STALE);
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);
}

static void test_color_failure_rollback_and_recovery(void)
{
    setup_env();
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63VideoColorCurve curve;
    uint32_t curve_bytes = make_curve(&curve, FX_Z63_LOG_LOG3G10,
                                      FX_Z63_VIDEO_COLOR_CURVE_CUSTOM,
                                      FX_Z63_VIDEO_COLOR_NAME_LUT,
                                      "RECOVER", 0x0500u, 3u);
    FxZ63VideoColorViewAssist va;
    uint32_t va_bytes = make_va(&va, FX_Z63_LOG_LOG3G10, 0x40u);
    FxZ63VideoColorCommit commit;
    uint32_t commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                                        FX_Z63_LOG_LOG3G10, 2u, 0u);
    mock_tone_values[1] = 1u;
    mock_tone_values[2] = 1u;

    /* Tone write failure rolls the applied Log curve back to stock. */
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_OK);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST, &va, va_bytes, 0)
           == FX_OK);
    mock_tone_fail_set = 1;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_IO);
    mock_tone_fail_set = 0;
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);
    assert(z63_svc_video_color_view_assist_record(0, 0) == 0);

    /* A write that reports success without moving memory is caught by the
     * slot/cave readback; unchanged memory leaves the transaction clean. */
    mock_ignore_write = 1;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_IO);
    mock_ignore_write = 0;
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);

    /* Rollback failure during panic returns FX_INTEGRITY, keeps the fault
     * latched, and a later recovery RESTORE after the writes recover wins. */
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_OK);
    assert(mock_tone_values[2] == 2u);
    assert(z63_svc_video_color_view_assist_record(0, 0) != 0);
    mock_fail_write = 1;
    assert(z63_svc_video_color_resource(FX_RESOURCE_PANIC, &owner1, 11u, 0, 0)
           == FX_INTEGRITY);
    mock_fail_write = 0;
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner2, 22u, 0, 0)
           == FX_OK);
    assert(svc_call(z63_svc_video_color_resource, &owner2, 22u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_INTEGRITY);
    assert(svc_call(z63_svc_video_color_resource, &owner2, 22u,
                    FX_Z63_VIDEO_COLOR_RESTORE, 0, 0u, 0) == FX_OK);
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);
    assert(z63_svc_video_color_view_assist_record(0, 0) == 0);

    /* Normal DETACH also restores a committed transaction. */
    assert(svc_call(z63_svc_video_color_resource, &owner2, 22u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_OK);
    assert(svc_call(z63_svc_video_color_resource, &owner2, 22u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_OK);
    assert(z63_svc_video_color_resource(FX_RESOURCE_DETACH, &owner2, 22u, 0, 0)
           == FX_OK);
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);
}

/* ------------------------------------------------------------------ */
/* camera.video.tone v1                                                */
/* ------------------------------------------------------------------ */

static void test_video_tone(void)
{
    setup_env();
    FxServiceReply reply;
    assert(z63_svc_video_tone_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63VideoToneRequest get = {FX_Z63_TONE_KEY_TONE_H265, 0u};
    FxZ63VideoToneRequest set = {FX_Z63_TONE_KEY_TONE_H265, 2u};
    FxZ63VideoToneState state;
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_GET, &get, 8u, &reply) == FX_OK);
    assert(fx_sdk_z63_video_tone_take_state(&reply, &state) == FX_OK);
    uint32_t generation0 = state.generation;
    assert(state.value == 0u && generation0 != 0u);

    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_SET, &set, 7u, 0) == FX_ARGUMENT);
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_SET, &set, 8u, &reply) == FX_OK);
    assert(fx_sdk_z63_video_tone_take_state(&reply, &state) == FX_OK);
    assert(state.value == 2u && state.generation > generation0);
    uint32_t generation1 = state.generation;

    FxZ63VideoToneCas cas = {FX_Z63_TONE_KEY_TONE_H265, 1u, generation0, 0u};
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_CAS, &cas, sizeof(cas), &reply)
           == FX_STALE);
    assert(mock_tone_values[2] == 2u);
    cas.expected_generation = generation1;
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_CAS, &cas, sizeof(cas), &reply)
           == FX_OK);
    assert(fx_sdk_z63_video_tone_take_state(&reply, &state) == FX_OK);
    assert(state.value == 1u && state.generation > generation1 &&
           mock_tone_values[2] == 1u);
    uint32_t generation2 = state.generation;
    cas.reserved = 1u;
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_CAS, &cas, sizeof(cas), 0)
           == FX_ARGUMENT);

    FxZ63VideoToneRequest bad = {0x06000502u, 1u};
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_SET, &bad, 8u, 0) == FX_CAPABILITY);
    FxZ63VideoToneRequest photo = {FX_Z63_TONE_KEY_PHOTO_CONTEXT, 0u};
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_SET, &photo, 8u, &reply) == FX_OK);
    assert(mock_tone_values[7] == 0u);
    FxZ63VideoToneRequest photo_tone = {FX_Z63_TONE_KEY_PHOTO_TONE, 0u};
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_SET, &photo_tone, 8u, &reply) == FX_OK);

    atomic_store_explicit(&host_port.app_ready, 0u, memory_order_release);
    cas.reserved = 0u;
    cas.expected_generation = generation2;
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_CAS, &cas, sizeof(cas), 0)
           == FX_CAPABILITY);
    assert(mock_tone_values[2] == 1u);
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);

    /* The legacy z63.tone alias shares the generation counter. */
    FxServiceRequest legacy;
    memset(&legacy, 0, sizeof(legacy));
    legacy.arg[2] = FX_Z63_TONE_GET;
    legacy.bytes = 8u;
    uint32_t kv[2] = {FX_Z63_TONE_KEY_TONE_H265, 0u};
    memcpy(legacy.data, kv, sizeof(kv));
    memset(&reply, 0, sizeof(reply));
    assert(z63_svc_tone_resource(&legacy, &reply) == FX_OK);
    assert(reply.bytes == 4u);
    uint32_t legacy_value = 0u;
    memcpy(&legacy_value, reply.data, 4u);
    assert(legacy_value == 1u);
    legacy.arg[2] = FX_Z63_TONE_SET;
    kv[1] = 1u;
    memcpy(legacy.data, kv, sizeof(kv));
    assert(z63_svc_tone_resource(&legacy, &reply) == FX_OK);
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_GET, &get, 8u, &reply) == FX_OK);
    assert(fx_sdk_z63_video_tone_take_state(&reply, &state) == FX_OK);
    assert(state.generation > generation2);
    uint32_t generation3 = state.generation;
    cas.expected_generation = generation2;
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_CAS, &cas, sizeof(cas), 0)
           == FX_STALE);
    cas.expected_generation = generation3;
    assert(svc_call(z63_svc_video_tone_resource, &owner1, 11u,
                    FX_Z63_VIDEO_TONE_CAS, &cas, sizeof(cas), 0) == FX_OK);
    assert(z63_svc_video_tone_resource(FX_RESOURCE_DETACH, &owner1, 11u, 0, 0)
           == FX_OK);
}

/* ------------------------------------------------------------------ */
/* camera.video.photo_log and camera.video.log_display                 */
/* ------------------------------------------------------------------ */

static void test_photo_log_and_log_display(void)
{
    setup_env();
    FxServiceReply reply;
    atomic_store_explicit(&host_port.app_ready, 0u, memory_order_release);
    assert(z63_svc_photo_log_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_INTERRUPTED);
    assert(z63_svc_log_display_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_INTERRUPTED);
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    assert(z63_svc_photo_log_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    assert(z63_svc_photo_log_resource(FX_RESOURCE_ATTACH, &owner2, 22u, 0, 0)
           == FX_BUSY);
    assert(z63_svc_log_display_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    assert(z63_svc_log_display_resource(FX_RESOURCE_ATTACH, &owner2, 22u, 0, 0)
           == FX_BUSY);

    FxZ63PhotoLogCache cache;
    memset(&cache, 0, sizeof(cache));
    cache.enable = 1u;
    for (uint32_t i = 0u; i < FX_Z63_VIDEO_PHOTO_LOG_POINTS; ++i)
        cache.curve[i] = (uint16_t)(0x1000u + i * 8u);
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, &cache,
                    (uint32_t)sizeof(cache) - 1u, 0) == FX_ARGUMENT);
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, &cache,
                    (uint32_t)sizeof(cache), &reply) == FX_OK);
    uint32_t generation1 = (uint32_t)reply.value[0];
    uint32_t read_gen = 0u;
    const FxZ63PhotoLogCache *active =
        z63_svc_video_color_photo_log_active(&read_gen);
    assert(active && read_gen == generation1 &&
           active->enable == 1u && active->generation == generation1 &&
           memcmp(active->curve, cache.curve, sizeof(cache.curve)) == 0);
    const void *slot_a = (const void *)active;

    FxZ63PhotoLogCache cache2;
    memset(&cache2, 0, sizeof(cache2));
    cache2.enable = 1u;
    for (uint32_t i = 0u; i < FX_Z63_VIDEO_PHOTO_LOG_POINTS; ++i)
        cache2.curve[i] = (uint16_t)(0x2000u + i * 4u);
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, &cache2,
                    (uint32_t)sizeof(cache2), &reply) == FX_OK);
    uint32_t generation2 = (uint32_t)reply.value[0];
    active = z63_svc_video_color_photo_log_active(&read_gen);
    assert(active && generation2 > generation1 && read_gen == generation2 &&
           (const void *)active != slot_a &&
           memcmp(active->curve, cache2.curve, sizeof(cache2.curve)) == 0);
    FxZ63PhotoLogCache invalid = cache;
    invalid.enable = 2u;
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, &invalid,
                    (uint32_t)sizeof(invalid), 0) == FX_ARGUMENT);
    active = z63_svc_video_color_photo_log_active(&read_gen);
    assert(active && read_gen == generation2);
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_CLEAR, 0, 0u, &reply) == FX_OK);
    assert((uint32_t)reply.value[0] > generation2);
    assert(z63_svc_video_color_photo_log_active(0) == 0);

    /* Log display: stage all four assets and Config, then flip once. */
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, 0, 0u, 0) == FX_STATE);
    FxZ63LogDisplayConfig config;
    memset(&config, 0, sizeof(config));
    config.fill = 0x7015u;
    config.selected = FX_Z63_LOG_SLOG3;
    memcpy(config.label[0], "S-Log3", 7u);
    memcpy(config.label[1], "Log3G10", 8u);
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &config,
                    (uint32_t)sizeof(config) - 1u, 0) == FX_ARGUMENT);
    FxZ63LogDisplayConfig bad_config = config;
    memset(bad_config.label[0], 'A', FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES);
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &bad_config,
                    (uint32_t)sizeof(bad_config), 0) == FX_ARGUMENT);
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &config,
                    (uint32_t)sizeof(config), 0) == FX_OK);
    static const uint32_t png_sizes[4] = {523u, 746u, 540u, 730u};
    FxZ63LogDisplayAsset asset;
    for (uint32_t n = 0u; n < 4u; ++n) {
        memset(&asset, 0, sizeof(asset));
        asset.index = n;
        asset.bytes = png_sizes[n];
        for (uint32_t i = 0u; i < asset.bytes; ++i)
            asset.data[i] = (uint8_t)(0x30u + n * 0x20u + i);
        if (n == 0u) {
            FxZ63LogDisplayAsset over = asset;
            over.bytes = FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES + 1u;
            assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                            FX_Z63_VIDEO_LOG_DISPLAY_ASSET, &over,
                            (uint32_t)sizeof(over), 0) == FX_ARGUMENT);
            over.index = 4u;
            over.bytes = 10u;
            assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                            FX_Z63_VIDEO_LOG_DISPLAY_ASSET, &over,
                            (uint32_t)sizeof(over), 0) == FX_ARGUMENT);
        }
        assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                        FX_Z63_VIDEO_LOG_DISPLAY_ASSET, &asset,
                        (uint32_t)sizeof(asset), 0) == FX_OK);
        if (n == 0u) {
            assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                            FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, 0, 0u, 0)
                   == FX_STATE);
            assert(z63_svc_video_color_log_display_config(0) == 0);
        }
    }
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, 0, 0u, &reply) == FX_OK);
    uint32_t display_gen1 = (uint32_t)reply.value[0];
    uint32_t display_read_gen = 0u;
    const FxZ63LogDisplayConfig *published =
        z63_svc_video_color_log_display_config(&display_read_gen);
    assert(published && display_read_gen == display_gen1 &&
           published->fill == 0x7015u && published->selected == FX_Z63_LOG_SLOG3 &&
           memcmp(published->label[0], "S-Log3", 7u) == 0 &&
           memcmp(published->label[1], "Log3G10", 8u) == 0);
    for (uint32_t n = 0u; n < 4u; ++n) {
        uint32_t bytes = 0u;
        const uint8_t *data = z63_svc_video_color_log_display_asset(
            n, &bytes, &display_read_gen);
        assert(data && bytes == png_sizes[n] && display_read_gen == display_gen1);
        for (uint32_t i = 0u; i < bytes; ++i)
            assert(data[i] == (uint8_t)(0x30u + n * 0x20u + i));
    }
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_STATUS, 0, 0u, &reply) == FX_OK);
    FxZ63LogDisplayStatus display_status;
    assert(fx_sdk_z63_video_log_display_take_status(&reply, &display_status) == FX_OK);
    assert(display_status.generation == display_gen1 &&
           (display_status.flags & 1u) != 0u &&
           ((display_status.flags >> 2) & 0xfu) == 0u);

    /* Re-stage without disturbing the published generation. */
    config.fill = 0x7017u;
    config.selected = FX_Z63_LOG_LOG3G10;
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &config,
                    (uint32_t)sizeof(config), 0) == FX_OK);
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_STATUS, 0, 0u, &reply) == FX_OK);
    assert(fx_sdk_z63_video_log_display_take_status(&reply, &display_status) == FX_OK);
    assert(display_status.generation == display_gen1 &&
           (display_status.flags & 1u) != 0u &&
           (display_status.flags & 2u) != 0u);
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_CLEAR, 0, 0u, &reply) == FX_OK);
    assert(z63_svc_video_color_log_display_config(0) == 0);
    assert(z63_svc_video_color_log_display_asset(0, 0, 0) == 0);

    /* Re-publish both caches, then DETACH clears them. */
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, &cache,
                    (uint32_t)sizeof(cache), &reply) == FX_OK);
    assert(z63_svc_video_color_photo_log_active(0) != 0);
    assert(z63_svc_photo_log_resource(FX_RESOURCE_DETACH, &owner1, 11u, 0, 0)
           == FX_OK);
    assert(z63_svc_video_color_photo_log_active(0) == 0);
    assert(z63_svc_log_display_resource(FX_RESOURCE_DETACH, &owner1, 11u, 0, 0)
           == FX_OK);
    assert(z63_svc_video_color_log_display_config(0) == 0);
}

/* ------------------------------------------------------------------ */
/* camera.card.config v1                                               */
/* ------------------------------------------------------------------ */

static uint8_t card_cfg[320];
static uint32_t card_cfg_len, card_cfg_present;
static uint32_t card_cfg_pos_read;
static int card_mounted = 1;
static int journal_fail_write;
static int journal_short_write;
static int corrupt_readback;

int fx_card_port_card_mounted(void) { return card_mounted; }
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return 0u; }

static const char *card_path = FX_Z63_LUT3D_CFG_PATH, *owner_id;
const char *fx_z63_worker_owner_id(const FxPlatformOwner *owner)
{
    return owner == &owner1 ? owner_id : 0;
}
int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode)
{
    (void)ctx;
    if (mode != FX_TEXT_READ || !path ||
        strcmp(path, card_path) != 0 || !card_cfg_present)
        return -1;
    card_cfg_pos_read = 0u;
    return 9;
}

uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buf,
                                  uint32_t len, uint32_t *actual)
{
    (void)ctx;
    if (fd != 9 || !buf || !actual)
        return 1u;
    uint32_t avail = card_cfg_pos_read < card_cfg_len
        ? card_cfg_len - card_cfg_pos_read : 0u;
    uint32_t take = len < avail ? len : avail;
    if (take)
        memcpy(buf, card_cfg + card_cfg_pos_read, take);
    card_cfg_pos_read += take;
    *actual = take;
    return 0u;
}

uint32_t fx_card_boot_close(void *ctx, int32_t fd)
{
    (void)ctx;
    return fd == 9 ? 0u : 1u;
}

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags,
                                   uint32_t attributes)
{
    (void)attributes;
    if (!path || strcmp(path, card_path) != 0 ||
        flags != 0x301u)
        return -1;
    return 9;
}

uint32_t fx_z63_journal_native_write(int32_t fd, const void *data,
                                     uint32_t bytes, uint32_t *done, void *arg)
{
    (void)arg;
    if (fd != 9 || !data || bytes > sizeof(card_cfg))
        return 1u;
    if (journal_fail_write)
        return UINT32_C(0x80000001);
    memcpy(card_cfg, data, bytes);
    card_cfg_len = bytes;
    card_cfg_present = 1u;
    card_cfg_pos_read = 0u;
    if (done)
        *done = journal_short_write && bytes ? bytes - 1u : bytes;
    if (corrupt_readback && bytes)
        card_cfg[bytes - 1u] ^= 0x5au;
    return 0u;
}

static void card_mock_reset(void)
{
    memset(card_cfg, 0, sizeof(card_cfg));
    card_cfg_len = 0u;
    card_cfg_pos_read = 0u;
    card_cfg_present = 0u;
    card_mounted = 1;
    journal_fail_write = 0;
    journal_short_write = 0;
    corrupt_readback = 0;
}

static uint32_t make_card_request(FxZ63CardConfigRecord *record,
                                  uint8_t fill)
{
    memset(record, 0, sizeof(*record));
    record->path = FX_Z63_CARD_CONFIG_PATH_LUT_CFG;
    record->bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES;
    for (uint32_t i = 0u; i < FX_Z63_CARD_CONFIG_RECORD_BYTES; ++i)
        record->record[i] = (uint8_t)(fill + i);
    return (uint32_t)sizeof(*record);
}

static void test_card_config(void)
{
    setup_env();
    card_mock_reset();
    FxServiceReply reply;
    assert(z63_svc_card_config_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63CardConfigRecord record, read_request, read_reply;
    uint32_t bytes = make_card_request(&record, 0x11u);
    atomic_store_explicit(&host_port.app_ready, 0u, memory_order_release);
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, 0)
           == FX_INTERRUPTED);
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    card_mounted = 0;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, 0) == FX_TIMEOUT);
    card_mounted = 1;
    fx_test_z63_movie_state = 1u;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, 0) == FX_BUSY);
    fx_test_z63_movie_state = 0u;

    FxZ63CardConfigRecord bad = record;
    bad.path = 3u;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, 0) == FX_ARGUMENT);
    /* The module's own file: named by the Port, never by the caller. */
    bad.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, 0) == FX_CAPABILITY);
    owner_id = "..\\gate";
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, 0) == FX_CAPABILITY);
    owner_id = "theme";
    card_path = "A:\\FENESTRA\\P_THEME.CFG";
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, &reply) == FX_OK);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN && !read_reply.rc);
    assert(svc_call(z63_svc_card_config_resource, &owner2, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, 0) == FX_CAPABILITY);
    card_path = FX_Z63_LUT3D_CFG_PATH;
    owner_id = 0;
    card_mock_reset();
    bad = record;
    bad.bytes--;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, 0) == FX_ARGUMENT);
    bad = record;
    bad.step = 1u;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &bad, bytes, 0) == FX_ARGUMENT);
    make_card_request(&read_request, 0u);
    read_request.bytes = 0u;
    memset(&read_reply, 0, sizeof(read_reply));

    /* Absent LUT.CFG is reported empty, not fabricated. */
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_READ, &read_request, bytes, &reply)
           == FX_EMPTY);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.bytes == 0u && read_reply.step == 1u);

    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, &reply) == FX_OK);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.path == FX_Z63_CARD_CONFIG_PATH_LUT_CFG &&
           read_reply.bytes == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
           read_reply.step == 0u && read_reply.rc == 0u);
    assert(card_cfg_len == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
           memcmp(card_cfg, record.record,
                  FX_Z63_CARD_CONFIG_RECORD_BYTES) == 0);
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_READ, &read_request, bytes, &reply)
           == FX_OK);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.bytes == FX_Z63_CARD_CONFIG_RECORD_BYTES &&
           memcmp(read_reply.record, record.record,
                  FX_Z63_CARD_CONFIG_RECORD_BYTES) == 0);

    journal_fail_write = 1;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, &reply) == FX_IO);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.step == 3u);
    journal_fail_write = 0;
    journal_short_write = 1;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, &reply) == FX_IO);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.step == 3u);
    journal_short_write = 0;
    corrupt_readback = 1;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_WRITE, &record, bytes, &reply)
           == FX_INTEGRITY);
    memcpy(&read_reply, reply.data, sizeof(read_reply));
    assert(read_reply.step == 6u);
    corrupt_readback = 0;

    card_cfg_len = FX_Z63_CARD_CONFIG_RECORD_BYTES - 1u;
    card_cfg_present = 1u;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_READ, &read_request, bytes, 0)
           == FX_INTEGRITY);
    card_cfg_len = FX_Z63_CARD_CONFIG_RECORD_BYTES + 1u;
    assert(svc_call(z63_svc_card_config_resource, &owner1, 11u,
                    FX_Z63_CARD_CONFIG_READ, &read_request, bytes, 0)
           == FX_INTEGRITY);
    card_cfg_len = FX_Z63_CARD_CONFIG_RECORD_BYTES;
    assert(z63_svc_card_config_resource(FX_RESOURCE_ATTACH, &owner2, 22u, 0, 0)
           == FX_OK);
    assert(z63_svc_card_config_resource(FX_RESOURCE_DETACH, &owner1, 11u, 0, 0)
           == FX_OK);
}

static void test_disable_clears_published_state(void)
{
    setup_env();
    assert(z63_svc_video_color_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63VideoColorCurve curve;
    uint32_t curve_bytes = make_curve(&curve, FX_Z63_LOG_SLOG3,
                                      FX_Z63_VIDEO_COLOR_CURVE_CUSTOM,
                                      FX_Z63_VIDEO_COLOR_NAME_LUT,
                                      "DISABLE", 0x0400u, 4u);
    FxZ63VideoColorCommit commit;
    uint32_t commit_bytes = make_commit(&commit, FX_Z63_VIDEO_COLOR_FILE_H265_10,
                                        FX_Z63_LOG_SLOG3, 2u, 0u);
    mock_tone_values[2] = 1u;
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_STAGE_CURVE, &curve, curve_bytes, 0)
           == FX_OK);
    assert(svc_call(z63_svc_video_color_resource, &owner1, 11u,
                    FX_Z63_VIDEO_COLOR_COMMIT, &commit, commit_bytes, 0)
           == FX_OK);
    assert(mock_tone_values[2] == 2u);
    assert(z63_svc_photo_log_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63PhotoLogCache cache;
    memset(&cache, 0, sizeof(cache));
    cache.enable = 1u;
    cache.curve[0] = 0x1000u;
    assert(svc_call(z63_svc_photo_log_resource, &owner1, 11u,
                    FX_Z63_VIDEO_PHOTO_LOG_PUBLISH, &cache,
                    (uint32_t)sizeof(cache), 0) == FX_OK);
    assert(z63_svc_log_display_resource(FX_RESOURCE_ATTACH, &owner1, 11u, 0, 0)
           == FX_OK);
    FxZ63LogDisplayConfig config;
    memset(&config, 0, sizeof(config));
    config.fill = 0x7015u;
    config.selected = 1u;
    memcpy(config.label[0], "S-Log3", 7u);
    memcpy(config.label[1], "Log3G10", 8u);
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &config,
                    (uint32_t)sizeof(config), 0) == FX_OK);
    FxZ63LogDisplayAsset asset;
    for (uint32_t n = 0u; n < 4u; ++n) {
        memset(&asset, 0, sizeof(asset));
        asset.index = n;
        asset.bytes = 64u;
        memset(asset.data, (int)(0x40u + n), asset.bytes);
        assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                        FX_Z63_VIDEO_LOG_DISPLAY_ASSET, &asset,
                        (uint32_t)sizeof(asset), 0) == FX_OK);
    }
    assert(svc_call(z63_svc_log_display_resource, &owner1, 11u,
                    FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, 0, 0u, 0) == FX_OK);
    assert(z63_svc_video_color_photo_log_active(0) != 0);
    assert(z63_svc_video_color_log_display_config(0) != 0);
    z63_svc_video_color_disable();
    assert_stock_log();
    assert(mock_tone_values[2] == 1u);
    assert(z63_svc_video_color_view_assist_record(0, 0) == 0);
    assert(z63_svc_video_color_photo_log_active(0) == 0);
    assert(z63_svc_video_color_log_display_config(0) == 0);
}

int main(void)
{
    test_color_lifecycle_and_commit();
    test_color_preconditions_and_busy();
    test_color_failure_rollback_and_recovery();
    test_video_tone();
    test_photo_log_and_log_display();
    test_card_config();
    test_disable_clears_published_state();
    puts("z63_c1_services_fixture: PASS");
    return 0;
}
