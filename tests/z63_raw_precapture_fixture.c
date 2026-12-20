#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/raw_precapture.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define META_BYTES UINT32_C(0x10000)
#define PAYLOAD_BYTES UINT32_C(0x8e1000)
#define R_OFF UINT32_C(0x0000)
#define M_OFF UINT32_C(0x2000)
#define E_OFF UINT32_C(0x6000)
#define Y_OFF UINT32_C(0x7000)
#define ENTRY_OFF UINT32_C(0x8000)
#define JPG0_OFF UINT32_C(0x9000)
#define JPG1_OFF UINT32_C(0xa000)
#define JPG2_OFF UINT32_C(0xb000)

static _Alignas(512) uint8_t meta[META_BYTES];
static _Alignas(512) uint8_t payload[PAYLOAD_BYTES];
static FxZ63PortState host_port;
static int host_master, host_gate;
static uint32_t key_hdr, key_release, key_raw, key_quality, key_compression, key_tier;
/* Stock UI readers: 0x2403 always yields the HSFC-polluted JPEG Fine enum (5). */
static int32_t stock_setting_value = 5, stock_batch_value = 5, stock_batch_result;
static uint64_t g_r, g_m, g_e, g_y, g_entry;
static uint32_t stock_mark_calls, stock_free_calls, stock_now_calls, stock_fill_calls;
static uint32_t stock_mark_seen_mode;

static uint64_t addr(uint32_t offset) {
    return (uint64_t)(uintptr_t)(meta + offset);
}

static uint64_t payload_addr(void) {
    return (uint64_t)(uintptr_t)payload;
}

static int in_region(uint64_t address, uint64_t bytes, const void *base, uint64_t size) {
    uint64_t start = (uint64_t)(uintptr_t)base;
    return address >= start && address <= start + size && bytes <= start + size - address;
}

int fx_test_z63_pc_window(uint64_t address, uint64_t bytes, uint32_t mode) {
    if (!bytes || in_region(address, bytes, meta, sizeof(meta)))
        return bytes != 0u;
    if (mode == 1u || mode == 2u)
        return in_region(address, bytes, payload, sizeof(payload));
    return 0;
}

static inline void w32(uint64_t where, uint32_t value) {
    *(volatile uint32_t *)(uintptr_t)where = value;
}

static inline void w64(uint64_t where, uint64_t value) {
    *(volatile uint64_t *)(uintptr_t)where = value;
}

static inline uint32_t r32(uint64_t where) {
    return *(const volatile uint32_t *)(uintptr_t)where;
}

static inline uint64_t r64(uint64_t where) {
    return *(const volatile uint64_t *)(uintptr_t)where;
}

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }

int fx_z63_item51_master(const FxZ63Item51 *state) {
    return host_master && state &&
        atomic_load_explicit(&state->master, memory_order_acquire) == FX_Z63_MASTER_ON;
}

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port;
    return host_gate && id &&
        strcmp(id, FX_Z63_RAW_PRECAPTURE_FEATURE_ID) == 0;
}

uint32_t fx_z63_raw_setting_get(uint32_t key) {
    switch (key) {
    case 0x2100u: return key_hdr;
    case FX_Z63_PC_KEY_RELEASE: return key_release;
    case 0x208cu: return key_raw;
    case FX_Z63_PC_KEY_QUALITY: return key_quality;
    case FX_Z63_PC_KEY_COMPRESSION: return key_compression;
    case FX_Z63_PC_KEY_JPEG_TIER: return key_tier;
    default: return 0xffffffffu;
    }
}

uint32_t fx_z63_pc_stock_setting_get(uint32_t key) {
    return key == 0x2403u ? (uint32_t)stock_setting_value : 0x77u;
}

int32_t fx_z63_pc_stock_batch_get(const uint32_t *keys, int32_t *values, uint32_t count) {
    for (uint32_t i = 0u; i < count; ++i)
        values[i] = keys[i] == 0x2403u ? stock_batch_value : 0x11;
    return stock_batch_result;
}

