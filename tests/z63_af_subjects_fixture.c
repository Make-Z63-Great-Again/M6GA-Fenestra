/* camera.af.subjects and camera.af.prefer with a made-up camera: a subject table, a ring of images, and requests to
 * the autofocus of every kind. All faces are numbers and all pictures are patterns. */
#include "module_services/services.h"
#include "port_subjects.h"
#include "port_subject_prefer.h"
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>

enum { TABLE_BYTES = 0x848 + 14 * 0x4ac8 + 26 * 0x2e0, PITCH = 320, W = 300, H = 200 };
#define TABLE_AT 0xa10000000u
#define AF_TABLE_AT 0xa10100000u
#define SETTINGS_AT 0xa10200000u
#define LUMA_AT 0x841000000u                      /* as the DSP sees it; the processor sees 0xc41000000 */
static _Alignas(8) uint8_t table[TABLE_BYTES], af_table[TABLE_BYTES], ring[8 + 6 * 0x1a0 + 8], request[0x1b4], settings[0x200], regions[17 * 16], luma[PITCH * H];
static _Alignas(8) uint8_t table_at[8], af_table_at[8], settings_at[8], ready[4], current[8], shutter[4], focusing[4], site[4];
static struct { uint64_t at; uint8_t *data; uint64_t bytes; } areas[] = {
    {TABLE_AT, table, sizeof table}, {AF_TABLE_AT, af_table, sizeof af_table}, {0xa03d927e0u, table_at, 8}, {0xa03d927e8u, ring, sizeof ring},
    {0xa04b88d80u, af_table_at, 8}, {0xa03994770u, settings_at, 8}, {SETTINGS_AT, settings, sizeof settings}, {0xa04b86200u, ready, 4},
    {0xa04b862f4u, current, 8}, {0xa03d8e97cu, shutter, 4}, {0xa03d8e9d8u, focusing, 4}, {0x410f4010u, site, 4}, {0xa03ab8a70u, request, sizeof request},
    {0xa04cf3098u, regions, sizeof regions}, {0xc41000000u, luma, sizeof luma}};
static uint64_t ticks = 24000u * 1000u;
uint64_t fx_test_ticks(void);
uint64_t fx_test_ticks(void) { return ticks; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes);
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    for (size_t i = 0; i < sizeof areas / sizeof areas[0]; ++i)
        if (at >= areas[i].at && at + bytes <= areas[i].at + areas[i].bytes) return areas[i].data + (at - areas[i].at);
    return 0;
}
static void w16(uint8_t *p, int v) { const int16_t x = (int16_t)v; memcpy(p, &x, 2); }
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void w64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }

static FxServiceReply a;
static FxPlatformOwner *const owner = (FxPlatformOwner *)table;        /* only handed through */
static _Alignas(8) uint8_t module[65536];
#define MODULE 0x5000u
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t address, uint32_t bytes, uint32_t write)
{
    assert(o == owner && write == 1u);
    return bytes && address >= MODULE && address - MODULE <= sizeof module && bytes <= sizeof module - (address - MODULE) ? FX_OK : FX_BOUNDS;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t address, void *data, uint32_t bytes, uint32_t write)
{
    const FxResult e = fx_platform_module_range(o, address, bytes, write);
    if (e == FX_OK) memcpy(module + (address - MODULE), data, bytes);
    return e;
}
static FxResult ask(uint32_t service, uint32_t op, const void *data, uint32_t bytes)
{
    FxServiceRequest q;
    memset(&q, 0, sizeof q); memset(&a, 0, sizeof a);
    q.arg[2] = op; q.bytes = bytes;
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_module_service(service, FX_RESOURCE_CALL, owner, 7u, 1, &q, &a);
}

