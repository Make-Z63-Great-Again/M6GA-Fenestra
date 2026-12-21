#include "../src/platform/z63_c201/video_controls.h"
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/prores.h"
#if FX_Z63_PRO_RES_WRITER
#include "../src/platform/z63_c201/prores_writer_routes.h"
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
static FxPlatformOwner host_owner;
static FxPlatformOwner other_owner;
static FxServiceReply host_reply;
static uint64_t host_cookie;
static const uint64_t host_token = 0x1234u;
static uint32_t native_type = 2u, native_tone = 0u, native_volume = 15u;
static int native_set_fail;
static int native_tone_fail;
static int native_type_get_budget = -1;

uint32_t fx_test_z63_movie_state;
int32_t fx_test_z63_monitor_dispatch = 1, fx_test_z63_monitor_ack = 1;
uint32_t fx_test_z63_monitor_active = 1u, fx_test_z63_monitor_applied = 15u;

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    switch (key) {
    case 0x03000f33u: *value = native_volume; return 1u;
    case 0x06000f06u:
        if (native_type_get_budget == 0) return 0u;
        if (native_type_get_budget > 0) --native_type_get_budget;
        *value = native_type;
        return 1u;
    case 0x06000f3du: *value = native_tone; return 1u;
    default: return 0u;
    }
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    if (key == 0x03000f33u) {
        if (value > 30u) return 0u;
        native_volume = value;
        return 1u;
    }
    if (key == 0x06000f06u) {
        if (native_set_fail) return 0u;
        native_type = value;
        return 1u;
    }
    if (key == 0x06000f3du) {
        if (native_set_fail || native_tone_fail) return 0u;
        native_tone = value;
        return 1u;
    }
    return 0u;
}

uint64_t fx_test_z63_prores_rate_word(uint32_t row, uint32_t word)
{
    static const uint64_t table[12][3] = {
        {UINT64_C(0x75300bd01500), UINT64_C(0x1000003e9), UINT64_C(0x78000000)},
        {UINT64_C(0x61a80bd01500), UINT64_C(0x1000003e8), UINT64_C(0x64000000)},
        {UINT64_C(0x5dc00bd01500), UINT64_C(0x1000003e9), UINT64_C(0x60400000)},
        {UINT64_C(0xea6008700f00), UINT64_C(0x1000003e9), UINT64_C(0x7a800000)},
        {UINT64_C(0xc35008700f00), UINT64_C(0x1000003e8), UINT64_C(0x66800000)},
        {UINT64_C(0x753008700f00), UINT64_C(0x1000003e9), UINT64_C(0x3d400000)},
        {UINT64_C(0x61a808700f00), UINT64_C(0x1000003e8), UINT64_C(0x33400000)},
        {UINT64_C(0x5dc008700f00), UINT64_C(0x1000003e9), UINT64_C(0x31600000)},
        {UINT64_C(0xea6004380780), UINT64_C(0x1000003e9), UINT64_C(0x1ea00000)},
        {UINT64_C(0xc35004380780), UINT64_C(0x1000003e8), UINT64_C(0x19a00000)},
        {UINT64_C(0x1d4c004380780), UINT64_C(0x1000003e9), UINT64_C(0x3d400000)},
        {UINT64_C(0x186a004380780), UINT64_C(0x1000003e8), UINT64_C(0x33400000)},
    };
    return row < 12u && word < 3u ? table[row][word] : 0u;
}

void fx_z63_video_native_monitor(uint32_t active)
{
    if (active) fx_test_z63_monitor_applied = native_volume;
}

int fx_z63_port_admits_modules(void) { return 1; }
FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
int fx_z63_record_active(void) { return 0; }
/* The ProRes service fixture links no opengate.c: no plan is ever latched,
 * so the rate row keeps its stock height and bps. */
int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num, uint64_t *den)
{
    (void)row; (void)num; (void)den;
    return 0;
}

#if FX_Z63_PRO_RES_WRITER
uintptr_t fx_test_z63_prores_template_address;
uintptr_t fx_test_z63_prores_nctg_pointer;
uint32_t fx_test_z63_prores_type_mode, fx_test_z63_prores_type_range1;
uint32_t fx_test_z63_prores_type_range2, fx_test_z63_prores_type_value;
uint32_t fx_test_z63_prores_type_out;