static void set_ids(uint32_t count, uint32_t first, uint32_t second) {
    w32(g_r + 0x14u, 1u);
    w32(g_r + 0x18u, count);
    w32(g_r + 0x1cu, first);
    w32(g_r + 0x20u, second);
}

uint64_t fx_z63_pc_stock_mark(uint64_t a0, uint64_t a1, uint64_t a2,
                              uint64_t a3, uint64_t a4, uint64_t a5,
                              uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_mark_calls;
    stock_mark_seen_mode = r32(g_m + 0x294u);
    if (stock_mark_seen_mode == 0u)
        set_ids(2u, 0x1000u, 0x1002u);
    else if (stock_mark_seen_mode == 1u)
        set_ids(1u, 0x1002u, 0u);
    return 0x2222u;
}

uint64_t fx_z63_pc_stock_free(uint64_t a0, uint64_t a1, uint64_t a2,
                              uint64_t a3, uint64_t a4, uint64_t a5,
                              uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_free_calls;
    return 0x3333u;
}

uint64_t fx_z63_pc_stock_now(uint64_t out, uint64_t a1, uint64_t a2,
                             uint64_t a3, uint64_t a4, uint64_t a5,
                             uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_now_calls;
    if (out)
        w64(out, UINT64_C(0x12345678));
    return 0x4444u;
}

uint64_t fx_z63_pc_stock_fill(uint64_t a0, uint64_t a1, uint64_t a2,
                              uint64_t a3, uint64_t a4, uint64_t a5,
                              uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_fill_calls;
    return 0x5555u;
}

static void setup_jpeg(uint32_t source, uint32_t destination,
                       uint32_t width, uint32_t height, uint32_t buffer_offset,
                       uint32_t length, uint32_t capacity) {
    uint64_t source_ptr = g_y + source;
    (void)destination;
    w32(source_ptr - 8u, capacity);
    w32(source_ptr, 1u);
    w32(source_ptr + 4u, (height << 16) | width);
    w64(source_ptr + 8u, addr(buffer_offset));
    w32(source_ptr + 0x10u, length);
}

static void reset_frame(uint32_t sequence) {
    memset(meta, 0, sizeof(meta));
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    host_master = 1;
    host_gate = 1;
    key_hdr = 1u;
    key_release = 6u;
    key_raw = 0u;
    key_quality = 0u;
    key_compression = 4u;
    stock_mark_calls = stock_free_calls = stock_now_calls = stock_fill_calls = 0u;
    stock_mark_seen_mode = 99u;

    g_r = addr(R_OFF);
    g_m = addr(M_OFF);
    g_e = addr(E_OFF);
    g_y = addr(Y_OFF);
    g_entry = addr(ENTRY_OFF);
    set_ids(1u, 0x1000u, 0u);
    w64(g_r + 0x620u, g_y);
    w64(g_r + 0x6c0u, g_e);
    w64(g_r + 0x710u, g_m);
    w32(g_m, 3u);
    w32(g_m + 0x120u, sequence);
    w32(g_m + 0x294u, 3u);
    w32(g_m + 0x2498u, 0u);
    w32(g_e + 0x30u, 3u);
    w32(g_e + 0x34u, 5u);
    w32(g_e + 0x38u, (UINT32_C(4040) << 16) | UINT32_C(6064));
    w64(g_e + 0x40u, payload_addr());
    /* Stock writes the request length at E+0x48 (0x40E5D998) and submits it
     * with the strip (TDEC 0x40E89784 reads E+0x48 into sp+72). */
    w32(g_e + 0x48u, 9186816u);

    setup_jpeg(0x38u, 0x100u, 6064u, 4040u, JPG0_OFF, 0x120u, 0x400u);
    setup_jpeg(0xa0u, 0x120u, 1620u, 1080u, JPG1_OFF, 0x220u, 0x400u);
    setup_jpeg(0xc0u, 0x140u, 640u, 424u, JPG2_OFF, 0x320u, 0x400u);

    w64(g_entry, g_y + 0x58u);
    w64(g_entry + 8u, g_y + 0x120u);
    w64(g_entry + 0x10u, g_y + 0x140u);
    w64(g_entry + 0x20u, g_y + 0x100u);
    w32(g_entry + 0x2b8u, 1u);
}