static void subject(uint8_t *t, int place, int id, uint32_t state, uint32_t role, uint32_t blocked, uint64_t birth)
{
    uint8_t *e = t + place * 0x50;
    memset(e + 0x20, 0xff, 14); e[0x2e] = (uint8_t)blocked;
    w32(e + 0x30, (uint32_t)id); w32(e + 0x34, role); w32(e + 0x3c, 1u); w32(e + 0x54, state); w64(e + 0x60, birth);
}
static void part(int place, int class, int k, uint32_t source, int x, int y, int w, int h)
{
    static const int at[] = {0x234, 0xd0, 0x260}, size[] = {0x230, 0xd4, 0x264};
    uint8_t *p = table + 0x848 + class * 0x4ac8 + k * 0x2e0;
    table[place * 0x50 + 0x20 + class] = (uint8_t)k;
    w32(p + 0x2a0, source); w32(p + 0x298, source);
    w16(p + at[source], x); w16(p + at[source] + 2, y); w16(p + size[source], w); w16(p + size[source] + 2, h);
}
static void setup(void)
{
    w64(table_at, TABLE_AT); w64(af_table_at, AF_TABLE_AT); w64(settings_at, SETTINGS_AT); w32(settings + 0x148, 2u);
    ready[0] = 1; w32(current, 2u); w32(current + 4, 3u); w32(site, 0x94123456u);
    w64(regions, 0u); w64(regions + 16, 0x800000000u); w32(regions + 24, 1u);
    for (int i = 2; i < 17; ++i) w64(regions + 16 * i, UINT64_MAX);
    for (int y = 0; y < H; ++y) for (int x = 0; x < PITCH; ++x) luma[y * PITCH + x] = (uint8_t)(x < W ? x + 2 * y : 255);
    w32(ring, 6u); w32(ring + 4, 1u);
    for (uint32_t i = 0; i < 6u; ++i) {
        uint8_t *e = ring + i * 0x1a0;
        w32(e + 8, 100u + (i + 5u) % 6u);                  /* 105 is the last (place 0), 104 (place 5) the newest complete */
        w16(e + 0xd0 + 0x28, PITCH); w16(e + 0xd0 + 0x36, W); w16(e + 0xd0 + 0x38, H); w64(e + 0xd0 + 0x50, LUMA_AT);
    }
}

static void subjects(void)
{
    enum { S = FX_Z63_AF_SUBJECTS };
    SubjectsLook l; Subject s[SUBJECTS_MAX]; SubjectsImage im; SubjectsEntry en;
    const SubjectsBuffer all = {MODULE, sizeof s, 0u};
    assert(fx_z63_module_service(S, FX_RESOURCE_ATTACH, owner, 7u, 1, 0, 0) == FX_OK);
    w64(table_at, 0u); assert(ask(S, SUBJECTS_LOOK, &all, 16u) == FX_EMPTY);
    w64(table_at, 0xdead0000u); assert(ask(S, SUBJECTS_LOOK, &all, 16u) == FX_EMPTY);
    w64(table_at, TABLE_AT); assert(ask(S, SUBJECTS_LOOK, &all, 16u) == FX_OK && a.bytes == sizeof l);
    memcpy(&l, a.data, sizeof l); assert(!l.written && l.frame == 104u && l.width == W && l.height == H && l.af_id == 3 && l.af_ready == 1u);
    subject(table, 3, 3, 2u, 2u, 0u, 777u); part(3, 0, 5, 1u, 150, 90, 34, 33); part(3, 4, 0, 0u, 141, 84, 6, 5);
    subject(table, 9, 9, 1u, 2u, 0u, 5u); subject(table, 25, 25, 2u, 0u, 1u, 900u); part(25, 2, 25, 2u, -4, 5, 60, 61);
    assert(ask(S, SUBJECTS_LOOK, &all, 16u) == FX_OK); memcpy(&l, a.data, sizeof l); memcpy(s, module, sizeof s);
    assert(l.written == 2u && s[0].id == 3 && s[0].birth == 777u && s[0].parts == 17u && s[0].part[0].x == 150 && s[0].part[0].h == 33);
    assert(s[0].part[4].x == 141 && s[0].part[4].w == 6 && s[1].number == 25u && s[1].blocked == 1u && s[1].part[2].x == -4 && s[1].part[2].w == 60);
    assert(ask(S, SUBJECTS_LOOK, &(SubjectsBuffer){MODULE, sizeof(Subject), 0u}, 16u) == FX_OK); memcpy(&l, a.data, sizeof l); assert(l.written == 1u);
    assert(ask(S, SUBJECTS_LOOK, &(SubjectsBuffer){MODULE, sizeof(Subject) - 1u, 0u}, 16u) == FX_BOUNDS);
    assert(ask(S, SUBJECTS_LOOK, &(SubjectsBuffer){MODULE + sizeof module - 100u, sizeof s, 0u}, 16u) == FX_BOUNDS);
    assert(ask(S, SUBJECTS_LOOK, &(SubjectsBuffer){MODULE, sizeof s, 1u}, 16u) == FX_ARGUMENT && ask(S, 9u, 0, 0u) == FX_ARGUMENT);

    SubjectsArea r = {.address = MODULE, .bytes = 100u, .x = 20, .y = 30, .w = 10, .h = 10, .step = 1u};
    memset(module, 0xee, 200u);
    assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_OK && a.bytes == sizeof im); memcpy(&im, a.data, sizeof im);
    assert(im.frame == 104u && im.width == W && im.bytes == 100u && !im.torn && module[0] == 80u && module[99] == 107u && module[100] == 0xee);
    r.step = 2u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_OK); memcpy(&im, a.data, sizeof im); assert(im.bytes == 25u && module[0] == 82u);
    r.step = 3u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_ARGUMENT);
    r.step = 0u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_ARGUMENT); r.step = 1u;
    r.bytes = 99u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_BOUNDS); r.bytes = 100u;
    r.x = W - 9; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_BOUNDS); r.x = W - 10; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_OK);
    r.y = -1; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_ARGUMENT); r.y = INT32_MAX; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_ARGUMENT); r.y = 0;
    r.w = INT32_MAX; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_ARGUMENT); r.w = 10;
    r.frame = 102u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_OK); memcpy(&im, a.data, sizeof im); assert(im.frame == 102u);
    r.frame = 99u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_EMPTY); r.frame = 0u;
    r.address = 0u; assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_BOUNDS); r.address = MODULE;
    w64(ring + 5 * 0x1a0 + 0xd0 + 0x50, 0x123456789u); assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_EMPTY);
    w64(ring + 5 * 0x1a0 + 0xd0 + 0x50, LUMA_AT); w16(ring + 5 * 0x1a0 + 0xd0 + 0x36, 5000); assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_EMPTY);
    w16(ring + 5 * 0x1a0 + 0xd0 + 0x36, W); w32(ring + 4, 6u); assert(ask(S, SUBJECTS_AREA, &r, sizeof r) == FX_EMPTY);
    assert(ask(S, SUBJECTS_ENTRY, 0, 0u) == FX_EMPTY); w32(ring + 4, 1u);
    assert(ask(S, SUBJECTS_ENTRY, 0, 0u) == FX_OK); memcpy(&en, a.data, sizeof en); assert(en.words == 104u && en.frame == 104u && en.raw[0] == 104u);
}