uint64_t fx_z63_prores_stock_type(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a0; (void)a1; (void)a2; (void)a3;
    (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}

uint64_t fx_z63_prores_stock_template(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a0; (void)a1; (void)a2; (void)a3;
    (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}

uint64_t fx_z63_prores_stock_fourcc(uint64_t a0) { return a0; }
uint64_t fx_z63_prores_stock_nctg(uint64_t a0, uint64_t a1)
{
    (void)a0; (void)a1;
    return 1u;
}
#endif

void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *a, const void *b, size_t bytes) { return memcmp(a, b, bytes); }

static Z63VideoStatus status(void)
{
    FxServiceRequest request = {0};
    Z63VideoStatus out;
    memset(&host_reply, 0, sizeof(host_reply));
    request.arg[2] = Z63_VIDEO_STATUS;
    FxResult result = fx_z63_video_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                            &host_cookie, &request, &host_reply);
    assert(result == FX_OK);
    assert(host_reply.bytes == sizeof(out));
    memcpy(&out, host_reply.data, sizeof(out));
    return out;
}

static FxResult set_control(uint32_t revision, uint32_t control, uint32_t value)
{
    FxServiceRequest request = {0};
    Z63VideoSet set = {.expected_revision = revision, .control = control, .value = value};
    memset(&host_reply, 0, sizeof(host_reply));
    request.arg[2] = Z63_VIDEO_SET;
    request.bytes = sizeof(set);
    memcpy(request.data, &set, sizeof(set));
    return fx_z63_video_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                 &host_cookie, &request, &host_reply);
}

static void setup(void)
{
    memset(&host_port, 0, sizeof(host_port));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    memset(&host_owner, 0, sizeof(host_owner));
    memset(&other_owner, 0, sizeof(other_owner));
    atomic_store_explicit(&host_owner.phase, FX_OWNER_RUNNING, memory_order_release);
    host_owner.capabilities = FX_SDK_BINDING;
    atomic_store_explicit(&other_owner.phase, FX_OWNER_RUNNING, memory_order_release);
    other_owner.capabilities = FX_SDK_BINDING;
    host_cookie = 0u;
    native_type = 2u;
    native_tone = 0u;
    native_tone_fail = 0;
    native_type_get_budget = -1;
    native_volume = 15u;
    native_set_fail = 0;
    fx_test_z63_movie_state = 0u;
    fx_test_z63_monitor_dispatch = 1;
    fx_test_z63_monitor_ack = 1;
    fx_test_z63_monitor_active = 1u;
    fx_test_z63_monitor_applied = 15u;
}