typedef struct {
    uint64_t pad0[3];
    uint64_t metadata;
    uint64_t q;
    uint64_t pad1;
    uint32_t sequence;
    uint32_t pad;
} FakeRequest;
_Static_assert(offsetof(FakeRequest, metadata) == 0x18u, "request metadata offset");
_Static_assert(offsetof(FakeRequest, q) == 0x20u, "request Q offset");
_Static_assert(offsetof(FakeRequest, sequence) == 0x30u, "request sequence offset");

static FakeRequest make_request(uint32_t sequence) {
    FakeRequest request;
    memset(&request, 0, sizeof(request));
    /* Request offsets used by the stock member-table call. */
    request.metadata = g_m;
    request.q = g_m + 0x26cu;
    request.sequence = sequence;
    return request;
}

static uint64_t call_mark(void) {
    FakeRequest request = make_request(1u);
    uint64_t req = (uint64_t)(uintptr_t)&request;
    return fx_z63_pc_mark(req, g_r + 0x14u, g_r + 0x38u,
                          0x11u, 0x22u, 0x33u, 0x44u, 0x55u);
}

static int has_raw_id(void) {
    return (r32(g_r + 0x1cu) & 0x0fu) == 2u ||
        (r32(g_r + 0x20u) & 0x0fu) == 2u;
}

static void test_selection(void) {
    uint32_t mode = 99u;
    assert(fx_z63_pc_selection(6u, 0u, 4u, &mode) == 1 && mode == 0u);
    assert(fx_z63_pc_selection(3u, 1u, 3u, &mode) == 1 && mode == 1u);
    assert(fx_z63_pc_selection(5u, 0u, 4u, &mode) == 1 && mode == 0u);
    assert(fx_z63_pc_selection(4u, 0u, 4u, &mode) == 1 && mode == 0u);
    assert(fx_z63_pc_selection(6u, 3u, 4u, &mode) == 0);
    assert(fx_z63_pc_selection(6u, 0u, 0u, &mode) == 0);
    assert(fx_z63_pc_selection(6u, 0u, 2u, &mode) == 0);
    assert(fx_z63_pc_selection(6u, 0u, 4u, NULL) == 0);
}

static void test_quality_matrix(void) {
    static const uint32_t compressions[] = {0u, 2u, 3u, 4u};
    uint32_t shadow[0x3acu / 4u] = {0};
    reset_frame(1u);
    for (uint32_t index = 0u; index <= 12u; ++index) {
        uint32_t type = index < 6u ? 0u : index == 6u ? 1u : 3u;
        uint32_t tier = index < 6u ? index / 2u : index == 6u ? 2u : 0u;
        uint32_t star = index < 6u ? 1u - index % 2u : 0u;
        shadow[0x0cu / 4u] = type;
        shadow[0x37cu / 4u] = tier;
        shadow[0x3a8u / 4u] = star;
        for (uint32_t release = 0u; release <= 7u; ++release) {
            key_release = release;
            key_quality = type;
            for (uint32_t c = 0u; c < sizeof(compressions) / sizeof(compressions[0]); ++c) {
                uint32_t compression = compressions[c];
                shadow[0xdcu / 4u] = compression;
                key_compression = compression;
                uint32_t mode = 99u;
                int he_release = (release == 3u || release == 4u ||
                                  release == 5u || release == 6u) &&
                    (compression == 3u || compression == 4u);
                int selected = he_release && (type == 0u || type == 1u);
                assert(fx_z63_pc_selection(release, type, compression, &mode) == selected);
                if (selected)
                    assert(mode == type);
                uint32_t stock_hsfc =
                    key_hdr == 1u && key_raw == 0u && (release - 3u) < 4u;
                for (uint32_t control = 0u; control <= 1u; ++control) {
                    host_master = (int)control;
                    host_gate = (int)control;
                    int combo = control && he_release && type == 0u &&
                        tier <= 2u && star <= 1u;
                    assert(fx_z63_pc_combo_enabled(release, shadow) == combo);
                    uint32_t override_hsfc = control && he_release;
                    assert(fx_z63_pc_hsfc() == (override_hsfc ? 0u : stock_hsfc));
                }
                host_master = 1;
                host_gate = 1;
            }
        }
    }
    shadow[0x0cu / 4u] = 0u;
    shadow[0xdcu / 4u] = 4u;
    shadow[0x37cu / 4u] = 3u;
    shadow[0x3a8u / 4u] = 0u;
    assert(!fx_z63_pc_combo_enabled(6u, shadow));
    shadow[0x37cu / 4u] = 0u;
    shadow[0x3a8u / 4u] = 2u;
    assert(!fx_z63_pc_combo_enabled(6u, shadow));
    assert(!fx_z63_pc_combo_enabled(6u, NULL));
    reset_frame(1u);
}

