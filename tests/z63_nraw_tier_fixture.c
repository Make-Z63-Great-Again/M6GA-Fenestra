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
    /* The caller's request must never carry the lowered index, even while a
     * stock call is in flight. */
    if (host_original &&
        *(const uint32_t *)(const void *)(host_original + 0xb8u) == 8u)
        ++host_original_untouched;
    if (a0) {
        if (host_skip_store) {
            /* Emulate a concurrent call writing the caller's +0x88 and stock
             * returning without producing one: the gate must not replay its
             * snapshot over that fresher value. */
            const uint32_t fresh = UINT32_C(0xabcd);
            memcpy((void *)(host_original + 0x88u), &fresh, sizeof(fresh));
        } else {
            const uint32_t produced = host_stock_index * 1000u;
            memcpy((void *)(uintptr_t)(a0 + 0x88u), &produced, sizeof(produced));
        }
    }
    if (host_reenter) {
        /* Re-enter the gate on the same request while the outer stock call is
         * still running: it must build its own copy, return the caller's
         * pointer and leave the original index alone. */
        host_reenter = 0;
        if (fx_z63_nraw_budget((uint64_t)host_original, a1, a2, a3, a4, a5, a6, a7) !=
            (uint64_t)host_original)
            host_reenter_failed = 1;
    }
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return a0; /* stock returns x0 */
}
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }

