/* camera.stabilizer.guide against a camera made of memory: a stabiliser chip that answers requests, a command queue,
 * a display unit with three buffers. The chip stops the test when it is written during an exposure or outside the
 * known places. */
#include "module_services/services.h"
#include "services/stabilizer_guide.h"
#include "services/display_scene.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
extern _Atomic uint32_t fx_z63_stabilizer_accept, fx_z63_stabilizer_steady;
void fx_z63_stabilizer_tick(void);
#define HZ 24000u                                   /* ticks per ms */
typedef struct { uint64_t x[19], lr, flags, spare; } Frame;
uint32_t fx_z63_stabilizer_queue(Frame *), fx_z63_stabilizer_report(Frame *),
    fx_z63_stabilizer_stop(Frame *), fx_z63_stabilizer_start(Frame *), fx_z63_stabilizer_blank(Frame *),
    fx_z63_stabilizer_monitor_off(Frame *), fx_z63_stabilizer_monitor_on(Frame *), fx_z63_stabilizer_display_setup(Frame *),
    fx_z63_stabilizer_displays_start(Frame *);
void fx_z63_layer_switched(const Frame *);         /* the entry that both services share */

/* ---- memory ---- */
static uint64_t ms = 1000;
uint64_t fx_test_ticks(void) { return ms * HZ; }
static const uint32_t sites[14][2] = {{0x40e9dc04, 0xd2829708}, {0x40e9eef0, 0xf81b0ffe}, {0x40e9f134, 0x71000b5f}, {0x40e9f194, 0x71000b5f},
    {0x40ea1954, 0x54000121}, {0x40ea3558, 0x5280040a}, {0x402b39c4, 0xf9400408}, {0x402b0928, 0xf81f0ffe}, {0x402b0814, 0xf81f0ffe},
    {0x402dc1f4, 0xf81d0ffe}, {0x402dd768, 0xd10103ff}, {0x402de9d8, 0xf81e0ffe}, {0x402da66c, 0xd101c3ff}, {0x402da020, 0xf81d0ffe}};
static uint32_t code[14], task_state = 2, got, put_, item;
enum { W = 1024, H = 682, REAR = 0x15484000 };
static uint8_t colour[3][W * 2 * H], alpha[3][W * H];
static const uint64_t cva[3] = {0xa1e8fe400, 0xa1ee7c800, 0xa1f3fac00}, ava[3] = {0xa1ea53400, 0xa1efd1800, 0xa1f54fc00};
static int locked = -1;
static uint32_t regs[0x1000], pipe_state = 2;
static uint8_t shooting = 1, none[128];
static uint16_t window[4] = {0, 0, 1024, 682};
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    for (uint32_t i = 0; i < 14; ++i) if (at == sites[i][0]) return (uint8_t *)&code[i];
    if (at == 0xa03d51f78) return (uint8_t *)&task_state;
    if (at == 0xa03d51f48) return (uint8_t *)&got;
    if (at == 0xa03d51f4c) return (uint8_t *)&put_;
    if (at == 0xa03f0ac50) return (uint8_t *)&item;
    if (at == 0xa03f28edc) return &shooting;
    if (at == 0xa03d42100) return (uint8_t *)&pipe_state;
    if (at >= 0xa03d75e78 && at < 0xa03d75e80) return (uint8_t *)window + (at - 0xa03d75e78);
    if (at >= 0x44b18bdc && at + bytes <= 0x44b18bdc + 120u) return none + (at - 0x44b18bdc);
    if (at >= REAR && at + bytes <= REAR + sizeof regs) return (uint8_t *)regs + (at - REAR);
    if (at >= REAR - 0x4000u && at + bytes <= REAR) return none;
    for (uint32_t i = 0; i < 3; ++i) {
        if (at >= cva[i] && at + bytes <= cva[i] + sizeof colour[i]) return colour[i] + (at - cva[i]);
        if (at >= ava[i] && at + bytes <= ava[i] + sizeof alpha[i]) return alpha[i] + (at - ava[i]);
    }
    CHECK(at > 0x100000000u || at < 0x15000000u || !"an address of the firmware that the test does not know");
    return (const volatile uint8_t *)(uintptr_t)at;                    /* the test's own memory */
}
uint32_t fx_test_register(uint64_t at) { CHECK(at >= REAR && at < REAR + 0x4000); return regs[(at - REAR) / 4]; }
int fx_test_writable(uint64_t at) { return locked < 0 || !((at >= cva[locked] && at < cva[locked] + sizeof colour[0]) || (at >= ava[locked] && at < ava[locked] + sizeof alpha[0])); }