static void test_hsfc_menu(void) {
    reset_frame(1u);
    key_quality = 3u;
    assert(fx_z63_pc_hsfc() == 0u);
    key_compression = 3u;
    assert(fx_z63_pc_hsfc() == 0u);
    key_compression = 2u;
    assert(fx_z63_pc_hsfc() == 1u);
    key_compression = 4u;
    key_release = 5u;
    assert(fx_z63_pc_hsfc() == 0u);
    key_release = 4u;
    assert(fx_z63_pc_hsfc() == 0u);
    key_release = 6u;
    host_gate = 0;
    assert(fx_z63_pc_hsfc() == 1u);
    host_gate = 1;
    host_master = 0;
    assert(fx_z63_pc_hsfc() == 1u);
    host_master = 1;
    key_hdr = 0u;
    assert(fx_z63_pc_hsfc() == 0u);
    key_hdr = 1u;
    key_raw = 1u;
    assert(fx_z63_pc_hsfc() == 0u);
    key_raw = 0u;
}

/* Owner report (v3b, C15/C30): the i-menu tile showed RAW as "Fine", RAW+Basic
 * as "Basic", RAW+Normal as "Normal" and every JPEG tier as "Fine". The stock
 * 0x2403 producer is fed the HSFC-forced combination/grade, so the Port mirrors
 * the ordinary keys for every UI reader instead. */
static void test_quality_display(void) {
    static const uint32_t keys[6] = {0x2400u, 0x2401u, 0x2402u, 0x2403u, 0x2404u, 0x2405u};
    int32_t values[6];
    key_release = 6u; /* C15 */
    key_compression = 3u; /* HE* */
    key_hdr = 1u;
    key_raw = 0u;
    host_master = 1u;
    host_gate = 1u;
    for (uint32_t index = 0u; index <= 12u; ++index) {
        key_quality = index < 6u ? 0u : index == 6u ? 1u : 3u;
        key_tier = index < 6u ? index / 2u : index == 6u ? 2u : (index - 7u) / 2u;
        /* Mirror of the stock non-HSFC producer 0x406DB6C8. */
        uint32_t expect = index == 6u ? 3u : index < 6u ? key_tier : 5u + key_tier;
        assert(fx_z63_pc_hsfc() == 0u);
        assert(fx_z63_pc_quality_read(0x2403u) == expect);
        assert(fx_z63_pc_quality_read(0x2404u) == 0x77u);
        memset(values, 0x5a, sizeof(values));
        assert(fx_z63_pc_quality_batch(keys, values, 6u) == stock_batch_result);
        assert(values[3] == (int32_t)expect && values[0] == 0x11 && values[4] == 0x11);
        /* i-menu list puts 0x2403 at index 3, LiveView/Info at index 4. */
        assert(fx_z63_pc_quality_batch(keys + 1u, values, 5u) == stock_batch_result);
        assert(values[2] == (int32_t)expect);
    }
    /* Outside the RAW admission window the stock value passes untouched. */
    key_compression = 2u; /* lossless */
    assert(fx_z63_pc_quality_read(0x2403u) == (uint32_t)stock_setting_value);
    key_compression = 4u; /* HE */
    host_gate = 0u;
    assert(fx_z63_pc_quality_read(0x2403u) == (uint32_t)stock_setting_value);
    host_gate = 1u;
    key_tier = 3u; /* unreadable tier: keep the stock enum */
    assert(fx_z63_pc_quality_read(0x2403u) == (uint32_t)stock_setting_value);
    key_tier = 0u;
    key_release = 2u; /* H*: outside the HSFC release window */
    assert(fx_z63_pc_hsfc() == 0u);
    assert(fx_z63_pc_quality_read(0x2403u) == (uint32_t)stock_setting_value);
    key_release = 6u; /* C15 */
    /* A failed stock snapshot is returned as-is. */
    stock_batch_result = -1;
    memset(values, 0x5a, sizeof(values));
    assert(fx_z63_pc_quality_batch(keys, values, 6u) == -1);
    assert(values[3] == stock_batch_value);
    stock_batch_result = 0;
    assert(fx_z63_pc_quality_batch(NULL, NULL, 0u) == 0);
    key_release = 6u; /* C15 */
    key_quality = 1u;
}

