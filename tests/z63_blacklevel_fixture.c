#define FX_Z63_BLACKLEVEL_HOST 1

#include "blacklevel_bridge.h"
#include "port.h"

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
static int feature_enabled;
static int menu_page_active;
static uint32_t stock_gain_result, stock_publish_result;
static uint32_t stock_pass_result, stock_dispatch_result;
static uint32_t gain_calls, publish_calls, pass_calls, dispatch_calls, send_calls;
static uint32_t last_packet, last_lens_word;
static uint32_t stock_cs_group, stock_cs_offset;
static uint32_t stock_addable_code, addable_calls;
static uint32_t pass_new_step;
static int pass_changes_step;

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
    return feature_enabled && id && strcmp(id, "black_level") == 0;
}

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    return port == &host_port && host_feature_allowed(&port->fenestra_adapter, id);
}

int fx_z63_menu_blacklevel_page_active(uint64_t window) {
    (void)window;
    return menu_page_active;
}

uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx) {
    (void)type; (void)ctx;
    ++gain_calls;
    return stock_gain_result;
}
uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags) {
    (void)sel; (void)flags;
    ++publish_calls;
    return stock_publish_result;
}
uint32_t fx_z63_bl_stock_pass(void) {
    ++pass_calls;
    if (pass_changes_step) bl_step_value = pass_new_step;
    return stock_pass_result;
}
uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx) {
    (void)type; (void)ctx;
    ++dispatch_calls;
    return stock_dispatch_result;
}
uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens) {
    ++send_calls;
    memcpy(&last_packet, (const void *)(uintptr_t)bytes, sizeof(last_packet));
    memcpy(&last_lens_word, (const void *)(uintptr_t)lens, sizeof(last_lens_word));
    return 0u;
}
uint32_t fx_z63_bl_stock_cs_offset(uint32_t group, uint32_t offset) {
    stock_cs_group = group;
    stock_cs_offset = offset;
    return 0u;
}
uint64_t fx_z63_bl_stock_row_state(uint64_t window, uint32_t index, uint32_t state) {
    (void)window; (void)index;
    return state;
}
void *fx_z63_bl_stock_row_value(uint64_t window, uint32_t id, uint32_t widget) {
    (void)window;
    return (void *)(uintptr_t)(0x10000u + id + widget);
}
uint32_t fx_z63_bl_stock_addable(uint32_t code) {
    ++addable_calls;
    stock_addable_code = code;
    return 1u;
}

static void reset_stock(void) {
    stock_gain_result = 0u;
    stock_publish_result = 0u;
    stock_pass_result = 0u;
    stock_dispatch_result = 0u;
    gain_calls = publish_calls = pass_calls = dispatch_calls = send_calls = 0u;
    last_packet = last_lens_word = 0u;
    stock_cs_group = stock_cs_offset = 0u;
    stock_addable_code = addable_calls = 0u;
    pass_new_step = 0u;
    pass_changes_step = 0;
}

static void reset_all(void) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    feature_enabled = 1;
    menu_page_active = 1;
    host_port.fenestra_gate_enforced = 1u;
    host_port.fenestra_allowed_fn = host_feature_allowed;
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    memset(bl_context, 0, sizeof(bl_context));
    *(uint32_t *)(void *)(bl_context + 0x0) = 14u;
    *(uint8_t *)(void *)(bl_context + 0x188) = 0u;
    *(uint32_t *)(void *)(bl_context + 0x74) = 0u;
    bl_step_value = 0u;
    bl_skip_value = 0u;
    reset_stock();
}

static FxPlatformOwner owner = {
    .owner = 41u, .generation = 1u, .capabilities = FX_SDK_BINDING,
};
static uint64_t session_cookie;

static FxResult bridge_call(uint32_t command, const void *data, uint32_t bytes,
                            FxServiceReply *reply) {
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = command;
    request.bytes = bytes;
    if (bytes) memcpy(request.data, data, bytes);
    memset(reply, 0, sizeof(*reply));
    return fx_z63_blacklevel_resource(FX_RESOURCE_CALL, &owner, session_cookie,
                                      &session_cookie, &request, reply);
}

static FxZ63BlacklevelStatus status_now(void) {
    FxServiceReply reply;
    assert(bridge_call(FX_Z63_BLACKLEVEL_STATUS, 0, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63BlacklevelStatus));
    FxZ63BlacklevelStatus status;
    memcpy(&status, reply.data, sizeof(status));
    return status;
}

