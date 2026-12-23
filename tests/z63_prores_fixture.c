#include "../src/platform/z63_c201/video_controls.h"
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/prores.h"
#include "../src/platform/z63_c201/prores_writer_routes.h"
#include "../src/platform/z63_c201/sdk_services/z63_menu_declare.h"
#include <assert.h>

void z63_menu2_bind_place_hook(uint32_t place, uint32_t control,
                               const FxZ63Menu2PlaceHook *hook)
{
    (void)place; (void)control; (void)hook;
}
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
static FxPlatformOwner host_owner;
static FxPlatformOwner other_owner;
static FxServiceReply host_reply;
static uint64_t host_cookie;
static const uint64_t host_token = UINT64_C(0x1234);

static uint32_t native_type = 2u, native_tone = 0u, native_volume = 15u;
static int native_set_fail;
static int native_set_ignores;
static int native_tone_fail;
static int native_type_get_fail;
static int open_gate_row_enabled;
static uint64_t open_gate_num = 1u, open_gate_den = 1u;

uint32_t fx_test_z63_movie_state;
int32_t fx_test_z63_monitor_dispatch = 1, fx_test_z63_monitor_ack = 1;
uint32_t fx_test_z63_monitor_active = 1u, fx_test_z63_monitor_applied = 15u;

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    switch (key) {
    case 0x03000f33u: *value = native_volume; return 1u;
    case 0x06000f06u:
        if (native_type_get_fail) return 0u;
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
        if (!native_set_ignores) native_type = value;
        return 1u;
    }
    if (key == 0x06000f3du) {
        if (native_set_fail || native_tone_fail) return 0u;
        if (!native_set_ignores) native_tone = value;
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

int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num, uint64_t *den)
{
    (void)row;
    if (!open_gate_row_enabled) return 0;
    if (num) *num = open_gate_num;
    if (den) *den = open_gate_den;
    return 1;
}

uintptr_t fx_test_z63_prores_template_address;
uintptr_t fx_test_z63_prores_nctg_pointer;
uint32_t fx_test_z63_prores_type_mode, fx_test_z63_prores_type_range1;
uint32_t fx_test_z63_prores_type_range2, fx_test_z63_prores_type_value;
uint32_t fx_test_z63_prores_type_out;

static uint8_t template_stock[FX_Z63_PRO_RES_TEMPLATE_MAX];
static uint8_t template_capture[FX_Z63_PRO_RES_TEMPLATE_MAX];
static uintptr_t template_pointer;
static uint32_t stock_fourcc_result;

uint64_t fx_z63_prores_stock_type(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return a0 + UINT64_C(0x10);
}

uint64_t fx_z63_prores_stock_template(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    template_pointer = (uintptr_t)a1;
    if (a1)
        memcpy(template_capture, (const void *)(uintptr_t)a1,
               sizeof(template_capture));
    return UINT64_C(0x22);
}

uint64_t fx_z63_prores_stock_fourcc(uint64_t a0)
{
    (void)stock_fourcc_result;
    return a0;
}

uint64_t fx_z63_prores_stock_nctg(uint64_t a0, uint64_t a1)
{
    (void)a0; (void)a1;
    return 1u;
}

void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *a, const void *b, size_t bytes) { return memcmp(a, b, bytes); }

static void setup(void)
{
    memset(&host_port, 0, sizeof(host_port));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    memset(&host_owner, 0, sizeof(host_owner));
    memset(&other_owner, 0, sizeof(other_owner));
    host_owner.owner = 7u;
    host_owner.generation = 3u;
    host_owner.capabilities = FX_SDK_BINDING;
    atomic_store_explicit(&host_owner.phase, FX_OWNER_RUNNING, memory_order_release);
    other_owner.owner = 8u;
    other_owner.generation = 4u;
    other_owner.capabilities = FX_SDK_BINDING;
    atomic_store_explicit(&other_owner.phase, FX_OWNER_RUNNING, memory_order_release);
    host_cookie = 0u;
    memset(&host_reply, 0, sizeof(host_reply));
    native_type = 2u;
    native_tone = 0u;
    native_volume = 15u;
    native_set_fail = 0;
    native_set_ignores = 0;
    native_tone_fail = 0;
    native_type_get_fail = 0;
    open_gate_row_enabled = 0;
    open_gate_num = 1u;
    open_gate_den = 1u;
    fx_test_z63_movie_state = 0u;
    fx_test_z63_monitor_dispatch = 1;
    fx_test_z63_monitor_ack = 1;
    fx_test_z63_monitor_active = 1u;
    fx_test_z63_monitor_applied = 15u;
    fx_test_z63_prores_nctg_pointer = UINT64_C(0x40707038);
    fx_test_z63_prores_type_mode = 0u;
    fx_test_z63_prores_type_range1 = 2u;
    fx_test_z63_prores_type_range2 = 2u;
    fx_test_z63_prores_type_value = 0u;
    fx_test_z63_prores_type_out = 0u;
    memset(template_stock, 0, sizeof(template_stock));
    template_stock[0] = 0x5au;
    memcpy(template_stock + 4, "apch", 4u);
    template_stock[50] = 19u;
    memcpy(template_stock + 51, "Apple ProRes 422 HQ", 19u);
    template_stock[82] = 0xa5u;
    fx_test_z63_prores_template_address = (uintptr_t)template_stock;
    memset(template_capture, 0, sizeof(template_capture));
    template_pointer = 0u;
    stock_fourcc_result = 0u;
}

