#define FX_Z63_NRAW_HOST 1
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
static uint32_t host_stock_index;
static uint32_t host_stock_max;
static uintptr_t host_original;
static int host_original_untouched;
static int host_reenter;
static int host_reenter_failed;
static int host_skip_store;
static FxZ63RecordSession host_record;
static uint32_t host_file_type = 6u;
static int host_get_file_type_ok = 1;
static uint32_t host_row_table[46][6];
uint32_t fx_test_z63_movie_state;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (rate >= 32u) return 0;
    uint32_t bit = 1u << rate;
    uint32_t std = (1u << FX_Z63_NRAW_RATE_30) | (1u << FX_Z63_NRAW_RATE_25) |
                   (1u << FX_Z63_NRAW_RATE_24);
    uint32_t praw6 = (1u << FX_Z63_NRAW_RATE_25) | (1u << FX_Z63_NRAW_RATE_24);
    if (file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW && kind == FX_Z63_NRAW_OPENGATE_6K)
        return (praw6 & bit) != 0u;
    if (file_type == FX_Z63_OPENGATE_FILE_NRAW ||
        file_type == FX_Z63_OPENGATE_FILE_PRORES_422 ||
        file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW)
        return (std & bit) != 0u &&
               (kind == FX_Z63_NRAW_OPENGATE_6K || kind == FX_Z63_NRAW_OPENGATE_4K);
    if (file_type == FX_Z63_OPENGATE_FILE_H265_8BIT ||
        file_type == FX_Z63_OPENGATE_FILE_H265_10BIT)
        return (std & bit) != 0u && kind == FX_Z63_H265_OPENGATE;
    return 0;
}
uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value) {
    if (!value || !host_get_file_type_ok) return 0u;
    if (key == UINT32_C(0x06000f06)) {
        *value = host_file_type;
        return 1u;
    }
    return 0u;
}
uint32_t fx_test_z63_r3d_table_word(uint32_t row, uint32_t word) {
    return row < 46u && word < 6u ? host_row_table[row][word] : 0u;
}
static void set_row(uint32_t row, uint32_t width, uint32_t height, uint64_t bps) {
    host_row_table[row][0] = width | (height << 16);
    host_row_table[row][1] = 0u;
    host_row_table[row][2] = 0u;
    host_row_table[row][3] = 0u;
    host_row_table[row][4] = (uint32_t)bps;
    host_row_table[row][5] = (uint32_t)(bps >> 32);
}
static void set_pair(uint32_t index, uint32_t width, uint32_t height,
                     uint64_t high, uint64_t norm) {
    set_row(index, width, height, high);
    set_row(index + 23u, width, height, norm);
}
static uint64_t scale_expected(uint64_t high, uint64_t norm, uint32_t factor) {
    int64_t delta = (int64_t)high - (int64_t)norm;
    int64_t scaled = delta * ((int64_t)factor - 15) / 15;
    return (uint64_t)((int64_t)norm + scaled);
}
uint64_t fx_z63_nraw_host_stock(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (a0) memcpy(&host_stock_index, (const void *)(uintptr_t)(a0 + 0xb8u), sizeof(host_stock_index));
    if (host_stock_index > host_stock_max) host_stock_max = host_stock_index;
    if (host_original &&
        *(const uint32_t *)(const void *)(host_original + 0xb8u) == 8u)
        ++host_original_untouched;
    if (a0) {
        if (host_skip_store) {
            const uint32_t fresh = UINT32_C(0xabcd);
            memcpy((void *)(host_original + 0x88u), &fresh, sizeof(fresh));
        } else {
            const uint32_t produced = host_stock_index * 1000u;
            memcpy((void *)(uintptr_t)(a0 + 0x88u), &produced, sizeof(produced));
        }
    }
    if (host_reenter) {
        host_reenter = 0;
        if (fx_z63_nraw_budget((uint64_t)host_original, a1, a2, a3, a4, a5, a6, a7) !=
            (uint64_t)host_original)
            host_reenter_failed = 1;
    }
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return a0;
}
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }

