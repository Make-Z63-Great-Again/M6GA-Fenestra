#include "fenestra_services.h"
#include "fenestra_memory.h"
#include "z63_debug_bridge.h"
#include <assert.h>
#include <stdio.h>

#include "../modules/debug_bridge/module.c"

static int server_enabled;
static int server_pending;
static int server_action;
static int server_completed;
static int server_result;
static int enable_calls;
static int disable_calls;
static int status_calls;
static int poll_calls;
static int ack_calls;
static int last_ack_sequence;
static int last_ack_result;
static uint32_t control_revision[8];
static uint32_t revision_counter;
static int inject_enable_event;
static int inject_disable_event;
static int event_sent;
static int submit_count;
static int open_calls;
static int open_failures_remaining;
static int corrupt_status_once;

static void fill_binding(FxServiceReply *reply) {
    FxZ63DebugBindingStatus status = {
        1u, (uint32_t)server_enabled, 1u, (uint32_t)server_pending,
        (uint32_t)server_action, (uint32_t)server_completed,
        (uint32_t)server_result, 0u,
    };
    reply->result = FX_OK;
    reply->bytes = sizeof(status);
    memcpy(reply->data, &status, sizeof(status));
}

static void handle_request(const FxServiceRequest *q, FxServiceReply *reply) {
    memset(reply, 0, sizeof(*reply));
    reply->sequence = q->sequence;
    ++submit_count;
    if (q->operation == FX_S_PLATFORM) {
        if (q->arg[0] == FX_BIND_OPEN) {
            const char *name = "z63.debug.bridge";
            assert(q->bytes == 64u && memcmp(q->data, name, 16u) == 0);
            ++open_calls;
            if (open_failures_remaining > 0) {
                --open_failures_remaining;
                reply->result = FX_BUSY;
                return;
            }
            reply->result = FX_OK;
            reply->value[0] = 7u;
            reply->value[1] = FX_BIND_DEVICE;
            reply->value[2] = FX_CALL_DEVICE;
            reply->value[3] = FX_BIND_PROVIDER;
            return;
        }
        if (q->arg[0] != FX_BIND_CALL || q->arg[1] != 7u) {
            reply->result = FX_ARGUMENT;
            return;
        }
        const uint32_t command = (uint32_t)q->arg[2];
        if (command == FX_Z63_DEBUG_BIND_STATUS) {
            assert(q->bytes == 0u);
            ++status_calls;
            fill_binding(reply);
            if (corrupt_status_once) {
                corrupt_status_once = 0;
                reply->bytes = (uint32_t)(sizeof(reply->data) + 4u);
            }
            return;
        }
        if (command == FX_Z63_DEBUG_BIND_ENABLE) {
            assert(q->bytes == 0u);
            ++enable_calls;
            server_enabled = 1;
            fill_binding(reply);
            return;
        }
        if (command == FX_Z63_DEBUG_BIND_DISABLE) {
            assert(q->bytes == 0u);
            ++disable_calls;
            server_enabled = 0;
            fill_binding(reply);
            return;
        }
        if (command == FX_Z63_DEBUG_BIND_POLL) {
            assert(q->bytes == 0u);
            ++poll_calls;
            if (inject_enable_event == 2) {
                server_pending = 2;
                server_action = FX_Z63_DEBUG_TRIGGER_UI_REFRESH;
                inject_enable_event = 0;
            }
            fill_binding(reply);
            return;
        }
        if (command == FX_Z63_DEBUG_BIND_ACK_TRIGGER) {
            FxZ63DebugTriggerAck ack;
            assert(q->bytes == sizeof(ack));
            memcpy(&ack, q->data, sizeof(ack));
            ++ack_calls;
            last_ack_sequence = (int)ack.sequence;
            last_ack_result = (int)ack.result;
            assert(ack.sequence == (uint32_t)server_pending);
            server_completed = (int)ack.sequence;
            server_result = (int)ack.result;
            server_pending = 0;
            fill_binding(reply);
            return;
        }
    }
    if (q->operation == FX_S_UI) {
        if (q->arg[0] == FX_UI_PUT) {
            FxUiControl control;
            assert(q->bytes == sizeof(control));
            memcpy(&control, q->data, sizeof(control));
            assert(control.abi == FX_PLATFORM_ABI && control.id >= 1u && control.id <= 5u);
            control_revision[control.id] = ++revision_counter;
            reply->result = FX_OK;
            reply->value[0] = control_revision[control.id];
            return;
        }
        if (q->arg[0] == FX_UI_POLL) {
            if (!event_sent && inject_enable_event == 1 && control_revision[UI_ENABLE]) {
                FxUiEvent event = {
                    1u, UI_ENABLE, FX_INPUT_ACTIVATE, 1u, control_revision[UI_ENABLE],
                };
                reply->result = FX_OK;
                reply->bytes = sizeof(event);
                memcpy(reply->data, &event, sizeof(event));
                event_sent = 1;
                inject_enable_event = 0;
                return;
            }
            if (!event_sent && inject_disable_event && control_revision[UI_DISABLE]) {
                FxUiEvent event = {
                    2u, UI_DISABLE, FX_INPUT_ACTIVATE, 1u, control_revision[UI_DISABLE],
                };
                reply->result = FX_OK;
                reply->bytes = sizeof(event);
                memcpy(reply->data, &event, sizeof(event));
                event_sent = 1;
                inject_disable_event = 0;
                return;
            }
            event_sent = 0;
            reply->result = FX_EMPTY;
            return;
        }
    }
    reply->result = FX_CAPABILITY;
}

