#include "../src/platform/z63_c201/opengate.h"
#include "../src/platform/z63_c201/item51.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
static int allow_row, map_called, row_state_called;
static uint32_t got_row_state, got_cursor_id;
static int opengate_enabled;

/* opengate.c redirects 0xA02900000..0xA04D00000 into fx_z63_opengate_host_base;
 * this buffer stands in for that span of stock RAM. */
#define SPAN_LO UINT64_C(0xA02900000)
#define SPAN_BYTES 0x2400000u
static uint8_t *stock_words;
static int current_test;
static int h265_active;
static uint8_t *at(uintptr_t address) {
    if (!(address >= SPAN_LO && address < SPAN_LO + SPAN_BYTES)) {
        fprintf(stderr, "stock address %llx outside the span (test %d)\n",
                (unsigned long long)address, current_test);
        abort();
    }
    return stock_words + (address - SPAN_LO);
}
static uint16_t stock16(uintptr_t address) {
    uint16_t value;
    memcpy(&value, at(address), sizeof(value));
    return value;
}
static void set16(uintptr_t address, uint16_t value) {
    memcpy(at(address), &value, sizeof(value));
}
static void set32(uintptr_t address, uint32_t value) {
    memcpy(at(address), &value, sizeof(value));
}
static void set64(uintptr_t address, uint64_t value) {
    memcpy(at(address), &value, sizeof(value));
}

#define MOVIE_WORD UINT64_C(0xA048BB160)
#define PIPE_STATE UINT64_C(0xA03D42100)
#define PIPE_CLASS UINT64_C(0xA03D42108)
#define MOVIE_WORK UINT64_C(0xA03324CE0)
#define MOVIE_OUT UINT64_C(0xA03324DC8)
#define SLOT_FILE_TYPE UINT64_C(0xA03F0EEE0)
#define SLOT_KEY_0F4E UINT64_C(0xA03F0F110)
#define SLOT_KEY_0F50 UINT64_C(0xA03F0F118)
#define PRORES_SIZE UINT64_C(0xA03324D74)
#define PRORES_RATE UINT64_C(0xA03324D70)
#define REC6 UINT64_C(0xA0298ECA0)
#define REC4 UINT64_C(0xA0298EEBC)
#define BLOCK_STOCK UINT64_C(0xA02BC8090)
#define BLOCK_OPEN UINT64_C(0xA02BC8070)
#define SENS_COPY1 UINT64_C(0xA04AFCA40)
#define SENS_COPY2 UINT64_C(0xA04AFCA5C)
#define RECORD_PTR_VAR UINT64_C(0xA04CE57F0)
#define RECORD_DESC UINT64_C(0xA0292ECD0)
#define RECORD_OBJECT UINT64_C(0xA0292F3E0)
#define LOOKUP_SCAN UINT64_C(0xA02BD4C84)
#define LOOKUP_FALLBACK UINT64_C(0xA02BD6EE0)
#define CLASSIFIER_TABLE UINT64_C(0xA02BD5B64)
#define MATRIX_TABLE UINT64_C(0xA02BD50DC)
#define MOVIE_STATE UINT64_C(0xA03D857E0)
#define PHOTO_INPUT UINT64_C(0xA0342657C)
#define PHOTO_STATE UINT64_C(0xA03D84F5C)
#define PHOTO_RUNNING UINT64_C(0xA03D84F7C)
#define PHOTO_TIER UINT64_C(0xA03D84FD4)
#define ENC_RES_BASE UINT64_C(0xA02E63B88)
#define ENC_SRC_BASE UINT64_C(0xA02E61EB0)
static uint8_t *host_record;

static const uintptr_t TABLE_AT[10] = {
    UINT64_C(0xA02BC7944), UINT64_C(0xA02BC7970), UINT64_C(0xA0298EEBE), UINT64_C(0xA0298F05A),
    UINT64_C(0xA0298F0B0), UINT64_C(0xA02BC820E), UINT64_C(0xA02BC80F2), UINT64_C(0xA02BC80FA),
    UINT64_C(0xA02BC8112), UINT64_C(0xA02BC811A)};
static const uint16_t STOCK_ROWS[10] = {3432u, 3432u, 3432u, 3432u, 2288u, 3432u, 3402u, 14u, 2268u, 10u};
static const uint16_t OPEN6[10] = {4040u, 4040u, 3432u, 3432u, 2288u, 4040u, 4032u, 4u, 2268u, 10u};
static const uint16_t OPEN4[10] = {4040u, 4040u, 4038u, 4038u, 2692u, 4040u, 3402u, 14u, 2688u, 2u};
static int tables_are(const uint16_t *rows) {
    for (uint32_t i = 0u; i < 10u; ++i)
        if (stock16(TABLE_AT[i]) != rows[i]) return 0;
    return 1;
}

static int gate_feature(const z63_fenestra_adapter_t *adapter, const char *feature) {
    (void)adapter;
    return strcmp(feature, "nraw_opengate") != 0 || opengate_enabled;
}

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
int fx_z63_record_h265_active(void) { return h265_active; }
uint32_t fx_z63_menu_file_type(void) { return 6u; }
int fx_z63_menu_frame_row_allowed(void *context, uint32_t index) {
    (void)context;
    return allow_row && index == 70u;
}
uint32_t fx_z63_menu_frame_map_id(void *context, uint32_t id) {
    (void)context;
    ++map_called;
    return id == 0x3203u ? 0x3192u : id;
}

/* ---- the stock functions, as the tests need them ---- */
static uint32_t plan_spec[3];
static uint64_t stock_plan(uint64_t a2) {
    if (!a2) return 0u;
    const uint32_t *spec = (const uint32_t *)(uintptr_t)a2;
    uint32_t type = spec[0], area = spec[1];
    if (area != 4u) return 0u;
    if (type == 5u || type == 6u || type == 9u || type == 10u || type == 12u) {
        /* Stock rewrites its record on every selecting call. */
        set16(REC6 + 6u, 6064u);
        set16(REC6 + 2u, 3432u);
        set16(REC6 + 0x19Eu, 3432u);
        set16(REC6 + 0x1F4u, 3432u);
        memcpy(at(REC6 + 0x202u), at(BLOCK_STOCK), 16u);
        return REC6;
    }
    if (type == 11u || type == 13u) {
        memcpy(at(REC4 + 0x202u), at(BLOCK_STOCK), 16u);
        return REC4;
    }
    return 0u;
}
uint64_t fx_z63_og_stock_row_state(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++row_state_called;
    got_row_state = (uint32_t)a2;
    return 7u;
}
uint64_t fx_z63_og_stock_cursor(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    got_cursor_id = (uint32_t)a1;
    return 11u;
}
uint64_t fx_z63_og_stock_mark(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_og_stock_lookup(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a4; (void)a5; (void)a6; (void)a7;
    return a3 == 0x3192u ? 69u : 0u;
}
uint64_t fx_z63_og_stock_plan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return stock_plan(a2);
}
uint64_t fx_z63_og_stock_nraw_header(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 9u;
}
/* Sample-description writers: record the height stock would have written
 * from [obj+0x51c] and whether the width at [obj+0x518] is the row's. */
static uint32_t container_height_seen, container_calls;
static uint64_t og_stock_container(uint64_t a0) {
    uint32_t *object = (uint32_t *)(uintptr_t)a0;
    container_height_seen = object[0x51cu / 4u];
    container_calls++;
    return object[0x518u / 4u] != 0u ? 7u : 0u;
}
uint64_t fx_z63_og_stock_prores_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return og_stock_container(a0);
}
uint64_t fx_z63_og_stock_prores_raw_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return og_stock_container(a0);
}
uint64_t fx_z63_og_stock_applier(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6;
    /* The adapter must hand the stock applier the caller's registers. */
    return a0 == 0x55u && a1 == 0x11u && a7 == 0x77u ? 0x1234u : 0u;
}
uint64_t fx_z63_og_stock_dims(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    if (!a1) return 0u;
    uint16_t *out = (uint16_t *)(uintptr_t)a1;
    out[0] = 6064u;
    out[1] = stock16(REC6 + 0x19Eu);
    return 1u;
}
uint64_t fx_z63_og_stock_memcpy(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    uint8_t *dst = a0 >= SPAN_LO ? at(a0) : (uint8_t *)(uintptr_t)a0;
    const uint8_t *src = a1 >= SPAN_LO ? at(a1) : (const uint8_t *)(uintptr_t)a1;
    memmove(dst, src, (size_t)a2);
    return a0;
}
static uint64_t leaf(uint64_t a1, uint16_t width, uint16_t rows) {
    if (a1) {
        uint16_t *out = (uint16_t *)(uintptr_t)a1;
        out[0] = width;
        out[1] = rows;
    }
    return 1u;
}
static uint32_t arg32(uint64_t base, uint32_t offset) {
    uint32_t value;
    memcpy(&value, (const void *)(uintptr_t)(base + offset), sizeof(value));
    return value;
}
uint64_t fx_z63_og_stock_leaf_eb40(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    /* The fixed 4K path writes (4040, 2288); the fall-back (table 0x7962
     * entry 3) writes the 6K readout pair. */
    return arg32(a0, 0x14u) == 1u && arg32(a0, 0x24u) - 3u <= 1u
               ? leaf(a1, 4040u, 2288u)
               : leaf(a1, 6064u, 3432u);
}
uint64_t fx_z63_og_stock_leaf_ebc0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    /* +0x20 == 4 writes (4040, 2276), else (6060, 3410). */
    if (arg32(a0, 0x14u) != 1u || arg32(a0, 0x24u) - 3u > 1u)
        return leaf(a1, 6064u, 3432u);                 /* tail B into 0x4105EB40 */
    return arg32(a0, 0x20u) == 4u ? leaf(a1, 4040u, 2276u) : leaf(a1, 6060u, 3410u);
}
uint64_t fx_z63_og_stock_leaf_ec38(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return arg32(a0, 0x1Cu) == 1u ? leaf(a1, 3466u, 2268u) : leaf(a1, 4032u, 2268u);
}
uint64_t fx_z63_og_stock_leaf_ee00(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    /* Selector 7 (class 7) writes (6048, 3402); selector 2 the 4K window. */
    if (arg32(a0, 0x14u) == 1u && arg32(a0, 0x24u) - 3u > 1u && arg32(a0, 0xcu) == 4u) {
        uint32_t sel, a = arg32(a0, 0x2cu), b = arg32(a0, 0x20u);
        if (a) sel = b == 2u ? 7u : b == 1u ? 2u : b;
        else sel = arg32(a0, 0x28u) ? 1u : b;
        if (sel == 7u) return leaf(a1, 6048u, 3402u);
        if (sel == 2u) return leaf(a1, 5760u, 3240u);
    }
    return leaf(a1, 3840u, 2160u);
}
uint64_t fx_z63_og_stock_classify(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    const uint32_t *in = (const uint32_t *)(uintptr_t)a0;
    if (!in || in[0] != 5u) return 3u;
    /* Stock type-5 path (0x41175EF0): in[4]+7 for 4..6, else 10. */
    return in[1] - 4u < 3u ? in[1] + 7u : 10u;
}

