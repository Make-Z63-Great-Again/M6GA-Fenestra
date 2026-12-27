/* End-to-end host fixture: real callback, service and portable module.
 * Firmware memory, the settings backend and card transport are simulated. */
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
extern FxZ63FeatureState *fn3_test_init_menu(int mixed);
extern void fn3_test_click_gate(const FxZ63Menu2Slot *slot);
extern void fn3_test_pick(unsigned i, const FxZ63Menu2Slot *slot, int pick);
static FxZ63FeatureState *fs;
static FxPlatformOwner owner = {.owner = 1, .generation = 1};
static uint64_t cookie, menu_cookie, gate_cookie;
static int ready, guard = 1, power_ok = 1, mounted = 1;
static unsigned io, writes, failures, attempts, acks, bad_probe;
static uint32_t settings[3] = {9, 0, 18};
static const uint32_t keys[3] = {Z63_FN3_KEY_F2, Z63_FN3_KEY_F3, Z63_FN3_KEY_G2};
_Atomic uint32_t fx_port_media_lost;
int fx_z63_app_ready(void) { return ready; }
int fx_port_nvm_guard_active(void) { return guard; }
int power_status_refuses(uint32_t k) { assert(k == POWER_WRITE_SETTINGS); return !power_ok; }
FxCardMountState fx_card_port_boot_status(void) {
    assert(ready && !fx_port_media_lost);
    return mounted ? FX_CARD_MOUNT_READY : FX_CARD_MOUNT_FAILED;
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
enum { SHORT = 1, CLOSE, VERIFY, ROTATE, PROMOTE, REMOVE, READ_FAIL,
       THIRD_VALUE, READBACK_FAIL, AFTER_LOAD, AFTER_APPLY, REVERT, DURING_WRITE,
       REPLACED, AT_ROTATE, AT_PROMOTE, AFTER_PROMOTE, UNDO_FAIL, LOW_POWER };
static int fault, unread;
static uint32_t get(void *ctx, uint32_t key) {
    (void)ctx;
    if (key == keys[0] && unread) { --unread; return UINT32_MAX; }
    return *setting(key);
}
static uint32_t set(void *ctx, uint32_t key, uint32_t value) {
    (void)ctx; assert(ready && guard && !fx_z63_fn3_report_slot()[0]);
    *setting(key) = value; ++writes;
    if (key == keys[0] && value == 4) {
        if (fault == THIRD_VALUE) settings[0] = 39;
        if (fault == READBACK_FAIL) unread = 1;
    }
    return 1;
}

enum { CFG = 1, NEW, BAK, GATE };
static struct { uint8_t data[64]; uint32_t len, pos; } files[GATE + 1];
static int opened;
static unsigned opens, closes, revoked;
static void flag(char value) { files[CFG].data[0] = (uint8_t)value; files[CFG].len = 1; }
static void record(const Fn3PolicyCfg *cfg) {
    files[CFG].len = sizeof(*cfg); memcpy(files[CFG].data, cfg, sizeof(*cfg));
}
static void io_check(void) { assert(ready && mounted && !fx_port_media_lost); ++io; }
static int file(const char *path) {
    if (!strcmp(path, "B:\\FENESTRA\\GATE.CFG")) return GATE;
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
    assert(!opened); opened = fd; ++opens;
    files[fd].pos = 0; return fd;
}
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    io_check(); assert(fd == opened && ((uintptr_t)buf & 511) == 0);
    if (fault == READ_FAIL && files[fd].pos) return 1;
    uint32_t got = files[fd].len - files[fd].pos;
    if (got > n) got = n;
    if (fd != GATE && got > 5) got = 5;
    memcpy(buf, files[fd].data + files[fd].pos, got);
    if (fd == NEW && fault == VERIFY && got) ((uint8_t *)buf)[0] ^= 1u;
    files[fd].pos += got; *done = got; return 0;
}
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *extra) {
    io_check(); assert(fd == NEW && n == 28 && !extra && power_ok);
    assert(fd == opened && ((uintptr_t)buf & 511) == 0);
    if (fault == REMOVE) {
        /* The media layer revokes the descriptor. Any further I/O, including
         * a close on a replacement medium, violates io_check. */
        fx_port_media_lost = 1; opened = 0; ++revoked;
    }
    if (fault == DURING_WRITE) settings[1] = 0;
    if (fault == SHORT) --n;
    memcpy(files[fd].data, buf, n); files[fd].len = *done = n; return 0;
}
uint32_t test_card_close(int32_t fd) {
    io_check(); assert(fd == opened); opened = 0; ++closes;
    return fault == CLOSE && fd == NEW;
}
uint32_t test_card_unlink(const char *p) {
    io_check(); assert(file(p) == BAK && power_ok);
    if (!files[BAK].len) return 0x80000010u;
    files[BAK].len = 0; return 0;
}
uint32_t test_card_rename(const char *from, const char *to) {
    io_check(); int a = file(from), b = file(to);
    assert(files[a].len && !files[b].len && power_ok);
    if ((fault == ROTATE && a == CFG) || (fault == PROMOTE && a == NEW)) return 1;
    if (fault == AT_ROTATE && a == CFG) flag('0');
    if (fault == AT_PROMOTE && a == NEW) { flag('0'); return 1; }
    if (fault == UNDO_FAIL && a != CFG) return 1;
    files[b] = files[a]; files[a].len = 0;
    if (fault == AFTER_PROMOTE && a == NEW) flag('0');
    if (fault == LOW_POWER && a == CFG) power_ok = 0;
    return 0;
}
uint32_t test_card_dir_open(const char *p, int32_t *fd) { (void)p; (void)fd; assert(0); return 1; }
uint32_t test_card_dir_close(int32_t fd) { (void)fd; assert(0); return 1; }

