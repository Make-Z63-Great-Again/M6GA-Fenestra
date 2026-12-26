/* End-to-end host fixture: real callback, service and portable module.
 * Only the gate, firmware memory, settings and card transport are simulated. */
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "z63_features.h"
#include "fenestra_resources.h"
#include "fenestra_sdk.h"
#include "port_fn3.h"
#include "fn3_addrs.h"
#include "fn3_policy.h"
#include "core/power_status.h"

extern int fenestra_module_entry(const FxModuleServices *base);
extern FxResult invoke(FxPlatformOwner *, const FxServiceRequest *, FxServiceReply *);
extern void stop(void);
static FxPortState port;
static FxZ63FeatureState fs;
static FxPlatformOwner owner = {.owner = 1, .generation = 1};
static uint64_t cookie;
static int ready, gate, guard = 1, power_ok = 1, mounted = 1;
static unsigned io, writes, failures, attempts, acks, bad_probe;
static uint32_t settings[3] = {9, 0, 18};
static const uint32_t keys[3] = {Z63_FN3_KEY_F2, Z63_FN3_KEY_F3, Z63_FN3_KEY_G2};
_Atomic uint32_t fx_port_media_lost;
FxPortState *fx_port_state(void) { return &port; }
int fx_z63_app_ready(void) { return ready; }
int fx_z63_port_master_on(void) { return fs.gate.master_on && !fx_port_media_lost; }
int fx_port_nvm_guard_active(void) { return guard; }
int power_status_refuses(uint32_t k) { assert(k == POWER_WRITE_SETTINGS); return !power_ok; }
FxCardMountState fx_card_port_boot_status(void) {
    assert(ready && !fx_port_media_lost);
    return mounted ? FX_CARD_MOUNT_READY : FX_CARD_MOUNT_FAILED;
}
uint32_t fx_z63_gate_lookup_code(FxZ63FeatureState *f, const char *id) {
    assert(f == &fs && !strcmp(id, "fn3.gate"));
    return gate < 0 ? 0u : 99u;
}
int fx_z63_gate_get_feature(FxZ63FeatureState *f, uint32_t code) {
    assert(f == &fs && code == 99); return gate;
}

/* The branch and veneer exist in host memory only. */
typedef struct { uint64_t gate; uint32_t site, before, link, reserved; } FxPortRoute;
const FxPortRoute fx_card_port_routes[1] = {{0x100000120ull, Z63_FN3_HOOK_SITE, Z63_FN3_HOOK_STOCK, 0, 0}};
static uint32_t site[] = {Z63_FN3_HOOK_PREV, 0x14000003};
static uint32_t veneer[] = {0xa9bf47f0, 0x58000070, 0xd61f0200, 0xd503201f, 0x120, 1};
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t len) {
    if (at == Z63_FN3_HOOK_SITE - 4 && len == 8) return (uint8_t *)site;
    if (at == Z63_FN3_HOOK_SITE + 12 && len == 24) return (uint8_t *)veneer;
    return 0;
}
static uint32_t *setting(uint32_t key) {
    for (unsigned i = 0; i < 3; i++) if (keys[i] == key) return &settings[i];
    assert(0); return NULL;
}
static uint32_t get(void *ctx, uint32_t key) { (void)ctx; return *setting(key); }
static uint32_t set(void *ctx, uint32_t key, uint32_t value) {
    (void)ctx; assert(ready && guard && !fx_z63_fn3_report_slot()[0]);
    *setting(key) = value; ++writes; return 1;
}