/* ---- AF / zoom / display / lit under open gate (opengate_af.c) ---- */
static int af_stock_calls;
static int af_grid_zero_exists = 1;
uint64_t fx_z63_af_stock_family(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    return (uint32_t)a1 == 4u ? 3u : 1u;
}
uint64_t fx_z63_af_stock_prop(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    return *(const uint32_t *)(uintptr_t)a1 == 0x2024u ? 1u : 0u;
}
uint64_t fx_z63_af_stock_grid(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    const uint32_t *req = (const uint32_t *)(uintptr_t)a0;
    uint32_t *out = (uint32_t *)(uintptr_t)a1;
    /* The area-0 record is all zero unless af_grid_zero_exists is set. */
    uint32_t fill = req[3] == 0u && af_grid_zero_exists ? 0x11u : req[3] << 8;
    for (uint32_t i = 0u; i < 7u; ++i) out[i] = fill | (fill ? i : 0u);
    return 1u;
}
uint64_t fx_z63_af_stock_zoom_get(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    return (uint32_t)a0 == 0x2024u ? 4u : 2u;
}
uint64_t fx_z63_af_stock_bounds(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    return 7u;
}
uint64_t fx_z63_af_stock_disp(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    return ((uint64_t)(uint32_t)a0 << 32) | (uint32_t)a1;
}
uint64_t fx_z63_af_stock_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++af_stock_calls;
    return (uint32_t)a0 == 4u && (uint32_t)a1 != 6u ? 4u : 1u;
}

static void put_be32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static void put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint16_t peek16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void make_header(uint8_t *buf, uint32_t kind, int corrupt) {
    memset(buf, 0, 0x400u);
    put_be32(buf + 0u, 0x400u);
    memcpy(buf + 4u, "NRAW", 4u);
    put_be32(buf + 8u, 12u);
    memcpy(buf + 12u, "NRFM", 4u);
    put_be32(buf + 0x14u, 73u);
    memcpy(buf + 0x18u, "NRFH", 4u);
    uint32_t pos = 0x1cu;
    put_be32(buf + pos, 17u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x01100101u);
    uint16_t stock_rows = (uint16_t)(kind == 6u ? 3410u : 2276u);
    buf[pos + 15u] = (uint8_t)(stock_rows >> 8);
    buf[pos + 16u] = (uint8_t)stock_rows;
    pos += 17u;
    put_be32(buf + pos, 17u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x0190000bu);
    buf[pos + 13u] = (uint8_t)(kind == 6u ? 6u : 4u);
    buf[pos + 14u] = (uint8_t)(kind == 6u ? 6u : 4u);
    buf[pos + 15u] = 4u;
    buf[pos + 16u] = corrupt ? 5u : 4u;
    pos += 17u;
    put_be32(buf + pos, 31u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x02000001u);
    buf[pos + 13u] = 'I';
    buf[pos + 14u] = 'I';
    uint8_t *ifd = buf + pos + 15u;
    put_le16(ifd, 0x45u);
    put_le16(ifd + 2u, 3u);
    put_be32(ifd + 4u, 4u);
    put_le16(ifd + 8u, (uint16_t)(kind == 6u ? 6u : 4u));
    put_le16(ifd + 10u, 4u);
    put_le16(ifd + 12u, (uint16_t)(kind == 6u ? 6048u : 4032u));
    put_le16(ifd + 14u, (uint16_t)(kind == 6u ? 3402u : 2268u));
}

static void set_latch(uint32_t kind, uint32_t mode) {
    atomic_store_explicit(&host_port.item51.opengate_latch, kind, memory_order_release);
    atomic_store_explicit(&host_port.item51.opengate_plan_mode, mode, memory_order_release);
}
static uint32_t latch(void) {
    return atomic_load_explicit(&host_port.item51.opengate_latch, memory_order_acquire);
}
static uint32_t plan_mode(void) {
    return atomic_load_explicit(&host_port.item51.opengate_plan_mode, memory_order_acquire);
}
static void stock_slots(uint32_t kind, uint32_t rate) {
    set32(SLOT_FILE_TYPE, 6u);
    set32(SLOT_KEY_0F4E, kind);
    set32(SLOT_KEY_0F50, rate);
}

static void publish_default_policy(void) {
    FxPlatformOwner owner;
    memset(&owner, 0, sizeof(owner));
    owner.owner = 0x61u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    const uint64_t token = UINT64_C(0x0061000100000001);
    uint64_t cookie = 0u;
    FxZ63OpenGatePolicySet set;
    memset(&set, 0, sizeof(set));
    set.expected_revision = fx_z63_opengate_policy_revision(&host_port);
    FxZ63OpenGatePolicy *p = &set.p;
    p->file_h265_8 = 2u; p->file_h265_10 = 3u;
    p->file_prores_422 = 4u; p->file_prores_raw = 5u; p->file_nraw = 6u;
    p->movie_ready = 1u; p->pipe_running = 2u;
    p->pipe_class_first = 6u; p->pipe_class_last = 11u;
    p->prores_422_base = 1u; p->prores_raw_base = 3u; p->prores_request_span = 2u;
    p->plan_area = 4u;
    p->plan_6k_mask = (1u << 5) | (1u << 6) | (1u << 9) | (1u << 10) | (1u << 12);
    p->plan_4k_mask = (1u << 11) | (1u << 13);
    p->select_always_mask = (1u << 0) | (1u << 1) | (1u << 23);
    p->select_ext_mask = (1u << 2) | (1u << 3) | (1u << 4) | (1u << 8);
    p->select_ext_min = 2u;
    p->select_ext_areas_mask = (1u << 4) | (1u << 5);
    p->select_noext_area4_mask = (1u << 4) | (1u << 8);
    p->select_area4_mask = (1u << 5) | (1u << 10) | (1u << 12);
    p->select_area45_mask = (1u << 6) | (1u << 9) | (1u << 11) | (1u << 13);
    p->select_flags_mask = 1u; p->select_fallback_max_area = 1u;
    p->classify_in0 = 5u; p->classify_first = 10u; p->classify_last = 13u;
    p->classify_mode = 8u;
    p->frame8_first = 0x3109u; p->frame8_last = 0x310bu;
    p->frame10_first = 0x311au; p->frame10_last = 0x311cu;
    p->frame_add = 7u;
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = FX_Z63_OPENGATE_POLICY;
    request.bytes = (uint32_t)sizeof(set);
    memcpy(request.data, &set, sizeof(set));
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    assert(fx_z63_opengate_resource(FX_RESOURCE_CALL, &owner, token, &cookie, &request,
                                    &reply) == FX_OK);
    assert(reply.value[0] == set.expected_revision + 1u);
}

static void reset(void) {
    memset(stock_words, 0, SPAN_BYTES);
    memset(host_record, 0, FX_Z63_OGDUMP_RECORD_BYTES);
    host_record[0] = 0x16u;
    host_record[1] = 0x20u;
    host_record[0x117b11u] = 4u;
    for (uint32_t i = 0u; i < 0x40u; ++i) {
        host_record[0x110840u + i] = (uint8_t)(0x40u + i);
        host_record[i] = i == 0u ? 0x16u : i == 1u ? 0x20u : 0u;
    }
    host_record[0x40u] = 0xaa;
    host_record[0x117b82u] = 0x3au;
    host_record[0x118600u] = 0xf6;
    set64(RECORD_PTR_VAR, UINT64_C(0x47E80000));
    set32(RECORD_DESC + 0u, 0x63u);
    set32(RECORD_DESC + 0x10u, 0u);
    set32(RECORD_DESC + 0x18u, FX_Z63_OGDUMP_RECORD_BYTES);
    set32(RECORD_DESC + 0x24u, 0x2cu);
    set32(RECORD_OBJECT + 0u, 0x47e80000u);
    set32(RECORD_OBJECT + 4u, 0u);
    set32(RECORD_OBJECT + 0x10u, 0x140000u);
    set32(RECORD_OBJECT + 0x14u, FX_Z63_OGDUMP_RECORD_BYTES);
    set32(RECORD_OBJECT + 0x18u, 1u);
    set32(RECORD_OBJECT + 0x20u, 0x10000u);
    set32(RECORD_OBJECT + 0x24u, 1u);
    set16(LOOKUP_SCAN + 71u * 8u, 0x63u);
    set32(LOOKUP_SCAN + 71u * 8u + 4u, 3u);
    for (uint32_t i = 0u; i < 5u; ++i)
        set32(LOOKUP_FALLBACK + (uintptr_t)(i * 4u), 0x100u + i);
    for (uint32_t i = 0u; i < 0x4cu; ++i)
        *at(CLASSIFIER_TABLE + i) = (uint8_t)i;
    for (uint32_t i = 0u; i < 0xc0u; ++i)
        *at(MATRIX_TABLE + i) = (uint8_t)(0x80u + i);
    memset(&host_port, 0, sizeof(host_port));
    host_port.fenestra_allowed_fn = gate_feature;
    atomic_store_explicit(&host_port.fenestra_gate_enforced, 1u, memory_order_release);
    opengate_enabled = 1;
    h265_active = 0;
    af_grid_zero_exists = 1;
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    fx_test_z63_movie_state = 0u;
    stock_slots(6u, FX_Z63_NRAW_RATE_30);
    for (uint32_t i = 0u; i < 10u; ++i) set16(TABLE_AT[i], STOCK_ROWS[i]);
    set16(REC6 + 6u, 6064u);
    set16(REC6 + 2u, 3432u);
    set16(REC6 + 0x19Eu, 3432u);
    set16(REC6 + 0x1F4u, 3432u);
    memset(at(BLOCK_STOCK), 0x11, 16u);
    memset(at(BLOCK_OPEN), 0x22, 16u);
    memcpy(at(REC6 + 0x202u), at(BLOCK_STOCK), 16u);
    memcpy(at(REC4 + 0x202u), at(BLOCK_STOCK), 16u);
    publish_default_policy();
}