/* ---- the chip ---- */
typedef struct { uint32_t id, at, bytes, none[3]; uint64_t from, to; uint32_t rest[2]; } Request;
typedef void (*Done)(uint32_t, const uint32_t *);
static uint8_t own[0xb00], chip[0xb00];
static struct { Request q; Done done; uint64_t due; } line[16];
static uint32_t in_line, writes, sent_ahead;
static int silent, lose, spoil_at = -1;
static uint64_t exposing_until, dark_since;
static uint32_t enqueue(const Request *q, Done done)
{
    CHECK((q->id == 0xf040u || q->id == 0xf041u) && q->bytes && q->bytes <= 0x80u && q->at < 0xb00u && q->at + q->bytes <= 0xb00u);
    CHECK(in_line < 16);
    line[in_line].q = *q; line[in_line].done = done; line[in_line++].due = ms + 4;
    ++put_;
    return 1;
}
uint32_t fx_z63_stabilizer_push(uint32_t c, uint32_t n, const void *d, Done done)
{
    const Request *q = d;
    CHECK(n == 0x30 && c == (q->id == 0xf041u ? 6u : 5u));
    if (done && q->id == 0xf041u) ++sent_ahead;
    return enqueue(q, done);
}
uint32_t fx_z63_stabilizer_request(const void *q, Done done) { return task_state == 2 || task_state == 3 ? enqueue(q, done) : 0; }
static void chip_runs(void)
{
    while (in_line && line[0].due <= ms && !silent) {
        const Request q = line[0].q; const Done done = line[0].done;
        memmove(line, line + 1, sizeof *line * --in_line); ++got;
        if (q.id == 0xf041u) {
            CHECK(ms > exposing_until && !dark_since);
            CHECK((q.bytes == 22 && (q.at - 0x12e) % 0x180 == 0) || (q.bytes == 36 && (q.at - 0x46) % 0x180 == 0) || (q.bytes == 2 && q.at == 0xaf0));
            ++writes;
            if (!lose) memcpy(chip + q.at, (void *)(uintptr_t)q.from, q.bytes);
            if (spoil_at == (int)q.at) { chip[q.at + 2] ^= 0x55; spoil_at = -1; }
        } else memcpy((void *)(uintptr_t)q.to, chip + q.at, q.bytes);
        const uint32_t result[4] = {0};
        done(0x04290023u, result);
    }
}
static void w16(uint8_t *b, uint32_t at, int v) { b[at] = (uint8_t)v; b[at + 1] = (uint8_t)(v >> 8); }
static int r16(const uint8_t *b, uint32_t at) { return (int16_t)(b[at] | b[at + 1] << 8); }
static void chip_starts(void)
{
    static const int hold[11] = {51, 0, -82, 93, -144, 124, -144, 124, 244, 3840, 13};
    static const uint8_t id[8] = {0x20, 0x24, 0x01, 0x15, 0x45, 0x4d, 0x44, 0x4d};
    for (uint32_t i = 0; i < sizeof own; ++i) own[i] = (uint8_t)(i * 7u);
    for (uint32_t x = 0; x < 3; ++x) for (uint32_t i = 0; i < 11; ++i) w16(own, 0x12e + x * 0x180 + 2 * i, hold[i]);
    for (uint32_t x = 0; x < 2; ++x) {
        w16(own, x * 0x180 + 0x46, 1400); w16(own, x * 0x180 + 0x62, 100); w16(own, x * 0x180 + 0x64, 100);
        w16(own, x * 0x180 + 0x66, -350); w16(own, x * 0x180 + 0x68, 400);
    }
    w16(own, 0xaf0, 0x100);
    memcpy(own + 0xaf8, id, 8);
    memcpy(chip, own, sizeof own);
}
static int chip_is_ours(int drift)
{
    for (uint32_t x = 0; x < 3; ++x) for (uint32_t i = 0; i < 22; i += 2) {
        const uint32_t at = 0x12e + x * 0x180 + i;
        if (r16(chip, at) != (i == 0 || i == 6 || i == 20 ? 0 : r16(own, at))) return 0;
    }
    if (r16(chip, 0xaf0)) return 0;
    for (uint32_t x = 0; x < 2; ++x) {
        static const int at[5] = {0x46, 0x62, 0x64, 0x66, 0x68}, v[5] = {1150, 60, 86, -345, 400};
        for (uint32_t i = 0; i < 5; ++i) { const uint32_t a = x * 0x180u + (uint32_t)at[i]; if (r16(chip, a) != (drift ? v[i] : r16(own, a))) return 0; }
    }
    return 1;
}
#define CHIP_IS_STOCK() (!memcmp(chip, own, sizeof own))

/* ---- the display's functions ---- */
static struct { uint32_t blanked, shown, begun, done, off, waited, stopped, told; } seen;
void fx_z63_stabilizer_mute(uint32_t b) { if (b) ++seen.blanked; else ++seen.shown; }
void fx_z63_stabilizer_flag_set(uint64_t f, uint32_t b) { CHECK(f == 0xa02fa2d0c); if (b == 2) ++seen.begun; else ++seen.done; }
void fx_z63_stabilizer_flag_clear(uint64_t f, uint32_t b) { CHECK(f == 0xa02fa2d0c && b == 3); }
uint32_t fx_z63_stabilizer_flag_wait(uint64_t f, uint32_t b, uint32_t *g, uint32_t n) { (void)f; (void)g; CHECK(b == 1 && n == 500); ++seen.waited; return 0; }
void fx_z63_stabilizer_delay(uint32_t n) { ms += n; }
void fx_z63_stabilizer_stock_monitor_off(uint64_t r) { CHECK(!r); ++seen.off; }
void fx_z63_stabilizer_stock_stop(uint64_t u, uint32_t p) { (void)u; seen.stopped |= p; for (uint32_t i = 0; i < 3; ++i) if (p >> i & 1) regs[(i ? 0x1100 + 0x1000 * i : 0x100) / 4] = 2; }
static void told(uint32_t c, uint64_t a) { CHECK(c == 77 && a == 88); ++seen.told; }