/* the other rows of the service table; not used here */
const FxZ63ModuleService fx_z63_ui_theme_service = {0}, fx_z63_power_status_service = {0}, fx_z63_highlight_service = {0}, fx_z63_orientation_service = {0},
    fx_z63_record_sound_service = {0}, fx_z63_shutter_sound_service = {0}, fx_z63_photo_finish_service = {0}, fx_z63_stabilizer_service = {0},
    fx_z63_h265_rate_service = {0}, fx_z63_prores_grade_service = {0}, fx_z63_module_memory_service = {0}, fx_z63_photo_log_service = {0};

/* ---- the autofocus ---- */
extern uint64_t fx_z63_prefer_take(uint32_t *copy);
static uint32_t copy[0x1b4 / 4 + 1], before[0x1b4 / 4];
uint64_t fx_z63_prefer_stock_take(uint32_t *to);
uint64_t fx_z63_prefer_stock_take(uint32_t *to) { memcpy(to, request, sizeof request); return 0x123u; }
/* one request; the id asked for, or -1 when the copy is as the camera made it */
static int take(uint32_t kind, uint32_t mode, uint32_t xy, uint32_t xy2, uint32_t tracking)
{
    for (uint32_t i = 0; i < sizeof request / 4u; ++i) w32(request + 4u * i, 0x01010101u * (i & 0x7fu));
    w32(request + 0x188, kind); w32(request + 0x190, mode); w32(request + 0x198, 0x55u); w32(request + 0x19c, xy); w32(request + 0x1a0, xy2); w32(request + 0x1b0, tracking);
    copy[sizeof request / 4u] = 0x600du;
    memcpy(before, request, sizeof request);
    assert(fx_z63_prefer_take(copy) == 0x123u && copy[sizeof request / 4u] == 0x600du && !memcmp(before, request, sizeof request));
    if (!memcmp(copy, request, sizeof request)) return -1;
    assert(copy[0x190 / 4] == 6u);
    const int id = (int)copy[0x198 / 4];
    copy[0x190 / 4] = before[0x190 / 4]; copy[0x198 / 4] = before[0x198 / 4];
    assert(!memcmp(copy, request, sizeof request));              /* the mode and the id, nothing else */
    return id;
}
#define AUTO() take(2u, 0u, 0xffffffffu, 0xffffffffu, 0u)
static PreferStatus st;
static FxResult prefer(uint32_t op, int32_t id, uint64_t birth, uint32_t lease)
{
    const PreferSubject p = {birth, id, lease};
    const FxResult e = ask(FX_Z63_AF_PREFER, op, &p, op == PREFER_SET ? (uint32_t)sizeof p : 0u);
    if (e == FX_OK) { assert(a.bytes == sizeof st); memcpy(&st, a.data, sizeof st); }
    return e;
}
static uint32_t last(void) { assert(prefer(PREFER_STATUS, 0, 0u, 0u) == FX_OK); return st.last; }
static void follow(int id) { w32(current, id < 0 ? 0u : 2u); w32(current + 4, (uint32_t)id); }