static FxServiceModule api;
static FxServiceExchange exchange;

static void pump(uint32_t steps) {
    for (uint32_t i = 0u; i < steps; ++i) {
        const uint32_t before = exchange.request.sequence;
        assert(fenestra_module_entry(&api.base) == 0);
        if (exchange.request.sequence != before) {
            FxServiceRequest request;
            memcpy(&request, &exchange.request, sizeof(request));
            handle_request(&request, &exchange.reply);
            assert(exchange.reply.sequence == request.sequence);
        }
    }
}

static void fresh_module(void) {
    memset(&client, 0, sizeof(client));
    memset(&exchange, 0, sizeof(exchange));
    memset(revision, 0, sizeof(revision));
    memset(&bridge, 0, sizeof(bridge));
    pending_action = PENDING_NONE;
    ui_row = UI_PAGE;
    ui_dirty = 1u;
    binding = 0u;
    local_action = 0u;
    turn_poll = 0u;
    enabled = 0u;
    selftest_runs = 0u;
    ui_refreshes = 0u;
    trigger_failures = 0u;
    handled_trigger = 0u;
    ack_sequence = 0u;
    ack_result = 0u;
    open_failed = 0u;
    status_dirty = 0u;
    turn_counter = 0u;
    turn_last_status = 0u;
    turn_last_open = 0u;
    last_result = FX_OK;
    event_sent = 0;
    inject_enable_event = 0;
    inject_disable_event = 0;
    open_calls = 0;
    open_failures_remaining = 0;
    corrupt_status_once = 0;
    server_pending = 0;
    server_completed = 0;
    server_result = 0;
}