/* ---- the module and the camera's life ---- */
static int reports_come;
static int motion;
static void one_report(void)
{
    uint8_t r[0x60]; memset(r, 0, sizeof r);
    w16(r, 0x22, motion); w16(r, 0x3a, -motion); w16(r, 0x52, 3); w16(r, 0x14, 100); w16(r, 0x2c, -200); w16(r, 0x44, 5);
    Frame f = {.x = {(uintptr_t)r}};
    CHECK(!fx_z63_stabilizer_report(&f));
}
static void step(void)
{
    ++ms;
    chip_runs();
    if (ms % 33 == 0) fx_z63_stabilizer_tick();
    if (reports_come && ms % 40 == 0) one_report();
}
static void pass(uint32_t n) { while (n--) step(); }
uint64_t fx_card_boot_clock_ms(void *c) { (void)c; return ms; }
FxResult fx_card_boot_wait_ms(void *c, uint32_t n) { (void)c; pass(n); return FX_OK; }

static FxServiceReply a;
static FxResult ask(uint32_t op, const void *d, uint32_t n)
{
    FxServiceRequest q; memset(&q, 0, sizeof q); memset(&a, 0, sizeof a);
    q.bytes = n; if (n) memcpy(q.data, d, n);
    return fx_z63_stabilizer_service.call(0, op, &q, &a);
}
static SgStatus status(void) { SgStatus t; CHECK(ask(SG_STATUS, 0, 0) == FX_OK && a.bytes == sizeof t); memcpy(&t, a.data, sizeof t); return t; }
static FxResult set(uint32_t w) { const SgConfigure c = {w, 0}; return ask(SG_CONFIGURE, &c, sizeof c); }
static SgStatus change(uint32_t w)
{
    CHECK(set(w) == FX_OK);
    const FxResult again = set(w);                          /* what needs nothing from the chip is done by now */
    CHECK(again == FX_BUSY || again == FX_OK);
    for (uint32_t i = 0; i < 60000 && status().state == SG_CHANGING; ++i) step();
    CHECK(status().state != SG_CHANGING && status().settings == w);
    return status();
}
static SgEvents events(void) { const SgNext n = {0}; SgEvents e; CHECK(ask(SG_NEXT, &n, sizeof n) == FX_OK && a.bytes == sizeof e); memcpy(&e, a.data, sizeof e); return e; }
static void forget_events(void) { while (events().count) { } }
enum { BASIC = SG_ENABLE | SG_SCREEN_PIXEL_SHIFT | SG_SCREEN_EXPOSURE | SG_PARAMETERS, ALL = SG_SETTINGS };
static uint32_t command[10];
/* what goes out for an exposure command of this kind */
static const uint32_t *expose(uint32_t kind, uint32_t us, uint32_t correction, int begins)
{
    memset(command, 0, sizeof command); command[2] = kind; command[5] = us; command[7] = correction;
    Frame f = {.x = {0x0b, 40, (uintptr_t)command}};
    while (in_line) step();                                 /* what was queued before runs first */
    if (begins) exposing_until = 0;
    CHECK(!fx_z63_stabilizer_queue(&f));
    if (begins) { ms += 4; const uint64_t was = ms; chip_runs(); CHECK(ms == was); exposing_until = ms + us / 1000; }
    return (const uint32_t *)(uintptr_t)f.x[2];
}
static void routes(uint32_t word) { for (uint32_t i = 0; i < 14; ++i) code[i] = word ? word : sites[i][1]; }
static void show_buffer(uint32_t i)
{
    const uint64_t c = cva[i] + 0x400000000u, al = ava[i] + 0x400000000u;
    regs[0x2200 / 4] = 0x30026; regs[0x2204 / 4] = regs[0x2400 / 4] = 0x02aa0400; regs[0x2640 / 4] = 1; regs[0x2600 / 4] = 0;
    regs[0x2580 / 4] = 0x800; regs[0x25c0 / 4] = 0x400;
    regs[0x2440 / 4] = (uint32_t)c; regs[0x2444 / 4] = (uint32_t)(c >> 32);
    regs[0x2500 / 4] = (uint32_t)al; regs[0x2504 / 4] = (uint32_t)(al >> 32);
}
static uint64_t unit[2] = {0, REAR};
static void layer_switch(uint32_t i) { show_buffer(i); Frame f = {.x = {(uintptr_t)unit, 0}}; fx_z63_layer_switched(&f); }

