#define FX_Z63_RECORD_HOST 1
#include "../src/platform/z63_c201/record_session.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_rec_file_type, fx_test_z63_rec_size;
uint32_t fx_test_z63_media_error;
int fx_test_z63_boot_card_ready;
int fx_z63_port_media_removed(void) { return 0; }
void fx_z63_port_media_latch(FxZ63PortState *state, uint32_t error) { (void)state; (void)error; }
void fx_z63_port_card_io_rejected(void) {}
uint32_t fx_z63_media_stock_remount(const void *context) { (void)context; return 0u; }
int32_t fx_z63_stock_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{ (void)path; (void)flags; (void)attributes; return -1; }
uint32_t fx_z63_stock_journal_native_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg)
{ (void)fd; (void)data; (void)bytes; (void)done; (void)arg; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_journal_native_remove(const char *path) { (void)path; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_open(const char *path, int32_t *directory)
{ (void)path; if (directory) *directory = -1; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_next(int32_t directory, void *entry)
{ (void)directory; (void)entry; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_close(int32_t directory) { (void)directory; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_pixel_card_rename(const char *from, const char *to)
{ (void)from; (void)to; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_card_mkdir(const char *path) { (void)path; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_card_seek64(int32_t fd, int64_t offset, uint32_t whence, uint64_t *position)
{ (void)fd; (void)offset; (void)whence; if (position) *position = 0u; return UINT32_C(0x80000001); }

uint64_t fx_z63_movie_stock_open(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a0; (void)a1; (void)a2; (void)a3;
    return UINT64_MAX;
}
uint64_t fx_z63_movie_stock_stop(void) { return 0u; }
uint32_t fx_z63_movie_stock_flush(uint32_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_close(uint64_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_write(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_media_stock_xlate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_thermal_stock_sample(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_thermal_stock_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}

static int allow_opengate(const z63_fenestra_adapter_t *adapter, const char *id) {
    (void)adapter;
    return strcmp(id, "nraw_opengate") == 0;
}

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
uint8_t fx_record_ram[0x4000];
uintptr_t fx_z63_record_host_slot_word;
uintptr_t fx_z63_record_host_base_word;
uintptr_t fx_z63_record_host_flag;
uintptr_t fx_z63_record_host_mode;
uintptr_t fx_z63_record_host_handle;
uintptr_t fx_z63_record_host_pool50;
uintptr_t fx_z63_record_host_nctg;
uintptr_t fx_z63_record_host_file_type;
uintptr_t fx_z63_record_host_size;
uintptr_t fx_z63_record_host_rate;
uintptr_t fx_z63_record_host_size10;
uintptr_t fx_z63_record_host_rate10;
uintptr_t fx_z63_record_host_movie;

static uint32_t reservations, releases;
static uint32_t prores_drains;
static int lock_stuck; /* the test holds video_lock itself */
/* Strong override of the ProRes weak hook: the record release route must call
 * it without holding video_lock, and this stub proves the lock is free and
 * can be taken before it returns. */
void fx_z63_prores_stop_drained(FxZ63PortState *port, uint32_t movie) {
    assert(port);
    if (lock_stuck) return;
    assert(atomic_load(&port->video_lock) == 0u);
    uint32_t expected = 0u;
    assert(atomic_compare_exchange_strong(&port->video_lock, &expected, 1u));
    atomic_store(&port->video_lock, 0u);
    assert(movie == 0u);
    ++prores_drains;
}
static int malformed_open_header;
static uint16_t pair_stock[2] = {3840u, 2160u};
static uint8_t descriptor[0x400];
static uint8_t node[0x20];
static uint8_t node_table[0x80];
static FxPlatformOwner owner_a, owner_b;

uint64_t fx_z63_record_resv(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_record_pair(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_record_reg(uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_record_rate(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_record_nctg(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);

static uint32_t rd32(uintptr_t address) { uint32_t v; memcpy(&v, (void *)address, 4); return v; }
static void wr32(uintptr_t address, uint32_t value) { memcpy((void *)address, &value, 4); }
static uint64_t rd64(uintptr_t address) { uint64_t v; memcpy(&v, (void *)address, 8); return v; }
static void wr64(uintptr_t address, uint64_t value) { memcpy((void *)address, &value, 8); }

uint64_t fx_z63_record_stock_reserve(uint64_t cfg, uint64_t count, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)cfg; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++reservations;
    uint32_t slot = rd32(fx_z63_record_host_slot_word);
    uint32_t handle = UINT32_C(0x00500001);
    wr32(fx_z63_record_host_handle, handle);
    wr32(fx_z63_record_host_flag, 1u);
    wr32((uintptr_t)node + 0u, handle);
    wr64((uintptr_t)node + 8u, rd64(fx_z63_record_host_base_word));
    uint32_t total = slot * (uint32_t)count;
    if (count == 5u || (count == 4u && malformed_open_header))
        total += UINT32_C(0x20000);
    wr32((uintptr_t)node + 0x10u, total);
    wr32((uintptr_t)node + 0x18u, slot);
    wr32((uintptr_t)node + 0x1cu, (uint32_t)count);
    wr64((uintptr_t)node_table + 8u + 8u, (uintptr_t)node);
    return 1u;
}

uint64_t fx_z63_record_stock_release(void) {
    ++releases;
    wr32(fx_z63_record_host_handle, 0u);
    wr32(fx_z63_record_host_flag, 0u);
    return 1u;
}

uint64_t fx_z63_record_stock_pair(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return a0 == 2u ? (uintptr_t)pair_stock : 0u;
}

uint64_t fx_z63_record_stock_writer(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}

uint64_t fx_z63_record_stock_stop(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}

uint64_t fx_z63_record_stock_ead0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}

uint64_t fx_z63_record_stock_eb14(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}

uint64_t fx_z63_record_stock_rate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}

uint64_t fx_z63_record_stock_nctg(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}

int fx_z63_port_admits_modules(void) { return 1; }
FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }

static void publish_record_policy(void)
{
    FxPlatformOwner policy_owner;
    memset(&policy_owner, 0, sizeof(policy_owner));
    policy_owner.owner = 0x60u;
    policy_owner.generation = 1u;
    policy_owner.capabilities = FX_SDK_BINDING;
    const uint64_t token = UINT64_C(0x0060000100000001);
    uint64_t cookie = 0u;
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &policy_owner, token,
                                  &cookie, 0, 0) == FX_OK);
    assert(cookie == token);

    FxZ63RecordPolicySet set;
    memset(&set, 0, sizeof(set));
    set.expected_revision = 1u;
    set.stock_slot = UINT32_C(0x009f3400);
    set.open_slot = UINT32_C(0x00bb5600);
    set.stock_count = 5u;
    set.open_count = 4u;
    set.stock_header = UINT32_C(0x20000);
    set.handle_tag = UINT32_C(0x50);
    set.handle_index_max = 10u;
    set.file_type_h265 = 2u;
    set.file_type_h26510 = 3u;
    set.uhd_size = 2u;
    set.rate_first = 6u;
    set.rate_last = 8u;
    set.mode_explicit = 2u;
    set.opengate_kind = FX_Z63_H265_OPENGATE;
    set.auto_enabled = 1u;
    set.stage_reject = 5u;
    set.kind_h265 = FX_Z63_RECORD_KIND_H265;
    set.pair_key = 2u;
    set.pair_open[0] = UINT32_C(0x0f00);
    set.pair_open[1] = UINT32_C(0x0a00);
    set.reg_in_size[0] = UINT32_C(0x7e9000);
    set.reg_in_size[1] = UINT32_C(0xa8c000);
    set.reg_in_half[0] = UINT32_C(0x0f00);
    set.reg_in_half[1] = UINT32_C(0x1400);
    set.reg_in_rows[0] = UINT32_C(0x870);
    set.reg_in_rows[1] = UINT32_C(0x870);
    set.reg_out_size[0] = UINT32_C(0x960000);
    set.reg_out_size[1] = UINT32_C(0xc80000);
    set.reg_out_half[0] = UINT32_C(0x500000);
    set.reg_out_half[1] = UINT32_C(0x640000);
    set.reg_out_rows[0] = UINT32_C(0xa00);
    set.reg_out_rows[1] = UINT32_C(0xa00);
    set.bld_rows_low[0] = UINT32_C(0x870);
    set.bld_rows_low[1] = UINT32_C(0x880);
    set.bld_rows_high = UINT32_C(0x440);
    set.bld_size_in[0] = UINT32_C(0x440000);
    set.bld_size_in[1] = UINT32_C(0x550000);
    set.bld_size_out[0] = UINT32_C(0x500000);
    set.bld_size_out[1] = UINT32_C(0x640000);
    set.bld_half_in[0] = UINT32_C(0xa8c000);
    set.bld_half_in[1] = UINT32_C(0xaa0000);
    set.bld_half_in[2] = UINT32_C(0x7e9000);
    set.bld_half_in[3] = UINT32_C(0x7f8000);
    set.bld_half_out[0] = UINT32_C(0xc80000);
    set.bld_half_out[1] = UINT32_C(0xc80000);
    set.bld_half_out[2] = UINT32_C(0x960000);
    set.bld_half_out[3] = UINT32_C(0x960000);
    set.bld_rows_out = UINT32_C(0xa00);
    set.bld_rows_out_low = UINT32_C(0x500);
    set.bld_extra_in = UINT32_C(0x400440);
    set.bld_extra_out = UINT32_C(0x400500);
    set.stop_open_arg = 3u;
    set.stop_stock_arg = 2u;
    set.stop_surface_rows = UINT32_C(0xa00);
    set.geom_width = 6064u;
    set.geom_height_in = 3432u;
    set.geom_height_out = 4040u;
    set.geom_sel_idx = 14u;
    set.geom_default_idx = 3u;
    set.rate_k0 = 1u;
    set.rate_k1_max = 1u;
    set.rate_k2 = 2u;
    set.rate_in_rows = UINT32_C(0x870);
    set.rate_out_rows = UINT32_C(0xa00);
    set.nctg_mode = 2u;
    set.nctg_proxy = 0u;
    set.nctg_in = UINT32_C(0x08700f00);
    set.nctg_out = UINT32_C(0x0a000f00);

    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = FX_Z63_RECORD_POLICY;
    request.bytes = (uint32_t)sizeof(set);
    memcpy(request.data, &set, sizeof(set));
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    assert(fx_z63_record_resource(FX_RESOURCE_CALL, &policy_owner, token,
                                  &cookie, &request, &reply) == FX_OK);
}

static void setup(void) {
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_record_session_init(&host_port.record);
    fx_z63_item51_init(&host_port.item51);
    memset(fx_record_ram, 0, sizeof(fx_record_ram));
    memset(node, 0, sizeof(node));
    memset(node_table, 0, sizeof(node_table));
    reservations = releases = 0u;
    fx_z63_record_host_slot_word = (uintptr_t)(fx_record_ram + 0x00u);
    fx_z63_record_host_base_word = (uintptr_t)(fx_record_ram + 0x08u);
    fx_z63_record_host_flag = (uintptr_t)(fx_record_ram + 0x10u);
    fx_z63_record_host_mode = (uintptr_t)(fx_record_ram + 0x14u);
    fx_z63_record_host_handle = (uintptr_t)(fx_record_ram + 0x18u);
    fx_z63_record_host_pool50 = (uintptr_t)node_table;
    fx_z63_record_host_nctg = (uintptr_t)(fx_record_ram + 0x20u);
    fx_z63_record_host_file_type = (uintptr_t)(fx_record_ram + 0x24u);
    fx_z63_record_host_size = (uintptr_t)(fx_record_ram + 0x28u);
    fx_z63_record_host_rate = (uintptr_t)(fx_record_ram + 0x2cu);
    fx_z63_record_host_size10 = (uintptr_t)(fx_record_ram + 0x34u);
    fx_z63_record_host_rate10 = (uintptr_t)(fx_record_ram + 0x38u);
    fx_z63_record_host_movie = (uintptr_t)(fx_record_ram + 0x30u);
    wr64(fx_z63_record_host_base_word, UINT64_C(0xa10000000));
    wr32(fx_z63_record_host_mode, 2u);
    wr32(fx_z63_record_host_nctg, UINT32_C(0x40707244));
    wr32(fx_z63_record_host_file_type, 2u);
    wr32(fx_z63_record_host_size, 2u);
    wr32(fx_z63_record_host_rate, 6u);
    wr32(fx_z63_record_host_movie, 0u);
    wr32(fx_z63_record_host_slot_word, UINT32_C(0x009f3400));
    *(uint32_t *)(void *)(descriptor + 0x20u) = UINT32_C(0x7e9000);
    *(uint16_t *)(void *)(descriptor + 0x24u) = UINT16_C(0xf00);
    *(uint16_t *)(void *)(descriptor + 0x30u) = UINT16_C(0x870);
    descriptor[0x32u] = 0xa5u;
    descriptor[0x3a4u] = 0u;
    fx_test_z63_movie_state = 0u;
    publish_record_policy();
}

static void copy_policy_from_hook(FxZ63RecordPolicySet *set)
{
    memset(set, 0, sizeof(*set));
    const uint32_t count = (uint32_t)(sizeof(*set) / sizeof(uint32_t));
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t word = atomic_load_explicit(&host_port.record_hook.words[i],
                                             memory_order_acquire);
        memcpy((uint8_t *)set + i * sizeof(word), &word, sizeof(word));
    }
}

static void enable_open_choice(void);

static void test_policy_lifecycle(void)
{
    const uint64_t token_a = UINT64_C(0x0051000100000001);
    setup();
    FxZ63RecordPolicySet set;
    copy_policy_from_hook(&set);
    memset(&host_port.record_hook, 0, sizeof(host_port.record_hook));
    enable_open_choice();
    reservations = releases = 0u;
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_CAPABILITY);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32((uintptr_t)node + 0x18u) == UINT32_C(0x009f3400));
    assert(rd32((uintptr_t)node + 0x1cu) == 5u);
    assert(!fx_z63_record_h265_active());
    assert(fx_z63_record_pair(2u, 0, 0, 0, 0, 0, 0, 0) == (uintptr_t)pair_stock);
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);

    setup();
    copy_policy_from_hook(&set);
    memset(&host_port.record_hook, 0, sizeof(host_port.record_hook));
    FxPlatformOwner policy_owner;
    memset(&policy_owner, 0, sizeof(policy_owner));
    policy_owner.owner = 0x61u;
    policy_owner.generation = 1u;
    policy_owner.capabilities = FX_SDK_BINDING;
    const uint64_t token = UINT64_C(0x0061000100000001);
    uint64_t cookie = 0u;
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &policy_owner, token,
                                  &cookie, 0, 0) == FX_OK);
    assert(cookie == token);

    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = FX_Z63_RECORD_POLICY;
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    set.expected_revision = 1u;
    request.bytes = (uint32_t)sizeof(set) - 1u;
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_record_resource(FX_RESOURCE_CALL, &policy_owner, token,
                                  &cookie, &request, &reply) == FX_ARGUMENT);
    request.bytes = (uint32_t)sizeof(set);
    set.reserved[0] = 1u;
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_record_resource(FX_RESOURCE_CALL, &policy_owner, token,
                                  &cookie, &request, &reply) == FX_ARGUMENT);
    set.reserved[0] = 0u;
    set.expected_revision = 99u;
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_record_resource(FX_RESOURCE_CALL, &policy_owner, token,
                                  &cookie, &request, &reply) == FX_STALE);
    set.expected_revision = 1u;
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_record_resource(FX_RESOURCE_CALL, &policy_owner, token,
                                  &cookie, &request, &reply) == FX_OK);
    assert(reply.value[0] == 2u);

    enable_open_choice();
    assert(fx_z63_record_session_begin(&policy_owner, token) == FX_OK);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(fx_z63_record_h265_active());
    wr32(fx_z63_record_host_movie, 1u);
    assert(fx_z63_record_resource(FX_RESOURCE_DETACH, &policy_owner, token,
                                  &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u);
    assert(fx_z63_record_h265_active());
    assert(fx_z63_record_pair(2u, 0, 0, 0, 0, 0, 0, 0) != (uintptr_t)pair_stock);
    wr32(fx_z63_record_host_movie, 0u);
    const uint32_t drains_before = prores_drains;
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);
    assert(prores_drains == drains_before + 1u);
    assert(!fx_z63_record_h265_active());
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_CAPABILITY);
}