int main(void) {
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    api.base.abi = FX_ABI;
    api.base.bytes = sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 1u;
    api.generation = 1u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &exchange;

    pump(3u);
    assert(binding == 7u && enabled == 0u && open_failed == 0u);
    pump(12u);
    assert(control_revision[UI_PAGE] && control_revision[UI_STATUS] &&
           control_revision[UI_ENABLE] && control_revision[UI_DISABLE] &&
           control_revision[UI_INFO]);

    event_sent = 0;
    inject_enable_event = 1;
    pump(8u);
    assert(enable_calls == 1 && enabled == 1u);
    const int polls_before = poll_calls;
    pump(20u);
    assert(poll_calls >= polls_before);

    server_pending = 1;
    server_action = FX_Z63_DEBUG_TRIGGER_SELFTEST;
    pump(8u);
    assert(ack_calls == 1 && last_ack_sequence == 1 && last_ack_result == 0);
    assert(selftest_runs == 1u && trigger_failures == 0u);

    inject_enable_event = 2;
    pump(20u);
    assert(ack_calls == 2 && last_ack_sequence == 2 && last_ack_result == 0);
    assert(ui_refreshes == 1u);

    event_sent = 0;
    inject_disable_event = 1;
    pump(20u);
    assert(disable_calls == 1 && enabled == 0u);
    assert(submit_count >= 20);

    /* Fresh module against an already-armed Port: the first status sync keeps
     * the bridge enabled, starts polling without a UI event and completes a
     * host trigger. This is the C2.01 path where the menu, not the module UI,
     * is the explicit enable. */
    memset(&client, 0, sizeof(client));
    memset(revision, 0, sizeof(revision));
    memset(&bridge, 0, sizeof(bridge));
    pending_action = PENDING_NONE;
    ui_row = UI_PAGE;
    ui_dirty = 1u;
    binding = 0u;
    local_action = 0u;
    turn_poll = 0u;
    enabled = 0u;
    selftest_runs = 0u;
    ui_refreshes = 0u;
    trigger_failures = 0u;
    handled_trigger = 0u;
    ack_sequence = 0u;
    ack_result = 0u;
    open_failed = 0u;
    status_dirty = 0u;
    last_result = FX_OK;
    event_sent = 0;
    inject_enable_event = 0;
    inject_disable_event = 0;
    server_enabled = 1;
    server_pending = 3;
    server_action = FX_Z63_DEBUG_TRIGGER_SELFTEST;
    server_completed = 0;
    server_result = 0;
    const int enables_before = enable_calls;
    const int polls_before_reopen = poll_calls;
    const int acks_before = ack_calls;
    const int statuses_before = status_calls;
    pump(40u);
    assert(binding == 7u && enabled == 1u && open_failed == 0u);
    assert(status_calls == statuses_before + 1);
    assert(enable_calls == enables_before);
    assert(poll_calls > polls_before_reopen);
    assert(ack_calls == acks_before + 1 && last_ack_sequence == 3 && last_ack_result == 0);
    assert(selftest_runs == 1u && trigger_failures == 0u);

    /* Bound while debug is disabled, then enable from the Port menu: periodic
     * status refresh notices the change and starts polling without a restart. */
    fresh_module();
    server_enabled = 0;
    pump(8u);
    assert(binding == 7u && enabled == 0u && open_failed == 0u);
    const int statuses_disabled = status_calls;
    const int polls_disabled_start = poll_calls;
    pump(64u);
    assert(status_calls > statuses_disabled);
    assert(poll_calls == polls_disabled_start);
    server_enabled = 1;
    pump(96u);
    assert(enabled == 1u && poll_calls > polls_disabled_start);

    /* Enable -> disable -> enable without rebinding. */
    const int polls_before_disable = poll_calls;
    pump(24u);
    assert(poll_calls > polls_before_disable);
    server_enabled = 0;
    pump(80u);
    assert(enabled == 0u);
    const int polls_after_disable = poll_calls;
    pump(24u);
    assert(poll_calls == polls_after_disable);
    server_enabled = 1;
    pump(96u);
    assert(enabled == 1u && poll_calls > polls_after_disable);

    /* First open attempts fail; retries are throttled, then recover. */
    fresh_module();
    server_enabled = 0;
    open_failures_remaining = 2;
    pump(70u);
    assert(binding == 0u && open_failed == 1u);
    assert(open_calls == 2);
    pump(200u);
    assert(binding == 7u && open_failed == 0u);
    assert(open_calls >= 3 && open_calls <= 5);
    server_enabled = 1;
    const int polls_after_open_retry = poll_calls;
    pump(96u);
    assert(enabled == 1u && poll_calls > polls_after_open_retry);

    /* One oversized/malformed reply must not fault the sole debug worker. */
    fresh_module();
    server_enabled = 0;
    corrupt_status_once = 1;
    pump(8u);
    assert(binding == 7u);
    pump(64u);
    assert(enabled == 0u && status_calls >= 3);

    printf("Z63_DEBUG_MODULE_OK\n");
    return 0;
}