static FxResult call_op(uint32_t op, const void *data, uint32_t bytes,
                        FxServiceReply *reply)
{
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.operation = FX_S_PLATFORM;
    request.arg[2] = op;
    request.arg[3] = 0u;
    request.bytes = bytes;
    if (bytes && data)
        memcpy(request.data, data, bytes);
    if (reply)
        memset(reply, 0, sizeof(*reply));
    return fx_z63_prores_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                  &host_cookie, &request, reply);
}

static FxResult attach_service(void)
{
    return fx_z63_prores_resource(FX_RESOURCE_ATTACH, &host_owner, host_token,
                                  &host_cookie, 0, 0);
}

static FxResult detach_service(uint32_t op)
{
    return fx_z63_prores_resource(op, &host_owner, host_token, &host_cookie,
                                  0, 0);
}

static FxZ63ProResStatus get_status(void)
{
    FxZ63ProResStatus status;
    memset(&status, 0, sizeof(status));
    assert(call_op(FX_Z63_PRO_RES_STATUS, 0, 0u, &host_reply) == FX_OK);
    assert(host_reply.bytes == (uint32_t)sizeof(status));
    memcpy(&status, host_reply.data, sizeof(status));
    return status;
}

static FxZ63ProResPolicySet make_policy(uint32_t revision)
{
    static const char names[4][23] = {
        "Apple ProRes 422 HQ",
        "Apple ProRes 422",
        "Apple ProRes 422 LT",
        "Apple ProRes 422 Proxy",
    };
    static const uint8_t lengths[4] = {19u, 16u, 19u, 22u};
    static const char tails[4] = {'h', 'n', 's', 'o'};
    static const uint32_t from[4] = {
        UINT32_C(0x61706368), UINT32_C(0x6170636e),
        UINT32_C(0x61706373), UINT32_C(0x6170636f),
    };
    FxZ63ProResPolicySet policy;
    memset(&policy, 0, sizeof(policy));
    policy.expected_revision = revision;
    policy.file_type_prores = FX_Z63_PRO_RES_TYPE;
    policy.file_type_max = 15u;
    policy.tone_max = 2u;
    policy.grade_count = FX_Z63_PRO_RES_GRADE_COUNT;
    policy.template_len = FX_Z63_PRO_RES_TEMPLATE_MAX;
    policy.name_len_off = 50u;
    policy.name_off = 51u;
    policy.name_capacity = 31u;
    for (uint32_t g = 0u; g < FX_Z63_PRO_RES_GRADE_COUNT; ++g) {
        policy.fourcc_tail[g] = (uint32_t)(uint8_t)tails[g];
        policy.type_value[g] = g;
        policy.name_len[g] = lengths[g];
        memcpy(policy.names[g], names[g], 23u);
    }
    policy.fourcc_count = 4u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        policy.fourcc_from[i] = from[i];
        policy.fourcc_to[i] = UINT32_C(0x61706368);
    }
    policy.rate_rows = 12u;
    policy.rate_den = 220u;
    policy.rate_num[0] = 220u;
    policy.rate_num[1] = 147u;
    policy.rate_num[2] = 102u;
    policy.rate_num[3] = 45u;
    policy.rate_round = UINT32_C(1) << 19;
    policy.rate_unit = UINT32_C(1) << 20;
    policy.nctg_grade = FX_Z63_PRO_RES_GRADE_HQ;
    policy.nctg_file_type = FX_Z63_PRO_RES_TYPE;
    policy.nctg_from_class = 0u;
    policy.nctg_to_class = 1u;
    policy.type_min_grade = FX_Z63_PRO_RES_GRADE_422;
    policy.type_max_grade = FX_Z63_PRO_RES_GRADE_PROXY;
    policy.type_stock_value = 0u;
    return policy;
}