static void test_mark_admission(void) {
    reset_frame(1u);
    assert(call_mark() == 0x2222u);
    assert(stock_mark_calls == 1u);
    assert(stock_mark_seen_mode == 0u);
    assert(r32(g_m + 0x294u) == 3u);
    assert(has_raw_id());

    reset_frame(1u);
    key_quality = 1u;
    key_compression = 3u;
    assert(call_mark() == 0x2222u);
    assert(stock_mark_seen_mode == 1u);
    assert(r32(g_m + 0x294u) == 3u);
    assert(has_raw_id());

    /* C60/C120 run the same stock release-action shape, HSFC predicate and
     * forced-combination gate as C15/C30, so they are admitted the same way. */
    reset_frame(1u);
    key_release = 5u;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 0u && has_raw_id());
    reset_frame(1u);
    key_release = 4u;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 0u && has_raw_id());
    reset_frame(1u);
    key_release = 5u;
    key_quality = 1u;
    key_compression = 3u;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 1u && has_raw_id());
    reset_frame(1u);
    key_release = 4u;
    key_quality = 1u;
    key_compression = 3u;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 1u && has_raw_id());
    reset_frame(1u);
    key_quality = 3u;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    reset_frame(1u);
    key_compression = 2u;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    reset_frame(1u);
    host_gate = 0;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    reset_frame(1u);
    host_master = 0;
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    reset_frame(1u);
    w32(g_e + 0x34u, 4u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
}

/* The sensor window differs per release mode, so the Port reads the strip
 * geometry the encoder produced instead of assuming one.  Anything outside
 * the evidenced envelope is rejected before the stock member table runs. */