static void test_plan_record(void) {
    /* The 6K fix only ever touches the fixed 6K record. */
    uint8_t record[0x240];
    memset(record, 0, sizeof(record));
    assert(!fx_z63_opengate_fix_plan_record((uintptr_t)record, BLOCK_STOCK, BLOCK_OPEN, 6u));
    reset();
    assert(fx_z63_opengate_fix_plan_record(REC6, BLOCK_STOCK, BLOCK_OPEN, 6u));
    assert(stock16(REC6 + 2u) == 4040u && stock16(REC6 + 0x19Eu) == 4040u &&
           stock16(REC6 + 0x1F4u) == 4040u);
    assert(memcmp(at(REC6 + 0x202u), at(BLOCK_OPEN), 16u) == 0);
    /* A foreign value in any patched field leaves the record alone. */
    reset();
    set16(REC6 + 0x19Eu, 777u);
    assert(!fx_z63_opengate_fix_plan_record(REC6, BLOCK_STOCK, BLOCK_OPEN, 6u));
    assert(stock16(REC6 + 2u) == 3432u);
    /* 4K: only the block moves; the row fields are og_sync table words. */
    reset();
    assert(fx_z63_opengate_fix_plan_record(REC4, BLOCK_STOCK, BLOCK_OPEN, 4u));
    assert(stock16(REC4 + 2u) == 3432u && stock16(REC4 + 0x19Eu) == 3432u &&
           stock16(REC4 + 0x1F4u) == 2288u);
    assert(memcmp(at(REC4 + 0x202u), at(BLOCK_OPEN), 16u) == 0);
    set16(REC4 + 0x202u, 0x5555u);
    assert(!fx_z63_opengate_fix_plan_record(REC4, BLOCK_STOCK, BLOCK_OPEN, 4u));
}

static void test_nraw_header(void) {
    uint8_t buf[0x400];
    make_header(buf, 6u, 0);
    assert(fx_z63_opengate_fix_nraw_header((uintptr_t)buf, 6u));
    assert(buf[0x1cu + 15u] == 0x0fu && buf[0x1cu + 16u] == 0xc8u);
    make_header(buf, 4u, 0);
    assert(fx_z63_opengate_fix_nraw_header((uintptr_t)buf, 4u));
    assert(buf[0x1cu + 15u] == 0x0au && buf[0x1cu + 16u] == 0x84u);
    assert(buf[0x1cu + 17u + 13u] == 6u && buf[0x1cu + 17u + 14u] == 6u);
    assert((uint16_t)(buf[85u + 6u] | ((uint16_t)buf[85u + 7u] << 8)) == 2688u);
    make_header(buf, 4u, 1);
    assert(!fx_z63_opengate_fix_nraw_header((uintptr_t)buf, 4u));
}

static void test_frame_adapters(void) {
    allow_row = 1;
    row_state_called = 0;
    assert(fx_z63_frame_row_state(0u, 70u, 1u, 0u, 0u, 0u, 0u, 0u) == 7u);
    assert(row_state_called == 1 && got_row_state == 0u);
    allow_row = 0;
    assert(fx_z63_frame_row_state(0u, 70u, 1u, 0u, 0u, 0u, 0u, 0u) == 7u);
    assert(got_row_state == 1u);
    map_called = 0;
    assert(fx_z63_frame_cursor(0u, 0x3203u, 0u, 0u, 0u, 0u, 0u, 0u) == 11u);
    assert(map_called == 1 && got_cursor_id == 0x3192u);
    /* The stock rows stay hidden unless the feature and master allow them. */
    opengate_enabled = 0;
    assert(!fx_z63_item51_opengate_row_allowed(&host_port, 6u, 0x3192u));
    assert(!fx_z63_item51_choose_opengate_row(&host_port, 6u, 0x3192u));
    (void)fx_z63_frame_select(0u, 127u, 24u, 0x3192u, ~0u, 0u, 0u, 0u);
    opengate_enabled = 1;
}

static void test_plan_kind_rule(void) {
    reset();
    assert(fx_z63_opengate_plan_kind() == 0u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_plan_kind() == 0u);            /* movie word 0 */
    set32(MOVIE_WORD, 1u);
    assert(fx_z63_opengate_plan_kind() == FX_Z63_NRAW_OPENGATE_6K);
    set32(MOVIE_WORD, 0u);
    set32(PIPE_STATE, 2u);
    set32(PIPE_CLASS, 5u);
    assert(fx_z63_opengate_plan_kind() == 0u);            /* photo live view */
    set32(PIPE_CLASS, 7u);
    assert(fx_z63_opengate_plan_kind() == FX_Z63_NRAW_OPENGATE_6K);  /* movie live view keeps it */
    set32(PIPE_STATE, 0u);
    assert(fx_z63_opengate_plan_kind() == 0u);
}

static void test_sync(void) {
    reset();
    assert(tables_are(STOCK_ROWS));
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    assert(tables_are(OPEN6));
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_4K));
    assert(tables_are(OPEN4));
    assert(fx_z63_opengate_sync(0u));
    assert(tables_are(STOCK_ROWS));
    /* A word holding neither value is FOREIGN: the whole set goes to stock. */
    set16(TABLE_AT[5], 1234u);
    assert(!fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    assert(stock16(TABLE_AT[0]) == 3432u);
    assert(stock16(TABLE_AT[6]) == 3402u);
    assert(stock16(TABLE_AT[5]) == 1234u);
    set16(TABLE_AT[5], 3432u);
    assert(fx_z63_opengate_sync(0u));
}

static void test_value(void) {
    reset();
    assert(fx_z63_opengate_value(3432u, 4040u, 6u) == 3432u);    /* no latch */
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_value(3432u, 4040u, 6u) == 3432u);    /* movie word 0 */
    set32(MOVIE_WORD, 1u);
    assert(fx_z63_opengate_value(3432u, 4040u, 6u) == 4040u);
    assert(fx_z63_opengate_value(3432u, 4040u, 0u) == 4040u);
    assert(fx_z63_opengate_value(3432u, 4040u, 4u) == 3432u);    /* 4K site */
    set_latch(FX_Z63_NRAW_OPENGATE_4K, 1u);
    assert(fx_z63_opengate_value(2288u, 2692u, 4u) == 2692u);
    assert(fx_z63_opengate_value(3402u, 4032u, 6u) == 3402u);
}

static void test_replan_raise_lower(void) {
    reset();
    set32(MOVIE_WORD, 1u);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, FX_Z63_OPENGATE_FILE_NRAW, FX_Z63_NRAW_OPENGATE_6K, FX_Z63_NRAW_RATE_25));
    stock_slots(6u, FX_Z63_NRAW_RATE_25);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == FX_Z63_NRAW_OPENGATE_6K && plan_mode() == 1u);
    assert(tables_are(OPEN6));
    /* The slots no longer name the choice: the next re-plan lowers. */
    stock_slots(6u, FX_Z63_NRAW_RATE_59_94);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == 0u && plan_mode() == 1u);
    assert(tables_are(STOCK_ROWS));
    /* Recording: nothing is read or stored. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    set32(MOVIE_WORK, 1u);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, FX_Z63_OPENGATE_FILE_NRAW, FX_Z63_NRAW_OPENGATE_4K, FX_Z63_NRAW_RATE_30));
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == FX_Z63_NRAW_OPENGATE_6K && tables_are(OPEN6));
    /* Card pulled in running movie live view: the lowering form. */
    set32(MOVIE_WORK, 0u);
    set32(MOVIE_WORD, 0u);
    set32(PIPE_STATE, 2u);
    set32(PIPE_CLASS, 7u);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == 0u && plan_mode() == 0u);
    assert(tables_are(STOCK_ROWS));
}

static void test_plan_postfix(void) {
    reset();
    set32(MOVIE_WORD, 1u);
    plan_spec[0] = 5u; plan_spec[1] = 4u;
    /* A 6K plan with no latch leaves the record stock. */
    assert(fx_z63_opengate_plan(0u, 0u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u) == REC6);
    assert(stock16(REC6 + 2u) == 3432u);
    /* The latch is applied to the record stock just rewrote. */
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_plan(0u, 0u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u) == REC6);
    assert(stock16(REC6 + 2u) == 4040u && stock16(REC6 + 0x1F4u) == 4040u);
    assert(memcmp(at(REC6 + 0x202u), at(BLOCK_OPEN), 16u) == 0);
    /* A slot change leaves the record stock: the next re-plan decides. */
    stock_slots(6u, FX_Z63_NRAW_RATE_59_94);
    assert(fx_z63_opengate_plan(0u, 0u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u) == REC6);
    assert(stock16(REC6 + 2u) == 3432u);
    /* 4K: only the block moves; the record's rows are table words. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_4K, 1u);
    stock_slots(4u, FX_Z63_NRAW_RATE_30);
    plan_spec[0] = 11u; plan_spec[1] = 4u;
    assert(fx_z63_opengate_plan(0u, 0u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u) == REC4);
    assert(memcmp(at(REC4 + 0x202u), at(BLOCK_OPEN), 16u) == 0);
    assert(tables_are(OPEN4));
    /* No hold and a photo plan: the plan mode goes off and the tables go stock. */
    set32(MOVIE_WORD, 0u);
    plan_spec[0] = 0u; plan_spec[1] = 0u;
    (void)fx_z63_opengate_plan(0u, 1u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u);
    assert(plan_mode() == 0u);
    assert(tables_are(STOCK_ROWS));
}