/* ---- the cases ---- */
static void requests(void)
{
    const SgConfigure bad = {SG_ENABLE, 1};
    CHECK(ask(9, 0, 0) == FX_ARGUMENT && ask(SG_STATUS, &bad, 8) == FX_ARGUMENT && ask(SG_CONFIGURE, &bad, 8) == FX_ARGUMENT && ask(SG_CONFIGURE, &bad, 4) == FX_ARGUMENT);
    CHECK(set(0x80) == FX_ARGUMENT && set(SG_PARAMETERS) == FX_ARGUMENT && set(SG_ENABLE | SG_SLOW_DRIFT) == FX_ARGUMENT);
    CHECK(set(SG_ENABLE | SG_HOLD_CENTER) == FX_STATE);
    const SgNext n = {0};
    CHECK(ask(SG_NEXT, &n, sizeof n) == FX_STATE);
    SgRead r = {0, 0, 16, 0};
    CHECK(ask(SG_READ, &r, sizeof r) == FX_CAPABILITY);
    CHECK(status().state == SG_OFF && status().tick_hz == 24000000u && status().parameter_bytes == 0xb00 && !status().recorder_bytes);
    routes(0); CHECK(set(BASIC) == FX_OK); pass(40); CHECK(status().state == SG_OFF && status().reason == SG_WHY_HOOKS);
    routes(0xd503201f); CHECK(set(BASIC) == FX_OK); pass(40); CHECK(status().state == SG_OFF && status().reason == SG_WHY_IN_USE && !status().active);
    routes(0x14000100);
    CHECK(!in_line && !writes);
}
static void parameters(void)
{
    SgStatus t = change(BASIC);
    CHECK(t.state == SG_ON && t.active == BASIC && t.reason == SG_FINE && !writes);
    uint8_t block[0xb00];
    for (uint32_t at = 0; at < sizeof block;) {
        SgRead r = {SG_AREA_PARAMETERS, at, sizeof block - at < SG_READ_MAX ? (uint32_t)sizeof block - at : SG_READ_MAX, 0};
        CHECK(ask(SG_READ, &r, sizeof r) == FX_OK && a.bytes == r.bytes && a.value[0] == 0xb00);
        memcpy(block + at, a.data, r.bytes); at += r.bytes;
    }
    CHECK(!memcmp(block, own, sizeof own));
    SgRead r = {SG_AREA_PARAMETERS, 0xb00 - 8, 9, 0}; CHECK(ask(SG_READ, &r, sizeof r) == FX_BOUNDS);
    r = (SgRead){SG_AREA_RECORDER, 0, 9, 0}; CHECK(ask(SG_READ, &r, sizeof r) == FX_CAPABILITY);
    t = change(ALL);
    CHECK(t.state == SG_ON && t.active == ALL && t.reason == SG_FINE && chip_is_ours(1) && writes == 6);
    CHECK(fx_z63_stabilizer_accept && fx_z63_stabilizer_steady);
    t = change(ALL); CHECK(t.active == ALL && writes == 6);               /* looks, finds all well */
    t = change(BASIC | SG_HOLD_CENTER); CHECK(chip_is_ours(0) && writes == 8 && !fx_z63_stabilizer_steady);
    t = change(BASIC); CHECK(CHIP_IS_STOCK() && t.active == BASIC);
    t = change(ALL); CHECK(chip_is_ours(1));
    t = change(0); CHECK(t.state == SG_OFF && !t.active && CHIP_IS_STOCK() && !fx_z63_stabilizer_accept && !fx_z63_stabilizer_steady);
}
static void failures(void)
{
    silent = 1; SgStatus t = change(BASIC); CHECK(t.state == SG_ON && t.reason == SG_WHY_SILENT && t.active == (BASIC & ~SG_PARAMETERS));
    silent = 0; pass(20); t = change(BASIC); CHECK(t.active == BASIC && t.reason == SG_FINE);           /* its late answer did no harm */
    lose = 1; t = change(ALL); CHECK(t.reason == SG_WHY_WRITE && t.active == BASIC && t.state == SG_ON && CHIP_IS_STOCK()); lose = 0;
    silent = 1; t = change(ALL); CHECK(t.reason == SG_WHY_SILENT && t.active == BASIC && t.state == SG_ON); silent = 0; pass(20);
    t = change(ALL); CHECK(t.active == ALL);
    silent = 1; t = change(0); CHECK(t.state == SG_STUCK && t.reason == SG_WHY_RESTORE); silent = 0; pass(20);
    CHECK(chip_is_ours(1)); t = change(0); CHECK(t.state == SG_OFF && CHIP_IS_STOCK());
    chip[0xaf8] ^= 1; t = change(BASIC); CHECK(t.reason == SG_WHY_UNKNOWN && t.active == (BASIC & ~SG_PARAMETERS)); chip_starts(); change(0);
    w16(chip, 0x62, 101); const uint32_t w = writes; change(BASIC); t = change(ALL);
    CHECK(t.reason == SG_WHY_UNKNOWN && t.active == (ALL & ~SG_SLOW_DRIFT) && r16(chip, 0x62) == 101 && writes == w + 4);
    change(0); CHECK(r16(chip, 0x62) == 101 && r16(chip, 0x12e) == 51); chip_starts();
    w16(chip, 0x12e, 0); change(BASIC); t = change(ALL); CHECK(t.reason == SG_WHY_LEFTOVER && t.active == BASIC); chip_starts(); change(0);
    /* a value that nobody knows appears later: not overwritten */
    change(BASIC); change(ALL); w16(chip, 0x12e, 7); t = change(ALL);
    CHECK(t.reason == SG_WHY_RESTORE && t.state == SG_STUCK && r16(chip, 0x12e) == 7); chip_starts(); t = change(0); CHECK(t.state == SG_OFF && CHIP_IS_STOCK());
}
static void exposures(void)
{
    change(BASIC); change(ALL); forget_events(); reports_come = 0; pass(2000);
    /* before any exposure no report is kept, then the first and those within a second */
    one_report(); CHECK(!events().count);
    const uint32_t *w = expose(2, 8000, 0x0f0d, 1);
    CHECK(w != command && w[2] == 1 && w[7] == 0x0f0d && w[5] == 8000 && command[2] == 2);
    motion = 40; one_report();
    SgEvents e = events();
    CHECK(e.count == 2 && e.event[0].kind == SG_EV_EXPOSURE && e.event[0].exposure_us == 8000 && !e.event[0].flags);
    CHECK(e.event[1].kind == SG_EV_REPORT && e.event[1].motion[0] == 40 && e.event[1].motion[1] == -40 && e.event[1].motion[2] == 3 && e.event[1].position[1] == -200);
    pass(900); one_report(); CHECK(events().count == 1); pass(200); one_report(); CHECK(!events().count);
    CHECK(expose(1, 8000, 0x0f0f, 1) == command && expose(0, 8000, 0, 1) == command);
    item = 2; w = expose(0, 8000, 0, 1); CHECK(w[2] == 1 && w[7] == 0x0f0f);
    e = events(); CHECK(e.event[e.count - 1].flags == (SG_F_PIXEL_SHIFT | SG_F_STEADY)); item = 0;
    SgStatus t = status(); CHECK(t.sport_as_normal == 1 && t.shift_as_normal == 1);
    /* others pass on unchanged */
    Frame f = {.x = {0x11, 40, (uintptr_t)command}}; CHECK(!fx_z63_stabilizer_queue(&f) && f.x[2] == (uintptr_t)command);
    /* the queue is full: the oldest go */
    pass(1200); forget_events(); expose(1, 8000, 0, 1); for (uint32_t i = 0; i < 300; ++i) one_report();
    e = events(); CHECK(e.count == SG_EVENTS_MAX && e.lost == 45 && e.event[0].kind == SG_EV_REPORT && !events().lost && status().events_lost == 45);
    /* NEXT waits, but not longer than asked */
    forget_events(); const uint64_t was = ms; const SgNext n = {50, 0}; CHECK(ask(SG_NEXT, &n, sizeof n) == FX_OK && ms - was == 50);
    const SgNext over = {51, 0}; CHECK(ask(SG_NEXT, &over, sizeof over) == FX_ARGUMENT);
    change(0);
}
static void keeper(void)
{
    change(BASIC); change(ALL); pass(1500); reports_come = 1; pass(2000);
    SgStatus t = status(); CHECK(t.keeper_checks > 4 && t.keeper_checks == t.keeper_held && !t.keeper_lost);
    chip_starts(); pass(2500); t = status(); CHECK(chip_is_ours(1) && t.keeper_lost == 1 && t.keeper_restored == 1 && !t.keeper_failed);
    /* lost during a long exposure: read, but not written before its end */
    expose(1, 3000000, 0x0f0f, 1); chip_starts(); const uint32_t w = writes; pass(3000); CHECK(writes == w); pass(2500); CHECK(chip_is_ours(1));
    /* lost, and a picture is taken before the keeper could write: ours go ahead of the command */
    reports_come = 0; pass(3000); chip_starts(); sent_ahead = 0;
    expose(1, 8000, 0x0f0f, 1); CHECK(sent_ahead == 6 && chip_is_ours(1) && status().keeper_guards == 1);
    reports_come = 1; pass(2000);
    /* unknown values: three looks, then it gives up and says so */
    w16(chip, 0x130, 999); pass(3000); t = status(); CHECK(t.reason == SG_WHY_UNKNOWN && t.keeper_failed == 3 && t.active == BASIC && r16(chip, 0x130) == 999);
    chip_starts(); t = change(ALL); CHECK(t.active == ALL && t.reason == SG_FINE && chip_is_ours(1));
    /* off in the middle of the keeper's work */
    chip_starts(); while (status().keeper_lost != 2) step();
    t = change(0); CHECK(t.state == SG_OFF && CHIP_IS_STOCK()); reports_come = 0;
}
static void gone(void)
{
    change(BASIC); change(ALL); pass(1500);
    fx_z63_stabilizer_service.stop(); CHECK(status().state == SG_OFF && CHIP_IS_STOCK());
    /* during a change */
    CHECK(set(BASIC) == FX_OK); pass(10); fx_z63_stabilizer_service.stop(); CHECK(status().state == SG_OFF);
    /* during a long exposure: the module can go, the chip is put back 300 ms after the end */
    change(BASIC); change(ALL); pass(1500); expose(1, 5000000, 0x0f0f, 1);
    const uint64_t was = ms; fx_z63_stabilizer_service.stop(); CHECK(ms - was < 1700 && status().state == SG_CHANGING && chip_is_ours(1));
    CHECK(set(BASIC) == FX_BUSY);
    pass(3700); CHECK(chip_is_ours(1)); pass(1500); CHECK(status().state == SG_OFF && CHIP_IS_STOCK());
    /* bulb: nobody knows how long */
    change(BASIC); change(ALL); pass(1500); expose(1, 0, 0x0f0f, 1); exposing_until = ms + 100000;
    fx_z63_stabilizer_service.stop(); pass(100000 - 3000); CHECK(chip_is_ours(1));
    exposing_until = ms; expose(1, 0, 0x0f0f, 0); pass(1500); CHECK(CHIP_IS_STOCK() && status().state == SG_OFF);
}
static void fresh(uint32_t i) { memset(colour[i], 0x5a, sizeof colour[i]); memset(alpha[i], 0, sizeof alpha[i]); }
static uint32_t opaque(uint32_t i) { uint32_t n = 0; for (uint32_t k = 0; k < W * H; ++k) n += alpha[i][k] != 0; return n; }
static void overlays(void)
{
    SgOverlay o = {.count = 2, .x = 440, .y = 467, .width = 146, .height = 146, .box = {{10, 10, 20, 4, 235, 128, 128, 255}, {21, 12, 3, 1, 81, 90, 240, 200}}};
    SgOverlay b = o; b.x = 441; CHECK(ask(SG_OVERLAY, &b, sizeof b) == FX_BOUNDS);
    b = o; b.width = 258; CHECK(ask(SG_OVERLAY, &b, sizeof b) == FX_BOUNDS);
    b = o; b.y = 600; CHECK(ask(SG_OVERLAY, &b, sizeof b) == FX_BOUNDS);
    b = o; b.box[1].width = 0; CHECK(ask(SG_OVERLAY, &b, sizeof b) == FX_BOUNDS);
    b = o; b.box[1].x = 144; CHECK(ask(SG_OVERLAY, &b, sizeof b) == FX_BOUNDS);
    b = o; b.count = 49; CHECK(ask(SG_OVERLAY, &b, sizeof b) == FX_ARGUMENT);
    for (uint32_t i = 0; i < 3; ++i) fresh(i);
    CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK);
    show_buffer(0); one_report(); CHECK(!opaque(0));        /* not enabled */
    change(SG_ENABLE); pass(1000); fresh(0); layer_switch(0); CHECK(!opaque(0));       /* no reports: a menu or playback */
    one_report(); CHECK(opaque(0) == 80);
    const uint32_t y = 467 + 12, x = 440 + 20;              /* the pair 20, 21: the second pixel is the red box's */
    CHECK(colour[0][y * 2048 + x * 2] == 235 && colour[0][y * 2048 + x * 2 + 1] == 81 && colour[0][y * 2048 + x * 2 + 2] == 90 && colour[0][y * 2048 + x * 2 + 3] == 240);
    CHECK(alpha[0][y * 1024 + x] == 255 && alpha[0][y * 1024 + x + 1] == 200);
    alpha[1][(467 + 100) * 1024 + 500] = 0x44;              /* something small of the firmware's in the area */
    layer_switch(1); CHECK(opaque(1) == 80 && !alpha[1][(467 + 100) * 1024 + 500]);
    CHECK(!memcmp(alpha[0], alpha[1], sizeof alpha[0]));
    /* the box moves: the shown buffer follows at the next report, the other one is left */
    o.box[1].y = 50; CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report(); CHECK(opaque(1) == 83 && opaque(0) == 80);
    const uint32_t draws = status().draws; one_report(); CHECK(status().draws == draws);
    /* a buffer shown without a layer switch is found within 16 reports */
    show_buffer(2); for (uint32_t i = 0; i < 16; ++i) one_report();
    CHECK(opaque(2) == 83);
    /* another place: the old one is cleared */
    o.x = 100; CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report(); CHECK(opaque(2) == 83 && !alpha[2][y * 1024 + x]); o.x = 440;
    CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report();
    /* a menu */
    memset(alpha[0], 255, sizeof alpha[0]); layer_switch(0); CHECK(opaque(0) == W * H); for (uint32_t i = 0; i < 40; ++i) one_report();
    CHECK(opaque(0) == W * H);
    /* a buffer that may not be written, a layer of another size */
    locked = 1; fresh(1); layer_switch(1); CHECK(!opaque(1) && status().draws_refused); locked = -1;
    show_buffer(1); regs[0x2204 / 4] = 0x01e00280; one_report(); CHECK(!opaque(1));
    fresh(0); layer_switch(0); CHECK(opaque(0) == 83);
    change(0); CHECK(!opaque(0));                           /* the overlay leaves with the service */
}
/* compose lines (camera.display.scene) in the guide's area: neither service takes the other's pixels away */
static uint8_t lines_of_scene[4096];
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t at, void *data, uint32_t bytes, uint32_t to_module)
{
    (void)o; (void)at; CHECK(!to_module && bytes <= sizeof lines_of_scene);
    memcpy(data, lines_of_scene, bytes);
    return FX_OK;
}
static uint64_t cookie;
static FxResult scene(uint32_t op, const void *data, uint32_t bytes)
{
    static FxServiceReply reply;
    FxServiceRequest q = {.arg = {0, 0, op, 0}, .bytes = bytes};
    if (bytes) memcpy(q.data, data, bytes);
    return ds_resource(FX_RESOURCE_CALL, (FxPlatformOwner *)(uintptr_t)1u, 5u, &cookie, &q, &reply);
}
static uint32_t lines_in(uint32_t i) { uint32_t n = 0; for (uint32_t k = 0; k < W * H; ++k) n += alpha[i][k] == DS_ALPHA; return n; }
static uint32_t boxes_in(uint32_t i) { uint32_t n = 0; for (uint32_t k = 0; k < W * H; ++k) n += alpha[i][k] == 255u; return n; }
static void shared_layer(void)
{
    /* the guide: a frame of 20 x 4 on the horizontal line, and nothing else */
    SgOverlay o = {.count = 1, .x = 440, .y = 467, .width = 146, .height = 146, .box = {{10, 40, 20, 4, 235, 128, 128, 255}}};
    const FxSceneCommand c[3] = {{.kind = FX_SCENE_CLEAR, .scale = FX_SCENE_CLEAR_TRANSPARENT},
        {.kind = FX_SCENE_RECT, .x = 0, .y = 507, .glyph = 1024, .scale = 2, .rgb = 0xffffff}, {.kind = FX_SCENE_RECT, .x = 512, .y = 0, .glyph = 2, .scale = 682, .rgb = 0xffffff}};
    memcpy(lines_of_scene, c, sizeof c);
    const FxSceneSubmission s = {.abi = FX_SCENE_ABI, .bytes = sizeof s, .page = FX_SCENE_GLOBAL_PAGE, .width = 1024, .height = 682, .commands = 16, .count = 3};
    enum { LINES = 1024 * 2 + 2 * 682 - 4, BOX = 80, UNDER = 40 };
    CHECK(ds_resource(FX_RESOURCE_ATTACH, (FxPlatformOwner *)(uintptr_t)1u, 5u, &cookie, 0, 0) == FX_OK);
    for (uint32_t i = 0; i < 3; ++i) fresh(i);
    show_buffer(0); regs[0x1200 / 4] = regs[0x2100 / 4] = regs[0x3100 / 4] = 3;
    CHECK(scene(FX_SCENE_SUBMIT, &s, sizeof s) == FX_OK && lines_in(0) == LINES);      /* the scene alone */
    change(SG_ENABLE); pass(1000); one_report();
    CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report();                         /* the guide comes on top */
    CHECK(boxes_in(0) == BOX && lines_in(0) == LINES - UNDER);
    fresh(1); layer_switch(1); CHECK(boxes_in(1) == BOX && lines_in(1) == LINES - UNDER);
    CHECK(!memcmp(alpha[0], alpha[1], sizeof alpha[0]));
    /* the box leaves the line: the place is clear, and the scene's next call fills it */
    o.box[0].y = 80; CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report();
    CHECK(boxes_in(1) == BOX && lines_in(1) == LINES - UNDER);
    CHECK(scene(FX_SCENE_STATUS, 0, 0) == FX_OK && boxes_in(1) == BOX && lines_in(1) == LINES);
    /* many moves over both lines, over buffers that the firmware did not draw anew */
    for (uint32_t i = 0; i < 200; ++i) {
        o.box[0].x = (uint16_t)(i * 7u % 120u); o.box[0].y = (uint16_t)(i * 5u % 140u);
        CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report();
        if (i % 3u == 0u) CHECK(scene(FX_SCENE_STATUS, 0, 0) == FX_OK);
        if (i % 4u == 0u) { const uint32_t n = i / 4u % 3u; if (n == 2u) fresh(n); layer_switch(n); }
        for (uint32_t b = 0; b < 3; ++b) if (regs[0x2440 / 4] == (uint32_t)(cva[b] + 0x400000000u)) CHECK(boxes_in(b) == BOX);
    }
    /* a menu of the firmware's is still a menu */
    memset(alpha[0], 255, sizeof alpha[0]); layer_switch(0); CHECK(boxes_in(0) == W * H);
    memset(alpha[0], DS_ALPHA, sizeof alpha[0]); layer_switch(0); CHECK(lines_in(0) == W * H);     /* same alpha, other colours */
    /* the guide goes, then the scene: nothing of either stays */
    fresh(0); layer_switch(0); CHECK(boxes_in(0) == BOX);
    change(0); CHECK(!boxes_in(0)); CHECK(scene(FX_SCENE_STATUS, 0, 0) == FX_OK && lines_in(0) == LINES);
    change(SG_ENABLE); pass(1000); one_report(); CHECK(ask(SG_OVERLAY, &o, sizeof o) == FX_OK); one_report(); CHECK(boxes_in(0) == BOX);
    CHECK(scene(FX_SCENE_HIDE, 0, 0) == FX_OK && !lines_in(0) && boxes_in(0) == BOX);
    CHECK(ds_resource(FX_RESOURCE_DETACH, (FxPlatformOwner *)(uintptr_t)1u, 5u, &cookie, 0, 0) == FX_OK);
    change(0); CHECK(!opaque(0));
}
static struct { uint32_t none[6]; uint64_t done; uint32_t code_, pad; uint64_t parameters, argument; } object;
static void screens(void)
{
    CHECK((uintptr_t)&object.done - (uintptr_t)&object == 0x18 && (uintptr_t)&object.parameters - (uintptr_t)&object == 0x28);
    uint32_t p[2] = {0, 0};
    object.done = (uintptr_t)told; object.code_ = 77; object.parameters = (uintptr_t)p; object.argument = 88;
    for (int on = 0; on < 2; ++on) {
        if (on) change(BASIC); else change(SG_ENABLE);
        forget_events(); memset(&seen, 0, sizeof seen);
        /* pixel shift */
        regs[0x1200 / 4] = 3; item = 2; p[0] = 0;
        Frame f = {.x = {(uintptr_t)&object}, .lr = 0x402db29c};
        CHECK(fx_z63_stabilizer_monitor_off(&f) == (uint32_t)on);
        CHECK(seen.told == (uint32_t)on && seen.shown == (uint32_t)on && seen.begun == (uint32_t)on && seen.done == (uint32_t)on);
        Frame g = {0}; CHECK(!fx_z63_stabilizer_displays_start(&g) && seen.off == (uint32_t)on && seen.blanked == (uint32_t)on && seen.waited == (uint32_t)on);
        CHECK(!fx_z63_stabilizer_display_setup(&g) && !fx_z63_stabilizer_monitor_on(&g) && seen.off == (uint32_t)on);     /* once */
        f.lr = 0x402d0000; CHECK(!fx_z63_stabilizer_monitor_off(&f)); f.lr = 0x402db29c; item = 0; CHECK(!fx_z63_stabilizer_monitor_off(&f));
        /* one long exposure */
        pass(1500); memset(&seen, 0, sizeof seen); forget_events();
        expose(1, 2000000, 0x0f0f, 1); pass(15); p[0] = 0; p[1] = 0;
        Frame b = {.x = {(uintptr_t)&object}};
        CHECK(fx_z63_stabilizer_blank(&b) == (uint32_t)on && seen.told == (uint32_t)on && (p[1] & 0xff) == (uint32_t)on && (!on || b.x[0] == 1));
        dark_since = ms; pass(25);
        regs[0x100 / 4] = regs[0x2100 / 4] = regs[0x3100 / 4] = 3;
        Frame s = {.x = {(uintptr_t)unit, 0x1f}}; CHECK(!fx_z63_stabilizer_stop(&s) && s.x[1] == (on ? 0x18u : 0x1fu));
        pass(1500); one_report();
        pass(500); expose(1, 2000000, 0x0f0f, 0); pass(90); p[0] = 1; b.x[0] = (uintptr_t)&object; CHECK(!fx_z63_stabilizer_blank(&b)); dark_since = 0;
        Frame t = {.x = {(uintptr_t)unit, 3}}; CHECK(!fx_z63_stabilizer_start(&t) && seen.stopped == (on ? 3u : 0u));
        SgEvents e = events(); CHECK(e.count == 5);
        CHECK(e.event[0].kind == SG_EV_EXPOSURE && e.event[1].kind == SG_EV_BLANK && e.event[1].flags == (on ? SG_F_KEPT : 0) && e.event[2].kind == SG_EV_REPORT);
        CHECK(e.event[3].kind == SG_EV_EXPOSURE && e.event[4].kind == SG_EV_SHOW);
        CHECK(status().exposure_screen_kept == (uint32_t)on && status().shift_screen_kept == (uint32_t)on);
    }
    /* the switch-off is made up for although the module has gone */
    item = 2; memset(&seen, 0, sizeof seen); Frame f = {.x = {(uintptr_t)&object}, .lr = 0x402db29c}; CHECK(fx_z63_stabilizer_monitor_off(&f) == 1);
    change(0); Frame g = {0}; CHECK(!fx_z63_stabilizer_displays_start(&g) && seen.off == 1); item = 0;
    CHECK(!fx_z63_stabilizer_monitor_off(&f));
}
static void off_changes_nothing(void)
{
    memset(&seen, 0, sizeof seen); const uint32_t w = writes; pass(3000);
    CHECK(expose(2, 8000, 0, 1) == command); one_report(); layer_switch(0); pass(2000);
    CHECK(writes == w && !in_line && !fx_z63_stabilizer_accept && !fx_z63_stabilizer_steady);
}
int main(void)
{
    chip_starts(); for (uint32_t i = 0; i < 3; ++i) fresh(i); show_buffer(0);
    requests(); parameters(); failures(); exposures(); keeper(); gone(); overlays(); shared_layer(); screens(); off_changes_nothing();
    puts("stabilizer guide ok");
    return 0;
}