static void test_strip_geometry(void) {
    /* A DX-sized strip (4000x2664) is accepted and its real length is what
     * the RAW descriptor carries. */
    reset_frame(1u);
    key_release = 5u;
    w32(g_e + 0x38u, (UINT32_C(2664) << 16) | UINT32_C(4000));
    w32(g_e + 0x48u, 3995856u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 0u && has_raw_id());
    uint64_t slot = 0u;
    assert(fx_z63_pc_keep(g_e, g_r, (uint64_t)(uintptr_t)&slot) == 0u);
    w64(g_r + 0x6c0u, 0u);
    assert(fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, g_r) == 0x4444u);
    assert(fx_z63_pc_fill(7u, g_r, g_y, 3u, 0u, g_entry, 6u, 7u) == 0x5555u);
    assert(r64(g_y + 0x58u) == r64(g_e + 0x30u));
    assert(r64(g_y + 0x60u) == r64(g_e + 0x38u));
    assert(r64(g_y + 0x68u) == payload_addr());
    assert(r64(g_y + 0x70u) == 3995856u);

    /* Zero length: the encoder has not reported a stream yet. */
    reset_frame(1u);
    key_release = 5u;
    w32(g_e + 0x48u, 0u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    /* Longer than the largest FX window can produce. */
    reset_frame(1u);
    key_release = 5u;
    w32(g_e + 0x48u, 9187969u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    /* Zero or oversized dimensions. */
    reset_frame(1u);
    w32(g_e + 0x38u, 0u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    reset_frame(1u);
    w32(g_e + 0x38u, (UINT32_C(4041) << 16) | UINT32_C(6064));
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    reset_frame(1u);
    w32(g_e + 0x38u, (UINT32_C(4040) << 16) | UINT32_C(6065));
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    /* Length overruns the payload buffer in the host window model. */
    reset_frame(1u);
    w32(g_e + 0x48u, (uint32_t)PAYLOAD_BYTES + 1u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
    /* A stale FX length on a DX window is refused: it exceeds that
     * window's own 3 bpp bound. */
    reset_frame(1u);
    w32(g_e + 0x38u, (UINT32_C(2664) << 16) | UINT32_C(4000));
    w32(g_e + 0x48u, 9186816u);
    assert(call_mark() == 0x2222u && stock_mark_seen_mode == 3u && !has_raw_id());
}

static void test_keep_restore_and_disable(void) {
    reset_frame(1u);
    assert(call_mark() == 0x2222u && has_raw_id());
    host_master = 0;
    host_gate = 0;
    uint64_t slot = 0u;
    assert(fx_z63_pc_keep(g_e, g_r, (uint64_t)(uintptr_t)&slot) == 0u);
    assert(stock_free_calls == 0u && slot == g_e);
    w64(g_r + 0x6c0u, 0u);
    assert(fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, g_r) == 0x4444u);
    assert(stock_now_calls == 1u && r64(g_r + 0x6c0u) == g_e);
    assert(slot == UINT64_C(0x12345678));

    reset_frame(1u);
    slot = 0u;
    assert(fx_z63_pc_keep(g_e, g_r, (uint64_t)(uintptr_t)&slot) == 0x3333u);
    assert(stock_free_calls == 1u && slot == 0u);
    assert(fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, g_r) == 0x4444u);
    assert(stock_now_calls == 1u && r64(g_r + 0x6c0u) == g_e);
}

static void test_fill(void) {
    reset_frame(1u);
    assert(call_mark() == 0x2222u && has_raw_id());
    uint64_t slot = 0u;
    assert(fx_z63_pc_keep(g_e, g_r, (uint64_t)(uintptr_t)&slot) == 0u);
    w64(g_r + 0x6c0u, 0u);
    assert(fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, g_r) == 0x4444u);
    host_master = 0;
    host_gate = 0;
    uint64_t result = fx_z63_pc_fill(7u, g_r, g_y, 3u, 0u, g_entry, 6u, 7u);
    assert(result == 0x5555u && stock_fill_calls == 1u);
    assert(r64(g_y + 0x58u) == r64(g_e + 0x30u));
    assert(r64(g_y + 0x60u) == r64(g_e + 0x38u));
    assert(r64(g_y + 0x68u) == payload_addr());
    assert(r64(g_y + 0x70u) == 9186816u);
    assert(r64(g_y + 0x100u) == r64(g_y + 0x38u));
    assert(r64(g_y + 0x108u) == r64(g_y + 0x40u));
    assert(r32(g_y + 0x110u) == r32(g_y + 0x48u));
    assert(r32(g_y + 0xf8u) == 0x400u);
    assert(r64(g_y + 0x120u) == r64(g_y + 0xa0u));
    assert(r64(g_y + 0x140u) == r64(g_y + 0xc0u));

    reset_frame(1u);
    w32(g_entry + 0x2b8u, 0u);
    assert(fx_z63_pc_fill(7u, g_r, g_y, 0u, 0u, g_entry, 0u, 0u) == 0x5555u);
    assert(r64(g_y + 0x58u) == 0u && r64(g_y + 0x100u) == 0u);
}