enum { CFG = 1, NEW, BAK };
enum { SHORT = 1, CLOSE, VERIFY, ROTATE, PROMOTE, REMOVE, READ_FAIL };
static struct { uint8_t data[64]; uint32_t len, pos; } files[4];
static int fault;
static void io_check(void) { assert(ready && mounted && !fx_port_media_lost); ++io; }
static int file(const char *path) {
    if (!strcmp(path, "B:\\FENESTRA\\FN3.CFG")) return CFG;
    if (!strcmp(path, "B:\\FENESTRA\\FN3.NEW")) return NEW;
    assert(!strcmp(path, "B:\\FENESTRA\\FN3.BAK")); return BAK;
}
int32_t test_card_open(const char *p, uint32_t flags, uint32_t attr) {
    io_check(); assert(!attr); int fd = file(p);
    if (flags) {
        assert(fd == NEW && flags == 0x301 && power_ok);
        ++attempts; files[fd].len = 0;
    } else if (!files[fd].len) return (int32_t)0x80000010u;
    files[fd].pos = 0; return fd;
}
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    io_check(); assert(((uintptr_t)buf & 511) == 0);
    if (fault == READ_FAIL && files[fd].pos) return 1;
    uint32_t got = files[fd].len - files[fd].pos;
    if (got > n) got = n;
    if (got > 5) got = 5;
    memcpy(buf, files[fd].data + files[fd].pos, got);
    if (fd == NEW && fault == VERIFY && got) ((uint8_t *)buf)[0] ^= 1u;
    files[fd].pos += got; *done = got; return 0;
}
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *extra) {
    io_check(); assert(fd == NEW && n == 28 && !extra && power_ok);
    if (fault == REMOVE) fx_port_media_lost = 1;
    if (fault == SHORT) --n;
    memcpy(files[fd].data, buf, n); files[fd].len = *done = n; return 0;
}
uint32_t test_card_close(int32_t fd) { io_check(); return fault == CLOSE && fd == NEW; }
uint32_t test_card_unlink(const char *p) {
    io_check(); assert(file(p) == BAK && power_ok);
    if (!files[BAK].len) return 0x80000010u;
    files[BAK].len = 0; return 0;
}
uint32_t test_card_rename(const char *from, const char *to) {
    io_check(); int a = file(from), b = file(to);
    assert(files[a].len && !files[b].len && power_ok);
    if ((fault == ROTATE && a == CFG) || (fault == PROMOTE && a == NEW)) return 1;
    files[b] = files[a]; files[a].len = 0; return 0;
}
uint32_t test_card_dir_open(const char *p, int32_t *fd) { (void)p; (void)fd; assert(0); return 1; }
uint32_t test_card_dir_close(int32_t fd) { (void)fd; assert(0); return 1; }

static FILE *trace;
static FxServiceExchange ex;
static FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
    .service_abi = FX_SERVICE_ABI, .owner = 1, .generation = 1,
    .capabilities = FX_SDK_CAPS, .exchange = &ex};
static FxResult cb(const FxServiceRequest *q, FxServiceReply *a) {
    return fx_z63_callback_resource(0, FX_RESOURCE_CALL, 0, &owner, 1, &cookie, q, a);
}
static void run(unsigned ticks) {
    while (ticks--) {
        api.time_ms += 100;
        fx_z63_fn3_tick();
        assert(fenestra_module_entry(&api.base) == 0);
        if (trace) {
            /* Replay only time and copied wire messages, never host pointers. */
            assert(fwrite(&api.time_ms, sizeof(api.time_ms), 1, trace) == 1);
            assert(fwrite(&ex, sizeof(ex), 1, trace) == 1);
        }
        FxServiceRequest *q = &ex.request;
        FxServiceReply *a = &ex.reply;
        if (a->sequence == q->sequence) continue;
        *a = (FxServiceReply){.sequence = q->sequence};
        if (q->arg[0] == FX_BIND_OPEN) {
            a->value[0] = !strcmp((char *)q->data, FX_Z63_CALLBACK_BINDING) ? 1 : 2;
        } else if (q->arg[1] == 1) {
            if (q->arg[2] == FX_Z63_CB_ACK) {
                FxZ63CallbackAck ack;
                memcpy(&ack, q->data, sizeof(ack));
                ++acks; failures += ack.result != 0;
            }
            a->result = cb(q, a);
            assert(a->result == FX_OK);
        } else {
            assert(q->arg[1] == 2);
            a->result = invoke(&owner, q, a);
            if (bad_probe) {
                /* Inject a legacy length-only reply, then a foreign route.
                 * Any other service request during these cycles is a failure. */
                assert(q->arg[2] == FX_Z63_FN3_REPORT_SIZE && a->result == FX_OK);
                assert(a->value[0] && a->value[1]);
                if (bad_probe == 1) a->value[1] = 0;
                else a->value[1] ^= 1;
            }
        }
    }
}