int main(void)
{
    setup();
    Z63VideoStatus s = status();
    assert(s.revision == 1u);
    assert(s.readable & (1u << Z63_VIDEO_MONITOR_VOLUME));
    assert(s.value[Z63_VIDEO_MONITOR_VOLUME] == 15u);
    assert(s.readable & (1u << Z63_VIDEO_PRORES_422));
    assert(s.value[Z63_VIDEO_PRORES_422] == FX_Z63_PRO_RES_HQ);
    assert(s.writable & (1u << Z63_VIDEO_PRORES_422));

    /* Stale revision is rejected before any native write. */
    assert(set_control(s.revision + 1u, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_STALE);
    assert(native_type == 2u);

    /* Selecting HQ switches the stock file type to 4 and captures the old type. */
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(native_type == 4u);
    assert(host_port.prores_captured == 1u);
    s = status();
    assert(s.value[Z63_VIDEO_PRORES_422] == FX_Z63_PRO_RES_HQ);

    /* 422/LT/Proxy need the external G4 writer; they are not enabled. */
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_422) == FX_CAPABILITY);
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_LT) == FX_CAPABILITY);
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_PROXY) == FX_CAPABILITY);
    assert(native_type == 4u);

    /* Recording makes the control read-only and rejects the request as busy. */
    fx_test_z63_movie_state = 1u;
    s = status();
    assert(!(s.writable & (1u << Z63_VIDEO_PRORES_422)));
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_BUSY);
    fx_test_z63_movie_state = 0u;
    s = status();

    /* A different owner cannot detach the capture. */
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &other_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);

    /* A detach while recording keeps the stock release order and defers restore. */
    fx_test_z63_movie_state = 1u;
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u && host_port.prores_pending == 1u);
    fx_test_z63_movie_state = 0u;
    s = status();
    assert(native_type == 2u && host_port.prores_captured == 0u && host_port.prores_pending == 0u);
    assert(host_port.prores_restore == 1u);

    /* Panic from the owning lease restores when idle. */
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    native_type = 3u;
    assert(fx_z63_video_resource(FX_RESOURCE_PANIC, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(native_type == 2u && host_port.prores_captured == 0u);

    /* A fresh HQ selection re-captures the new type. */
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);

    /* A partial type/tone failure restores the type and stays retryable. */
    setup();
    native_type = 3u;
    native_tone = 3u;
    native_tone_fail = 1;
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_IO);
    assert(native_type == 3u && native_tone == 3u);
    assert(host_port.prores_captured == 0u && host_port.prores_restore == 1u);
    native_tone_fail = 0;
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(native_type == 4u);

    /* A detach whose native restore fails keeps the lease with its owner and
     * retries on the next request instead of stranding the capture. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    native_set_fail = 1;
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_IO);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 1u &&
           host_port.prores_owner == (uintptr_t)&host_owner);
    native_set_fail = 0;
    s = status();
    assert(native_type == 2u && host_port.prores_captured == 0u && host_port.prores_pending == 0u);

    /* A dead ProRes getter must not take the headphone row down with it. */
    setup();
    native_type_get_budget = 0;
    s = status();
    assert(s.readable & (1u << Z63_VIDEO_MONITOR_VOLUME));
    assert(s.value[Z63_VIDEO_MONITOR_VOLUME] == 15u);
    assert(!(s.readable & (1u << Z63_VIDEO_PRORES_422)));
    assert(!(s.writable & (1u << Z63_VIDEO_PRORES_422)));
    assert(set_control(s.revision, Z63_VIDEO_MONITOR_VOLUME, 7) == FX_OK);
    assert(native_volume == 7u);
    s = status();
    assert(s.value[Z63_VIDEO_MONITOR_VOLUME] == 7u);
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_IO);
    assert(native_type == 2u);
    native_type_get_budget = -1;

    /* An inconsistent final readback rolls back, keeps the capture pending and
     * completes on the next service request. */
    setup();
    s = status();
    native_type_get_budget = 3;
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_INTEGRITY);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 1u && host_port.prores_owner == 0u);
    native_type_get_budget = -1;
    s = status();
    assert(native_type == 2u && host_port.prores_captured == 0u && host_port.prores_pending == 0u);
    assert(host_port.prores_restore == 1u);

    /* A DETACH that lands while a service call holds the state queues the
     * requester and the worker tick completes it without a service request. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 0u &&
           host_port.prores_owner == (uintptr_t)&host_owner);
    assert(atomic_load_explicit(&host_port.prores_retire[0].state,
                                memory_order_acquire) == 2u);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 2u && host_port.prores_captured == 0u && host_port.prores_pending == 0u);
    assert(host_port.prores_owner == 0u);

    /* The drain hook keeps retrying when the state is busy and never skips the
     * only stop callback. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    fx_test_z63_movie_state = 1u;
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(host_port.prores_pending == 1u && native_type == 4u);
    fx_test_z63_movie_state = 0u;
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    fx_z63_prores_stop_drained(&host_port, 0u);
    assert(host_port.prores_pending == 1u && native_type == 4u);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 2u && host_port.prores_captured == 0u && host_port.prores_pending == 0u);

    /* A foreign owner that misses the lock must not retire the captured lease
     * when the queued identity is checked. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &other_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 0u &&
           host_port.prores_owner == (uintptr_t)&host_owner);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(native_type == 2u && host_port.prores_captured == 0u);

    /* The owning owner with a stale token is treated the same way. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token ^ 1u,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 0u &&
           host_port.prores_owner == (uintptr_t)&host_owner);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);

    /* Foreign first, legit second while the lock is held: both entries queue,
     * and only the matching identity may retire the captured lease. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &other_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 2u && host_port.prores_captured == 0u);
    assert(host_port.prores_owner == 0u);

    /* Legit first, foreign second: same contract, queue order independent. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &other_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 2u && host_port.prores_captured == 0u);

    /* The queue only claims empty slots: four foreign detaches fill it, the
     * fifth stays BUSY, and the lease survives for a later retry. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    atomic_store_explicit(&host_port.video_lock, 1u, memory_order_release);
    for (unsigned i = 0u; i < 4u; ++i)
        assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &other_owner, host_token,
                                     &host_cookie, 0, &host_reply) == FX_OK);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &other_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_BUSY);
    atomic_store_explicit(&host_port.video_lock, 0u, memory_order_release);
    fx_z63_prores_service(&host_port);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 0u &&
           host_port.prores_owner == (uintptr_t)&host_owner);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(native_type == 2u && host_port.prores_captured == 0u);

#if FX_Z63_PRO_RES_WRITER
    /* The G4 writer lease: install on a grade, stock NCTG on HQ, restore on
     * detach, and no non-HQ advertisement once the preimage moved. */
    setup();
    fx_test_z63_prores_nctg_pointer = 0x40707038u;
    fx_z63_prores_writer_probe(&host_port);
    assert(host_port.prores_writer_ready == 1u && host_port.prores_writer_active == 0u);
    s = status();
    assert(s.writable & (1u << Z63_VIDEO_PRORES_422));
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_422) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_422 &&
           host_port.prores_writer_active == 1u);
    assert(fx_test_z63_prores_nctg_pointer == (uintptr_t)fx_z63_prores_nctg_route);
    s = status();
    assert(s.value[Z63_VIDEO_PRORES_422] == FX_Z63_PRO_RES_422);
    /* Same lease, HQ again: the writer must hand NCTG back to the stock getter. */
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(fx_test_z63_prores_nctg_pointer == 0x40707038u);
    assert(host_port.prores_writer_active == 0u &&
           host_port.prores_grade == FX_Z63_PRO_RES_HQ);
    s = status();
    assert(s.value[Z63_VIDEO_PRORES_422] == FX_Z63_PRO_RES_HQ);
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_LT) == FX_OK);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_LT);
    assert(fx_test_z63_prores_nctg_pointer == (uintptr_t)fx_z63_prores_nctg_route);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(fx_test_z63_prores_nctg_pointer == 0x40707038u && native_type == 2u);
    assert(host_port.prores_captured == 0u && host_port.prores_writer_active == 0u &&
           host_port.prores_writer_ready == 1u);

    /* A second session reuses the same route. */
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_PROXY) == FX_OK);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_PROXY);
    assert(fx_z63_video_resource(FX_RESOURCE_DETACH, &host_owner, host_token,
                                 &host_cookie, 0, &host_reply) == FX_OK);
    assert(fx_test_z63_prores_nctg_pointer == 0x40707038u && native_type == 2u);

    /* A moved NCTG preimage withdraws the non-HQ writability immediately. */
    fx_test_z63_prores_nctg_pointer = 0x1234u;
    assert(!fx_z63_prores_writer_route_available(&host_port));
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_422) == FX_CAPABILITY);
    assert(native_type == 2u && host_port.prores_captured == 0u &&
           host_port.prores_writer_ready == 0u && host_port.prores_writer_active == 0u);