static void fill_policy(FxZ63NrawPolicySet *p, uint32_t tier, uint32_t revision) {
    static const uint32_t factors[9] = {10u, 20u, 30u, 40u, 50u, 60u, 70u, 15u, 25u};
    memset(p, 0, sizeof(*p));
    p->expected_revision = revision;
    p->tier = tier;
    p->type = 10u;
    p->index_count = 9u;
    p->factor_den = 80u;
    p->bytes_align = 512u;
    p->open_rows = 4040u;
    p->open_width_min = 4000u;
    p->open_width_max = 6064u;
    p->open_usable_bytes = UINT32_C(0x670E00);
    p->cap_index = 1u;
    p->row_count = 46u;
    p->row_pair = 23u;
    p->row_high_index = 2u;
    p->row_norm_index = 7u;
    p->row_bias = 15u;
    p->row_den = 15u;
    memcpy(p->factor10, factors, sizeof(factors));
    for (uint32_t t = 0u; t < FX_Z63_NRAW_TIER_COUNT; ++t) {
        for (uint32_t i = 0u; i < 9u; ++i) {
            p->lease_map[t][i] = i;
            p->open_lease_map[t][i] = i;
        }
    }
    p->lease_map[FX_Z63_NRAW_TIER_BASIC][7] = 0u;
    p->open_lease_map[FX_Z63_NRAW_TIER_BASIC][7] = 0u;
    p->lease_map[FX_Z63_NRAW_TIER_FINE][2] = 1u;
    p->open_lease_map[FX_Z63_NRAW_TIER_FINE][2] = 1u;
    p->lease_map[FX_Z63_NRAW_TIER_HIGH][2] = 2u;
    p->open_lease_map[FX_Z63_NRAW_TIER_HIGH][2] = 8u;
}

static FxResult status_call(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                            FxZ63NrawStatus *out) {
    FxServiceRequest request = {0};
    FxServiceReply reply = {0};
    request.arg[2] = Z63_NRAW_STATUS;
    FxResult result = fx_z63_nraw_resource(FX_RESOURCE_CALL, owner, token, cookie,
                                           &request, &reply);
    if (result == FX_OK) {
        assert(reply.bytes == sizeof(*out));
        memcpy(out, reply.data, sizeof(*out));
    }
    return result;
}

static FxResult set_call(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                         uint32_t tier) {
    FxZ63NrawStatus status;
    FxResult result = status_call(owner, token, cookie, &status);
    if (result != FX_OK)
        return result;
    FxZ63NrawPolicySet policy;
    fill_policy(&policy, tier, status.revision);
    FxServiceRequest request = {0};
    FxServiceReply reply = {0};
    request.arg[2] = Z63_NRAW_SET;
    request.bytes = (uint32_t)sizeof(policy);
    memcpy(request.data, &policy, sizeof(policy));
    return fx_z63_nraw_resource(FX_RESOURCE_CALL, owner, token, cookie,
                                &request, &reply);
}

static FxResult clear_call(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie) {
    FxServiceRequest request = {0};
    FxServiceReply reply = {0};
    request.arg[2] = Z63_NRAW_CLEAR;
    return fx_z63_nraw_resource(FX_RESOURCE_CALL, owner, token, cookie,
                                &request, &reply);
}