static void autofocus(void)
{
    enum { P = FX_Z63_AF_PREFER };
    subject(af_table, 3, 3, 2u, 2u, 0u, 777u); subject(af_table, 7, 7, 2u, 1u, 0u, 888u); subject(af_table, 8, 8, 2u, 0u, 1u, 999u);
    follow(3);
    assert(AUTO() == -1);                                         /* nobody uses the service */
    assert(fx_z63_module_service(P, FX_RESOURCE_ATTACH, owner, 7u, 1, 0, 0) == FX_OK);
    assert(prefer(PREFER_STATUS, 0, 0u, 0u) == FX_OK && st.reason == PREFER_READY && st.id == -1 && !st.requests);
    assert(AUTO() == -1);
    assert(prefer(PREFER_SET, 7, 888u, 1000u) == FX_OK && st.id == 7 && st.birth == 888u && st.requests == 1u && !st.changed);
    /* every way the camera chooses by itself */
    assert(AUTO() == 7 && take(2u, 1u, 5u, 5u, 0u) == 7 && take(2u, 4u, 0xffffffffu, 0xffffffffu, 0u) == 7 && last() == PREFER_DONE && st.changed == 3u && st.mode == 4u);
    /* other requests are not for the autofocus, or not understood */
    assert(take(1u, 0u, 0u, 0u, 0u) == -1 && take(3u, 0u, 0u, 0u, 0u) == -1);
    assert(take(2u, 5u, 0u, 0u, 0u) == -1 && last() == PREFER_OTHER_MODE && take(2u, 11u, 0u, 0u, 0u) == -1 && take(2u, 0xffffffffu, 0u, 0u, 0u) == -1);
    assert(take(2u, 10u, 0u, 0u, 0u) == 7 && last() == PREFER_DONE);      /* nobody chosen yet */
    assert(AUTO() == 7);
    /* gone, somebody else with the number, not offered */
    subject(af_table, 7, 7, 1u, 2u, 0u, 888u); assert(AUTO() == -1 && last() == PREFER_GONE);
    subject(af_table, 7, 7, 2u, 2u, 0u, 889u); assert(AUTO() == -1 && last() == PREFER_GONE);
    subject(af_table, 7, 6, 2u, 2u, 0u, 888u); assert(AUTO() == -1 && last() == PREFER_GONE);
    subject(af_table, 7, 7, 2u, 1u, 1u, 888u); assert(AUTO() == -1 && last() == PREFER_NOT_OFFERED);
    subject(af_table, 7, 7, 2u, 2u, 1u, 888u); assert(AUTO() == 7);
    subject(af_table, 7, 7, 2u, 0u, 0u, 888u); assert(AUTO() == -1 && last() == PREFER_NOT_OFFERED);
    subject(af_table, 7, 7, 2u, 1u, 0u, 888u); assert(AUTO() == 7);
    w64(af_table_at, 0u); assert(AUTO() == -1 && last() == PREFER_GONE); w64(af_table_at, AF_TABLE_AT);
    follow(7); assert(AUTO() == -1 && last() == PREFER_ALREADY); follow(3);
    /* somebody else is being focused on; when nobody is, the wish counts */
    w32(shutter, 1u); assert(AUTO() == -1 && last() == PREFER_FOCUSING); follow(-1); assert(AUTO() == 7); w32(shutter, 0u);
    w32(focusing, 0x80u); assert(AUTO() == 7); follow(3); assert(AUTO() == -1 && last() == PREFER_FOCUSING); w32(focusing, 0u);
    /* what the camera looks for */
    for (uint32_t d = 0u; d < 9u; ++d) { w32(settings + 0x148, d); assert(AUTO() == (d == 1u || d == 2u ? 7 : -1)); }
    w32(settings + 0x148, 1u); w64(settings_at, 0u); assert(AUTO() == -1 && last() == PREFER_NOT_PEOPLE); w64(settings_at, SETTINGS_AT);
    /* the user's choice stays until that subject is gone */
    static const uint32_t users[][4] = {{2, ~0u, ~0u, 0}, {3, ~0u, ~0u, 0}, {4, 0x00500040u, ~0u, 0}, {4, ~0u, 0x00500040u, 0}, {6, ~0u, ~0u, 0},
                                        {7, ~0u, ~0u, 0}, {8, ~0u, ~0u, 0}, {9, ~0u, ~0u, 0}, {0, ~0u, ~0u, 1}, {4, ~0u, ~0u, 2}};
    for (size_t i = 0; i < sizeof users / sizeof users[0]; ++i) {
        follow(3); assert(AUTO() == 7);
        assert(take(2u, users[i][0], users[i][1], users[i][2], users[i][3]) == -1 && last() == PREFER_USERS_CHOICE);
        assert(AUTO() == -1 && AUTO() == -1 && last() == PREFER_USERS_CHOICE);
        if (i & 1u) follow(-1); else { subject(af_table, 3, 3, 2u, 2u, 0u, 1000u + i); }
        assert(AUTO() == 7);
    }
    /* also when it was made while there was no wish; switching the wish off and on forgets it */
    assert(prefer(PREFER_CLEAR, 0, 0u, 0u) == FX_OK && st.id == -1); follow(3); assert(AUTO() == -1 && take(2u, 3u, 0u, 0u, 0u) == -1);
    assert(prefer(PREFER_SET, 7, 888u, 1000u) == FX_OK && AUTO() == -1 && last() == PREFER_USERS_CHOICE);
    assert(prefer(PREFER_CLEAR, 0, 0u, 0u) == FX_OK && prefer(PREFER_SET, 7, 888u, 1000u) == FX_OK && AUTO() == 7);
    /* the lease */
    ticks += 24000u * 999u; assert(AUTO() == 7); ticks += 24000u; assert(AUTO() == -1 && last() == PREFER_OLD);
    assert(prefer(PREFER_SET, 7, 888u, PREFER_LEASE_MAX) == FX_OK && AUTO() == 7);
    /* what is refused */
    assert(prefer(PREFER_SET, -1, 888u, 10u) == FX_ARGUMENT && prefer(PREFER_SET, 26, 888u, 10u) == FX_ARGUMENT && prefer(PREFER_SET, 255, 888u, 10u) == FX_ARGUMENT);
    assert(prefer(PREFER_SET, 7, 0u, 10u) == FX_ARGUMENT && prefer(PREFER_SET, 7, UINT64_C(1) << 56, 10u) == FX_ARGUMENT);
    assert(prefer(PREFER_SET, 7, 888u, 0u) == FX_ARGUMENT && prefer(PREFER_SET, 7, 888u, PREFER_LEASE_MAX + 1u) == FX_ARGUMENT);
    assert(ask(P, PREFER_SET, 0, 0u) == FX_ARGUMENT && ask(P, 9u, 0, 0u) == FX_ARGUMENT && AUTO() == 7);
    /* the module goes away */
    assert(fx_z63_module_service(P, FX_RESOURCE_PANIC, owner, 7u, 1, 0, 0) == FX_OK && AUTO() == -1);
    assert(fx_z63_module_service(P, FX_RESOURCE_ATTACH, owner, 7u, 1, 0, 0) == FX_OK && prefer(PREFER_STATUS, 0, 0u, 0u) == FX_OK && st.id == -1 && AUTO() == -1);
    /* not installed */
    w32(site, 0x97f3162au); assert(prefer(PREFER_SET, 7, 888u, 10u) == FX_STATE && prefer(PREFER_STATUS, 0, 0u, 0u) == FX_OK && st.reason == PREFER_FAILED);
    w32(site, 0xd503201fu); assert(prefer(PREFER_STATUS, 0, 0u, 0u) == FX_OK && st.reason == PREFER_TAKEN);
}
int main(void) { setup(); subjects(); autofocus(); return 0; }