#endif

    /* ProRes remaining-time rows: HQ stays the 1.0 stock baseline, 422/LT/
     * Proxy scale by 147/102/45 over 220 and round to 0x100000 bps. */
    setup();
#if FX_Z63_PRO_RES_WRITER
    fx_test_z63_prores_nctg_pointer = 0x40707038u;
    fx_z63_prores_writer_probe(&host_port);
#endif
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    uint64_t row[3] = {
        fx_test_z63_prores_rate_word(0u, 0u),
        fx_test_z63_prores_rate_word(0u, 1u),
        fx_test_z63_prores_rate_word(0u, 2u),
    };
#if FX_Z63_PRO_RES_WRITER
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x78000000));
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_422) == FX_OK);
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x50300000));
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_LT) == FX_OK);
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x37a00000));
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_PROXY) == FX_OK);
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x18900000));
    row[0] = fx_test_z63_prores_rate_word(8u, 0u);
    row[1] = fx_test_z63_prores_rate_word(8u, 1u);
    row[2] = fx_test_z63_prores_rate_word(8u, 2u);
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x6400000));
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_LT) == FX_OK);
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0xe300000));
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_422) == FX_OK);
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x14700000));
    for (uint32_t k = 0u; k < 12u; ++k) {
        row[0] = fx_test_z63_prores_rate_word(k, 0u);
        row[1] = fx_test_z63_prores_rate_word(k, 1u);
        row[2] = fx_test_z63_prores_rate_word(k, 2u);
        const uint64_t stock = row[2];
        s = status();
        assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_422) == FX_OK);
        const uint64_t g1 = fx_z63_prores_row_bps(row, stock);
        s = status();
        assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_LT) == FX_OK);
        const uint64_t g2 = fx_z63_prores_row_bps(row, stock);
        s = status();
        assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_PROXY) == FX_OK);
        const uint64_t g3 = fx_z63_prores_row_bps(row, stock);
        assert(stock > g1 && g1 > g2 && g2 > g3);
    }
    /* Foreign row, non-ProRes, invalid tone, inactive writer and master off
     * all fall back to the stock bps. */
    row[0] = fx_test_z63_prores_rate_word(0u, 0u);
    row[1] = fx_test_z63_prores_rate_word(0u, 1u);
    row[2] = fx_test_z63_prores_rate_word(0u, 2u);
    const uint64_t base_stock = row[2];
    row[0] = UINT64_C(0x1234);
    assert(fx_z63_prores_row_bps(row, base_stock) == base_stock);
    row[0] = fx_test_z63_prores_rate_word(0u, 0u);
    native_type = 2u;
    assert(fx_z63_prores_row_bps(row, base_stock) == base_stock);
    native_type = 4u;
    native_tone = 3u;
    assert(fx_z63_prores_row_bps(row, base_stock) == base_stock);
    native_tone = 0u;
    host_port.prores_writer_active = 0u;
    assert(fx_z63_prores_row_bps(row, base_stock) == base_stock);
    host_port.prores_writer_active = 1u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_prores_row_bps(row, base_stock) == base_stock);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