int main(void) {
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_nraw_init(&host_port.nraw);
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    FxPlatformOwner owner_a = {.owner = 0x61u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    FxPlatformOwner owner_b = {.owner = 0x62u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    const uint64_t token = UINT64_C(0x0061000100000001);
    const uint64_t other = UINT64_C(0x0062000100000001);
    const uint64_t token2 = UINT64_C(0x0061000200000001);
    uint64_t cookie = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_a, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == token);
    uint64_t cookie_b = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_b, other, &cookie_b, 0, 0) == FX_BUSY);
    assert(cookie_b == 0u);
    assert(atomic_load(&host_port.nraw.bound) == 1u);

    uint8_t request_buffer[0x100];
    memset(request_buffer, 0, sizeof(request_buffer));
    *(uint32_t *)(void *)(request_buffer + 0x00) = 10u;
    *(uint32_t *)(void *)(request_buffer + 0x10) = 6u;
    *(uint16_t *)(void *)(request_buffer + 0x1a) = 6060u;
    *(uint16_t *)(void *)(request_buffer + 0x1c) = 4040u;
    *(uint64_t *)(void *)(request_buffer + 0x30) = UINT64_C(0xa10000000);
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 8u;
    host_original = (uintptr_t)request_buffer;

    /* With no WLM policy the Open Gate 6K safety bound still lowers index 8. */
    atomic_store_explicit(&host_port.item51.opengate_kind,
                          FX_Z63_NRAW_OPENGATE_6K, memory_order_release);
    atomic_store_explicit(&host_port.item51.opengate_rate,
                          FX_Z63_NRAW_RATE_30, memory_order_release);
    atomic_store_explicit(&host_port.item51.opengate_file_type,
                          FX_Z63_OPENGATE_FILE_NRAW, memory_order_release);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 1u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(atomic_load(&host_port.nraw.capped) == 1u);
    atomic_store(&host_port.nraw.gate_copies, 0u);
    host_original_untouched = 0;
    host_stock_max = 0u;
    atomic_store_explicit(&host_port.item51.opengate_kind, 0u, memory_order_release);

    assert(set_call(&owner_a, token, &cookie, FX_Z63_NRAW_FINE) == FX_OK);
    FxServiceReply stale_reply = {0};
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_b, other, &cookie_b,
                                &(FxServiceRequest){0}, &stale_reply) == FX_STALE);
    FxZ63NrawStatus status;
    assert(status_call(&owner_a, token, &cookie, &status) == FX_OK);
    assert(status.readable == 1u && status.writable == 1u && status.bound == 1u);
    assert(status.tier == FX_Z63_NRAW_FINE && status.active == 1u);

    host_stock_index = UINT32_MAX;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 1u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(atomic_load(&host_port.nraw.last_index) == 1u);
    assert(atomic_load(&host_port.nraw.source_index) == 8u);
    assert(atomic_load(&host_port.nraw.last_bytes) == UINT32_C(6120960));
    assert(atomic_load(&host_port.nraw.capped) == 1u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 1u);
    assert(host_original_untouched == 1);
    assert(*(uint32_t *)(void *)(request_buffer + 0x88) == 1000u);

    assert(atomic_exchange(&host_port.nraw.lock, 1u) == 0u);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    atomic_store(&host_port.nraw.lock, 0u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 2u);

    host_stock_max = 0u;
    host_original_untouched = 0;
    host_reenter = 1;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_reenter_failed == 0 && host_stock_max == 1u);
    assert(host_original_untouched == 2);
    assert(atomic_load(&host_port.nraw.gate_copies) == 4u);

    *(uint32_t *)(void *)(request_buffer + 0x88) = 0u;
    host_skip_store = 1;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    host_skip_store = 0;
    assert(*(uint32_t *)(void *)(request_buffer + 0x88) == UINT32_C(0xabcd));
    assert(atomic_load(&host_port.nraw.gate_copies) == 5u);

    uint8_t uhd_buffer[0x100];
    memset(uhd_buffer, 0, sizeof(uhd_buffer));
    *(uint32_t *)(void *)(uhd_buffer + 0x00) = 10u;
    *(uint16_t *)(void *)(uhd_buffer + 0x1a) = 3840u;
    *(uint16_t *)(void *)(uhd_buffer + 0x1c) = 2160u;
    *(uint64_t *)(void *)(uhd_buffer + 0x30) = UINT64_C(0xa10000000);
    *(uint32_t *)(void *)(uhd_buffer + 0xb8) = 2u;
    assert(set_call(&owner_a, token, &cookie, FX_Z63_NRAW_HIGH) == FX_OK);
    assert(fx_z63_nraw_budget((uintptr_t)uhd_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)uhd_buffer);
    assert(host_stock_index == 2u && atomic_load(&host_port.nraw.gate_copies) == 5u);
    assert(atomic_load(&host_port.nraw.capped) == 0u);
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 8u;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 1u && atomic_load(&host_port.nraw.capped) == 1u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 6u);

    assert(clear_call(&owner_a, token, &cookie) == FX_OK);
    assert(status_call(&owner_a, token, &cookie, &status) == FX_OK);
    assert(status.tier == FX_Z63_NRAW_NONE && status.active == 0u);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 8u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_a, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_a, token, &cookie, 0, 0) == FX_STALE);

    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_b, other, &cookie_b, 0, 0) == FX_OK);
    assert(set_call(&owner_b, other, &cookie_b, FX_Z63_NRAW_FINE) == FX_OK);
    assert(fx_z63_nraw_resource(FX_RESOURCE_PANIC, &owner_b, other, &cookie_b, 0, 0) == FX_OK);
    assert(cookie_b == other && atomic_load(&host_port.nraw.bound) == 0u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_b, other, &cookie_b, 0, 0) == FX_OK);

    /* Remaining-time rows use the policy maps and fail closed without one. */
    memset(host_row_table, 0, sizeof(host_row_table));
    set_pair(4u, 6060u, 3410u, UINT64_C(1518000000), UINT64_C(778000000));
    set_pair(18u, 3996u, 2248u, UINT64_C(678000000), UINT64_C(358000000));
    set_pair(20u, 6060u, 4040u, UINT64_C(1800000000), UINT64_C(900000000));
    set_pair(22u, 3840u, 2160u, UINT64_C(9000000), UINT64_C(5000000));
    host_file_type = 6u;
    host_get_file_type_ok = 1;
    cookie = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_a, token2, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    assert(set_call(&owner_a, token2, &cookie, FX_Z63_NRAW_FINE) == FX_OK);
    uint64_t fine_high = scale_expected(1518000000, 778000000, 20u);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == fine_high);
    assert(fx_z63_r3d_nraw_row_bps(27u, UINT64_C(778000000)) == UINT64_C(778000000));
    assert(fx_z63_r3d_nraw_row_bps(18u, UINT64_C(678000000)) ==
           scale_expected(678000000, 358000000, 20u));
    assert(fx_z63_r3d_nraw_row_bps(41u, UINT64_C(358000000)) ==
           UINT64_C(358000000));
    assert(fx_z63_r3d_nraw_row_bps(5u, UINT64_C(12345)) == UINT64_C(12345));

    assert(set_call(&owner_a, token2, &cookie, FX_Z63_NRAW_HIGH) == FX_OK);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    uint64_t cap_high = scale_expected(1800000000, 900000000, 20u);
    assert(fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000)) == cap_high);
    assert(fx_z63_r3d_nraw_row_bps(45u, UINT64_C(5000000)) == UINT64_C(5000000));
    assert(set_call(&owner_a, token2, &cookie, FX_Z63_NRAW_BASIC) == FX_OK);
    assert(fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000)) == cap_high);
    assert(fx_z63_r3d_nraw_row_bps(43u, UINT64_C(900000000)) ==
           scale_expected(1800000000, 900000000, 10u));
    host_file_type = 3u;
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    host_file_type = 6u;
    host_get_file_type_ok = 0;
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    host_get_file_type_ok = 1;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(46u, UINT64_C(5000000)) == UINT64_C(5000000));
    assert(fx_z63_r3d_nraw_row_bps(4u, 0u) == 0u);
    set_pair(6u, 3840u, 2160u, UINT64_C(1000), UINT64_C(1000));
    assert(fx_z63_r3d_nraw_row_bps(6u, UINT64_C(1000)) == UINT64_C(1000));
    assert(clear_call(&owner_a, token2, &cookie) == FX_OK);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    return 0;
}