/* The stock release (0x41045c14 -> 0x40cdc564) has no refcount, so a
 * pin must be exactly-once and a full ledger must never skip the free. */
static void test_ring_ledger(void) {
    FxZ63PcRing ring;
    uint32_t i;
    fx_z63_pc_ring_init(&ring);
    assert(ring.used == 0u && ring.rejected == 0u);
    assert(fx_z63_pc_ring_pin(&ring, 0u, 1u) == FX_Z63_PC_RING_INVALID);
    assert(fx_z63_pc_ring_pin(NULL, 0x1000u, 1u) == FX_Z63_PC_RING_INVALID);
    assert(fx_z63_pc_ring_unpin(&ring, 0u) == 0u);
    assert(fx_z63_pc_ring_holds(&ring, 0u) == 0);

    assert(fx_z63_pc_ring_pin(&ring, 0x1000u, 7u) == FX_Z63_PC_RING_OK);
    assert(fx_z63_pc_ring_holds(&ring, 0x1000u) && ring.used == 1u);
    /* Same strip twice is a no-op, never a double count. */
    assert(fx_z63_pc_ring_pin(&ring, 0x1000u, 8u) == FX_Z63_PC_RING_DUPLICATE);
    assert(ring.used == 1u && ring.pins[0].tag == 7u);
    /* Fill every remaining slot. */
    for (i = 1u; i < FX_Z63_PC_RING_SLOTS; ++i)
        assert(fx_z63_pc_ring_pin(&ring, 0x1000u + i, i) == FX_Z63_PC_RING_OK);
    assert(ring.used == FX_Z63_PC_RING_SLOTS);
    /* Budget exhausted: reject, count it, and keep the ledger intact. */
    assert(fx_z63_pc_ring_pin(&ring, 0x2000u, 99u) == FX_Z63_PC_RING_FULL);
    assert(ring.rejected == 1u && ring.used == FX_Z63_PC_RING_SLOTS);
    assert(!fx_z63_pc_ring_holds(&ring, 0x2000u));
    /* Unpin is exactly-once; a second unpin is a harmless miss. */
    assert(fx_z63_pc_ring_unpin(&ring, 0x1000u) == 0x1000u);
    assert(fx_z63_pc_ring_unpin(&ring, 0x1000u) == 0u);
    assert(ring.used == FX_Z63_PC_RING_SLOTS - 1u);
    assert(fx_z63_pc_ring_pin(&ring, 0x2000u, 99u) == FX_Z63_PC_RING_OK);
}

/* Budget exhaustion must degrade to the stock free, never leak a strip. */
static void test_keep_degrades_when_ledger_full(void) {
    uint32_t i;
    uint64_t slot = 0u;
    reset_frame(1u);
    assert(call_mark() == 0x2222u && has_raw_id());
    /* Saturate the ledger with unrelated strips. */
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        assert(fx_z63_pc_ring_pin(fx_z63_pc_ring(), 0x9000u + i, i) == FX_Z63_PC_RING_OK);
    assert(stock_free_calls == 0u);
    /* The marked frame's strip no longer fits: stock free must run. */
    assert(fx_z63_pc_keep(g_e, g_r, (uint64_t)(uintptr_t)&slot) == 0x3333u);
    assert(stock_free_calls == 1u && slot == 0u);
    assert(fx_z63_pc_ring()->rejected == 1u);
    /* And nothing was published for it. */
    assert(fx_z63_pc_fill(7u, g_r, g_y, 0u, 0u, g_entry, 0u, 0u) == 0x5555u);
    assert(r64(g_y + 0x58u) == 0u);
}

/* restore only puts the strip back into R+0x6c0; fill still needs it
 * there to publish the RAW entry, and fill is what drops the pin once
 * the descriptor is copied. */