static void test_consumers(void) {
    uint16_t dims[2];
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    plan_spec[0] = 5u; plan_spec[1] = 4u;
    /* Another core's stock store lands between the post-fix and the read:
     * the dims query's output is fixed after the call. */
    set16(REC6 + 0x19Eu, 3432u);
    assert(fx_z63_opengate_dims((uintptr_t)plan_spec, (uintptr_t)dims, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(dims[0] == 6064u && dims[1] == 4040u);
    /* Without the latch the stock rows are handed on unchanged. */
    set_latch(0u, 0u);
    set16(REC6 + 0x19Eu, 3432u);
    (void)fx_z63_opengate_dims((uintptr_t)plan_spec, (uintptr_t)dims, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(dims[1] == 3432u);
    /* A 4K plan never gets the 6K dims fix. */
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    plan_spec[0] = 11u;
    set16(REC6 + 0x19Eu, 3432u);
    (void)fx_z63_opengate_dims((uintptr_t)plan_spec, (uintptr_t)dims, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(dims[1] == 3432u);
    /* Sensor copy: both copies of the record are fixed after the memcpy. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    memcpy(at(SENS_COPY1), at(REC6), 0x1Cu);
    (void)fx_z63_opengate_sens(SENS_COPY2, REC6 + 0x19Cu, 0x78u, 0u, 0u, 0u, 0u, 0u);
    assert(stock16(SENS_COPY2 + 2u) == 4040u && stock16(SENS_COPY2 + 0x58u) == 4040u);
    assert(memcmp(at(SENS_COPY2 + 0x66u), at(BLOCK_OPEN), 16u) == 0);
    assert(stock16(SENS_COPY1 + 2u) == 4040u);
    /* A foreign value in any patched field leaves both copies alone. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    set16(REC6 + 0x1F4u, 777u);
    memcpy(at(SENS_COPY1), at(REC6), 0x1Cu);
    (void)fx_z63_opengate_sens(SENS_COPY2, REC6 + 0x19Cu, 0x78u, 0u, 0u, 0u, 0u, 0u);
    assert(stock16(SENS_COPY2 + 2u) == 3432u && stock16(SENS_COPY2 + 0x58u) == 777u);
    /* 4K: only the block of the second copy moves. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_4K, 1u);
    stock_slots(4u, FX_Z63_NRAW_RATE_30);
    (void)fx_z63_opengate_sens(SENS_COPY2, REC4 + 0x19Cu, 0x78u, 0u, 0u, 0u, 0u, 0u);
    assert(memcmp(at(SENS_COPY2 + 0x66u), at(BLOCK_OPEN), 16u) == 0);
    /* Without the latch the copies stay what stock made. */
    reset();
    set32(MOVIE_WORD, 1u);
    (void)fx_z63_opengate_sens(SENS_COPY2, REC6 + 0x19Cu, 0x78u, 0u, 0u, 0u, 0u, 0u);
    assert(stock16(SENS_COPY2 + 2u) == 3432u);
    assert(memcmp(at(SENS_COPY2 + 0x66u), at(BLOCK_STOCK), 16u) == 0);
}

static void test_leaf_adapters(void) {
    uint8_t in[0x30], out[4];
    reset();
    set32(MOVIE_WORD, 1u);
    memset(in, 0, sizeof(in));
    put_le32(in + 4u, 3u);      /* +4 */
    put_le32(in + 0x14u, 1u);   /* +0x14 */
    put_le32(in + 0x20u, 4u);   /* +0x20 (the 4K pair) */
    put_le32(in + 0x24u, 3u);   /* +0x24 */
    /* Without a latch every leaf is stock. */
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_eb40((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 4040u && peek16(out + 2u) == 2288u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ec38((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 4032u && peek16(out + 2u) == 2268u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ebc0((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 4040u && peek16(out + 2u) == 2276u);
    /* 4K latch. */
    set_latch(FX_Z63_NRAW_OPENGATE_4K, 1u);
    stock_slots(4u, FX_Z63_NRAW_RATE_30);
    assert(fx_z63_opengate_leaf_eb40((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out + 2u) == 2692u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ebc0((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 4040u && peek16(out + 2u) == 2692u);
    assert(fx_z63_opengate_leaf_ec38((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 4032u && peek16(out + 2u) == 2688u);
    /* +0x1C == 1 narrows the width: 3466, rows still 2688. */
    put_le32(in + 0x1Cu, 1u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ec38((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 3466u && peek16(out + 2u) == 2688u);
    put_le32(in + 0x1Cu, 0u);
    /* 6K latch: the coded pair becomes 4040. */
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    stock_slots(6u, FX_Z63_NRAW_RATE_30);
    put_le32(in + 0x20u, 0u);                             /* +0x20 != 4: the 6K pair */
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ebc0((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 6060u && peek16(out + 2u) == 4040u);
    /* ee00: the size-class-7 path. */
    put_le32(in + 0x24u, 5u);                             /* outside 3..4 */
    put_le32(in + 0xCu, 4u);
    put_le32(in + 0x2Cu, 1u);                             /* +0x2C != 0 and +0x20 == 2: selector 7 */
    put_le32(in + 0x20u, 2u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ee00((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 6048u && peek16(out + 2u) == 4032u);
    /* +0x28 set with +0x2C clear selects class 1: stock rows stay. */
    put_le32(in + 0x2Cu, 0u);
    in[0x28] = 1u;
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ee00((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out + 2u) == 2160u);
    /* +0x2C clear and +0x28 clear: the selector is +0x20 (1: class 1), not 7;
     * its rows stay stock. */
    in[0x28] = 0u;
    put_le32(in + 0x20u, 1u);
    memset(out, 0, sizeof(out));
    (void)fx_z63_opengate_leaf_ee00((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(peek16(out + 2u) == 2160u);
    /* Classifier: every type-5 movie mode (10, and 11/12/13 for in[4] 4..6)
     * gives sensor mode 8 under the latch. */
    in[0] = 5u; in[1] = 0u; in[2] = 0u; in[3] = 0u;
    put_le32(in + 4u, 7u);                                /* +4 */
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    put_le32(in + 4u, 4u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    put_le32(in + 4u, 5u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    put_le32(in + 4u, 6u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    put_le32(in, 0u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 3u); /* not the movie path */
    put_le32(in, 5u);
    set_latch(0u, 0u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 13u);
    put_le32(in + 4u, 7u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 10u);
}

static void test_opengate_diag(void) {
    reset();
    set32(MOVIE_WORD, 1u);
    set32(PIPE_STATE, 2u);
    set32(PIPE_CLASS, 7u);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, FX_Z63_OPENGATE_FILE_NRAW,
                                                  FX_Z63_NRAW_OPENGATE_6K,
                                                  FX_Z63_NRAW_RATE_30));
    stock_slots(6u, FX_Z63_NRAW_RATE_30);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    FxZ63OpenGateDiag d, before;
    fx_z63_opengate_diag(&d);
    assert(d.policy_ready == 1u && d.policy_revision != 0u);
    assert(d.latch == FX_Z63_NRAW_OPENGATE_6K && d.latch_file == FX_Z63_OPENGATE_FILE_NRAW);
    assert(d.plan_mode == 1u && d.rate == FX_Z63_NRAW_RATE_30);
    assert(d.file_type == 6u && d.size_slot == 6u && d.rate_slot == FX_Z63_NRAW_RATE_30);
    assert(d.movie_word == 1u && d.pipe_state == 2u && d.pipe_class == 7u);
    assert(d.sync[0] == 4040u && d.sync[1] == 4040u && d.sync[5] == 4040u &&
           d.sync[6] == 4032u && d.sync[8] == 2268u);
    assert(d.rec6_w == 6064u && d.rec6_row0 == 3432u);
    before = d;
    uint64_t sig_before = fx_z63_opengate_diag_sig();
    assert(fx_z63_opengate_fix_plan_record(REC6, BLOCK_STOCK, BLOCK_OPEN, 6u));
    uint8_t header[0x400];
    make_header(header, 6u, 0);
    assert(fx_z63_opengate_fix_nraw_header((uintptr_t)header, 6u));
    uint8_t in[0x30];
    memset(in, 0, sizeof(in));
    put_le32(in, 5u);
    put_le32(in + 4u, 5u);
    /* Active latch + type-5 in[4]=5: stock 12 maps to 8 and is captured. */
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    /* An active call with another in[0] is captured separately, not mapped. */
    put_le32(in, 8u);
    put_le32(in + 4u, 8u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 3u);
    fx_z63_opengate_diag(&d);
    assert(d.fix_plan == before.fix_plan + 1u);
    assert(d.fix_header == before.fix_header + 1u);
    assert(d.rec6_row0 == 4040u && d.rec6_row19e == 4040u && d.rec6_row1f4 == 4040u);
    assert(d.rec6_blk0 == 0x2222u);
    assert(d.cls_calls == before.cls_calls + 2u);
    assert(d.cls_type5 == before.cls_type5 + 1u);
    assert(d.cls_active == before.cls_active + 2u);
    assert(d.cls_hits == before.cls_hits + 1u);
    assert(d.cls5_in0 == 5u && d.cls5_in4 == 5u && d.cls5_stock == 12u &&
           d.cls5_out == 8u && d.cls5_hits == before.cls5_hits + 1u);
    assert(d.cls_act_in0 == 8u && d.cls_act_in4 == 8u &&
           d.cls_act_stock == 3u && d.cls_act_out == 3u);
    assert(fx_z63_opengate_diag_sig() != sig_before);
}

/* ProRes Open Gate: file types 4 (422) and 5 (RAW) ride the same geometry
 * latch as N-RAW. Their stock admission words are the ProRes start request;
 * the rate row gets the full height and the sample-description writer sees
 * it for the length of its call only. ProRes RAW 6K 30p stays closed. */
static void test_prores_opengate(void) {
    uint32_t object[0x520u / 4u];
    uint64_t row[3];
    reset();
    set32(MOVIE_WORD, 1u);
    /* Type 4, 6K plan: the stock 422 6K row (5376x3024) becomes 5376x3584. */
    set32(SLOT_FILE_TYPE, 4u);
    set32(PRORES_SIZE, 1u);
    set32(PRORES_RATE, 1u);
    atomic_store_explicit(&host_port.item51.opengate_file_type, 4u, memory_order_release);
    atomic_store_explicit(&host_port.item51.opengate_rate, FX_Z63_NRAW_RATE_30, memory_order_release);
    set_latch(6u, 0u);
    assert(fx_z63_opengate_plan_kind() == 6u);
    assert(fx_z63_opengate_slots_allow(6u));
    row[0] = 5376u | ((uint64_t)3024u << 16);
    row[1] = 30000u | ((uint64_t)1001u << 32);
    row[2] = UINT64_C(0x78000000);
    uint64_t num = 0u, den = 0u;
    assert(fx_z63_opengate_prores_row(row, &num, &den) == 1);
    assert(num == 3584u && den == 3024u);
    assert((uint16_t)(row[0] >> 16) == 3584u && (uint16_t)row[0] == 5376u);
    /* A row that is not the plan's stock 16:9 row is left alone. */
    row[0] = 3840u | ((uint64_t)2160u << 16);
    assert(fx_z63_opengate_prores_row(row, &num, &den) == 0);
    assert((uint16_t)(row[0] >> 16) == 2160u);
    /* The 4K plan maps the 422 4K row 3840x2160 -> 3840x2560. */
    set_latch(4u, 0u);
    assert(fx_z63_opengate_plan_kind() == 4u && fx_z63_opengate_slots_allow(4u));
    assert(fx_z63_opengate_prores_row(row, &num, &den) == 1 && num == 2560u);
    /* Admission words outside stock's ProRes 422 range (1..3) refuse. */
    set32(PRORES_SIZE, 5u);
    assert(!fx_z63_opengate_slots_allow(4u));
    set32(PRORES_SIZE, 1u);
    /* A latch raised for ProRes does not follow the N-RAW file type. */
    set32(SLOT_FILE_TYPE, 6u);
    assert(fx_z63_opengate_plan_kind() == 0u);
    /* Sample-description writer: sees 2560 while it runs, object restored. */
    set32(SLOT_FILE_TYPE, 4u);
    memset(object, 0, sizeof(object));
    object[0x518u / 4u] = 3840u;
    object[0x51cu / 4u] = 2160u;
    container_calls = 0u;
    assert(fx_z63_opengate_prores_container((uintptr_t)object, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 7u);
    assert(container_calls == 1u && container_height_seen == 2560u);
    assert(object[0x51cu / 4u] == 2160u);
    /* A foreign object height is never rewritten. */
    object[0x51cu / 4u] = 2161u;
    (void)fx_z63_opengate_prores_container((uintptr_t)object, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(container_height_seen == 2161u && object[0x51cu / 4u] == 2161u);
    /* Type 5, ProRes RAW: admission words 3..5; 6K 30p is closed by the rate
     * policy, 6K 25p and the 4K rows open. */
    set32(SLOT_FILE_TYPE, 5u);
    set32(PRORES_SIZE, 3u);
    set32(PRORES_RATE, 3u);
    atomic_store_explicit(&host_port.item51.opengate_file_type, 5u, memory_order_release);
    set_latch(6u, 0u);
    assert(fx_z63_opengate_plan_kind() == 6u);
    assert(!fx_z63_opengate_slots_allow(6u));
    assert(!fx_z63_item51_opengate_rate_allowed(5u, 6u, FX_Z63_NRAW_RATE_30));
    atomic_store_explicit(&host_port.item51.opengate_rate, FX_Z63_NRAW_RATE_25, memory_order_release);
    assert(fx_z63_opengate_slots_allow(6u));
    row[0] = 6060u | ((uint64_t)3410u << 16);
    assert(fx_z63_opengate_prores_row(row, &num, &den) == 1 && num == 4040u && den == 3410u);
    set32(PRORES_SIZE, 4u);
    set_latch(4u, 0u);
    atomic_store_explicit(&host_port.item51.opengate_rate, FX_Z63_NRAW_RATE_30, memory_order_release);
    row[0] = 4040u | ((uint64_t)2276u << 16);
    assert(fx_z63_opengate_prores_row(row, &num, &den) == 1 && num == 2692u);
    set32(PRORES_RATE, 6u);
    assert(!fx_z63_opengate_slots_allow(4u));
    /* No plan: the stock row is untouched. */
    set_latch(0u, 0u);
    row[0] = 6060u | ((uint64_t)3410u << 16);
    assert(fx_z63_opengate_prores_row(row, &num, &den) == 0);
    assert((uint16_t)(row[0] >> 16) == 3410u);
}

/* The H.265 3:2 session (3840 x 2560 from the 6064 x 4040 readout): every
 * 4040-row adapter acts on fx_z63_record_h265_active() alone, with no N-RAW
 * latch, and leaves anything that is not the known stock value alone. */
static void test_h265_geometry(void) {
    uint8_t in[0x30], out[4];
    uint16_t dims[2];
    /* Plan: path 6 (the UHD movie plan) gets the 6K rows and the open block. */
    reset();
    plan_spec[0] = 6u; plan_spec[1] = 4u;
    assert(fx_z63_opengate_plan(0u, 0x11u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u) == REC6);
    assert(stock16(REC6 + 2u) == 3432u && memcmp(at(REC6 + 0x202u), at(BLOCK_STOCK), 16u) == 0);
    h265_active = 1;
    assert(fx_z63_opengate_plan(0u, 0x11u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u) == REC6);
    assert(stock16(REC6 + 2u) == 4040u && stock16(REC6 + 0x19Eu) == 4040u &&
           stock16(REC6 + 0x1F4u) == 4040u);
    assert(memcmp(at(REC6 + 0x202u), at(BLOCK_OPEN), 16u) == 0);
    /* A plan the post-fix does not own (path 11: the 4K record) is left stock. */
    plan_spec[0] = 11u;
    (void)fx_z63_opengate_plan(0u, 0x11u, (uintptr_t)plan_spec, 0u, 0u, 0u, 0u, 0u);
    assert(memcmp(at(REC4 + 0x202u), at(BLOCK_STOCK), 16u) == 0);
    /* The session never latches the N-RAW plan kind. */
    assert(latch() == 0u && plan_mode() == 0u);
    /* Dims query. */
    plan_spec[0] = 6u;
    set16(REC6 + 0x19Eu, 3432u);
    assert(fx_z63_opengate_dims((uintptr_t)plan_spec, (uintptr_t)dims, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(dims[0] == 6064u && dims[1] == 4040u);
    /* Sensor copy: both copies of the record are fixed after the memcpy. */
    memcpy(at(SENS_COPY1), at(REC6), 0x1Cu);
    (void)fx_z63_opengate_sens(SENS_COPY2, REC6 + 0x19Cu, 0x78u, 0u, 0u, 0u, 0u, 0u);
    assert(stock16(SENS_COPY2 + 2u) == 4040u && stock16(SENS_COPY2 + 0x58u) == 4040u);
    assert(memcmp(at(SENS_COPY2 + 0x66u), at(BLOCK_OPEN), 16u) == 0);
    assert(stock16(SENS_COPY1 + 2u) == 4040u);
    /* A foreign value in any patched field leaves both copies alone. */
    reset();
    h265_active = 1;
    set16(REC6 + 0x1F4u, 777u);
    memcpy(at(SENS_COPY1), at(REC6), 0x1Cu);
    (void)fx_z63_opengate_sens(SENS_COPY2, REC6 + 0x19Cu, 0x78u, 0u, 0u, 0u, 0u, 0u);
    assert(stock16(SENS_COPY2 + 2u) == 3432u && stock16(SENS_COPY2 + 0x58u) == 777u);
    assert(memcmp(at(SENS_COPY2 + 0x66u), at(BLOCK_STOCK), 16u) == 0);
    /* Leaves: the fall-back pair {6064, 3432} becomes 4040 rows in the session. */
    memset(in, 0, sizeof(in));
    put_le32(in + 4u, 3u);
    assert(fx_z63_opengate_leaf_eb40((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 6064u && peek16(out + 2u) == 4040u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ebc0((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 6064u && peek16(out + 2u) == 4040u);
    /* The fixed 4K path (+0x14 == 1, +0x24 in 3..4, +0x20 == 4) keeps its rows. */
    put_le32(in + 0x14u, 1u);
    put_le32(in + 0x24u, 3u);
    put_le32(in + 0x20u, 4u);
    (void)fx_z63_opengate_leaf_eb40((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(peek16(out) == 4040u && peek16(out + 2u) == 2288u);
    /* ee00: the selector-2 window {5760, 3240} becomes the 3:2 window of the
     * same width. */
    put_le32(in + 0x24u, 5u);                            /* outside 3..4 */
    put_le32(in + 0xcu, 4u);
    put_le32(in + 0x20u, 1u);                            /* +0x2C set: 1 -> selector 2 */
    put_le32(in + 0x2cu, 1u);
    memset(out, 0, sizeof(out));
    assert(fx_z63_opengate_leaf_ee00((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(peek16(out) == 5760u && peek16(out + 2u) == 3840u);
    /* The selector-7 path (N-RAW 6K's) keeps its stock rows in this session. */
    put_le32(in + 0x20u, 2u);                            /* 2 -> selector 7 */
    memset(out, 0, sizeof(out));
    (void)fx_z63_opengate_leaf_ee00((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(peek16(out) == 6048u && peek16(out + 2u) == 3402u);
    /* +0x1C == 1 is not the 3:2 window. */
    put_le32(in + 0x20u, 1u);
    put_le32(in + 0x1cu, 1u);
    (void)fx_z63_opengate_leaf_ee00((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(peek16(out + 2u) == 3240u);
    /* Classifier: the type-5 movie path gives sensor mode 8, not 10. */
    in[0] = 5u; in[1] = 0u; in[2] = 0u; in[3] = 0u;
    put_le32(in + 4u, 7u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    put_le32(in + 4u, 5u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 8u);
    /* Without the session every adapter is stock. */
    h265_active = 0;
    put_le32(in + 4u, 7u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 10u);
    put_le32(in + 4u, 5u);
    assert(fx_z63_opengate_classify((uintptr_t)in, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 12u);
    memset(out, 0, sizeof(out));
    (void)fx_z63_opengate_leaf_ebc0((uintptr_t)in, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(peek16(out + 2u) == 3432u);
    set16(REC6 + 0x19Eu, 3432u);
    (void)fx_z63_opengate_dims((uintptr_t)plan_spec, (uintptr_t)dims, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(dims[1] == 3432u);
}

/* Anti-hang reconciliation (#22 geometry latch x #31 H.265 session): the live
 * view re-plan is the path the real-camera freeze was traced to (menu exit
 * back into LV). An H.265 3:2 session must never raise, lower or re-table
 * the N-RAW latch; without a session the re-plan still follows the stock
 * slots so a stale latch cannot outlive the file type it was raised for. */
static void test_nraw_opengate_replan_guard(void) {
    /* H.265 session: the N-RAW choice and slots are live, yet the re-plan
     * reads nothing, stores nothing and leaves the tables stock. */
    reset();
    set32(MOVIE_WORD, 1u);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, FX_Z63_OPENGATE_FILE_NRAW,
                                                  FX_Z63_NRAW_OPENGATE_6K, FX_Z63_NRAW_RATE_25));
    stock_slots(6u, FX_Z63_NRAW_RATE_25);
    h265_active = 1;
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == 0u && plan_mode() == 0u && tables_are(STOCK_ROWS));
    /* A latch already raised for N-RAW is neither lowered nor re-synced while
     * the H.265 session runs: the session owns its own 4040-row adapters. */
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    set32(MOVIE_WORD, 0u);
    set32(PIPE_STATE, 2u);
    set32(PIPE_CLASS, 7u);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == FX_Z63_NRAW_OPENGATE_6K && plan_mode() == 1u);
    assert(tables_are(OPEN6));
    h265_active = 0;
    /* The same LV-return form without a session lowers the latch and puts
     * the tables back to stock: this is the #22 lowering path. */
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == 0u && plan_mode() == 0u && tables_are(STOCK_ROWS));
    /* Stale latch: raised for N-RAW, the user has left for ProRes 422. The
     * re-plan reads the live file-type slot and lowers (readers then go
     * stock through fx_z63_opengate_plan_kind). */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    set32(SLOT_FILE_TYPE, 4u);
    set32(PRORES_SIZE, 1u);
    set32(PRORES_RATE, 1u);
    atomic_store_explicit(&host_port.item51.opengate_file_type, 4u, memory_order_release);
    atomic_store_explicit(&host_port.item51.opengate_rate, FX_Z63_NRAW_RATE_30,
                          memory_order_release);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, FX_Z63_OPENGATE_FILE_PRORES_422,
                                                  FX_Z63_NRAW_OPENGATE_6K, FX_Z63_NRAW_RATE_30));
    assert(fx_z63_opengate_plan_kind() == FX_Z63_NRAW_OPENGATE_6K);
    set32(SLOT_FILE_TYPE, 6u);
    assert(fx_z63_opengate_plan_kind() == 0u);
    /* A ProRes latch follows the re-plan the same way the N-RAW one does. */
    set32(SLOT_FILE_TYPE, 4u);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == FX_Z63_NRAW_OPENGATE_6K && plan_mode() == 1u && tables_are(OPEN6));
    set32(PRORES_SIZE, 5u); /* outside stock's 422 admission range */
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == 0u && tables_are(STOCK_ROWS));
}

/* AF, zoom, display size and lit points follow the latched N-RAW plan only:
 * every adapter is stock without the latch (photo view, other formats) and
 * for every value that is not the one the latch's rule names. */
static void test_af_open_gate(void) {
    uint32_t req[7], out[7], key = 0x2024u, area = 4u;
    uint16_t bounds[6];
#define AF_GRID_KINDS UINT64_C(0xA02B91E08)
    /* Without a latch every adapter is stock. */
    reset();
    af_stock_calls = 0;
    assert(fx_z63_af_family(10u, 4u, 0u, 0u, 0u, 0u, 0u, 0u) == 3u);
    assert(fx_z63_af_area(1u, (uintptr_t)&key, (uintptr_t)&area, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(area == 4u);
    assert(fx_z63_af_zoom(0x2024u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 4u);
    assert(fx_z63_af_disp(4u, 2u, 0u, 0u, 0u, 0u, 0u, 0u) == (UINT64_C(4) << 32 | 2u));
    assert(fx_z63_af_lit(4u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 4u);
    /* 6K latch: the latched size's plan types give family 0; 4K's do not. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    stock_slots(6u, FX_Z63_NRAW_RATE_30);
    assert(fx_z63_af_family(10u, 4u, 0u, 0u, 0u, 0u, 0u, 0u) == 0u);
    assert(fx_z63_af_family(12u, 4u, 0u, 0u, 0u, 0u, 0u, 0u) == 0u);
    assert(fx_z63_af_family(11u, 4u, 0u, 0u, 0u, 0u, 0u, 0u) == 3u);
    assert(fx_z63_af_family(10u, 5u, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(fx_z63_af_family(9u, 4u, 0u, 0u, 0u, 0u, 0u, 0u) == 3u);
    /* AF area: property 0x2024 reading 4 becomes 0; other keys and areas stay. */
    area = 4u;
    assert(fx_z63_af_area(1u, (uintptr_t)&key, (uintptr_t)&area, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(area == 0u);
    area = 2u;
    (void)fx_z63_af_area(1u, (uintptr_t)&key, (uintptr_t)&area, 0u, 0u, 0u, 0u, 0u);
    assert(area == 2u);
    key = 0x2025u; area = 4u;
    (void)fx_z63_af_area(1u, (uintptr_t)&key, (uintptr_t)&area, 0u, 0u, 0u, 0u, 0u);
    assert(area == 4u);
    key = 0x2024u;
    /* Grid: an area-4 request reads the area-0 record where it exists. */
    memset(req, 0, sizeof(req));
    req[0] = 0xCu; req[2] = 3u; req[3] = 4u;              /* kind 2 via the table */
    set64(AF_GRID_KINDS + 8u * 2u, 2u);
    af_grid_zero_exists = 1;
    assert(fx_z63_af_grid((uintptr_t)req, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(out[0] == 0x11u && req[3] == 4u);
    /* No area-0 record: the area-4 record. */
    af_grid_zero_exists = 0;
    (void)fx_z63_af_grid((uintptr_t)req, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(out[0] == 0x400u);
    /* Kind > 8: stock. Another area: stock. */
    set64(AF_GRID_KINDS + 8u * 2u, 9u);
    af_grid_zero_exists = 1;
    (void)fx_z63_af_grid((uintptr_t)req, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(out[0] == 0x400u);
    set64(AF_GRID_KINDS + 8u * 2u, 2u);
    req[3] = 5u;
    (void)fx_z63_af_grid((uintptr_t)req, (uintptr_t)out, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(out[0] == 0x500u);
    /* Zoom area, display size, lit mode. */
    assert(fx_z63_af_zoom(0x2024u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0u);
    assert(fx_z63_af_zoom(0x2025u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 2u);
    assert(fx_z63_af_disp(4u, 2u, 0u, 0u, 0u, 0u, 0u, 0u) == 2u);
    assert(fx_z63_af_disp(4u, 3u, 0u, 0u, 0u, 0u, 0u, 0u) == (UINT64_C(4) << 32 | 3u));
    assert(fx_z63_af_lit(4u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0u);
    assert(fx_z63_af_lit(4u, 6u, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(fx_z63_af_lit(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    /* Zoom bounds: the rear monitor's 16:9 source rectangle gets full rows;
     * any other rectangle is left as stock wrote it. */
    bounds[0] = 1024u; bounds[1] = 682u; bounds[2] = 0u; bounds[3] = 54u;
    bounds[4] = 1024u; bounds[5] = 630u;
    assert(fx_z63_af_bounds((uintptr_t)bounds, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 7u);
    assert(bounds[3] == 0u && bounds[5] == 682u);
    bounds[3] = 54u; bounds[5] = 630u; bounds[4] = 800u;
    (void)fx_z63_af_bounds((uintptr_t)bounds, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(bounds[3] == 54u && bounds[5] == 630u);
    /* Readiness gone (no movie live view running): the latch is not in force. */
    set32(MOVIE_WORD, 0u);
    assert(fx_z63_af_zoom(0x2024u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 4u);
    assert(fx_z63_af_family(10u, 4u, 0u, 0u, 0u, 0u, 0u, 0u) == 3u);
    (void)af_stock_calls;
}

static void test_policy_lifecycle(void) {
    const uint64_t token = UINT64_C(0x0061000100000001);
    FxPlatformOwner owner;
    memset(&owner, 0, sizeof(owner));
    owner.owner = 0x61u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    FxServiceRequest request;
    FxServiceReply reply;
    FxZ63OpenGatePolicySet set;
    uint64_t cookie = token;

    reset();
    uint32_t revision = fx_z63_opengate_policy_revision(&host_port);
    assert(revision == 1u);
    memset(&set, 0, sizeof(set));
    set.expected_revision = revision - 1u;
    memset(&request, 0, sizeof(request));
    request.arg[2] = FX_Z63_OPENGATE_POLICY;
    request.bytes = (uint32_t)sizeof(set);
    memcpy(request.data, &set, sizeof(set));
    memset(&reply, 0, sizeof(reply));
    assert(fx_z63_opengate_resource(FX_RESOURCE_CALL, &owner, token, &cookie, &request,
                                    &reply) == FX_STALE);
    set.expected_revision = revision;
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_opengate_resource(FX_RESOURCE_CALL, &owner, token, &cookie, &request,
                                    &reply) == FX_ARGUMENT);
    assert(fx_z63_opengate_policy_revision(&host_port) == revision);
    assert(fx_z63_opengate_resource(FX_RESOURCE_DETACH, &owner, token + 1u, &cookie,
                                    0, 0) == FX_STALE);

    /* Idle detach restores the stock geometry and drops the policy while
     * keeping the revision, so a later publisher must still match it. */
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    assert(fx_z63_opengate_plan_kind() == FX_Z63_NRAW_OPENGATE_6K);
    assert(fx_z63_opengate_resource(FX_RESOURCE_DETACH, &owner, token, &cookie,
                                    0, 0) == FX_OK);
    assert(latch() == 0u && plan_mode() == 0u && tables_are(STOCK_ROWS));
    assert(fx_z63_opengate_plan_kind() == 0u);
    assert(fx_z63_opengate_slots_allow(FX_Z63_NRAW_OPENGATE_6K) == 0);
    assert(fx_z63_opengate_policy_revision(&host_port) == revision);

    /* Busy detach fails closed immediately and defers stock restore until
     * the movie words are clear. */
    reset();
    set32(MOVIE_WORD, 1u);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    assert(fx_z63_opengate_sync(FX_Z63_NRAW_OPENGATE_6K));
    set32(MOVIE_WORK, 1u);
    cookie = token;
    assert(fx_z63_opengate_resource(FX_RESOURCE_DETACH, &owner, token, &cookie,
                                    0, 0) == FX_OK);
    assert(fx_z63_opengate_plan_kind() == 0u);
    assert(tables_are(OPEN6));
    set32(MOVIE_WORK, 0u);
    assert(fx_z63_opengate_replan(0x55u, 0x11u, 0u, 0u, 0u, 0u, 0u, 0x77u) == 0x1234u);
    assert(latch() == 0u && plan_mode() == 0u && tables_are(STOCK_ROWS));
    assert(fx_z63_opengate_plan_kind() == 0u);

    /* Republishing after detach uses the unchanged revision and works. */
    reset();
    cookie = token;
    assert(fx_z63_opengate_resource(FX_RESOURCE_DETACH, &owner, token, &cookie,
                                    0, 0) == FX_OK);
    revision = fx_z63_opengate_policy_revision(&host_port);
    publish_default_policy();
    assert(fx_z63_opengate_policy_revision(&host_port) == revision + 1u);
}


static void test_ogdump(void) {
    reset();
    atomic_store_explicit(&host_port.maintenance_ticks, 1000u, memory_order_relaxed);
    set16(SENS_COPY1, 6064u);
    set16(SENS_COPY1 + 2u, 3432u);
    set16(SENS_COPY2, 4040u);
    set16(SENS_COPY2 + 2u, 2268u);
    set32(PHOTO_INPUT, 0x1234u);
    set32(PHOTO_STATE, 0x5678u);
    set32(PHOTO_RUNNING, 1u);
    set32(PHOTO_TIER, 2u);
    set32(ENC_RES_BASE, 0x0a0b0c0du);
    set32(ENC_SRC_BASE, 0x01020304u);
    set32(MOVIE_STATE, 0u);
    host_port.precapture.used = 2u;
    host_port.precapture.admitted = 3u;
    host_port.precapture.kept = 4u;
    host_port.precapture.published = 5u;
    host_port.precapture.refused = 6u;
    host_port.precapture.last_refused = 7u;

    uint32_t why = 0xffffffffu;
    assert(fx_z63_opengate_dump_validate(&why) == 1u && why == 0u);
    uint32_t gen = fx_z63_opengate_dump_generation();
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_IDLE);
    assert(fx_z63_opengate_dump_generation() >= gen);
    FxZ63OpenGateSnapshot snap;
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_IDLE, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.magic == 0x4E53474Fu && snap.version == FX_Z63_OGDUMP_VERSION);
    assert(snap.kind == FX_Z63_OG_SNAP_IDLE && snap.trigger == FX_Z63_OG_SAMPLE_IDLE);
    assert(snap.capture_tick == 1000u && snap.flags == FX_Z63_OG_SNAP_FLAG_RECORD_VALID);
    assert(snap.policy_ready == 1u && snap.policy_revision != 0u);
    assert(snap.file_type == 6u && snap.plan_kind == 0u);
    for (uint32_t i = 0u; i < 10u; ++i) assert(snap.sync[i] == STOCK_ROWS[i]);
    assert(memcmp(snap.rec6, at(REC6), 0x220u) == 0);
    assert(memcmp(snap.rec4, at(REC4), 0x220u) == 0);
    assert(memcmp(snap.sens_copy1, at(SENS_COPY1), 0x80u) == 0);
    assert(memcmp(snap.sens_copy2, at(SENS_COPY2), 0x80u) == 0);
    assert(memcmp(snap.enc_res[0], at(ENC_RES_BASE), 0x470u) == 0);
    assert(memcmp(snap.enc_res[1], at(ENC_RES_BASE + 0x470u), 0x470u) == 0);
    assert(memcmp(snap.enc_src[0], at(ENC_SRC_BASE), 0x220u) == 0);
    assert(memcmp(snap.enc_src[1], at(ENC_SRC_BASE + 0x220u), 0x220u) == 0);
    assert(memcmp(snap.record_head, host_record, 0x40u) == 0);
    assert(memcmp(snap.record_sel, host_record + 0x110840u, 0x40u) == 0);
    assert(memcmp(snap.record_b00, host_record + 0x117b00u, 0x100u) == 0);
    assert(memcmp(snap.record_600, host_record + 0x118600u, 0x100u) == 0);
    assert(memcmp(snap.photo_state_raw, at(0xA03D84F40), 0x40u) == 0);
    assert(memcmp(snap.photo_input_raw, at(0xA03426560), 0x20u) == 0);
    assert(snap.record_sel[0] == 0x40u && snap.record_b00[0x11u] == 4u &&
           snap.record_b00[0x82u] == 0x3au && snap.record_600[0] == 0xf6u);
    assert(snap.photo_release_input == 0x1234u && snap.photo_release_state == 0x5678u &&
           snap.photo_release_tier == 2u && snap.photo_running == 1u);
    assert(snap.pc_used == 2u && snap.pc_admitted == 3u && snap.pc_kept == 4u &&
           snap.pc_published == 5u && snap.pc_refused == 6u && snap.pc_last_refused == 7u);

    /* Burst sample: hot activity blocks idle until 90 ticks have passed. */
    assert(fx_z63_opengate_dump_has_evidence() == 0u);
    uint32_t gen_before_burst = fx_z63_opengate_dump_generation();
    atomic_store_explicit(&host_port.maintenance_ticks, 1200u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_PHOTO_MARK);
    assert(fx_z63_opengate_dump_generation() == gen_before_burst + 1u);
    assert(fx_z63_opengate_dump_has_evidence() == 1u);
    assert(fx_z63_opengate_dump_idle() == 0);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_BURST, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.kind == FX_Z63_OG_SNAP_BURST && snap.trigger == FX_Z63_OG_SAMPLE_PHOTO_MARK);
    assert(snap.capture_tick == 1200u && snap.flags == FX_Z63_OG_SNAP_FLAG_RECORD_VALID);
    atomic_store_explicit(&host_port.maintenance_ticks, 1290u, memory_order_relaxed);
    assert(fx_z63_opengate_dump_idle() == 1);

    /* Open Gate movie sample: active movie + matching latch/type. */
    set32(MOVIE_WORK, 1u);
    set32(MOVIE_WORD, 1u);
    set32(SLOT_FILE_TYPE, FX_Z63_OPENGATE_FILE_NRAW);
    set_latch(FX_Z63_NRAW_OPENGATE_6K, 1u);
    atomic_store_explicit(&host_port.item51.opengate_file_type, FX_Z63_OPENGATE_FILE_NRAW,
                          memory_order_release);
    atomic_store_explicit(&host_port.maintenance_ticks, 2000u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_PLAN);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_OPEN_GATE, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.kind == FX_Z63_OG_SNAP_OPEN_GATE && snap.capture_tick == 2000u);
    assert(snap.movie_work == 1u && snap.latch == FX_Z63_NRAW_OPENGATE_6K &&
           snap.latch_file == FX_Z63_OPENGATE_FILE_NRAW &&
           snap.file_type == FX_Z63_OPENGATE_FILE_NRAW && snap.plan_kind == FX_Z63_NRAW_OPENGATE_6K);

    /* Normal 16:9 movie sample: movie active but latch is cleared. */
    atomic_store_explicit(&host_port.item51.opengate_latch, 0u, memory_order_release);
    atomic_store_explicit(&host_port.maintenance_ticks, 3000u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_CLASSIFY);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_NORMAL_16_9, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.kind == FX_Z63_OG_SNAP_NORMAL_16_9 && snap.trigger == FX_Z63_OG_SAMPLE_CLASSIFY);
    assert(snap.capture_tick == 3000u && snap.movie_work == 1u && snap.latch == 0u);
    uint32_t seq = snap.sequence;

    /* Per-slot throttle: 20 ticks must pass before the same slot updates. */
    atomic_store_explicit(&host_port.maintenance_ticks, 3010u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_CLASSIFY);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_NORMAL_16_9, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.sequence == seq && snap.capture_tick == 3000u);
    atomic_store_explicit(&host_port.maintenance_ticks, 3020u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_CLASSIFY);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_NORMAL_16_9, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.sequence == seq + 1u && snap.capture_tick == 3020u);

    /* Export freeze excludes new samples and rejects a second begin. */
    assert(fx_z63_opengate_dump_begin() == 1);
    atomic_store_explicit(&host_port.maintenance_ticks, 4000u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_PHOTO_MARK);
    assert(fx_z63_opengate_dump_begin() == 0);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_NORMAL_16_9, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.sequence == seq + 1u && snap.capture_tick == 3020u);
    fx_z63_opengate_dump_end();
    set32(MOVIE_WORK, 0u);
    atomic_store_explicit(&host_port.maintenance_ticks, 5000u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_PHOTO_MARK);
    memset(&snap, 0, sizeof(snap));
    assert(fx_z63_opengate_dump_snapshot_read(FX_Z63_OG_SNAP_BURST, 0u,
                                              (uint8_t *)&snap, (uint32_t)sizeof(snap)) ==
           FX_Z63_OGDUMP_SNAPSHOT_BYTES);
    assert(snap.kind == FX_Z63_OG_SNAP_BURST && snap.capture_tick == 5000u);
    uint32_t gen_after_evidence = fx_z63_opengate_dump_generation();
    atomic_store_explicit(&host_port.maintenance_ticks, 6000u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_IDLE);
    assert(fx_z63_opengate_dump_generation() == gen_after_evidence);
    atomic_store_explicit(&host_port.maintenance_ticks, 7000u, memory_order_relaxed);
    fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_IDLE);
    assert(fx_z63_opengate_dump_generation() == gen_after_evidence);

    _Alignas(8) uint8_t header[FX_Z63_OGDUMP_HEADER_BYTES];
    assert(fx_z63_opengate_dump_size() ==
           FX_Z63_OGDUMP_HEADER_BYTES + 4u * FX_Z63_OGDUMP_SNAPSHOT_BYTES +
               FX_Z63_OGDUMP_RECORD_BYTES);
    assert(fx_z63_opengate_dump_header(header, (uint32_t)sizeof(header) - 1u) == 0u);
    assert(fx_z63_opengate_dump_header(header + 1u, (uint32_t)sizeof(header)) == 0u);
    assert(fx_z63_opengate_dump_header(header, (uint32_t)sizeof(header)) ==
           FX_Z63_OGDUMP_HEADER_BYTES);
    FxZ63OgDumpHeader *h = (FxZ63OgDumpHeader *)(void *)header;
    assert(memcmp(h->magic, "OGDUMP01", 8u) == 0);
    assert(h->version == FX_Z63_OGDUMP_VERSION &&
           h->header_bytes == FX_Z63_OGDUMP_HEADER_BYTES &&
           h->snapshot_bytes == FX_Z63_OGDUMP_SNAPSHOT_BYTES &&
           h->snapshot_count == FX_Z63_OGDUMP_SNAPSHOT_COUNT &&
           h->snapshot_offset == FX_Z63_OGDUMP_HEADER_BYTES &&
           h->record_offset == FX_Z63_OGDUMP_HEADER_BYTES +
                                   4u * FX_Z63_OGDUMP_SNAPSHOT_BYTES &&
           h->record_length == FX_Z63_OGDUMP_RECORD_BYTES);
    assert(h->record_valid == 1u && h->record_version == 0x2016u);
    assert(h->lookup_fallback_index == 4 && h->lookup_fallback_value == 0x104u);
    assert(h->lookup_scan_key == 0x63u && h->lookup_scan_index == 71u &&
           h->lookup_scan_value == 3u);
    assert(h->descriptor_id == 0x63u && h->descriptor_offset == 0u &&
           h->descriptor_length == FX_Z63_OGDUMP_RECORD_BYTES &&
           h->descriptor_object_index == 0x2cu);
    assert(h->object_capacity == 0x140000u && h->object_length == FX_Z63_OGDUMP_RECORD_BYTES &&
           h->object_word18 == 1u && h->object_word20 == 0x10000u && h->object_word24 == 1u);
    assert(h->record_ptr_addr == RECORD_PTR_VAR && h->record_ptr_value == 0x47E80000u &&
           h->record_base == 0x47E80000u);
    assert(h->descriptor_entry_addr == RECORD_DESC && h->object_entry_addr == RECORD_OBJECT &&
           h->scan_table_addr == LOOKUP_SCAN && h->fallback_table_addr == LOOKUP_FALLBACK &&
           h->classifier_table_addr == CLASSIFIER_TABLE && h->matrix_table_addr == MATRIX_TABLE);
    assert((h->snapshots_present & 0xfu) == 0xfu && h->sample_total >= 4u);
    assert(memcmp(h->descriptor_entry, at(RECORD_DESC), 0x30u) == 0);
    assert(memcmp(h->object_entry, at(RECORD_OBJECT), 0x28u) == 0);
    assert(memcmp(h->scan_table, at(LOOKUP_SCAN), 0x368u) == 0);
    assert(memcmp(h->fallback_table, at(LOOKUP_FALLBACK), 0x14u) == 0);
    assert(memcmp(h->classifier_table, at(CLASSIFIER_TABLE), 0x4cu) == 0);
    assert(memcmp(h->matrix_table, at(MATRIX_TABLE), 0xc0u) == 0);

    uint8_t buf[0x100];
    assert(fx_z63_opengate_dump_record_read(0u, buf, 64u) == 64u);
    assert(memcmp(buf, host_record, 64u) == 0);
    assert(fx_z63_opengate_dump_record_read(0x117b00u, buf, 0x100u) == 0x100u);
    assert(memcmp(buf, host_record + 0x117b00u, 0x100u) == 0);
    assert(fx_z63_opengate_dump_record_read(FX_Z63_OGDUMP_RECORD_BYTES, buf, 1u) == 0u);
    assert(fx_z63_opengate_dump_record_read(FX_Z63_OGDUMP_RECORD_BYTES - 8u, buf, 16u) == 0u);
    assert(fx_z63_opengate_dump_snapshot_read(4u, 0u, buf, 4u) == 0u);
    assert(fx_z63_opengate_dump_snapshot_read(0u, FX_Z63_OGDUMP_SNAPSHOT_BYTES, buf, 1u) == 0u);
    assert(fx_z63_opengate_dump_snapshot_read(0u, FX_Z63_OGDUMP_SNAPSHOT_BYTES - 4u, buf, 4u) == 4u);

    /* Fail-closed validation: every static/runtime mismatch refuses export. */
    reset();
    atomic_store_explicit(&host_port.maintenance_ticks, 6000u, memory_order_relaxed);
    const uintptr_t desc_cases[] = {0u, 0x10u, 0x18u, 0x24u};
    const uint32_t desc_orig[4] = {0x63u, 0u, FX_Z63_OGDUMP_RECORD_BYTES, 0x2cu};
    const uint32_t desc_bad[4] = {0x64u, 4u, FX_Z63_OGDUMP_RECORD_BYTES + 1u, 0x2du};
    const uint32_t desc_bits[4] = {1u, 2u, 4u, 8u};
    for (uint32_t i = 0u; i < 4u; ++i) {
        set32(RECORD_DESC + desc_cases[i], desc_bad[i]);
        assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & desc_bits[i]) != 0u);
        assert(fx_z63_opengate_dump_header(header, (uint32_t)sizeof(header)) == 0u);
        assert(fx_z63_opengate_dump_record_read(0u, buf, 4u) == 0u);
        set32(RECORD_DESC + desc_cases[i], desc_orig[i]);
        assert(fx_z63_opengate_dump_validate(&why) == 1u && why == 0u);
    }
    set32(RECORD_OBJECT + 0u, 0x47e81000u);
    assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 16u) != 0u);
    set32(RECORD_OBJECT + 0u, 0x47e80000u);
    set32(RECORD_OBJECT + 0x10u, 0x120000u);
    assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 32u) != 0u);
    set32(RECORD_OBJECT + 0x10u, 0x140000u);
    set32(RECORD_OBJECT + 0x14u, FX_Z63_OGDUMP_RECORD_BYTES - 1u);
    assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 32u) != 0u);
    set32(RECORD_OBJECT + 0x14u, FX_Z63_OGDUMP_RECORD_BYTES);
    const uintptr_t obj_cases[] = {0x18u, 0x20u, 0x24u};
    const uint32_t obj_bad[3] = {0u, 0x20000u, 2u};
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t orig = i == 0u ? 1u : i == 1u ? 0x10000u : 1u;
        set32(RECORD_OBJECT + obj_cases[i], obj_bad[i]);
        assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 64u) != 0u);
        set32(RECORD_OBJECT + obj_cases[i], orig);
        assert(fx_z63_opengate_dump_validate(&why) == 1u && why == 0u);
    }
    set64(RECORD_PTR_VAR, UINT64_C(0x47E80004));
    assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 128u) != 0u);
    set64(RECORD_PTR_VAR, UINT64_C(0x47E80000));
    host_record[0] = 0x17u;
    assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 256u) != 0u);
    host_record[0] = 0x16u;
    fx_z63_opengate_host_record = 0;
    assert(fx_z63_opengate_dump_validate(&why) == 0u && (why & 0x4000u) != 0u);
    assert(fx_z63_opengate_dump_header(header, (uint32_t)sizeof(header)) == 0u);
    fx_z63_opengate_host_record = host_record;
    assert(fx_z63_opengate_dump_validate(&why) == 1u && why == 0u);
    assert(fx_z63_opengate_dump_header(header, (uint32_t)sizeof(header)) ==
           FX_Z63_OGDUMP_HEADER_BYTES);
}

int main(void) {
    stock_words = calloc(1u, SPAN_BYTES);
    assert(stock_words);
    host_record = calloc(1u, FX_Z63_OGDUMP_RECORD_BYTES);
    assert(host_record);
    fx_z63_opengate_host_base = (uintptr_t)stock_words;
    fx_z63_opengate_host_record = host_record;
    struct { const char *name; void (*run)(void); } tests[] = {
        {"plan_record", test_plan_record},         {"nraw_header", test_nraw_header},
        {"frame_adapters", test_frame_adapters},   {"plan_kind_rule", test_plan_kind_rule},
        {"sync", test_sync},                       {"value", test_value},
        {"replan_raise_lower", test_replan_raise_lower}, {"plan_postfix", test_plan_postfix},
        {"consumers", test_consumers},             {"leaf_adapters", test_leaf_adapters},
        {"h265_geometry", test_h265_geometry},     {"af_open_gate", test_af_open_gate},
        {"nraw_opengate_replan_guard", test_nraw_opengate_replan_guard},
        {"prores_opengate", test_prores_opengate},
        {"opengate_diag", test_opengate_diag},
        {"ogdump", test_ogdump},
        {"policy_lifecycle", test_policy_lifecycle}};
    for (uint32_t i = 0u; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        current_test = (int)i;
        fprintf(stderr, "test %s\n", tests[i].name);
        tests[i].run();
    }
    free(host_record);
    free(stock_words);
    return 0;
}