static void check_sequences(void) {
    FxServiceReply a = {0};
    FxServiceRequest q = {0};
    FxZ63CallbackFeature req = {FX_Z63_CB_FN3, 0};
    q.bytes = sizeof(req); memcpy(q.data, &req, sizeof(req));
    q.arg[2] = FX_Z63_CB_POLL;
    gate = 1;
    assert(cb(&q, &a) == FX_OK && a.value[0]);
    uint32_t old = (uint32_t)a.value[0];
    assert(cb(&q, &a) == FX_OK && !a.value[0]);
    q.arg[2] = FX_Z63_CB_DETACH; assert(cb(&q, &a) == FX_OK);
    q.arg[2] = FX_Z63_CB_POLL; assert(cb(&q, &a) == FX_STALE);
    ++owner.generation;
    q.arg[2] = FX_Z63_CB_ATTACH; assert(cb(&q, &a) == FX_OK);
    q.arg[2] = FX_Z63_CB_POLL; assert(cb(&q, &a) == FX_OK);
    assert(a.value[0] && a.value[0] != old && a.value[1] == 20u);
    FxZ63CallbackAck ack = {FX_Z63_CB_FN3, old, 0, 0};
    q.arg[2] = FX_Z63_CB_ACK; q.bytes = sizeof(ack); memcpy(q.data, &ack, sizeof(ack));
    assert(cb(&q, &a) == FX_STALE);
    ack.sequence = (uint32_t)a.value[0]; memcpy(q.data, &ack, sizeof(ack));
    assert(cb(&q, &a) == FX_OK && cb(&q, &a) == FX_STALE);
}