static FxZ63BlacklevelSet active_config(uint32_t stills) {
    FxZ63BlacklevelSet set;
    memset(&set, 0, sizeof(set));
    set.revision = status_now().revision;
    set.active = 1u;
    set.mode_first = 8u;
    set.mode_last = 16u;
    set.mode_inhibit_mask = 0xffu;
    set.mode_inhibit_allowed = 0u;
    set.capture_inhibit_mask = 0u;
    set.capture_inhibit_allowed = 0u;
    set.gain_action = FX_Z63_BLACKLEVEL_SEND_FAST;
    set.publish_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.pass_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.start_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.capture_action = stills ? FX_Z63_BLACKLEVEL_SEND_SLOW
                                : FX_Z63_BLACKLEVEL_SEND_NONE;
    set.publish_selector = 1u;
    set.publish_step_blocked = 2u;
    set.publish_flags_mask = 4u;
    set.publish_flags_blocked = 4u;
    set.publish_skip_mask = 1u;
    set.publish_skip_blocked = 1u;
    set.publish_aux_mask = 0xffffffffu;
    set.publish_aux_blocked = 1u;
    set.pass_step_before = 2u;
    set.pass_step_after = 0u;
    set.fast_packet = UINT32_C(0x08302881);
    set.slow_packet = UINT32_C(0x01302881);
    set.lens_word = UINT32_C(0x00000004);
    set.row_hide_limit = 97u;
    set.row_value_id = 0x3487u;
    set.row_value_widget = 0x4dc0u;
    set.offset_group = 3u;
    set.offset_from = 2u;
    set.offset_to = 1u;
    set.blocked_code = 0x4033u;
    return set;
}

static void expect_send(uint32_t packet) {
    assert(send_calls == 1u);
    assert(last_packet == packet);
    assert(last_lens_word == 4u);
}

static void attach_owner(void) {
    memset(&owner, 0, sizeof(owner));
    owner.owner = 41u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    session_cookie = 0u;
    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    assert(fx_z63_blacklevel_resource(FX_RESOURCE_ATTACH, &owner, 0x1111u,
                                      &session_cookie, &request, &reply) == FX_OK);
}

static void detach_owner(void) {
    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    assert(fx_z63_blacklevel_resource(FX_RESOURCE_DETACH, &owner, session_cookie,
                                      &session_cookie, &request, &reply) == FX_OK);
    assert(session_cookie == 0u);
}

static void test_service_owner_revision_and_default_off(void) {
    reset_all();
    attach_owner();
    FxZ63BlacklevelStatus status = status_now();
    assert(status.revision == 1u && status.active == 0u);
    assert(status.writable == 1u && status.stills_opt_in == 0u);
    assert(fx_z63_blacklevel_gain(7u, (uint64_t)(uintptr_t)bl_context) == 0u);
    assert(gain_calls == 1u && send_calls == 0u);

    FxServiceReply reply;
    FxZ63BlacklevelSet set = active_config(1u);
    set.revision = 0u;
    assert(bridge_call(FX_Z63_BLACKLEVEL_SET, &set, sizeof(set), &reply) == FX_STALE);
    set.revision = status.revision;
    assert(bridge_call(FX_Z63_BLACKLEVEL_SET, &set, sizeof(set), &reply) == FX_OK);

    FxServiceRequest wrong;
    memset(&wrong, 0, sizeof(wrong));
    wrong.arg[2] = FX_Z63_BLACKLEVEL_CLEAR;
    uint64_t cookie = 0x1111u;
    assert(fx_z63_blacklevel_resource(FX_RESOURCE_CALL, &owner, 0x2222u,
                                      &cookie, &wrong, &reply) == FX_STALE);
    assert(bridge_call(FX_Z63_BLACKLEVEL_CLEAR, 0, 0u, &reply) == FX_OK);
    reset_stock();
    assert(fx_z63_blacklevel_gain(7u, (uint64_t)(uintptr_t)bl_context) == 0u);
    assert(gain_calls == 1u && send_calls == 0u);

    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    assert(fx_z63_blacklevel_resource(FX_RESOURCE_DETACH, &owner, 0x1111u,
                                      &session_cookie, &request, &reply) == FX_OK);
    assert(session_cookie == 0u);
}