int main(void) {
    const uint32_t open6k = UINT32_C(6060) | (UINT32_C(4040) << 16);
    const uint32_t uhd = UINT32_C(3840) | (UINT32_C(2160) << 16);
    int capped = 0;

    assert(fx_z63_nraw_bytes(8u, open6k) == UINT32_C(7650816));
    assert(fx_z63_nraw_bytes(1u, open6k) == UINT32_C(6120960));
    assert(fx_z63_nraw_bytes(9u, open6k) == 0u);

    assert(fx_z63_nraw_plan(10u, open6k, 8u, FX_Z63_NRAW_HIGH, &capped) == 1u);
    assert(capped == 1);
    assert(fx_z63_nraw_plan(10u, open6k, 2u, FX_Z63_NRAW_HIGH, &capped) == 1u);
    assert(capped == 1);
    assert(fx_z63_nraw_plan(10u, open6k, 2u, FX_Z63_NRAW_FINE, &capped) == 1u);
    assert(capped == 0);
    assert(fx_z63_nraw_plan(10u, open6k, 7u, FX_Z63_NRAW_BASIC, &capped) == 0u);
    assert(capped == 0);
    assert(fx_z63_nraw_plan(10u, uhd, 2u, FX_Z63_NRAW_HIGH, &capped) == 2u);
    assert(capped == 0);
    assert(fx_z63_nraw_plan(3u, open6k, 8u, FX_Z63_NRAW_HIGH, &capped) == 8u);
    assert(capped == 0);
    assert(fx_z63_nraw_plan(10u, open6k, 8u, (uint32_t)FX_Z63_NRAW_NONE, &capped) == 8u);
    assert(capped == 0);
    assert(fx_z63_nraw_menu_plan(10u, uhd, FX_Z63_NRAW_HIGH, &capped) == 2u);
    assert(fx_z63_nraw_menu_plan(10u, uhd, FX_Z63_NRAW_FINE, &capped) == 1u);
    assert(fx_z63_nraw_menu_plan(10u, uhd, FX_Z63_NRAW_NORMAL, &capped) == 7u);
    assert(fx_z63_nraw_menu_plan(10u, uhd, FX_Z63_NRAW_BASIC, &capped) == 0u);
    assert(fx_z63_nraw_menu_plan(10u, open6k, FX_Z63_NRAW_HIGH, &capped) == 1u);
    assert(capped == 1);
    assert(fx_z63_nraw_menu_plan(3u, uhd, FX_Z63_NRAW_FINE, &capped) == UINT32_MAX);
    assert(fx_z63_nraw_menu_plan(10u, 0u, FX_Z63_NRAW_FINE, &capped) == UINT32_MAX);

    memset(&host_port, 0, sizeof(host_port));
    fx_z63_nraw_init(&host_port.nraw);
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    FxPlatformOwner owner_a = {.owner = 0x61u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    FxPlatformOwner owner_b = {.owner = 0x62u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    const uint64_t token = UINT64_C(0x0061000100000001);
    const uint64_t other = UINT64_C(0x0062000100000001);
    const uint64_t token2 = UINT64_C(0x0061000200000001);
    const uint64_t token3 = UINT64_C(0x0061000300000001);
    uint64_t cookie = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_a, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == token);
    uint64_t cookie_b = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_b, other, &cookie_b, 0, 0) == FX_BUSY);
    assert(cookie_b == 0u);
    assert(atomic_load(&host_port.nraw.bound) == 1u);
    assert(atomic_load(&host_port.nraw.owner) == owner_a.owner);
    assert(atomic_load(&host_port.nraw.lease) == token);
    uint64_t reopened = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_a, token2, &reopened, 0, 0) == FX_BUSY);
    assert(reopened == 0u);

    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    memset(&reply, 0, sizeof(reply));
    request.arg[2] = Z63_NRAW_SET;
    request.arg[3] = FX_Z63_NRAW_FINE;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_a, token, &cookie, &request, &reply) == FX_OK);
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_b, other, &cookie, &request, &reply) == FX_STALE);
    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_NRAW_STATUS;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_a, token, &cookie, &request, &reply) == FX_OK);
    assert(reply.bytes == sizeof(Z63NrawStatus));
    Z63NrawStatus status;
    memcpy(&status, reply.data, sizeof(status));
    assert(status.tier == FX_Z63_NRAW_FINE);
    assert(status.owner == owner_a.owner);
    assert(status.bound == 1u);

    uint8_t request_buffer[0x100];
    memset(request_buffer, 0, sizeof(request_buffer));
    *(uint32_t *)(void *)(request_buffer + 0x00) = 10u;
    *(uint32_t *)(void *)(request_buffer + 0x10) = 6u;
    *(uint16_t *)(void *)(request_buffer + 0x1a) = 6060u;
    *(uint16_t *)(void *)(request_buffer + 0x1c) = 4040u;
    *(uint64_t *)(void *)(request_buffer + 0x30) = UINT64_C(0xa10000000);
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 8u;
    host_original = (uintptr_t)request_buffer;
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

    /* Another task holds the ownership lock: the active tier must still cap. */
    assert(atomic_exchange(&host_port.nraw.lock, 1u) == 0u);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    atomic_store(&host_port.nraw.lock, 0u);
    assert(host_stock_index == 1u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 2u);

    /* Re-enter the gate on the same request inside the first stock call. */
    host_stock_max = 0u;
    host_original_untouched = 0;
    host_reenter = 1;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_reenter_failed == 0);
    assert(host_stock_max == 1u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(host_original_untouched == 2);
    assert(atomic_load(&host_port.nraw.gate_copies) == 4u);

    /* Stock returns without writing +0x88: the caller's fresher value wins. */
    *(uint32_t *)(void *)(request_buffer + 0x88) = 0u;
    host_skip_store = 1;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    host_skip_store = 0;
    assert(*(uint32_t *)(void *)(request_buffer + 0x88) == UINT32_C(0xabcd));
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 5u);

    /* 4K is not an open-gate geometry: only the tier mapping applies there. */
    uint8_t uhd_buffer[0x100];
    memset(uhd_buffer, 0, sizeof(uhd_buffer));
    *(uint32_t *)(void *)(uhd_buffer + 0x00) = 10u;
    *(uint16_t *)(void *)(uhd_buffer + 0x1a) = 3840u;
    *(uint16_t *)(void *)(uhd_buffer + 0x1c) = 2160u;
    *(uint64_t *)(void *)(uhd_buffer + 0x30) = UINT64_C(0xa10000000);
    *(uint32_t *)(void *)(uhd_buffer + 0xb8) = 3u;
    assert(fx_z63_nraw_budget((uintptr_t)uhd_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)uhd_buffer);
    assert(host_stock_index == 3u);
    assert(*(uint32_t *)(void *)(uhd_buffer + 0xb8) == 3u);
    assert(atomic_load(&host_port.nraw.capped) == 0u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 5u); /* no lowering: no copy */

    /* High keeps index 2 at 4K and caps open gate 6060x4040 to index 1. */
    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_NRAW_SET;
    request.arg[3] = FX_Z63_NRAW_HIGH;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_a, token, &cookie, &request, &reply) == FX_OK);
    *(uint32_t *)(void *)(uhd_buffer + 0xb8) = 2u;
    assert(fx_z63_nraw_budget((uintptr_t)uhd_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)uhd_buffer);
    assert(host_stock_index == 2u);
    assert(*(uint32_t *)(void *)(uhd_buffer + 0xb8) == 2u);
    assert(atomic_load(&host_port.nraw.capped) == 0u);
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 8u;
    assert(atomic_exchange(&host_port.nraw.lock, 1u) == 0u);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    atomic_store(&host_port.nraw.lock, 0u);
    assert(host_stock_index == 1u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(atomic_load(&host_port.nraw.capped) == 1u);
    assert(atomic_load(&host_port.nraw.gate_copies) == 6u);

    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_NRAW_SET;
    request.arg[3] = FX_Z63_NRAW_FINE;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_a, token, &cookie, &request, &reply) == FX_OK);

    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_NRAW_CLEAR;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_a, token, &cookie, &request, &reply) == FX_OK);
    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_NRAW_STATUS;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_a, token, &cookie, &request, &reply) == FX_OK);
    memcpy(&status, reply.data, sizeof(status));
    assert(status.tier == (uint32_t)FX_Z63_NRAW_NONE);

    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) == (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 8u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    memset(request_buffer, 0, sizeof(request_buffer));
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 8u;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) == (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 8u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);

    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_a, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u);
    assert(atomic_load(&host_port.nraw.bound) == 0u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_a, token, &cookie, 0, 0) == FX_STALE);

    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_b, other, &cookie_b, 0, 0) == FX_OK);
    assert(cookie_b == other);
    memset(&request, 0, sizeof(request));
    request.arg[2] = Z63_NRAW_SET;
    request.arg[3] = FX_Z63_NRAW_FINE;
    assert(fx_z63_nraw_resource(FX_RESOURCE_CALL, &owner_b, other, &cookie_b, &request, &reply) == FX_OK);
    memset(request_buffer, 0, sizeof(request_buffer));
    *(uint32_t *)(void *)(request_buffer + 0x00) = 10u;
    *(uint32_t *)(void *)(request_buffer + 0x10) = 6u;
    *(uint16_t *)(void *)(request_buffer + 0x1a) = 6060u;
    *(uint16_t *)(void *)(request_buffer + 0x1c) = 4040u;
    *(uint64_t *)(void *)(request_buffer + 0x30) = UINT64_C(0xa10000000);
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 8u;
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) == (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 1u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 8u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_PANIC, &owner_a, token, &cookie_b, 0, 0) == FX_STALE);
    assert(fx_z63_nraw_resource(FX_RESOURCE_PANIC, &owner_b, other, &cookie_b, 0, 0) == FX_OK);
    assert(cookie_b == other);
    assert(atomic_load(&host_port.nraw.bound) == 0u);
    assert(atomic_load(&host_port.nraw.tier) == (uint32_t)FX_Z63_NRAW_NONE);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) == (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 8u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_b, other, &cookie_b, 0, 0) == FX_OK);
    assert(cookie_b == 0u);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_b, other, &cookie_b, 0, 0) == FX_STALE);

    cookie = 0u;
    assert(fx_z63_nraw_resource(FX_RESOURCE_ATTACH, &owner_a, token3, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_nraw_resource(FX_RESOURCE_DETACH, &owner_a, token3, &cookie, 0, 0) == FX_OK);

    /* The native-menu path selects an absolute factor and the Fenestra master
     * switch restores stock without clearing the remembered selection. */
    memset(request_buffer, 0, sizeof(request_buffer));
    *(uint32_t *)(void *)(request_buffer + 0x00) = 10u;
    *(uint16_t *)(void *)(request_buffer + 0x1a) = 3840u;
    *(uint16_t *)(void *)(request_buffer + 0x1c) = 2160u;
    *(uint64_t *)(void *)(request_buffer + 0x30) = UINT64_C(0xa10000000);
    *(uint32_t *)(void *)(request_buffer + 0xb8) = 2u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_NORMAL) == 0);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 2u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_NORMAL) == 1);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 7u);
    assert(*(uint32_t *)(void *)(request_buffer + 0xb8) == 2u);
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_BASIC) == 1);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 0u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_nraw_budget((uintptr_t)request_buffer, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)request_buffer);
    assert(host_stock_index == 2u);

    /* MovieFileType 6 remaining-time rows: High/Fine/Normal/Basic scale the
     * stock High/Normal row pair with the cap and restore stock on fallback. */
    memset(host_row_table, 0, sizeof(host_row_table));
    set_pair(4u, 6060u, 3410u, UINT64_C(1518000000), UINT64_C(778000000));
    set_pair(18u, 3996u, 2248u, UINT64_C(678000000), UINT64_C(358000000));
    set_pair(20u, 6060u, 4040u, UINT64_C(1800000000), UINT64_C(900000000));
    set_pair(22u, 3840u, 2160u, UINT64_C(9000000), UINT64_C(5000000));
    host_file_type = 6u;
    host_get_file_type_ok = 1;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    atomic_store_explicit(&host_port.item51.nraw_selected, 0u, memory_order_release);
    atomic_store_explicit(&host_port.nraw.bound, 0u, memory_order_release);
    atomic_store_explicit(&host_port.nraw.tier, (uint32_t)FX_Z63_NRAW_NONE, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    assert(fx_z63_r3d_nraw_row_bps(27u, UINT64_C(778000000)) == UINT64_C(778000000));
    assert(fx_z63_r3d_nraw_row_bps(46u, UINT64_C(1518000000)) == UINT64_C(1518000000));

    {
        const struct { uint32_t tier, factor; } menu_tiers[] = {
            {FX_Z63_NRAW_HIGH, 30u},
            {FX_Z63_NRAW_FINE, 20u},
            {FX_Z63_NRAW_NORMAL, 15u},
            {FX_Z63_NRAW_BASIC, 10u},
        };
        uint64_t previous_bps = UINT64_MAX;
        for (unsigned i = 0u; i < sizeof(menu_tiers) / sizeof(menu_tiers[0]); ++i) {
            uint32_t tier = menu_tiers[i].tier;
            uint32_t factor = menu_tiers[i].factor;
            assert(fx_z63_item51_select_nraw(&host_port, tier) == 1);
            uint64_t high = fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000));
            uint64_t norm = fx_z63_r3d_nraw_row_bps(27u, UINT64_C(778000000));
            assert(high == scale_expected(1518000000, 778000000, factor));
            assert(norm == high);
            /* Higher bitrate means shorter remaining time: High <= Fine <=
             * Normal <= Basic when expressed as remaining-time duration. */
            assert(high <= previous_bps);
            previous_bps = high;
            assert(fx_z63_r3d_nraw_row_bps(18u, UINT64_C(678000000)) ==
                   scale_expected(678000000, 358000000, factor));
            assert(fx_z63_r3d_nraw_row_bps(41u, UINT64_C(358000000)) ==
                   scale_expected(678000000, 358000000, factor));
            assert(fx_z63_r3d_nraw_row_bps(5u, UINT64_C(12345)) == UINT64_C(12345));
        }
    }

    /* 6K open-gate High caps 8(2.5) -> 1(2.0), equal to Fine; Normal and
     * Basic continue the same duration ordering. */
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_HIGH) == 1);
    uint64_t cap_high = fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000));
    uint64_t cap_norm = fx_z63_r3d_nraw_row_bps(43u, UINT64_C(900000000));
    assert(cap_high == scale_expected(1800000000, 900000000, 20u));
    assert(cap_norm == cap_high);
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_FINE) == 1);
    assert(fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000)) == cap_high);
    assert(fx_z63_r3d_nraw_row_bps(43u, UINT64_C(900000000)) == cap_norm);
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_NORMAL) == 1);
    uint64_t normal = fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000));
    assert(normal == UINT64_C(900000000));
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_BASIC) == 1);
    uint64_t basic = fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000));
    assert(basic == UINT64_C(600000000));
    assert(cap_high >= normal && normal >= basic);

    /* Last valid row 45 scales; row 46 and malformed/empty rows fall back. */
    assert(fx_z63_item51_select_nraw(&host_port, FX_Z63_NRAW_FINE) == 1);
    assert(fx_z63_r3d_nraw_row_bps(45u, UINT64_C(5000000)) ==
           scale_expected(9000000, 5000000, 20u));
    assert(fx_z63_r3d_nraw_row_bps(46u, UINT64_C(5000000)) == UINT64_C(5000000));
    assert(fx_z63_r3d_nraw_row_bps(4u, 0u) == 0u);
    set_pair(6u, 3840u, 2160u, UINT64_C(1000), UINT64_C(1000));
    assert(fx_z63_r3d_nraw_row_bps(6u, UINT64_C(1000)) == UINT64_C(1000));

    /* Other MovieFileType values, getter failure and master off stay stock. */
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1024666666));
    for (uint32_t file_type = 0u; file_type <= 8u; ++file_type) {
        if (file_type == 6u) continue;
        host_file_type = file_type;
        assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
        assert(fx_z63_r3d_nraw_row_bps(27u, UINT64_C(778000000)) == UINT64_C(778000000));
    }
    host_get_file_type_ok = 0;
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    host_get_file_type_ok = 1;
    host_file_type = 6u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    assert(fx_z63_r3d_nraw_row_bps(27u, UINT64_C(778000000)) == UINT64_C(778000000));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1024666666));
    atomic_store_explicit(&host_port.item51.nraw_selected, 0u, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));

    /* WLM lease rows are relative to the stock High/Normal pairs and keep
     * their own ordering; CLEAR/invalid/unbound restore stock. */
    atomic_store_explicit(&host_port.nraw.bound, 1u, memory_order_release);
    atomic_store_explicit(&host_port.nraw.tier, FX_Z63_NRAW_FINE, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1024666666));
    assert(fx_z63_r3d_nraw_row_bps(27u, UINT64_C(778000000)) == UINT64_C(778000000));
    atomic_store_explicit(&host_port.nraw.tier, FX_Z63_NRAW_BASIC, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(20u, UINT64_C(1800000000)) == cap_high);
    assert(fx_z63_r3d_nraw_row_bps(43u, UINT64_C(900000000)) == basic);
    atomic_store_explicit(&host_port.nraw.tier, (uint32_t)FX_Z63_NRAW_NONE, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(4u, UINT64_C(1518000000)) == UINT64_C(1518000000));
    atomic_store_explicit(&host_port.nraw.tier, 9u, memory_order_release);
    assert(fx_z63_r3d_nraw_row_bps(43u, UINT64_C(900000000)) == UINT64_C(900000000));
    atomic_store_explicit(&host_port.nraw.bound, 0u, memory_order_release);
    atomic_store_explicit(&host_port.nraw.tier, (uint32_t)FX_Z63_NRAW_NONE, memory_order_release);
    return 0;
}
