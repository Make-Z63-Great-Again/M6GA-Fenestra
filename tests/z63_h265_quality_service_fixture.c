#include "sdk_services/z63_h265_quality.h"
#include "port.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define Z63_H265_FIRST_ROW 13u
#define Z63_H265_LAST_ROW 60u

static FxZ63PortState test_port;
static FxZ63RecordSession test_record;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_h265_selector_key;
static uint32_t host_rows[Z63_H265_ROW_COUNT][9];

FxZ63PortState *fx_z63_port_state(void) { return &test_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &test_record; }
int fx_z63_port_admits_modules(void) { return 1; }
void *fx_z63_h265_stock_copy(void *out, const void *input, uint64_t bytes) {
    uint64_t address = (uint64_t)(uintptr_t)input;
    if (address >= Z63_H265_TABLE_ADDRESS && bytes == Z63_H265_ROW_BYTES) {
        uint64_t index = (address - Z63_H265_TABLE_ADDRESS) / Z63_H265_ROW_BYTES;
        if (index < Z63_H265_ROW_COUNT)
            return memcpy(out, host_rows[index], (size_t)bytes);
    }
    return memcpy(out, input, (size_t)bytes);
}
uint32_t fx_z63_h265_hook_selector_key(void) {
    return fx_test_z63_h265_selector_key;
}

static uint64_t fixture_eligible_mask(void) {
    uint64_t mask = 0u;
    for (uint32_t index = 13u; index <= 60u; ++index) {
        uint32_t local = (index - 13u) % 24u;
        if (local < 5u || local > 7u) mask |= UINT64_C(1) << index;
    }
    return mask;
}

static uint32_t fixture_share(uint32_t tier) {
    static const uint32_t shares[Z63_H265_TIER_COUNT] = {100u, 60u, 45u, 30u, 20u};
    return tier < Z63_H265_TIER_COUNT ? shares[tier] : 0u;
}

static Z63H265Set fixture_set(uint32_t revision, uint32_t tier) {
    Z63H265Set set = {0};
    set.expected_revision = revision;
    set.tier = tier;
    set.scale_numerator = fixture_share(tier);
    set.scale_denominator = 100u;
    set.rate_min_inclusive = 0x30d40u;
    set.rate_max_exclusive = 0x3a980u;
    set.selector_key_expected = 1u;
    set.eligible_rows = fixture_eligible_mask();
    return set;
}

static FxPlatformOwner make_owner(uint32_t id, uint32_t generation) {
    FxPlatformOwner owner;
    memset(&owner, 0, sizeof(owner));
    owner.owner = id;
    owner.generation = generation;
    owner.capabilities = FX_SDK_BINDING;
    atomic_store_explicit(&owner.phase, FX_OWNER_RUNNING, memory_order_release);
    return owner;
}

static FxResult attach(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie) {
    return fx_z63_h265_quality_resource(FX_RESOURCE_ATTACH, owner, token, cookie, 0, 0);
}

static FxResult call(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                     uint32_t command, uint32_t tier, uint32_t revision,
                     FxServiceReply *reply) {
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = command;
    if (command == Z63_H265_SET) {
        Z63H265Set set = fixture_set(revision, tier);
        request.bytes = sizeof(set);
        memcpy(request.data, &set, sizeof(set));
    }
    return fx_z63_h265_quality_resource(FX_RESOURCE_CALL, owner, token, cookie, &request, reply);
}

static FxResult call_set(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                         const Z63H265Set *set, FxServiceReply *reply) {
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_H265_SET;
    request.bytes = (uint32_t)sizeof(*set);
    memcpy(request.data, set, sizeof(*set));
    return fx_z63_h265_quality_resource(FX_RESOURCE_CALL, owner, token, cookie,
                                        &request, reply);
}

static FxResult detach(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie, uint32_t op) {
    return fx_z63_h265_quality_resource(op, owner, token, cookie, 0, 0);
}

static Z63H265Status read_status(FxServiceReply *reply) {
    Z63H265Status out;
    assert(reply->bytes == sizeof(out));
    memcpy(&out, reply->data, sizeof(out));
    return out;
}