static void enable_open_choice(void) {
    wr32(fx_z63_record_host_size, 2u);
    wr32(fx_z63_record_host_rate, 7u);
    wr32(fx_z63_record_host_size10, 2u);
    wr32(fx_z63_record_host_rate10, 7u);
    uint32_t type = rd32(fx_z63_record_host_file_type);
    uint32_t rate = type == 3u ? rd32(fx_z63_record_host_rate10) :
                                 rd32(fx_z63_record_host_rate);
    host_port.fenestra_allowed_fn = allow_opengate;
    atomic_store_explicit(&host_port.fenestra_gate_enforced, 1u, memory_order_release);
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, type,
                                                  FX_Z63_H265_OPENGATE, rate));
}

int main(void) {
    owner_a.owner = 0x51u;
    owner_a.generation = 1u;
    owner_a.capabilities = FX_SDK_BINDING;
    owner_b.owner = 0x52u;
    owner_b.generation = 1u;
    owner_b.capabilities = FX_SDK_BINDING;
    const uint64_t token_a = UINT64_C(0x0051000100000001);
    const uint64_t token_b = UINT64_C(0x0052000100000001);

    setup();
    wr32(fx_z63_record_host_file_type, 2u);
    wr32(fx_z63_record_host_size, 2u);
    wr32(fx_z63_record_host_rate, 7u);
    enable_open_choice();
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_ARMED);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(fx_z63_record_active());
    assert(rd32(fx_z63_record_host_slot_word) == UINT32_C(0x009f3400));
    assert(rd32(fx_z63_record_host_handle) == UINT32_C(0x00500001));
    assert(rd32(fx_z63_record_host_nctg) == UINT32_C(0x40707244));

    uint64_t pair = fx_z63_record_pair(2u, 0, 0, 0, 0, 0, 0, 0);
    assert(pair != (uintptr_t)pair_stock);
    assert(((const uint16_t *)(uintptr_t)pair)[0] == 3840u);
    assert(((const uint16_t *)(uintptr_t)pair)[1] == 2560u);
    (void)fx_z63_record_reg(0, (uintptr_t)descriptor, 0, 0, 0, 0, 0, 0);
    assert(*(uint32_t *)(void *)(descriptor + 0x20u) == UINT32_C(0x960000));
    assert(*(uint32_t *)(void *)(descriptor + 0x28u) == UINT32_C(0x500000));
    assert(*(uint16_t *)(void *)(descriptor + 0x30u) == UINT16_C(0xa00));
    assert(descriptor[0x32u] == 0xa5u);

    wr32(fx_z63_record_host_movie, 1u);
    assert(fx_z63_record_session_stop(&owner_b, token_b) == FX_STALE);
    assert(fx_z63_record_session_stop(&owner_a, token_a) == FX_BUSY);
    wr32(fx_z63_record_host_movie, 0u);
    assert(fx_z63_record_session_stop(&owner_a, token_a) == FX_OK);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);
    assert(!atomic_load(&host_port.record.token));
    assert(rd32(fx_z63_record_host_handle) == 0u);
    assert(rd32(fx_z63_record_host_flag) == 0u);
    assert(rd32(fx_z63_record_host_nctg) == UINT32_C(0x40707244));
    assert(reservations == 1u && releases == 1u);

    setup();
    atomic_store_explicit(&host_port.item51.opengate_latch, 6u, memory_order_release);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32((uintptr_t)node + 0x10u) ==
           UINT32_C(0x009f3400) * 5u + UINT32_C(0x20000));
    atomic_store_explicit(&host_port.item51.opengate_latch, 0u, memory_order_release);
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_ACTIVE);
    assert(fx_z63_record_session_stop(&owner_a, token_a) == FX_OK);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);

    setup();
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    uint64_t cookie = 0u;
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &owner_a, token_a, &cookie, 0, 0) == FX_OK);
    assert(cookie == token_a);
    wr32(fx_z63_record_host_movie, 1u);
    assert(fx_z63_record_resource(FX_RESOURCE_DETACH, &owner_a, token_a, &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_ACTIVE);
    assert(rd32(fx_z63_record_host_handle) != 0u);
    assert(host_port.record.bound == 0u);
    wr32(fx_z63_record_host_movie, 0u);
    uint32_t drains_before = prores_drains;
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);
    /* release-first: the ProRes drain hook ran before the session bookkeeping
     * took video_lock, and the lock is free again afterwards. */
    assert(prores_drains == drains_before + 1u);
    assert(atomic_load(&host_port.video_lock) == 0u);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);

    setup();
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    cookie = 0u;
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &owner_a, token_a, &cookie, 0, 0) == FX_OK);
    uint64_t cookie_b = 0u;
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &owner_b, token_b, &cookie_b, 0, 0) == FX_OK);
    assert(fx_z63_record_resource(FX_RESOURCE_DETACH, &owner_b, token_b, &cookie_b, 0, 0) == FX_STALE);
    assert(fx_z63_record_resource(FX_RESOURCE_DETACH, &owner_a, token_a, &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);
    assert(rd32(fx_z63_record_host_handle) == 0u);
    assert(rd32(fx_z63_record_host_flag) == 0u);

    setup();
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    cookie = token_a;
    request.arg[2] = UINT64_C(0x100000000);
    assert(fx_z63_record_resource(FX_RESOURCE_CALL, &owner_a, token_a, &cookie, &request, &reply) == FX_ARGUMENT);
    assert(fx_z63_record_session_stop(&owner_a, token_a) == FX_OK);

    setup();
    wr32(fx_z63_record_host_file_type, 3u);
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_CAPABILITY);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);

    setup();
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    host_port.fenestra_allowed_fn = allow_opengate;
    atomic_store_explicit(&host_port.fenestra_gate_enforced, 1u, memory_order_release);
    assert(fx_z63_item51_select_opengate_for_file(&host_port, 6u, 6u, 6u));
    /* N-RAW open gate keeps the stock five-slot reservation (the four-slot
     * swap belongs to H.265 3:2 only). */
    wr32(fx_z63_record_host_file_type, 6u);
    wr32(fx_z63_record_host_size, 6u);
    wr32(fx_z63_record_host_rate, 6u);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(!fx_z63_record_active() && !fx_z63_record_h265_active());
    assert(host_port.record.kind == FX_Z63_RECORD_KIND_NONE);
    assert(rd32((uintptr_t)node + 0x18u) == UINT32_C(0x009f3400));
    assert(rd32((uintptr_t)node + 0x1cu) == 5u);
    assert(rd32(fx_z63_record_host_nctg) == UINT32_C(0x40707244));
    assert(fx_z63_record_pair(2u, 0, 0, 0, 0, 0, 0, 0) == (uintptr_t)pair_stock);
    wr32(fx_z63_record_host_movie, 0u);
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);
    assert(host_port.record.kind == FX_Z63_RECORD_KIND_NONE);

    /* Ordinary H.265 never enters the four-slot ring or the Open Gate
     * geometry hooks without an explicit matching row choice. */
    setup();
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32(fx_z63_record_host_slot_word) == UINT32_C(0x009f3400));
    assert(rd32((uintptr_t)node + 0x18u) == UINT32_C(0x009f3400));
    assert(rd32((uintptr_t)node + 0x1cu) == 5u);
    assert(fx_z63_record_active() && !fx_z63_record_h265_active());
    assert(fx_z63_record_pair(2u, 0, 0, 0, 0, 0, 0, 0) == (uintptr_t)pair_stock);
    assert(fx_z63_record_session_stop(&owner_a, token_a) == FX_OK);
    assert(!fx_z63_record_active() && !fx_z63_record_h265_active());

    setup();
    enable_open_choice();
    reservations = releases = 0u;
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32(fx_z63_record_host_slot_word) == UINT32_C(0x009f3400));
    assert(rd32((uintptr_t)node + 0x18u) == UINT32_C(0x00bb5600));
    assert(rd32((uintptr_t)node + 0x1cu) == 4u);
    assert(fx_z63_record_h265_active());
    assert(!fx_z63_record_active());
    assert(host_port.record.kind == FX_Z63_RECORD_KIND_H265);
    assert(rd32(fx_z63_record_host_nctg) == UINT32_C(0x40707244));
    assert(*(const uint16_t *)(uintptr_t)fx_z63_record_pair(2u, 0, 0, 0, 0, 0, 0, 0) == 3840u);
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);
    assert(!fx_z63_record_h265_active());
    assert(host_port.record.kind == FX_Z63_RECORD_KIND_NONE);

    setup();
    wr32(fx_z63_record_host_file_type, 3u);
    wr32(fx_z63_record_host_size10, 2u);
    wr32(fx_z63_record_host_rate10, 7u);
    enable_open_choice();
    *(uint32_t *)(void *)(descriptor + 0x20u) = UINT32_C(0xa8c000);
    *(uint16_t *)(void *)(descriptor + 0x24u) = UINT16_C(0x1400);
    *(uint16_t *)(void *)(descriptor + 0x30u) = UINT16_C(0x870);
    descriptor[0x32u] = 0x5au;
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(fx_z63_record_h265_active());
    (void)fx_z63_record_reg(0, (uintptr_t)descriptor, 0, 0, 0, 0, 0, 0);
    assert(*(uint32_t *)(void *)(descriptor + 0x20u) == UINT32_C(0xc80000));
    assert(*(uint32_t *)(void *)(descriptor + 0x28u) == UINT32_C(0x640000));
    assert(*(uint16_t *)(void *)(descriptor + 0x30u) == UINT16_C(0xa00));
    assert(descriptor[0x32u] == 0x5au);
    uint32_t rate_key[4] = {1u, 1u, 2u, 7u};
    uint8_t rate_row[12] = {0};
    *(uint32_t *)(void *)(rate_row + 8u) = UINT32_C(0x870);
    (void)fx_z63_record_rate((uintptr_t)rate_key, (uintptr_t)rate_row, 0, 0, 0, 0, 0, 0);
    assert(*(uint32_t *)(void *)(rate_row + 8u) == UINT32_C(0xa00));
    uint8_t nctg_context[0x100] = {0};
    uint8_t nctg_record[0x100] = {0};
    *(uint32_t *)(void *)(nctg_context + 0x0cu) = 2u;
    nctg_context[0xecu] = 0u;
    nctg_context[0xedu] = 0xffu;
    *(uint32_t *)(void *)(nctg_record + 0xc4u) = UINT32_C(0x08700f00);
    (void)fx_z63_record_nctg((uintptr_t)nctg_context, (uintptr_t)nctg_record,
                             0, 0, 0, 0, 0, 0);
    assert(*(uint32_t *)(void *)(nctg_record + 0xc4u) == UINT32_C(0x0a000f00));
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);

    /* Nobody gives the lock back: the camera still records, unchanged. */
    setup();
    enable_open_choice();
    atomic_store(&host_port.video_lock, 1u);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32((uintptr_t)node + 0x1cu) == 5u && !fx_z63_record_h265_active());
    atomic_store(&host_port.video_lock, 0u);
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);
    /* A release that missed the lock does not spoil the next recording. */
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32((uintptr_t)node + 0x1cu) == 4u);
    atomic_store(&host_port.video_lock, 1u);
    lock_stuck = 1;
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);
    lock_stuck = 0;
    atomic_store(&host_port.video_lock, 0u);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(rd32((uintptr_t)node + 0x1cu) == 4u && fx_z63_record_h265_active());
    assert(fx_z63_record_release(0, 0, 0, 0, 0, 0, 0, 0) == 1u);

    setup();
    malformed_open_header = 1;
    enable_open_choice();
    assert(fx_z63_record_session_begin(&owner_a, token_a) == FX_OK);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_ARMED);
    assert(fx_z63_record_resv((uintptr_t)descriptor, 5u, 0, 0, 0, 0, 0, 0) == 1u);
    assert(atomic_load(&host_port.record.phase) == FX_Z63_RECORD_IDLE);
    assert(host_port.record.result == FX_IO);
    assert(rd32(fx_z63_record_host_slot_word) == UINT32_C(0x009f3400));
    assert(rd32(fx_z63_record_host_handle) == UINT32_C(0x00500001));
    assert(rd32(fx_z63_record_host_flag) == 1u);
    assert(reservations == 2u && releases == 1u);
    malformed_open_header = 0;
    assert(fx_z63_record_stock_release() == 1u);
    assert(rd32(fx_z63_record_host_handle) == 0u);
    assert(rd32(fx_z63_record_host_flag) == 0u);
    test_policy_lifecycle();
    return 0;
}