static void publish_policy(uint32_t revision)
{
    FxZ63ProResPolicySet policy = make_policy(revision);
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy),
                   &host_reply) == FX_OK);
}

static FxResult apply_grade(uint32_t revision, uint32_t grade, uint32_t flags,
                            uint32_t saved_type, uint32_t saved_tone)
{
    FxZ63ProResApply request = {
        revision, grade, flags, saved_type, saved_tone,
    };
    return call_op(FX_Z63_PRO_RES_APPLY, &request, sizeof(request), &host_reply);
}

static FxResult restore_snapshot(uint32_t revision, uint32_t flags,
                                 uint32_t saved_type, uint32_t saved_tone)
{
    FxZ63ProResRestore request = {
        revision, flags, saved_type, saved_tone,
    };
    return call_op(FX_Z63_PRO_RES_RESTORE, &request, sizeof(request),
                   &host_reply);
}

static void test_video_controls_read_only(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    memset(&port->video_lock, 0, sizeof(port->video_lock));
    FxServiceReply reply;
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.operation = FX_S_PLATFORM;
    request.arg[2] = Z63_VIDEO_STATUS;
    request.arg[3] = 0u;
    assert(fx_z63_video_resource(FX_RESOURCE_ATTACH, &host_owner, host_token,
                                 &host_cookie, &request, &reply) == FX_OK);
    assert(fx_z63_video_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                 &host_cookie, &request, &reply) == FX_OK);
    Z63VideoStatus status;
    assert(reply.bytes == (uint32_t)sizeof(status));
    memcpy(&status, reply.data, sizeof(status));
    const uint32_t mon_bit = 1u << Z63_VIDEO_MONITOR_VOLUME;
    const uint32_t pro_bit = 1u << Z63_VIDEO_PRORES_422;
    assert((status.readable & mon_bit) != 0u);
    assert((status.readable & pro_bit) != 0u);
    assert((status.writable & mon_bit) != 0u);
    assert((status.writable & pro_bit) == 0u);
    assert(status.value[Z63_VIDEO_PRORES_422] == FX_Z63_PRO_RES_HQ);

    Z63VideoSet set = {status.revision, Z63_VIDEO_PRORES_422, FX_Z63_PRO_RES_HQ};
    memset(&request, 0, sizeof(request));
    request.operation = FX_S_PLATFORM;
    request.arg[2] = Z63_VIDEO_SET;
    request.arg[3] = 0u;
    request.bytes = (uint32_t)sizeof(set);
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_video_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                 &host_cookie, &request, &reply) == FX_CAPABILITY);
    assert(native_type == 2u);
    set.expected_revision = status.revision + 1u;
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_video_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                 &host_cookie, &request, &reply) == FX_STALE);
    assert(fx_z63_video_resource(FX_RESOURCE_CALL, &host_owner, host_token,
                                 &host_cookie, &request, &reply) == FX_STALE);
}

static void test_attach_status_policy(void)
{
    assert(attach_service() == FX_OK);
    assert(host_cookie == host_token);
    assert(attach_service() == FX_BUSY);

    FxZ63ProResStatus status = get_status();
    assert(status.revision == 1u);
    assert(status.file_type == 2u && status.tone == 0u);
    assert(status.grade == FX_Z63_PRO_RES_GRADE_HQ);
    assert(status.movie == 0u);
    assert(status.writer_slot == FX_Z63_PRO_RES_SLOT_STOCK);
    assert(status.writer_ready == (FX_Z63_PRO_RES_WRITER ? 1u : 0u));
    assert(status.writer_active == 0u);
    assert(status.captured == 0u && status.pending == 0u);
    assert(status.bound == 1u && status.active == 0u);
    assert(status.owner == host_owner.owner &&
           status.generation == host_owner.generation);

    FxZ63ProResApply apply = {
        1u, FX_Z63_PRO_RES_GRADE_HQ, FX_Z63_PRO_RES_APPLY_WRITER_RESTORE,
        2u, 0u,
    };
    assert(call_op(FX_Z63_PRO_RES_APPLY, &apply, sizeof(apply),
                   &host_reply) == FX_STATE);
    assert(call_op(FX_Z63_PRO_RES_STATUS, 0, sizeof(uint32_t),
                   &host_reply) == FX_ARGUMENT);

    FxZ63ProResPolicySet policy = make_policy(1u);
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy) - 1u,
                   &host_reply) == FX_ARGUMENT);
    policy.expected_revision = 99u;
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy),
                   &host_reply) == FX_STALE);
    policy = make_policy(1u);
    policy.reserved[0] = 1u;
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy),
                   &host_reply) == FX_ARGUMENT);
    policy = make_policy(1u);
    policy.grade_count = 3u;
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy),
                   &host_reply) == FX_ARGUMENT);
    policy = make_policy(1u);
    policy.fourcc_count = 5u;
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy),
                   &host_reply) == FX_ARGUMENT);
    policy = make_policy(1u);
    policy.rate_unit = 0u;
    assert(call_op(FX_Z63_PRO_RES_POLICY, &policy, sizeof(policy),
                   &host_reply) == FX_ARGUMENT);
    publish_policy(1u);
    status = get_status();
    assert(status.revision == 1u && status.active == 1u);

    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.operation = FX_S_PLATFORM;
    request.arg[2] = FX_Z63_PRO_RES_STATUS;
    FxServiceReply reply;
    assert(fx_z63_prores_resource(FX_RESOURCE_CALL, &other_owner, host_token,
                                  &host_cookie, &request, &reply) == FX_STALE);
}