static void expect_status(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                          uint32_t revision, uint32_t tier, uint32_t active, uint32_t writable) {
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    assert(call(owner, token, cookie, Z63_H265_STATUS, 0u, 0u, &reply) == FX_OK);
    Z63H265Status s = read_status(&reply);
    assert(s.readable == 1u);
    assert(s.revision == revision);
    assert(s.tier == tier);
    assert(s.active == active);
    assert(s.writable == writable);
}

int main(void) {
    FxPlatformOwner owner_a = make_owner(1u, 1u);
    FxPlatformOwner owner_b = make_owner(2u, 2u);
    FxServiceReply reply;
    uint64_t cookie_a = 0u, cookie_b = 0u;
    memset(&reply, 0, sizeof(reply));
    memset(&test_record, 0, sizeof(test_record));
    memset(&test_port, 0, sizeof(test_port));
    fx_z63_item51_init(&test_port.item51);
    atomic_store_explicit(&test_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    atomic_store_explicit(&test_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    fx_test_z63_movie_state = 0u;
    fx_test_z63_h265_selector_key = 1u;

    atomic_store_explicit(&test_port.settings, FX_Z63_SETTINGS_STOP, memory_order_release);
    assert(attach(&owner_b, 0x220u, &cookie_b) == FX_INTERRUPTED);
    assert(cookie_b == 0u);
    assert(!atomic_load_explicit(&test_port.h265.bound, memory_order_acquire));
    atomic_store_explicit(&test_port.settings, 0u, memory_order_release);

    /* Owner A claims the writable lease. */
    assert(attach(&owner_a, 0x111u, &cookie_a) == FX_OK);
    assert(cookie_a == 0x111u);
    expect_status(&owner_a, 0x111u, &cookie_a, 1u, Z63_H265_TIER_100, 0u, 1u);
    assert(call(&owner_a, 0x111u, &cookie_a, Z63_H265_SET, Z63_H265_TIER_45, 1u, &reply) == FX_OK);
    expect_status(&owner_a, 0x111u, &cookie_a, 2u, Z63_H265_TIER_45, 1u, 1u);
    assert(fx_z63_h265_rate_rule_active(0x3a900u) == 1);

    /* ARMED, ACTIVE, STOPPING, FAULT and native movie state all defer writes
     * and owner cleanup; the lease and the selected tier stay in place. */
    static const uint32_t windows[] = {
        FX_Z63_RECORD_ARMED, FX_Z63_RECORD_ACTIVE, FX_Z63_RECORD_STOPPING, FX_Z63_RECORD_FAULT,
    };
    for (uint32_t i = 0u; i < sizeof(windows) / sizeof(windows[0]); ++i) {
        atomic_store_explicit(&test_record.phase, windows[i], memory_order_release);
        assert(call(&owner_a, 0x111u, &cookie_a, Z63_H265_CLEAR, 0u, 0u, &reply) == FX_BUSY);
        assert(detach(&owner_a, 0x111u, &cookie_a, FX_RESOURCE_DETACH) == FX_BUSY);
        assert(cookie_a == 0x111u);
        expect_status(&owner_a, 0x111u, &cookie_a, 2u, Z63_H265_TIER_45, 1u, 0u);
    }
    atomic_store_explicit(&test_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    fx_test_z63_movie_state = 1u;
    assert(detach(&owner_a, 0x111u, &cookie_a, FX_RESOURCE_DETACH) == FX_BUSY);
    fx_test_z63_movie_state = 0u;
    assert(detach(&owner_a, 0x111u, &cookie_a, FX_RESOURCE_DETACH) == FX_OK);
    assert(cookie_a == 0u);
    assert(!atomic_load_explicit(&test_port.h265.bound, memory_order_acquire));
    assert(!fx_z63_h265_state_active(
        atomic_load_explicit(&test_port.h265.state, memory_order_acquire)));

    /* Reattach: revision continues; the owner can select again. */
    assert(attach(&owner_a, 0x112u, &cookie_a) == FX_OK);
    expect_status(&owner_a, 0x112u, &cookie_a, 3u, Z63_H265_TIER_100, 0u, 1u);
    assert(call(&owner_a, 0x112u, &cookie_a, Z63_H265_SET, Z63_H265_TIER_30, 3u, &reply) == FX_OK);
    expect_status(&owner_a, 0x112u, &cookie_a, 4u, Z63_H265_TIER_30, 1u, 1u);

    /* Owner B gets a read-only lease: STATUS works, SET/CLEAR return FX_BUSY,
     * and B's DETACH/PANIC never clears A's tier. */
    assert(attach(&owner_b, 0x222u, &cookie_b) == FX_OK);
    expect_status(&owner_b, 0x222u, &cookie_b, 4u, Z63_H265_TIER_30, 1u, 0u);
    assert(call(&owner_b, 0x222u, &cookie_b, Z63_H265_SET, Z63_H265_TIER_60, 4u, &reply) == FX_BUSY);
    assert(call(&owner_b, 0x222u, &cookie_b, Z63_H265_CLEAR, 0u, 0u, &reply) == FX_BUSY);
    assert(detach(&owner_b, 0x222u, &cookie_b, FX_RESOURCE_DETACH) == FX_OK);
    assert(cookie_b == 0u);
    expect_status(&owner_a, 0x112u, &cookie_a, 4u, Z63_H265_TIER_30, 1u, 1u);

    assert(attach(&owner_b, 0x223u, &cookie_b) == FX_OK);
    assert(detach(&owner_b, 0x223u, &cookie_b, FX_RESOURCE_PANIC) == FX_OK);
    assert(cookie_b == 0x223u);
    assert(detach(&owner_b, 0x223u, &cookie_b, FX_RESOURCE_DETACH) == FX_OK);
    expect_status(&owner_a, 0x112u, &cookie_a, 4u, Z63_H265_TIER_30, 1u, 1u);

    /* Cookies and stale revisions are checked; PANIC keeps the cookie. */
    uint64_t wrong = 0x999u;
    assert(detach(&owner_a, 0x112u, &wrong, FX_RESOURCE_DETACH) == FX_STALE);
    assert(call(&owner_a, 0x112u, &cookie_a, Z63_H265_SET, Z63_H265_TIER_60, 3u, &reply) == FX_STALE);
    uint64_t busy_cookie = 0x777u;
    assert(attach(&owner_a, 0x113u, &busy_cookie) == FX_BUSY);

    assert(call(&owner_a, 0x112u, &cookie_a, Z63_H265_CLEAR, 0u, 0u, &reply) == FX_OK);
    expect_status(&owner_a, 0x112u, &cookie_a, 5u, Z63_H265_TIER_100, 0u, 1u);
    assert(fx_z63_h265_rate_rule_active(0x3a900u) == 0);

    /* The real owner can PANIC-clean once the recording window is clear. */
    assert(call(&owner_a, 0x112u, &cookie_a, Z63_H265_SET, Z63_H265_TIER_20, 5u, &reply) == FX_OK);
    assert(detach(&owner_a, 0x112u, &cookie_a, FX_RESOURCE_PANIC) == FX_OK);
    assert(cookie_a == 0x112u);
    assert(!atomic_load_explicit(&test_port.h265.bound, memory_order_acquire));
    assert(!fx_z63_h265_state_active(
        atomic_load_explicit(&test_port.h265.state, memory_order_acquire)));

    FxPlatformOwner no_caps = make_owner(3u, 3u);
    no_caps.capabilities = 0u;
    uint64_t no_cookie = 0u;
    assert(attach(&no_caps, 0x333u, &no_cookie) == FX_ARGUMENT);

    assert(detach(&owner_a, 0x112u, &cookie_a, FX_RESOURCE_DETACH) == FX_OK);
    assert(attach(&owner_a, 0x114u, &cookie_a) == FX_OK);
    atomic_store_explicit(&test_port.h265.revision, UINT32_MAX, memory_order_release);
    assert(detach(&owner_a, 0x114u, &cookie_a, FX_RESOURCE_DETACH) == FX_OK);
    assert(cookie_a == 0u);
    assert(!atomic_load_explicit(&test_port.h265.bound, memory_order_acquire));
    assert(atomic_load_explicit(&test_port.h265.revision, memory_order_acquire) == UINT32_MAX);

    /* Hook path: policy parameters arrive only through the v2 SET request. */
    memset(&test_port, 0, sizeof(test_port));
    fx_z63_item51_init(&test_port.item51);
    atomic_store_explicit(&test_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    atomic_store_explicit(&test_record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
    fx_test_z63_movie_state = 0u;
    fx_test_z63_h265_selector_key = 1u;
    FxPlatformOwner hook_owner = make_owner(8u, 8u);
    uint64_t hook_cookie = 0u;
    assert(attach(&hook_owner, 0x888u, &hook_cookie) == FX_OK);
    assert(call(&hook_owner, 0x888u, &hook_cookie, Z63_H265_SET,
                Z63_H265_TIER_45, 1u, &reply) == FX_OK);
    assert(fx_z63_h265_rate_rule_active(0x30d3fu) == 0);
    assert(fx_z63_h265_rate_rule_active(0x30d40u) == 1);
    assert(fx_z63_h265_rate_rule_active(0x3a900u) == 1);
    assert(fx_z63_h265_rate_rule_active(0x3a980u) == 0);
    fx_test_z63_h265_selector_key = 0u;
    assert(fx_z63_h265_rate_rule_active(0x3a900u) == 0);
    fx_test_z63_h265_selector_key = 1u;

    host_rows[Z63_H265_FIRST_ROW][0] = 1u;
    host_rows[Z63_H265_FIRST_ROW][1] = (5376u << 16) | 8u;
    host_rows[Z63_H265_FIRST_ROW][2] = 3024u;
    host_rows[Z63_H265_FIRST_ROW][7] = 100000u;
    host_rows[Z63_H265_FIRST_ROW + 1u][0] = 0u;
    host_rows[Z63_H265_FIRST_ROW + 1u][7] = 100000u;
    const void *table_row = (const void *)(uintptr_t)
        (Z63_H265_TABLE_ADDRESS + Z63_H265_ROW_BYTES * Z63_H265_FIRST_ROW);
    uint32_t out[9];
    assert(fx_z63_h265_select(out, table_row, Z63_H265_ROW_BYTES, Z63_H265_FIRST_ROW) == out);
    assert(out[7] == 45000u);
    assert(fx_z63_h265_select(out, (const void *)(uintptr_t)(Z63_H265_TABLE_ADDRESS +
            Z63_H265_ROW_BYTES * (Z63_H265_FIRST_ROW + 1u)),
            Z63_H265_ROW_BYTES, Z63_H265_FIRST_ROW + 1u) == out);
    assert(out[7] == 100000u);
    assert(call(&hook_owner, 0x888u, &hook_cookie, Z63_H265_SET,
                Z63_H265_TIER_20, 2u, &reply) == FX_OK);
    assert(fx_z63_h265_select(out, table_row, Z63_H265_ROW_BYTES, Z63_H265_FIRST_ROW) == out);
    assert(out[7] == 20000u);
    atomic_store_explicit(&test_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_h265_select(out, table_row, Z63_H265_ROW_BYTES, Z63_H265_FIRST_ROW) == out);
    assert(out[7] == 100000u);
    atomic_store_explicit(&test_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    Z63H265Set invalid = fixture_set(3u, Z63_H265_TIER_60);
    invalid.scale_numerator = 101u;
    assert(call_set(&hook_owner, 0x888u, &hook_cookie, &invalid, &reply) == FX_ARGUMENT);
    invalid = fixture_set(3u, Z63_H265_TIER_60);
    invalid.eligible_rows |= UINT64_C(1) << 61u;
    assert(call_set(&hook_owner, 0x888u, &hook_cookie, &invalid, &reply) == FX_ARGUMENT);
    invalid = fixture_set(3u, Z63_H265_TIER_60);
    invalid.expected_revision = 0u;
    assert(call_set(&hook_owner, 0x888u, &hook_cookie, &invalid, &reply) == FX_STALE);
    invalid = fixture_set(3u, 0u);
    assert(call_set(&hook_owner, 0x888u, &hook_cookie, &invalid, &reply) == FX_ARGUMENT);
    assert(call(&hook_owner, 0x888u, &hook_cookie, Z63_H265_CLEAR, 0u, 0u, &reply) == FX_OK);
    assert(fx_z63_h265_select(out, table_row, Z63_H265_ROW_BYTES, Z63_H265_FIRST_ROW) == out);
    assert(out[7] == 100000u);
    fx_z63_h265_hook_reset(&test_port);
    assert(fx_z63_h265_select(out, table_row, Z63_H265_ROW_BYTES, Z63_H265_FIRST_ROW) == out);
    assert(out[7] == 100000u);

    puts("z63 h265 quality service fixture: PASS");
    return 0;
}