int main(int argc, char **argv) {
    if (argc == 2) {
        trace = fopen(argv[1], "wb");
        assert(trace);
    }
    port.feature_state = &fs;
    fs.gate.master_on = fs.gate.booted = 1;
    fx_z63_core_svcs_init(&fs);
    assert(fx_z63_callback_resource(0, FX_RESOURCE_ATTACH, 0, &owner, 1, &cookie, 0, 0) == FX_OK);
    FxZ63Fn3Ops ops = {.setting_get = get, .setting_set = set};
    fx_z63_fn3_set_ops(&ops);
#ifdef FN3_TEST_NO_SITES
    assert(!fx_z63_fn3_sites_present());
    ready = gate = 1;
    run(24);
    assert(acks == 1 && failures == 1 && !fx_z63_fn3_report_slot()[0]);
    FxServiceRequest probe = {0};
    FxServiceReply absent = {.value = {1, 1}};
    probe.arg[2] = FX_Z63_FN3_REPORT_SIZE;
    assert(invoke(&owner, &probe, &absent) == FX_CAPABILITY);
    assert(!absent.value[0] && !absent.value[1]);
    probe.arg[2] = FX_Z63_FN3_CFG_LOAD;
    assert(invoke(&owner, &probe, &absent) == FX_CAPABILITY);
    probe.arg[2] = FX_Z63_FN3_SETTINGS_GET;
    probe.bytes = sizeof(keys); memcpy(probe.data, keys, sizeof(keys));
    assert(invoke(&owner, &probe, &absent) == FX_CAPABILITY);
    assert(!io && !writes);
    if (trace) assert(!fclose(trace));
    return 0;
#endif
    assert(fx_z63_fn3_sites_present());
    veneer[4] ^= 4u; assert(!fx_z63_fn3_sites_present()); veneer[4] ^= 4u;
    site[0] ^= 1; assert(!fx_z63_fn3_sites_present()); site[0] ^= 1;
    uint32_t *slot = fx_z63_fn3_report_slot();
    gate = 1; run(16); ready = 1; gate = -1; run(12); gate = 0; run(12);
    assert(!io && !acks && !slot[0]);
    Fn3PolicyCfg original, saved;
    const uint32_t values[] = {4, 0, 0};
    fn3_cfg_build(&original, 1, 1, values);
    files[CFG].len = sizeof(original); memcpy(files[CFG].data, &original, sizeof(original));
    guard = 0; gate = 1; run(24);
    assert(!io && !slot[0] && failures == 1);
    guard = 1; gate = 0; run(16);
    for (bad_probe = 1; bad_probe <= 2; ++bad_probe) {
        unsigned before = failures;
        gate = 1; run(24); gate = 0; run(16);
        assert(failures == before + 2 && !io && !writes && !slot[0]);
    }
    bad_probe = 0; gate = 1; run(40);
    assert(slot[0] && writes == 1 && settings[0] == 4 && settings[2] == 18);
    FxServiceRequest restricted = {0};
    FxServiceReply reply = {0};
    restricted.arg[2] = FX_Z63_FN3_CODE_WRITE;
    assert(invoke(&owner, &restricted, &reply) == FX_CAPABILITY);
    restricted.arg[2] = FX_Z63_FN3_SETTINGS_SET;
    assert(invoke(&owner, &restricted, &reply) == FX_STATE);
    settings[2] = 34; slot[1] = 1;
    power_ok = 0; run(12); assert(!attempts); power_ok = 1;
    for (fault = SHORT; fault <= PROMOTE; ++fault) {
        unsigned before = attempts;
        run(18);
        assert(attempts > before && files[CFG].len == sizeof(original));
        assert(!memcmp(files[CFG].data, &original, sizeof(original)) && slot[0] && slot[1]);
    }
    fault = 0; run(20);
    assert(fn3_cfg_parse(&saved, files[CFG].data, files[CFG].len));
    assert(saved.valid_mask == 5 && saved.values[2] == 34 && saved.values[0] == 4);
    unsigned successful = attempts; run(20); assert(attempts == successful && slot[1]);
    gate = 0; run(20);
    assert(!slot[0] && !slot[1] && settings[0] == 9 && settings[2] == 34);
    settings[2] = 18; gate = 1; run(32);
    assert(slot[0] && settings[0] == 4 && settings[2] == 34);
    veneer[5] ^= 1; run(4); assert(!slot[0] && settings[0] == 9 && settings[2] == 18);
    veneer[5] ^= 1; gate = 0; run(20);
    /* A packaged '0' stays off until an actual assignment has been saved. */
    files[CFG].data[0] = '0'; files[CFG].len = 1;
    gate = 1; run(24);
    assert(!slot[0] && attempts == successful);
    FxZ63Fn3ReportState on = {.enabled = 1};
    restricted.arg[2] = FX_Z63_FN3_SET_REPORT;
    restricted.bytes = sizeof(on); memcpy(restricted.data, &on, sizeof(on));
    assert(invoke(&owner, &restricted, &reply) == FX_CAPABILITY && !slot[0]);
    settings[1] = 24; fault = PROMOTE; run(18);
    assert(!slot[0] && attempts > successful && files[CFG].data[0] == '0');
    fault = 0; run(20);
    assert(slot[0] && fn3_cfg_parse(&saved, files[CFG].data, files[CFG].len));
    assert(saved.valid_mask == 2 && saved.values[1] == 24);
    gate = 0; run(16);
    assert(!slot[0]); settings[1] = 0;
    successful = attempts;
    files[CFG].data[0] = '1'; files[CFG].len = 1;
    fault = READ_FAIL; gate = 1; run(24); assert(!slot[0]);
    fault = 0; gate = 0; run(16); gate = 1; run(24); assert(slot[0]);
    settings[1] = 24; fault = REMOVE;
    while (!fx_port_media_lost && attempts < successful + 2) {
        run(1);
        assert(api.time_ms < 100000);
    }
    assert(fx_port_media_lost); stop();
    assert(!slot[0] && files[CFG].data[0] == '1');
    fx_port_media_lost = 0; gate = 0; run(20);
    check_sequences();
    if (trace) assert(!fclose(trace));
    puts("PASS Fn3 input lifecycle, managed restore, media rollback, owner generations");
    return 0;
}