#else
    (void)row;
#endif

    /* Without the writer hooks, the ProRes rate row stays stock. */
    setup();
    {
        const uint64_t stock = fx_test_z63_prores_rate_word(0u, 2u);
        uint64_t fallback_row[3] = {fx_test_z63_prores_rate_word(0u, 0u),
                                    fx_test_z63_prores_rate_word(0u, 1u), stock};
        assert(fx_z63_prores_row_bps(fallback_row, stock) == stock);
    }

    /* Fenestra master switch Off: the grade row is read-only at the stock HQ
     * value, SET is refused, and a captured grade is released to stock. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    assert(host_port.prores_captured == 1u && native_type == 4u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    s = status();
    assert(s.readable & (1u << Z63_VIDEO_PRORES_422));
    assert(!(s.writable & (1u << Z63_VIDEO_PRORES_422)));
    assert(s.value[Z63_VIDEO_PRORES_422] == FX_Z63_PRO_RES_HQ);
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_CAPABILITY);
    fx_z63_prores_master_off(&host_port);
    assert(native_type == 2u && host_port.prores_captured == 0u);
    /* While a movie records the switch keeps the captured settings deferred. */
    setup();
    s = status();
    assert(set_control(s.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ) == FX_OK);
    fx_test_z63_movie_state = 1u;
    fx_z63_prores_master_off(&host_port);
    assert(native_type == 4u && host_port.prores_captured == 1u &&
           host_port.prores_pending == 1u);

    puts("fixture: healthy readback -> HQ type/tone -> writer gate -> busy -> restore");
    return 0;
}