static void test_apply_validation_and_hq(void)
{
    assert(apply_grade(99u, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_STALE);
    assert(apply_grade(1u, 4u,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_ARGUMENT);
    assert(apply_grade(1u, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_ARGUMENT);
    assert(apply_grade(1u, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       UINT32_C(1) << 20, 2u, 0u) == FX_ARGUMENT);
    assert(apply_grade(1u, FX_Z63_PRO_RES_GRADE_422,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE, 2u, 0u) == FX_CAPABILITY);
    assert(apply_grade(1u, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 3u, 0u) == FX_STALE);
    fx_test_z63_movie_state = 1u;
    assert(apply_grade(1u, FX_Z63_PRO_RES_GRADE_422,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_INSTALL, 2u, 0u) == FX_BUSY);
    fx_test_z63_movie_state = 0u;

    assert(apply_grade(1u, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_OK);
    assert(host_reply.value[0] == 2u);
    assert(native_type == 4u && native_tone == 0u);
    assert(host_port.prores_captured == 1u);
    assert(host_port.prores_saved_type == 2u && host_port.prores_saved_tone == 0u);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_HQ);
    assert(host_port.prores_pending == 0u);
    assert(host_port.prores_owner == host_owner.owner);
    assert(host_port.prores_token == host_token);

    FxZ63ProResStatus status = get_status();
    assert(status.revision == 2u && status.file_type == 4u &&
           status.tone == 0u && status.grade == 0u);
    assert(status.captured == 1u && status.saved_type == 2u &&
           status.saved_tone == 0u && status.pending == 0u);
    assert(status.restore_state == 0u && status.last_result == 0u);
    uint32_t value = 9u, readable = 0u, writable = 1u;
    assert(fx_z63_prores_bridge_read(&host_port, &value, &readable, &writable,
                                     0u) == 1);
    assert(readable == 1u && writable == 0u && value == FX_Z63_PRO_RES_HQ);
}

static void test_non_hq_apply_and_writer_routes(void)
{
#if FX_Z63_PRO_RES_WRITER
    assert(apply_grade(2u, FX_Z63_PRO_RES_GRADE_422,
                       FX_Z63_PRO_RES_APPLY_WRITER_INSTALL, 2u, 0u) == FX_OK);
    assert(host_reply.value[0] == 3u);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_422);
    assert(host_port.prores_writer_active == 1u);
    assert(host_port.prores_writer_ready == 1u);
    assert(fx_test_z63_prores_nctg_pointer ==
           (uintptr_t)fx_z63_prores_nctg_route);
    FxZ63ProResStatus status = get_status();
    assert(status.revision == 3u && status.grade == FX_Z63_PRO_RES_GRADE_422);
    assert(status.writer_active == 1u &&
           status.writer_slot == FX_Z63_PRO_RES_SLOT_OWN);
    uint32_t value = 9u, readable = 0u, writable = 1u;
    assert(fx_z63_prores_bridge_read(&host_port, &value, &readable, &writable,
                                     0u) == 1);
    assert(readable == 1u && writable == 0u &&
           value == FX_Z63_PRO_RES_GRADE_422);

    /* Type gate rewrites only the exact stock window, once. */
    fx_test_z63_prores_type_mode = 0u;
    fx_test_z63_prores_type_range1 = 1u;
    fx_test_z63_prores_type_range2 = 3u;
    fx_test_z63_prores_type_value = 0u;
    fx_test_z63_prores_type_out = 0u;
    assert(fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                    UINT64_C(0xa03324e00)) == UINT64_C(0x11));
    assert(fx_test_z63_prores_type_out == 1u);
    fx_test_z63_prores_type_out = 5u;
    (void)fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                   UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 5u);
    fx_test_z63_prores_type_out = 0u;
    fx_test_z63_prores_type_range1 = 0u;
    (void)fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                   UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 0u);
    fx_test_z63_prores_type_range1 = 1u;
    fx_test_z63_prores_type_value = 1u;
    (void)fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                   UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 0u);

    /* Template gate rewrites FourCC, name length and NUL-padded name. */
    memset(template_capture, 0, sizeof(template_capture));
    template_pointer = 0u;
    const uint64_t tpl_result =
        fx_z63_prores_template_route(1u, fx_test_z63_prores_template_address,
                                     0x56u, 4u, 5u, 6u, 7u, 8u);
    assert(tpl_result == UINT64_C(0x22));
    assert(template_pointer != 0u &&
           template_pointer != fx_test_z63_prores_template_address);
    assert(template_capture[0] == 0x5au);
    assert(template_capture[4] == 'a' && template_capture[5] == 'p' &&
           template_capture[6] == 'c' && template_capture[7] == 'n');
    assert(template_capture[50] == 16u);
    assert(memcmp(template_capture + 51, "Apple ProRes 422", 16u) == 0);
    assert(template_capture[51u + 16u] == 0u);
    assert(template_capture[81] == 0u && template_capture[82] == 0xa5u);

    /* FourCC gate folds 422/LT/Proxy descriptions back to apch. */
    assert(fx_z63_prores_fourcc_route(UINT64_C(0x6170636e)) ==
           UINT64_C(0x61706368));
    assert(fx_z63_prores_fourcc_route(UINT64_C(0x61706373)) ==
           UINT64_C(0x61706368));
    assert(fx_z63_prores_fourcc_route(UINT64_C(0x6170636f)) ==
           UINT64_C(0x61706368));
    assert(fx_z63_prores_fourcc_route(UINT64_C(0x61706368)) ==
           UINT64_C(0x61706368));
    assert(fx_z63_prores_fourcc_route(UINT64_C(0x4e524157)) ==
           UINT64_C(0x4e524157));
    fx_test_z63_prores_type_out = 0u;
    fx_test_z63_prores_type_range1 = 1u;
    fx_test_z63_prores_type_range2 = 3u;
    fx_test_z63_prores_type_value = 0u;
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                             UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 1u);
    host_port.prores_grade = 0u;
    fx_test_z63_prores_type_out = 0u;
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                             UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 0u);
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_422;

    /* NCTG class gate applies only to HQ + type 4 + class 0 + guard 0. */
    _Alignas(8) uint8_t nctg_request[0x100];
    _Alignas(8) uint8_t nctg_out[0x100];
    memset(nctg_request, 0, sizeof(nctg_request));
    memset(nctg_out, 0, sizeof(nctg_out));
    *(uint32_t *)(void *)(nctg_request + 0x20u) = FX_Z63_PRO_RES_TYPE;
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_HQ;
    assert(fx_z63_prores_nctg_route((uint64_t)(uintptr_t)nctg_request,
                                    (uint64_t)(uintptr_t)nctg_out) == 1u);
    assert(*(uint32_t *)(void *)(nctg_out + 0xa8u) == 1u);
    memset(nctg_out, 0, sizeof(nctg_out));
    nctg_request[0xecu] = 1u;
    (void)fx_z63_prores_nctg_route((uint64_t)(uintptr_t)nctg_request,
                                   (uint64_t)(uintptr_t)nctg_out);
    assert(*(uint32_t *)(void *)(nctg_out + 0xa8u) == 0u);
    nctg_request[0xecu] = 0u;
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_422;
    (void)fx_z63_prores_nctg_route((uint64_t)(uintptr_t)nctg_request,
                                   (uint64_t)(uintptr_t)nctg_out);
    assert(*(uint32_t *)(void *)(nctg_out + 0xa8u) == 0u);
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_422;

    /* Master Off and non-active writer make every route transparent. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    fx_test_z63_prores_type_out = 0u;
    (void)fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                   UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 0u);
    assert(fx_z63_prores_fourcc_route(UINT64_C(0x6170636e)) ==
           UINT64_C(0x6170636e));
    template_pointer = 0u;
    (void)fx_z63_prores_template_route(1u, fx_test_z63_prores_template_address,
                                       0x56u, 4u, 5u, 6u, 7u, 8u);
    assert(template_pointer == fx_test_z63_prores_template_address);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);

    /* Remaining-time rows scale with the published policy, then Open Gate. */
    uint64_t row[3] = {
        fx_test_z63_prores_rate_word(0u, 0u),
        fx_test_z63_prores_rate_word(0u, 1u),
        fx_test_z63_prores_rate_word(0u, 2u),
    };
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x50300000));
    fx_test_z63_prores_type_range1 = 2u;
    fx_test_z63_prores_type_range2 = 2u;
    fx_test_z63_prores_type_value = 0u;
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x50300000));
    open_gate_row_enabled = 1;
    open_gate_num = 5u;
    open_gate_den = 4u;
    assert(fx_z63_prores_row_bps(row, row[2]) ==
           UINT64_C(0x643c0000));
    open_gate_row_enabled = 0;
    uint64_t foreign_row[3] = {1u, 2u, row[2]};
    assert(fx_z63_prores_row_bps(foreign_row, foreign_row[2]) ==
           foreign_row[2]);
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_LT;
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x37a00000));
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_PROXY;
    assert(fx_z63_prores_row_bps(row, row[2]) == UINT64_C(0x18900000));
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_HQ;
    assert(fx_z63_prores_row_bps(row, row[2]) == row[2]);
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_422;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    assert(fx_z63_prores_row_bps(row, row[2]) == row[2]);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    native_type = 2u;
    assert(fx_z63_prores_row_bps(row, row[2]) == row[2]);
    native_type = 4u;
