#define FX_Z63_BLACKLEVEL_HOST 1
#include "../src/platform/z63_c201/blacklevel.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint8_t bl_context[0x190] __attribute__((aligned(8)));
static uint32_t bl_step_value;
static uint8_t bl_skip_value;
uint8_t *fx_test_bl_context = bl_context;
uint32_t *fx_test_bl_step = &bl_step_value;
uint8_t *fx_test_bl_skip = &bl_skip_value;

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
static int bl_feature_enabled;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes);
}
static int host_feature_allowed(const z63_fenestra_adapter_t *adapter, const char *id) {
    (void)adapter;
    return bl_feature_enabled && id && strcmp(id, "black_level") == 0;
}
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    return port == &host_port && host_feature_allowed(&port->fenestra_adapter, id);
}

static uint32_t stock_gain_result, stock_publish_result;
static uint32_t stock_pass_result, stock_dispatch_result;
static uint32_t gain_calls, publish_calls, pass_calls, dispatch_calls, send_calls;
static uint32_t last_gain_type, last_publish_sel, last_publish_flags;
static uint32_t last_dispatch_type;
static uint64_t last_gain_ctx, last_dispatch_ctx;
static uint32_t pass_new_step;
static int pass_changes_step;
static uint32_t last_packet, last_lens_word;
static uint64_t last_packet_addr, last_lens_addr;

uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx) {
    ++gain_calls; last_gain_type = type; last_gain_ctx = ctx;
    return stock_gain_result;
}
uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags) {
    ++publish_calls; last_publish_sel = sel; last_publish_flags = flags;
    return stock_publish_result;
}
uint32_t fx_z63_bl_stock_pass(void) {
    ++pass_calls;
    if (pass_changes_step) bl_step_value = pass_new_step;
    return stock_pass_result;
}
uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx) {
    ++dispatch_calls; last_dispatch_type = type; last_dispatch_ctx = ctx;
    return stock_dispatch_result;
}
uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens) {
    ++send_calls;
    last_packet_addr = bytes;
    last_lens_addr = lens;
    memcpy(&last_packet, (const void *)(uintptr_t)bytes, sizeof(last_packet));
    memcpy(&last_lens_word, (const void *)(uintptr_t)lens, sizeof(last_lens_word));
    return 0u;
}

static void reset_stock(void) {
    stock_gain_result = 0u;
    stock_publish_result = 0u;
    stock_pass_result = 0u;
    stock_dispatch_result = 0u;
    gain_calls = publish_calls = pass_calls = dispatch_calls = send_calls = 0u;
    last_gain_type = last_publish_sel = last_publish_flags = last_dispatch_type = 0u;
    last_gain_ctx = last_dispatch_ctx = 0u;
    pass_new_step = 0u;
    pass_changes_step = 0;
    last_packet = last_lens_word = 0u;
    last_packet_addr = last_lens_addr = 0u;
}

static void reset_all(int master_on) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    bl_feature_enabled = master_on;
    host_port.fenestra_gate_enforced = 1u;
    host_port.fenestra_allowed_fn = host_feature_allowed;
    fx_z63_item51_init(&host_port.item51);
    if (master_on)
        atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    memset(bl_context, 0, sizeof(bl_context));
    *(uint32_t *)(void *)(bl_context + 0x0) = 14u;
    bl_step_value = 0u;
    bl_skip_value = 0u;
    reset_stock();
}

static void expect_one_send(uint32_t packet) {
    assert(send_calls == 1u);
    assert(last_packet == packet);
    assert(last_lens_word == 4u);
    assert(last_packet_addr != 0u && last_lens_addr != 0u);
    assert(last_packet_addr != last_lens_addr);
}

static void test_master_and_stills(void) {
    reset_all(0);
    assert(fx_z63_item51_select_blacklevel(&host_port, 1u) == 0);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 0u);
    assert(fx_z63_blacklevel_gain(7u, (uint64_t)(uintptr_t)bl_context) == 0u);
    assert(gain_calls == 1u && send_calls == 0u);
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(publish_calls == 1u && send_calls == 0u);
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(pass_calls == 1u && send_calls == 0u);
    assert(fx_z63_blacklevel_start(9u, (uint64_t)(uintptr_t)bl_context) == 0u);
    assert(dispatch_calls == 1u && send_calls == 0u);

    reset_all(1);
    assert(fx_z63_item51_select_blacklevel(&host_port, 2u) == 0);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 0u);
    assert(fx_z63_item51_select_blacklevel(&host_port, 1u) == 1);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 1u);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_item51_select_blacklevel(&host_port, 0u) == 0);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    assert(fx_z63_item51_toggle_master(&host_port) == 1);
    assert(fx_z63_item51_master(&host_port.item51) == 0);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 0u);
}

static void test_feature_gate_default_off(void) {
    reset_all(1);
    bl_feature_enabled = 0;
    bl_step_value = 2u;
    pass_changes_step = 1;
    pass_new_step = 0u;
    const uint64_t ctx = (uint64_t)(uintptr_t)bl_context;
    assert(fx_z63_item51_select_blacklevel(&host_port, 1u) == 0);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 0u);
    assert(fx_z63_blacklevel_gain(7u, ctx) == 0u);
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(fx_z63_blacklevel_start(9u, ctx) == 0u);
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    assert(gain_calls == 1u && publish_calls == 1u && pass_calls == 1u);
    assert(dispatch_calls == 2u && send_calls == 0u);

    reset_all(1);
    assert(fx_z63_item51_select_blacklevel(&host_port, 1u) == 1);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 1u);
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    expect_one_send(UINT32_C(0x01302881));
    reset_stock();
    bl_feature_enabled = 0;
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 0u);
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    assert(send_calls == 0u);
}