static void install_active(uint32_t stills) {
    reset_stock();
    FxServiceReply reply;
    FxZ63BlacklevelSet set = active_config(stills);
    assert(bridge_call(FX_Z63_BLACKLEVEL_SET, &set, sizeof(set), &reply) == FX_OK);
    reset_stock();
}

static void test_hook_mechanics(void) {
    reset_all();
    attach_owner();
    install_active(1u);

    uint64_t ctx = (uint64_t)(uintptr_t)bl_context;
    assert(fx_z63_blacklevel_gain(7u, ctx) == 0u);
    expect_send(UINT32_C(0x08302881));
    reset_stock();
    stock_gain_result = 5u;
    assert(fx_z63_blacklevel_gain(7u, ctx) == 5u && send_calls == 0u);

    reset_stock();
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    expect_send(UINT32_C(0x01302881));
    reset_stock();
    assert(fx_z63_blacklevel_publish(2u, 0u) == 0u && send_calls == 0u);
    reset_stock();
    assert(fx_z63_blacklevel_publish(1u, 4u) == 0u && send_calls == 0u);
    reset_stock();
    bl_step_value = 2u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u && send_calls == 0u);
    reset_stock();
    bl_step_value = 0u;
    bl_skip_value = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u && send_calls == 0u);
    reset_stock();
    bl_skip_value = 0u;
    *(uint32_t *)(void *)(bl_context + 0x74) = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u && send_calls == 0u);
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x74) = 2u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    expect_send(UINT32_C(0x01302881));
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 7u;
    *(uint32_t *)(void *)(bl_context + 0x74) = 0u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u && send_calls == 0u);
    reset_stock();
    *(uint32_t *)(void *)(bl_context + 0x0) = 14u;
    *(uint8_t *)(void *)(bl_context + 0x188) = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u && send_calls == 0u);
    reset_stock();
    *(uint8_t *)(void *)(bl_context + 0x188) = 0u;

    bl_step_value = 2u;
    pass_changes_step = 1;
    pass_new_step = 0u;
    assert(fx_z63_blacklevel_pass() == 0u);
    expect_send(UINT32_C(0x01302881));
    reset_stock();
    bl_step_value = 1u;
    pass_changes_step = 0;
    assert(fx_z63_blacklevel_pass() == 0u && send_calls == 0u);

    reset_stock();
    assert(fx_z63_blacklevel_start(9u, ctx) == 0u);
    expect_send(UINT32_C(0x01302881));
    reset_stock();
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    expect_send(UINT32_C(0x01302881));
    reset_stock();
    *(uint8_t *)(void *)(bl_context + 0x188) = 1u;
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u);
    expect_send(UINT32_C(0x01302881));
    reset_stock();
    *(uint8_t *)(void *)(bl_context + 0x188) = 0u;

    install_active(0u);
    assert(fx_z63_blacklevel_capture(9u, ctx) == 0u && send_calls == 0u);

    detach_owner();
    reset_all();
    assert(fx_z63_blacklevel_gain(7u, ctx) == 0u && send_calls == 0u);
}

static void test_menu_hooks_use_published_parameters(void) {
    reset_all();
    attach_owner();
    install_active(1u);
    uint64_t window = 0x12345678u;

    assert(fx_z63_bl_menu_row_show(window, 29u, 1u) == 0u);
    assert(fx_z63_bl_menu_row_show(window, 97u, 1u) == 1u);
    menu_page_active = 0;
    assert(fx_z63_bl_menu_row_show(window, 29u, 1u) == 1u);
    menu_page_active = 1;

    assert(fx_z63_bl_menu_row_value(window, 0x3487u, 0x4dc0u) == 0);
    assert(fx_z63_bl_menu_row_value(window, 0x1234u, 0x4dc0u) != 0);
    fx_z63_bl_menu_offset(3u, 2u);
    assert(stock_cs_group == 3u && stock_cs_offset == 1u);
    fx_z63_bl_menu_offset(2u, 2u);
    assert(stock_cs_group == 2u && stock_cs_offset == 2u);
    reset_stock();
    assert(fx_z63_bl_menu_addable(0x4033u) == 0u && addable_calls == 0u);
    assert(fx_z63_bl_menu_addable(0x4034u) == 1u && addable_calls == 1u);
    assert(stock_addable_code == 0x4034u);
    detach_owner();
}

int main(void) {
    test_service_owner_revision_and_default_off();
    test_hook_mechanics();
    test_menu_hooks_use_published_parameters();
    return 0;
}