static FILE *trace;
static unsigned period_ms = 100;
static FxServiceExchange ex;
static FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof(api)},
    .service_abi = FX_SERVICE_ABI, .owner = 1, .generation = 1,
    .capabilities = FX_SDK_CAPS, .exchange = &ex};
static FxResult cb(const FxServiceRequest *q, FxServiceReply *a) {
    return fx_z63_callback_resource(0, FX_RESOURCE_CALL, 0, &owner, 1, &cookie, q, a);
}
static void run(unsigned ticks) {
    while (ticks--) {
        api.time_ms += period_ms;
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
            assert(q->arg[1] == 1 && q->bytes == 64);
            const char *name = (const char *)q->data;
            if (!strcmp(name, FX_Z63_CALLBACK_BINDING)) a->value[0] = 1;
            else if (!strcmp(name, FX_Z63_FN3_BINDING)) a->value[0] = 2;
            else if (!strcmp(name, FX_Z63_MENU_BINDING)) {
                a->result = fx_z63_menu_resource(0, FX_RESOURCE_ATTACH, 0, &owner, 3, &menu_cookie, 0, 0);
                a->value[0] = 3;
            } else if (!strcmp(name, FX_Z63_GATE_BINDING)) {
                a->result = fx_z63_gate_resource(0, FX_RESOURCE_ATTACH, 0, &owner, 4, &gate_cookie, 0, 0);
                a->value[0] = 4;
            } else assert(0);
        } else if (q->arg[1] == 3) {
            a->result = fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 3, &menu_cookie, q, a);
            assert(a->result == FX_OK || a->result == FX_EMPTY);
        } else if (q->arg[1] == 4) {
            a->result = fx_z63_gate_resource(0, FX_RESOURCE_CALL, 0, &owner, 4, &gate_cookie, q, a);
            assert(a->result == FX_OK);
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
            if (fault == REVERT && q->arg[2] == FX_Z63_FN3_CFG_STORE) settings[1] = 0;
            a->result = invoke(&owner, q, a);
            assert(!opened && opens == closes + revoked);
            if ((fault == AFTER_LOAD && q->arg[2] == FX_Z63_FN3_CFG_LOAD) ||
                (fault == AFTER_APPLY && q->arg[2] == FX_Z63_FN3_SETTINGS_SET)) flag('0');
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

static FxZ63Menu2Slot *find_row(const char *id, uint32_t place, uint32_t control) {
    FxZ63Menu2Slot *rows[4];
    assert(fx_z63_menu2_place_slots(fs, place, rows, 4) == 1);
    FxZ63Menu2Slot *row = rows[0];
    assert(!strcmp(row->id, id) && row->control == control && row->owner == owner.owner);
    for (unsigned lang = 0; lang < 2; ++lang) {
        unsigned n = 0;
        while (n < FX_Z63_MENU2_HELP_UTF16 && row->help[lang][n]) ++n;
        assert(n && n <= 30);
    }
    return row;
}

static FxZ63Menu2Slot *native_row(unsigned i, int list) {
    const char *ids[] = {"fn3.f2", "fn3.f3", "fn3.g2"};
    const unsigned pages[] = {0x1e5, 0x1ee, 0x211};
    return find_row(ids[i], FX_Z63_MENU_PLACE_NATIVE_PAGE(2, pages[i]),
                    list ? FX_Z63_MENU2_CONTROL_LIST : FX_Z63_MENU2_CONTROL_STATUS);
}

static void check_status(const uint16_t *text) {
    for (unsigned i = 0; i < 3; ++i) {
        FxZ63Menu2Slot *row = native_row(i, text == NULL);
        fn3_test_pick(i, row, -1);
        if (!text) continue;
        assert(row->option_count == 1);
        for (unsigned j = 0; j < FX_Z63_MENU2_OPTION_UTF16; ++j) {
            assert(text[j] == row->options[0][j]);
            if (!text[j]) break;
        }
    }
}

static void toggle(unsigned on) {
    FxZ63Menu2Slot *row = find_row("fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST, FX_Z63_MENU2_CONTROL_TOGGLE);
    uint32_t code = fx_z63_gate_lookup_code(fs, "fn3.gate");
    assert(code && code == row->gate_code && row->value != on);
    assert(fx_z63_gate_get_feature(fs, code) != (int)on);
    fn3_test_click_gate(row);
    assert(row->value == on);
    for (unsigned tick = 0; tick < 32 && fx_z63_gate_get_feature(fs, code) != (int)on; ++tick) run(1);
    assert(fx_z63_gate_get_feature(fs, code) == (int)on && !row->event_count);
}

static void check_off(void) {
    FxZ63Menu2Slot *row = find_row("fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST, FX_Z63_MENU2_CONTROL_TOGGLE);
    assert(!row->value && !fx_z63_gate_get_feature(fs, row->gate_code));
    assert(!fx_z63_fn3_report_slot()[0]);
    check_status(u"未开启");
}

static void check_pickers(void) {
    const uint32_t expected[][6] = {{0, 4, 9, 18, 34, 39}, {0, 24}, {0, 18, 34}};
    const unsigned count[] = {6, 2, 3};
    const uint16_t *labels[][6] = {
        {u"无", u"AE/AF锁定", u"AF-ON", u"虚拟水平", u"白平衡", u"设定优化校准"},
        {u"无", u"保护"}, {u"无", u"虚拟水平", u"白平衡"},
    };
    uint32_t *slot = fx_z63_fn3_report_slot();
    Fn3PolicyCfg cfg;
    const uint32_t initial[] = {9, 0, 18};
    for (unsigned i = 0; i < 3; ++i) for (unsigned j = 0; j < count[i]; ++j) {
        flag('0'); toggle(1); run(36);
        assert(!slot[0] && !memcmp(settings, initial, sizeof(settings)));
        FxZ63Menu2Slot *row = native_row(i, 1);
        assert(row->list_total == count[i] && row->list_selected == UINT32_MAX);
        unsigned len = 0;
        while (labels[i][j][len]) ++len;
        assert(!memcmp(row->list_labels[j], labels[i][j], (len + 1) * sizeof(uint16_t)));
        unsigned before = attempts, prev = writes;
        fn3_test_pick(i, row, (int)j); run(32);
        assert(slot[0] && attempts == before + 1 && settings[i] == expected[i][j]);
        assert(writes == prev + (initial[i] != expected[i][j]));
        assert(fn3_cfg_parse(&cfg, files[CFG].data, files[CFG].len));
        assert(cfg.enabled && cfg.valid_mask == (1u << i) && cfg.values[i] == expected[i][j]);
        assert(row->list_selected == j && row->list_labels[j][0] == '*');
        FxZ63Fn3Status status;
        fx_z63_fn3_status_snapshot(&status);
        unsigned committed = status.cfg_save_count;
        fn3_test_pick(i, row, (int)j); run(32);
        fx_z63_fn3_status_snapshot(&status);
        assert(slot[0] && attempts == before + 1 && status.cfg_save_count == committed);
        toggle(0); run(32); check_off();
        assert(!memcmp(settings, initial, sizeof(settings)));
    }
    /* Reassign two different pages and the same key twice in one lease. */
    flag('0'); toggle(1); run(36);
    fn3_test_pick(0, native_row(0, 1), 1); run(30);
    fn3_test_pick(2, native_row(2, 1), 2); run(30);
    fn3_test_pick(0, native_row(0, 1), 5); run(30);
    assert(slot[0] && settings[0] == 39 && settings[2] == 34);
    assert(fn3_cfg_parse(&cfg, files[CFG].data, files[CFG].len));
    assert(cfg.valid_mask == 5 && cfg.values[0] == 39 && cfg.values[2] == 34);
    toggle(0); run(32); check_off(); assert(!memcmp(settings, initial, sizeof(settings)));
}

static void check_picker_faults(void) {
    uint32_t *slot = fx_z63_fn3_report_slot();
    const uint32_t initial[] = {9, 0, 18};
    const int errors[] = {SHORT, CLOSE, VERIFY, ROTATE, PROMOTE, READBACK_FAIL, THIRD_VALUE, REPLACED};
    for (unsigned i = 0; i < sizeof(errors) / sizeof(*errors); ++i) {
        flag('0'); toggle(1); run(36);
        unsigned before = attempts, prev = writes;
        fault = errors[i];
        if (fault == REPLACED) flag('1');
        fn3_test_pick(0, native_row(0, 1), 1); run(48);
        assert(!slot[0] && !slot[1] && !opened);
        assert(files[CFG].len == 1 && files[CFG].data[0] == (fault == REPLACED ? '1' : '0'));
        assert(settings[0] == (fault == THIRD_VALUE ? 39u : 9u));
        if (fault == REPLACED) assert(writes == prev);
        assert(attempts == before + (fault <= PROMOTE));
        check_off();
        FxZ63Fn3Status status;
        fx_z63_fn3_status_snapshot(&status);
        assert(status.cfg_save_rc && status.diag_rc == status.cfg_save_rc);
        if (fault == REPLACED || fault == READBACK_FAIL || fault == THIRD_VALUE)
            assert(!status.diag_step && !status.diag_bytes);
        fault = 0; settings[0] = 9;
    }
    /* A brief loss of readiness can put RESTORE and ARM back to back,
     * without a menu update in between. An unconsumed pick must expire. */
    flag('0'); toggle(1); run(36);
    unsigned before_reset = attempts, old_acks = acks;
    for (unsigned i = 0; i < 24 && !(ex.request.arg[1] == 2 &&
         ex.request.arg[2] == FX_Z63_FN3_ASSIGN); ++i) run(1);
    assert(ex.request.arg[1] == 2 && ex.request.arg[2] == FX_Z63_FN3_ASSIGN);
    fn3_test_pick(1, native_row(1, 1), 1);
    fs->gate.booted = 0; run(1); fs->gate.booted = 1;
    run(56);
    assert(acks == old_acks + 2);
    assert(!slot[0] && settings[1] == 0 && attempts == before_reset);
    fn3_test_pick(1, native_row(1, 1), 1); run(32);
    assert(slot[0] && settings[1] == 24 && attempts == before_reset + 1);
    toggle(0); run(32); check_off();
    /* Explicit confirmation while held waits for full key release. */
    flag('0'); toggle(1); run(36);
    fn3_test_pick(1, native_row(1, 1), 1); run(32);
    assert(slot[0] && settings[1] == 24);
    slot[1] = 1;
    unsigned before = attempts;
    fn3_test_pick(2, native_row(2, 1), 2); run(24);
    assert(slot[0] && slot[1] && attempts == before && settings[2] == 18);
    slot[1] = 0; run(32);
    assert(slot[0] && settings[2] == 34 && attempts == before + 1);
    /* Failed reallocation must restore every still-owned setting. */
    fault = PROMOTE;
    fn3_test_pick(1, native_row(1, 1), 0); run(48);
    check_off(); assert(!memcmp(settings, initial, sizeof(settings)));
    fault = 0;
    Fn3PolicyCfg saved;
    assert(fn3_cfg_parse(&saved, files[CFG].data, files[CFG].len) && saved.valid_mask == 6);
    assert(saved.values[1] == 24 && saved.values[2] == 34);
    /* No user confirmation means no write, even for a valid lease. */
    flag('0'); toggle(1); run(36);
    before = attempts;
    FxServiceRequest request = {.bytes = 12};
    request.arg[2] = FX_Z63_FN3_ASSIGN;
    FxServiceReply reply = {0};
    uint32_t handles[3];
    for (unsigned i = 0; i < 3; ++i) handles[i] = (uint32_t)(native_row(i, 1) - fs->menu2.slots) + 1;
    memcpy(request.data, handles, sizeof(handles));
    assert(invoke(&owner, &request, &reply) == FX_EMPTY && attempts == before);
    request.bytes = sizeof(saved);
    memcpy(request.data, &saved, sizeof(saved));
    assert(invoke(&owner, &request, &reply) == FX_ARGUMENT && attempts == before);
    /* A stale row must not authorize an assignment under a new owner. */
    FxZ63Menu2Slot *stale = native_row(1, 1);
    fn3_test_pick(1, stale, 1);
    ++stale->generation;
    run(56); check_off(); assert(attempts == before && settings[1] == 0);
    toggle(1); run(40);
    assert(!slot[0] && attempts == before && settings[1] == 0);
    power_ok = 0; fn3_test_pick(1, native_row(1, 1), 1); run(48);
    assert(!slot[0] && settings[1] == 0 && attempts == before && files[CFG].data[0] == '0');
    check_off(); power_ok = 1;
}

static void check_recovery(void) {
    uint32_t *slot = fx_z63_fn3_report_slot();
    const uint32_t values[] = {4, 24, 34};
    Fn3PolicyCfg cfg;
    FxZ63Fn3Status status;
    unsigned before = attempts, prior = writes;
    /* No implicit enable from a backup, extended legacy flag or bad bitmap. */
    files[CFG].len = 0;
    assert(files[BAK].len);
    toggle(1); run(32); check_off();
    flag('1'); files[CFG].len = 2;
    toggle(1); run(32); check_off();
    for (unsigned i = 0; i < 4; ++i) {
        fn3_cfg_build(&cfg, 1, 7, values);
        if (i == 0) cfg.valid_mask = 0;
        if (i == 1) cfg.valid_mask = 8;
        if (i == 2) cfg.values[1] = 34;
        cfg.crc32 = fn3_crc32(&cfg, offsetof(Fn3PolicyCfg, crc32));
        if (i == 3) cfg.crc32 ^= 1u;
        record(&cfg); toggle(1); run(32); check_off();
    }
    fn3_cfg_build(&cfg, 0, 0, NULL); record(&cfg);
    toggle(1); run(24); settings[1] = 24; run(12);
    assert(!slot[0] && writes == prior && attempts == before);
    settings[1] = 0; check_off();
    /* A valid zero is an assignment. Unmasked values must be ignored. */
    fn3_cfg_build(&cfg, 1, 4, (uint32_t[]){4, 24, 0}); record(&cfg);
    toggle(1); run(32);
    assert(slot[0] && settings[0] == 9 && settings[1] == 0 && settings[2] == 0);
    unsigned idle = io; run(24); assert(io == idle);
    toggle(0); run(24); assert(settings[2] == 18);
    fn3_cfg_build(&cfg, 1, 1, values);
    for (fault = THIRD_VALUE; fault <= AFTER_APPLY; ++fault) {
        record(&cfg); prior = writes;
        toggle(1); run(32); check_off();
        assert(settings[0] == (fault == THIRD_VALUE ? 39u : 9u));
        if (fault == AFTER_LOAD) assert(writes == prior);
        if (fault == AFTER_APPLY) assert(writes == prior + 2);
        settings[0] = 9;
    }
    fault = 0; record(&cfg); toggle(1); run(32); assert(slot[0]);
    unread = 1; stop(); assert(!slot[0] && settings[0] == 4);
    fx_z63_fn3_tick(); assert(settings[0] == 9);
    toggle(0); run(24);
    /* An unchanged or already reverted setting must not arm a packaged '0'. */
    flag('0'); toggle(1); run(24);
    FxServiceRequest q = {.bytes = sizeof(cfg)};
    FxServiceReply a = {0};
    q.arg[2] = FX_Z63_FN3_CFG_STORE;
    Fn3PolicyCfg unchanged;
    fn3_cfg_build(&unchanged, 1, 1, settings);
    memcpy(q.data, &unchanged, sizeof(unchanged));
    assert(invoke(&owner, &q, &a) == FX_ARGUMENT && attempts == before);
    settings[1] = 24; fault = REVERT; run(24);
    assert(!slot[0] && attempts == before && files[CFG].len == 1 && settings[1] == 0);
    toggle(0); run(24);
    fault = DURING_WRITE; toggle(1); run(24);
    settings[1] = 24; run(24);
    assert(!slot[0] && attempts == before + 1 && files[CFG].len == 1 && files[CFG].data[0] == '0');
    toggle(0); run(24);
    fault = 0; toggle(1); run(24);
    assert(!slot[0] && settings[1] == 0);
    settings[0] = 0; run(24);
    assert(slot[0] && fn3_cfg_parse(&unchanged, files[CFG].data, files[CFG].len));
    assert(unchanged.valid_mask == 1 && !unchanged.values[0]);
    toggle(0); run(24); settings[0] = 9;
    for (fault = REPLACED; fault <= LOW_POWER; ++fault) {
        record(&cfg); toggle(1); run(32); assert(slot[0] && settings[0] == 4);
        fx_z63_fn3_status_snapshot(&status);
        unsigned count = status.cfg_save_count;
        before = attempts;
        if (fault == REPLACED) flag('0');
        settings[2] = 34; slot[1] = 1;
        for (unsigned i = 0; i < 24 && slot[0]; ++i) run(1);
        assert(!slot[0] && !slot[1] && settings[0] == 9 && settings[2] == 34);
        assert(attempts == before + (fault != REPLACED));
        if (fault == UNDO_FAIL || fault == LOW_POWER) {
            assert(!files[CFG].len && files[BAK].len == sizeof(cfg));
            assert(!memcmp(files[BAK].data, &cfg, sizeof(cfg)));
        } else assert(files[CFG].len == 1 && files[CFG].data[0] == '0');
        power_ok = 1; before = attempts;
        run(24); fx_z63_fn3_status_snapshot(&status);
        assert(attempts == before && status.cfg_save_count == count && status.cfg_save_rc == FX_STALE);
        assert(!status.cfg_ready && !status.applied && !status.cfg_enabled && !status.cfg_valid_mask);
        toggle(0); run(20); settings[2] = 18;
    }
    fault = 0;
}

static void check_sequences(void) {
    FxServiceReply a = {0};
    FxServiceRequest q = {0};
    FxZ63CallbackFeature req = {FX_Z63_CB_FN3, 0};
    q.bytes = sizeof(req); memcpy(q.data, &req, sizeof(req));
    q.arg[2] = FX_Z63_CB_POLL;
    toggle(1);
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
    int restored = argc == 2 && !strcmp(argv[1], "--restored");
    if (argc >= 2 && !restored) {
        trace = fopen(argv[1], "wb");
        assert(trace);
    }
    int mixed = argc == 3 && !strcmp(argv[2], "--mixed");
    if (mixed) period_ms = 33; /* production period under mixed registration order */
    fs = fn3_test_init_menu(mixed);
    fx_z63_core_svcs_init(fs);
    assert(fx_z63_callback_resource(0, FX_RESOURCE_ATTACH, 0, &owner, 1, &cookie, 0, 0) == FX_OK);
    FxZ63Fn3Ops ops = {.setting_get = get, .setting_set = set};
    fx_z63_fn3_set_ops(&ops);
    assert(!fx_z63_gate_lookup_code(fs, "fn3.gate"));
    if (restored) {
        uint8_t row[384] = "fn3";
        strcpy((char *)row + 16, "org.m6ga.fn3"); strcpy((char *)row + 48, "fn3");
        row[80] = FX_Z63_MENU_PLACE_CAT_ASSIST;
        ready = 1;
        assert(!fx_z63_gate_record_encode(1, Z63_GATE_DEFAULT_MASK | (UINT64_C(1) << 44), files[GATE].data));
        files[GATE].len = Z63_GATE_RECORD_BYTES;
        fx_z63_gate_boot_from_card(fx_port_state());
        uint64_t launch = 0;
        assert(fx_z63_install_switches(fx_port_state(), row, 1, &launch) == FX_OK && launch == 1);
        Fn3PolicyCfg assignment;
        fn3_cfg_build(&assignment, 1, 1, (const uint32_t[]){4, 0, 0});
        record(&assignment);
        run(80);
#ifdef FN3_TEST_NO_SITES
        assert(!writes && failures);
#else
        assert(!failures && fx_z63_fn3_report_slot()[0] && settings[0] == 4);
        toggle(0); run(32);
        assert(settings[0] == 9);
#endif
        check_off();
        return 0;
    }
    run(32);
    check_status(u"未开启");
    assert(fx_z63_gate_lookup_code(fs, "fn3.gate") != Z63_MENU2_GATE_BASE + Z63_GATE_NRAW_OPENGATE_INDEX);
    assert(fx_z63_gate_set_feature(fx_port_state(), Z63_MENU2_GATE_BASE + Z63_GATE_NRAW_OPENGATE_INDEX, 1)
           == Z63_GATE_ERR_NOT_FOUND);
    assert(!io && !acks && !fx_z63_fn3_report_slot()[0]);
    toggle(1); run(16);
    assert(!io && !acks && !fx_z63_fn3_report_slot()[0]);
    toggle(0); run(16);
    ready = fs->gate.booted = 1;
#ifdef FN3_TEST_NO_SITES
    assert(!fx_z63_fn3_sites_present());
    toggle(1);
    run(24);
    assert(acks == 2 && failures == 2);
    check_off();
    FxServiceRequest probe = {0};
    FxServiceReply absent = {.value = {1, 1, 1}};
    probe.arg[2] = FX_Z63_FN3_REPORT_SIZE;
    assert(invoke(&owner, &probe, &absent) == FX_CAPABILITY);
    assert(!absent.value[0] && !absent.value[1] && !absent.value[2]);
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
    run(12);
    assert(!io && !acks && !slot[0]);
    Fn3PolicyCfg original, saved;
    const uint32_t values[] = {4, 0, 0};
    fn3_cfg_build(&original, 1, 1, values);
    record(&original);
    guard = 0; toggle(1); run(24);
    assert(!io && failures == 2);
    check_off();
    guard = 1;
    for (bad_probe = 1; bad_probe <= 2; ++bad_probe) {
        unsigned before = failures;
        toggle(1); run(32);
        check_off();
        assert(failures == before + 2 && !io && !writes && !slot[0]);
    }
    bad_probe = 0; mounted = 0; toggle(1); run(32); check_off();
    assert(!io && !writes);
    mounted = 1; toggle(1); run(40);
    assert(slot[0] && writes == 1 && settings[0] == 4 && settings[2] == 18);
    check_status(NULL);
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
    toggle(0); run(20);
    assert(!slot[0] && !slot[1] && settings[0] == 9 && settings[2] == 34);
    settings[2] = 18; toggle(1); run(32);
    assert(slot[0] && settings[0] == 4 && settings[2] == 34);
    veneer[5] ^= 1; run(4); assert(!slot[0] && settings[0] == 9 && settings[2] == 18);
    veneer[5] ^= 1; toggle(0); run(20);
    /* A packaged '0' stays off until an actual assignment has been saved. */
    flag('0');
    toggle(1); run(24);
    assert(!slot[0] && attempts == successful);
    check_status(NULL);
    FxZ63Fn3ReportState on = {.enabled = 1};
    restricted.arg[2] = FX_Z63_FN3_SET_REPORT;
    restricted.bytes = sizeof(on); memcpy(restricted.data, &on, sizeof(on));
    assert(invoke(&owner, &restricted, &reply) == FX_CAPABILITY && !slot[0]);
    /* Returning without a choice must not arm the first assignment. */
    run(12); assert(!slot[0] && attempts == successful);
    settings[1] = 24; fault = PROMOTE; run(18);
    assert(!slot[0] && attempts > successful && files[CFG].data[0] == '0');
    fault = 0; run(20);
    assert(slot[0] && fn3_cfg_parse(&saved, files[CFG].data, files[CFG].len));
    assert(saved.valid_mask == 2 && saved.values[1] == 24);
    settings[0] = 4; settings[2] = 34; run(24);
    assert(fn3_cfg_parse(&saved, files[CFG].data, files[CFG].len) && saved.valid_mask == 7);
    assert(saved.values[0] == 4 && saved.values[1] == 24 && saved.values[2] == 34);
    check_status(NULL);
    assert(fx_z63_menu2_reset_gates(fs) == Z63_GATE_OK);
    run(32); check_off();
    settings[0] = 9; settings[1] = 0; settings[2] = 18;
    check_recovery();
    check_pickers();
    check_picker_faults();
    /* Exercise the actual projected lists and selection callback, with no
     * test-side setting mutation between selection and commit. */
    flag('0'); toggle(1); run(40);
    check_status(NULL);
    unsigned idle_io = io, start = attempts;
    run(28); assert(!slot[0] && io == idle_io && attempts == start);
    fn3_test_pick(1, native_row(1, 1), 1); run(32);
    assert(settings[1] == 24 && slot[0] && attempts == start + 1);
    assert(fn3_cfg_parse(&saved, files[CFG].data, files[CFG].len));
    assert(saved.valid_mask == 2 && saved.values[1] == 24);
    toggle(0); run(32); check_off(); assert(settings[1] == 0);
    toggle(1); run(40); assert(slot[0] && settings[1] == 24);
    toggle(0); run(32); assert(!slot[0] && settings[1] == 0);
    successful = attempts;
    flag('1');
    fault = READ_FAIL; toggle(1); run(32); check_off();
    fault = 0; toggle(1); run(24); assert(slot[0]);
    settings[1] = 24; fault = REMOVE;
    for (unsigned i = 0; i < 24 && !fx_port_media_lost; ++i) run(1);
    assert(fx_port_media_lost && attempts == successful + 1 && revoked == 1);
    assert(!slot[0] && !slot[1] && files[CFG].data[0] == '1');
    FxZ63Fn3Status lost;
    fx_z63_fn3_status_snapshot(&lost);
    assert(!lost.applied && !lost.cfg_enabled && !lost.cfg_ready && !lost.cfg_valid_mask);
    assert(lost.cfg_save_rc == FX_INTERRUPTED && lost.diag_rc == lost.cfg_save_rc);
    unsigned last_io = io;
    fx_z63_fn3_tick(); stop();
    assert(io == last_io && opens == closes + revoked);
    fx_port_media_lost = 0; toggle(0); run(20);
    check_sequences();
    if (trace) assert(!fclose(trace));
    puts("PASS Fn3 input lifecycle, managed restore, media rollback, owner generations");
    return 0;
}