static void test_gain_fast_packet(void) {
    reset_all(1);
    assert(fx_z63_blacklevel_gain(7u, 0x1234u) == 0u);
    assert(gain_calls == 1u && last_gain_type == 7u && last_gain_ctx == 0x1234u);
    expect_one_send(UINT32_C(0x08302881));
    const uint8_t *bytes = (const uint8_t *)&last_packet;
    assert(bytes[0] == 0x81u && bytes[1] == 0x28u &&
           bytes[2] == 0x30u && bytes[3] == 0x08u);
    assert(fx_z63_blacklevel_gain(0x1au, 0x1234u) == 0u);
    assert(send_calls == 2u);

    reset_stock();
    stock_gain_result = 5u;
    assert(fx_z63_blacklevel_gain(7u, 0x1234u) == 5u);
    assert(gain_calls == 1u && send_calls == 0u);
}

static void test_publish_slow_packet(void) {
    reset_all(1);
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(publish_calls == 1u && last_publish_sel == 1u && last_publish_flags == 0u);
    expect_one_send(UINT32_C(0x01302881));
    const uint8_t *bytes = (const uint8_t *)&last_packet;
    assert(bytes[0] == 0x81u && bytes[1] == 0x28u &&
           bytes[2] == 0x30u && bytes[3] == 0x01u);

    reset_stock();
    assert(fx_z63_blacklevel_publish(1u, 4u) == 0u);
    assert(send_calls == 0u);
    bl_step_value = 2u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(send_calls == 0u);
    bl_step_value = 0u;
    bl_skip_value = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(send_calls == 0u);
    bl_skip_value = 0u;
    *(uint32_t *)(void *)(bl_context + 0x74) = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(send_calls == 0u);
    *(uint32_t *)(void *)(bl_context + 0x74) = 0u;
    *(uint32_t *)(void *)(bl_context + 0x0) = 7u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(send_calls == 0u);
    *(uint32_t *)(void *)(bl_context + 0x0) = 17u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(send_calls == 0u);
    *(uint32_t *)(void *)(bl_context + 0x0) = 14u;
    bl_context[0x188] = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(send_calls == 0u);
    bl_context[0x188] = 0u;
    assert(fx_z63_blacklevel_publish(2u, 0u) == 0u);
    assert(send_calls == 0u);
    stock_publish_result = 3u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 3u);
    assert(send_calls == 0u);
}

static void test_pass_and_start_sequence(void) {
    reset_all(1);
    bl_step_value = 2u;
    pass_changes_step = 1;
    pass_new_step = 0u;
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(pass_calls == 1u);
    expect_one_send(UINT32_C(0x01302881));

    reset_stock();
    bl_step_value = 2u;
    pass_changes_step = 0;
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(send_calls == 0u);
    bl_step_value = 1u;
    pass_changes_step = 1;
    pass_new_step = 0u;
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(send_calls == 0u);
    pass_changes_step = 1;
    pass_new_step = 0u;
    bl_step_value = 2u;
    bl_context[0x188] = 1u;
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(send_calls == 0u);

    reset_all(1);
    const uint64_t ctx = (uint64_t)(uintptr_t)bl_context;
    assert(fx_z63_blacklevel_start(9u, ctx) == 0u);
    assert(dispatch_calls == 1u && last_dispatch_type == 9u && last_dispatch_ctx == ctx);
    expect_one_send(UINT32_C(0x01302881));
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 7u;
    assert(fx_z63_blacklevel_start(9u, ctx) == 0u);
    assert(send_calls == 0u);
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 14u;
    stock_dispatch_result = 7u;
    assert(fx_z63_blacklevel_start(9u, ctx) == 7u);
    assert(send_calls == 0u);
    reset_stock();
    stock_dispatch_result = 0u;
    *(uint32_t *)(void *)(bl_context + 0x0) = 8u;
    assert(fx_z63_blacklevel_start(9u, ctx) == 0u);
    expect_one_send(UINT32_C(0x01302881));
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 16u;
    assert(fx_z63_blacklevel_start(9u, ctx) == 0u);
    expect_one_send(UINT32_C(0x01302881));
}

static void test_capture_optin(void) {
    reset_all(1);
    const uint64_t ctx = (uint64_t)(uintptr_t)bl_context;
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    assert(send_calls == 0u);
    assert(fx_z63_item51_select_blacklevel(&host_port, 1u) == 1);
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    expect_one_send(UINT32_C(0x01302881));
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 17u;
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    assert(send_calls == 0u);
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 14u;
    stock_dispatch_result = 9u;
    assert(fx_z63_blacklevel_capture(9u, ctx) == 9u);
    assert(send_calls == 0u);
    reset_stock();
    stock_dispatch_result = 0u;
    assert(fx_z63_blacklevel_capture(9u, 0u) == 0u);
    assert(send_calls == 0u);
    reset_stock();
    assert(fx_z63_item51_toggle_master(&host_port) == 1);
    assert(fx_z63_item51_blacklevel_stills(&host_port) == 0u);
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    assert(send_calls == 0u);
}

int main(void) {
    test_master_and_stills();
    test_feature_gate_default_off();
    test_gain_fast_packet();
    test_publish_slow_packet();
    test_pass_and_start_sequence();
    test_capture_optin();
    return 0;
}