#else
    assert(apply_grade(2u, FX_Z63_PRO_RES_GRADE_422,
                       FX_Z63_PRO_RES_APPLY_WRITER_INSTALL, 2u, 0u) ==
           FX_CAPABILITY);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_HQ);
    assert(host_port.prores_writer_active == 0u);
    assert(fx_test_z63_prores_nctg_pointer == UINT64_C(0x40707038));
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_422;
    host_port.prores_writer_active = 1u;
    uint64_t row[3] = {
        fx_test_z63_prores_rate_word(0u, 0u),
        fx_test_z63_prores_rate_word(0u, 1u),
        fx_test_z63_prores_rate_word(0u, 2u),
    };
    assert(fx_z63_prores_row_bps(row, row[2]) == row[2]);
    fx_test_z63_prores_type_out = 0u;
    fx_test_z63_prores_type_range1 = 1u;
    fx_test_z63_prores_type_range2 = 3u;
    (void)fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                   UINT64_C(0xa03324e00));
    assert(fx_test_z63_prores_type_out == 0u);
    host_port.prores_writer_active = 0u;
    host_port.prores_grade = FX_Z63_PRO_RES_GRADE_HQ;
    (void)template_capture;
    (void)template_pointer;
#endif
}

static void test_restore_and_rollback(void)
{
    FxZ63ProResStatus status = get_status();
    const uint32_t rev = status.revision;

    /* Wrong snapshot identity returns STALE before touching the writer. */
    assert(restore_snapshot(rev, FX_Z63_PRO_RES_RESTORE_TYPE |
                                 FX_Z63_PRO_RES_RESTORE_TONE |
                                 FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE,
                            2u, 1u) == FX_STALE);
    assert(host_port.prores_captured == 1u);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_HQ ||
           host_port.prores_grade == FX_Z63_PRO_RES_GRADE_422);
    assert(restore_snapshot(rev + 1u, FX_Z63_PRO_RES_RESTORE_TYPE, 2u, 0u) ==
           FX_STALE);
    assert(restore_snapshot(rev, FX_Z63_PRO_RES_RESTORE_TYPE |
                                 FX_Z63_PRO_RES_RESTORE_TONE |
                                 FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
                                 FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
                                 FX_Z63_PRO_RES_RESTORE_RESET_GRADE, 2u, 0u) ==
           FX_OK);
    assert(host_reply.value[0] == rev + 1u);
    assert(native_type == 2u && native_tone == 0u);
    assert(host_port.prores_captured == 0u);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_HQ);
    assert(host_port.prores_writer_active == 0u);
    assert(fx_test_z63_prores_nctg_pointer == UINT64_C(0x40707038));
    assert(restore_snapshot(rev + 1u, 0x8000u, 2u, 0u) == FX_ARGUMENT);

    /* Readback mismatch rolls back settings, capture and writer. */
    status = get_status();
    native_set_ignores = 1;
    assert(apply_grade(status.revision, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) ==
           FX_INTEGRITY);
    native_set_ignores = 0;
    assert(native_type == 2u && native_tone == 0u);
    assert(host_port.prores_captured == 0u);
    assert(host_port.prores_pending == 0u);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_HQ);
    assert(host_port.prores_writer_active == 0u);
    assert(fx_test_z63_prores_nctg_pointer == UINT64_C(0x40707038));
    status = get_status();
    assert(status.last_result == (uint32_t)FX_INTEGRITY);
    assert(status.captured == 0u && status.restore_state == 1u);

    /* A failed native setter also leaves no dangling capture or writer. */
    native_set_fail = 1;
    assert(apply_grade(status.revision, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_IO);
    native_set_fail = 0;
    assert(native_type == 2u && host_port.prores_captured == 0u);
    assert(host_port.prores_writer_active == 0u);
    assert(fx_test_z63_prores_nctg_pointer == UINT64_C(0x40707038));

    /* A fresh capture restores cleanly through DETACH. */
    status = get_status();
    assert(apply_grade(status.revision, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_OK);
    assert(host_port.prores_captured == 1u && native_type == 4u);
    assert(detach_service(FX_RESOURCE_DETACH) == FX_OK);
    assert(host_cookie == 0u && native_type == 2u);
    assert(host_port.prores_captured == 0u);
    assert(host_port.prores_writer_active == 0u);

    /* A type picked after that is the user's and stays. */
    assert(attach_service() == FX_OK);
    status = get_status();
    publish_policy(status.revision);
    status = get_status();
    assert(apply_grade(status.revision, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_OK);
    assert(native_type == 4u);
    native_type = 3u;
    assert(detach_service(FX_RESOURCE_DETACH) == FX_OK);
    assert(native_type == 3u && host_port.prores_captured == 0u);
    native_type = 2u;
}

static void test_master_off_and_stop_drain(void)
{
    assert(attach_service() == FX_OK);
    FxZ63ProResStatus status = get_status();
    publish_policy(status.revision);
    status = get_status();
    assert(apply_grade(status.revision, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_OK);
    assert(host_port.prores_captured == 1u && native_type == 4u);

    /* Master Off during a movie defers the settings restore. */
    fx_test_z63_movie_state = 1u;
    fx_z63_prores_master_off(&host_port);
    assert(host_port.prores_captured == 1u);
    assert(host_port.prores_pending == 1u);
    assert(atomic_load_explicit(&host_port.prores_deferred,
                                memory_order_acquire) == 1u);
    assert(host_port.prores_writer_active == 0u);
    fx_z63_prores_service(&host_port);
    assert(native_type == 4u && host_port.prores_pending == 1u);
    fx_test_z63_movie_state = 0u;
    fx_z63_prores_service(&host_port);
    assert(native_type == 2u && host_port.prores_captured == 0u);
    assert(host_port.prores_pending == 0u);
    assert(atomic_load_explicit(&host_port.prores_deferred,
                                memory_order_acquire) == 0u);

    /* Stop-drain restores only once the movie state is idle. */
    status = get_status();
    assert(apply_grade(status.revision, FX_Z63_PRO_RES_GRADE_HQ,
                       FX_Z63_PRO_RES_APPLY_CAPTURE |
                       FX_Z63_PRO_RES_APPLY_SET_TYPE |
                       FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u) == FX_OK);
    host_port.prores_pending = 1u;
    fx_test_z63_movie_state = 1u;
    fx_z63_prores_stop_drained(&host_port, 1u);
    assert(native_type == 4u && host_port.prores_pending == 1u);
    fx_test_z63_movie_state = 0u;
    fx_z63_prores_stop_drained(&host_port, 0u);
    assert(native_type == 2u && host_port.prores_captured == 0u);
    assert(host_port.prores_pending == 0u);

    assert(detach_service(FX_RESOURCE_DETACH) == FX_OK);
}

/* The stock file-type page applies a pressed grade on behalf of the lease
 * holder: no caller-side revision or flags, the user's own format is the
 * restore snapshot, and every refusal leaves the camera untouched. */
static void test_menu_apply(void)
{
    /* No lease yet: nothing is applied. */
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_422) == FX_STALE);
    assert(native_type == 2u && host_port.prores_captured == 0u);
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_COUNT) == FX_ARGUMENT);

    assert(attach_service() == FX_OK);
    /* Attached but no policy published: refused, nothing captured. */
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_422) == FX_STATE);
    assert(host_port.prores_captured == 0u && native_type == 2u);
    FxZ63ProResStatus status = get_status();
    publish_policy(status.revision);

