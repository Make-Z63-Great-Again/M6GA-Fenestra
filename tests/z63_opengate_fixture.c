#include "../src/platform/z63_c201/opengate.h"
#include "../src/platform/z63_c201/item51.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
static uint32_t file_type = 6u;
static int allow_row, map_called, row_state_called;
static uint32_t got_row_state, got_cursor_id;
static int opengate_enabled;

static int gate_feature(const z63_fenestra_adapter_t *adapter, const char *feature) {
    (void)adapter;
    return strcmp(feature, "nraw_opengate") != 0 || opengate_enabled;
}

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
uint32_t fx_z63_menu_file_type(void) { return file_type; }
int fx_z63_menu_frame_row_allowed(void *context, uint32_t index) {
    (void)context;
    return allow_row && index == 70u;
}
uint32_t fx_z63_menu_frame_map_id(void *context, uint32_t id) {
    (void)context;
    ++map_called;
    return id == 0x3203u ? 0x3192u : id;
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
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_og_stock_nraw_header(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 9u;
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
    buf[pos + 12u] = 0u;
    buf[pos + 13u] = 0u;
    buf[pos + 14u] = 0u;
    uint16_t stock_rows = (uint16_t)(kind == 6u ? 3410u : 2276u);
    buf[pos + 15u] = (uint8_t)(stock_rows >> 8);
    buf[pos + 16u] = (uint8_t)stock_rows;
    pos += 17u;
    put_be32(buf + pos, 17u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x0190000bu);
    buf[pos + 12u] = 0u;
    buf[pos + 13u] = (uint8_t)(kind == 6u ? 6u : 4u);
    buf[pos + 14u] = (uint8_t)(kind == 6u ? 6u : 4u);
    buf[pos + 15u] = 4u;
    buf[pos + 16u] = corrupt ? 5u : 4u;
    pos += 17u;
    put_be32(buf + pos, 31u);
    memcpy(buf + pos + 4u, "NRMT", 4u);
    put_be32(buf + pos + 8u, 0x02000001u);
    buf[pos + 12u] = 0u;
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

static void test_plan_record(void) {
    uint8_t stock[16], open[16], record[0x240];
    for (uint32_t i = 0u; i < 16u; ++i) {
        stock[i] = (uint8_t)(0x10u + i);
        open[i] = (uint8_t)(0x80u + i);
    }
    memset(record, 0, sizeof(record));
    *(uint16_t *)(void *)(record + 6u) = 6064u;
    *(uint16_t *)(void *)(record + 2u) = 3432u;
    *(uint16_t *)(void *)(record + 0x19eu) = 3432u;
    *(uint16_t *)(void *)(record + 0x1f4u) = 3432u;
    memcpy(record + 0x202u, stock, 16u);
    assert(fx_z63_opengate_fix_plan_record((uintptr_t)record, (uintptr_t)stock,
                                           (uintptr_t)open, 6u));
    assert(*(uint16_t *)(void *)(record + 2u) == 4040u &&
           *(uint16_t *)(void *)(record + 0x19eu) == 4040u &&
           *(uint16_t *)(void *)(record + 0x1f4u) == 4040u &&
           memcmp(record + 0x202u, open, 16u) == 0);
    memset(record, 0, sizeof(record));
    *(uint16_t *)(void *)(record + 2u) = 3432u;
    *(uint16_t *)(void *)(record + 0x19eu) = 3432u;
    *(uint16_t *)(void *)(record + 0x1f4u) = 2288u;
    memcpy(record + 0x202u, stock, 16u);
    assert(fx_z63_opengate_fix_plan_record((uintptr_t)record, (uintptr_t)stock,
                                           (uintptr_t)open, 4u));
    assert(*(uint16_t *)(void *)(record + 2u) == 4038u &&
           *(uint16_t *)(void *)(record + 0x19eu) == 4038u &&
           *(uint16_t *)(void *)(record + 0x1f4u) == 2692u);
    record[0x202u] = 0x55u;
    assert(!fx_z63_opengate_fix_plan_record((uintptr_t)record, (uintptr_t)stock,
                                            (uintptr_t)open, 4u));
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

    memset(&host_port, 0, sizeof(host_port));
    host_port.fenestra_allowed_fn = gate_feature;
    atomic_store_explicit(&host_port.fenestra_gate_enforced, 1u, memory_order_release);
    opengate_enabled = 1;
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_frame_select(0u, 127u, 24u, 0x3192u, ~0u, 0u, 0u, 0u) == 69u);
    uint32_t kind = 0u, rate = 0u;
    assert(!fx_z63_item51_opengate(&host_port, 6u, &kind, &rate));

    uint8_t header[0x400], before[0x400], out[0x30];
    make_header(header, 6u, 0);
    memcpy(before, header, sizeof(header));
    memset(out, 0, sizeof(out));
    *(uint64_t *)(void *)(out + 0x18u) = (uintptr_t)header;
    *(uint32_t *)(void *)(out + 0x20u) = 0x400u;
    atomic_store_explicit(&host_port.item51.opengate_kind,
                          FX_Z63_NRAW_OPENGATE_6K, memory_order_release);
    atomic_store_explicit(&host_port.item51.opengate_rate, 6u, memory_order_release);
    assert(fx_z63_opengate_nraw_header(4u, 0u, 0u, (uintptr_t)out,
                                       0u, 0u, 0u, 0u) == 9u);
    assert(memcmp(header, before, sizeof(header)) == 0);

    opengate_enabled = 0;
    assert(!fx_z63_item51_opengate_row_allowed(&host_port, 6u, 0x3192u));
    assert(!fx_z63_item51_choose_opengate_row(&host_port, 6u, 0x3192u));
    assert(!fx_z63_item51_opengate(&host_port, 6u, &kind, &rate));
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_HIGH));
}

int main(void) {
    test_plan_record();
    test_nraw_header();
    test_frame_adapters();
    return 0;
}