static void test_keep_restore_ledger_ownership(void) {
    uint64_t slot = 0u;
    reset_frame(1u);
    assert(call_mark() == 0x2222u && has_raw_id());
    assert(fx_z63_pc_keep(g_e, g_r, (uint64_t)(uintptr_t)&slot) == 0u);
    assert(fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)g_e));
    assert(fx_z63_pc_ring()->used == 1u);
    w64(g_r + 0x6c0u, 0u);
    assert(fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, g_r) == 0x4444u);
    assert(r64(g_r + 0x6c0u) == g_e);
    /* Still pinned: fill has not published yet. */
    assert(fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)g_e));
    assert(fx_z63_pc_ring()->used == 1u);
    /* fill publishes the RAW entry and hands ownership to stock. */
    assert(fx_z63_pc_fill(7u, g_r, g_y, 0u, 0u, g_entry, 0u, 0u) == 0x5555u);
    assert(r64(g_y + 0x58u) == r64(g_e + 0x30u));
    assert(r64(g_y + 0x68u) == payload_addr());
    assert(!fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)g_e));
    assert(fx_z63_pc_ring()->used == 0u);
    /* A second fill for the same frame must not republish: the RAW
     * descriptor is already non-empty and the strip is no longer ours. */
    assert(fx_z63_pc_fill(7u, g_r, g_y, 0u, 0u, g_entry, 0u, 0u) == 0x5555u);
    assert(r64(g_y + 0x58u) == r64(g_e + 0x30u));
    assert(fx_z63_pc_ring()->used == 0u);
}

/* Stock effective-value callback 0x40ec1dbc forces combination 3 while
 * HSFC is active; the Port only lets RAW through by turning the
 * predicate off, so leaving 3..6 must restore the JPEG-only value. */
static void test_combo_and_exit_restore(void) {
    /* Predicate on (stock): always 3, whatever the candidate. */
    assert(fx_z63_pc_combo(1u, 0u) == FX_Z63_PC_COMBO_JPEG);
    assert(fx_z63_pc_combo(1u, 1u) == FX_Z63_PC_COMBO_JPEG);
    assert(fx_z63_pc_combo(1u, 3u) == FX_Z63_PC_COMBO_JPEG);
    /* Predicate off (Port): candidate passes through unchanged. */
    assert(fx_z63_pc_combo(0u, 0u) == 0u);
    assert(fx_z63_pc_combo(0u, 1u) == 1u);
    assert(fx_z63_pc_combo(0u, 3u) == 3u);

    /* Inside HSFC nothing to restore: stock keeps forcing 3. */
    assert(fx_z63_pc_exit_restore_needed(3u, 0u) == 0);
    assert(fx_z63_pc_exit_restore_needed(6u, 1u) == 0);
    /* Leaving HSFC with a RAW combination left behind must restore. */
    assert(fx_z63_pc_exit_restore_needed(0u, 0u) == 1);
    assert(fx_z63_pc_exit_restore_needed(2u, 1u) == 1);
    /* Leaving HSFC already at 3 needs nothing. */
    assert(fx_z63_pc_exit_restore_needed(1u, 3u) == 0);
    /* C60/C120 (5, 4) are inside 3..6 and now admitted like C15/C30;
     * inside the window stock keeps forcing 3, so nothing to restore. */
    assert(fx_z63_pc_exit_restore_needed(5u, 3u) == 0);
    assert(fx_z63_pc_exit_restore_needed(4u, 3u) == 0);
    /* Leaving HSFC from C60/C120 with RAW left behind must restore. */
    assert(fx_z63_pc_exit_restore_needed(5u, 0u) == 0);
    assert(fx_z63_pc_exit_restore_needed(2u, 0u) == 1);
}

int main(void) {
    test_selection();
    test_quality_matrix();
    test_hsfc_menu();
    test_quality_display();
    test_mark_admission();
    test_strip_geometry();
    test_keep_restore_and_disable();
    test_fill();
    test_ring_ledger();
    test_keep_degrades_when_ledger_full();
    test_keep_restore_ledger_ownership();
    test_combo_and_exit_restore();
    printf("ALL RAW PRECAPTURE HOST TESTS PASSED!\n");
    return 0;
}