#if !FX_Z63_PRO_RES_WRITER
    /* Without the writer route no added grade can be honoured: the pick is
     * refused and nothing is captured (the menu shows the stock page). */
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_422) == FX_CAPABILITY);
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_PROXY) == FX_CAPABILITY);
    assert(host_port.prores_captured == 0u && native_type == 2u);
    assert(detach_service(FX_RESOURCE_DETACH) == FX_OK);
    return;
#endif

    /* Four grades straight from the menu; the first pick snapshots the
     * user's H.265 8-bit format (type 2, tone 0), not ProRes. */
    static const uint32_t order[FX_Z63_PRO_RES_GRADE_COUNT] = {
        FX_Z63_PRO_RES_GRADE_422, FX_Z63_PRO_RES_GRADE_LT,
        FX_Z63_PRO_RES_GRADE_PROXY, FX_Z63_PRO_RES_GRADE_HQ,
    };
    for (uint32_t i = 0u; i < FX_Z63_PRO_RES_GRADE_COUNT; ++i) {
        assert(fx_z63_prores_menu_apply(&host_port, order[i]) == FX_OK);
        status = get_status();
        assert(status.grade == order[i]);
        assert(status.file_type == FX_Z63_PRO_RES_TYPE && status.tone <= 2u);
        assert(status.captured == 1u && status.active == 1u);
        assert(host_port.prores_saved_type == 2u && host_port.prores_saved_tone == 0u);
        assert(host_port.prores_grade == order[i] && host_port.prores_pending == 0u);
        assert(atomic_load_explicit(&host_port.prores_deferred,
                                    memory_order_acquire) == 0u);
    }
    /* The plugin's own service path still agrees afterwards: its next apply
     * must re-read the revision the menu pick produced. */
    status = get_status();
    assert(apply_grade(status.revision - 1u, FX_Z63_PRO_RES_GRADE_LT,
                       FX_Z63_PRO_RES_APPLY_WRITER_INSTALL, 4u, 0u) == FX_STALE);

    /* A movie in progress refuses the pick and keeps the current grade. */
    fx_test_z63_movie_state = 1u;
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_PROXY) == FX_BUSY);
    assert(host_port.prores_grade == FX_Z63_PRO_RES_GRADE_HQ);
    fx_test_z63_movie_state = 0u;

    /* A tone outside the ProRes range is reset by the pick; when that
     * verified write fails the pick is refused and, because the rollback
     * write fails too, the snapshot is kept pending for the deferred
     * service pass instead of being dropped. */
    native_tone = 3u;
    native_tone_fail = 1;
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_LT) != FX_OK);
    assert(host_port.prores_pending == 1u && host_port.prores_captured == 1u);
    assert(atomic_load_explicit(&host_port.prores_hook.last_result,
                                memory_order_acquire) != 0u);
    assert(atomic_load_explicit(&host_port.prores_deferred,
                                memory_order_acquire) == 1u);
    native_tone_fail = 0;
    fx_z63_prores_service(&host_port);
    assert(host_port.prores_captured == 0u && host_port.prores_pending == 0u);
    assert(native_type == 2u && native_tone == 0u);
    assert(atomic_load_explicit(&host_port.prores_deferred,
                                memory_order_acquire) == 0u);

    /* Master Off restores the user's own format. */
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_PROXY) == FX_OK);
    assert(native_type == 4u && host_port.prores_captured == 1u);
    fx_z63_prores_master_off(&host_port);
    status = get_status();
    assert(status.captured == 0u && status.file_type == 2u && status.tone == 0u);
    assert(status.grade == FX_Z63_PRO_RES_GRADE_HQ && status.pending == 0u);
    assert(native_type == 2u && host_port.prores_pending == 0u);

    assert(detach_service(FX_RESOURCE_DETACH) == FX_OK);
    /* After the plugin is gone the page is refused again. */
    assert(fx_z63_prores_menu_apply(&host_port, FX_Z63_PRO_RES_GRADE_422) == FX_STALE);
    /* DIAG counters: four grades + Proxy applied; BUSY, the failed tone
     * write and the post-detach pick were refused. */
    {
        uint32_t picks[2] = {0u, 0u};
        fx_z63_prores_menu_stats(picks);
        assert(picks[0] == 5u);
        assert(picks[1] == 3u);
    }
}

int main(void)
{
    setup();
    test_video_controls_read_only();
    setup();
    test_attach_status_policy();
    test_apply_validation_and_hq();
    test_non_hq_apply_and_writer_routes();
    test_restore_and_rollback();
    setup();
    test_master_off_and_stop_drain();
    setup();
    test_menu_apply();
    puts("prores v2 hook fixture: policy, apply/restore, writer gates, row bps and menu pick");
    return 0;
}
