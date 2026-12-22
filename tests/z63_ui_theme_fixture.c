/* camera.ui.theme: a look is complete or not there at all, only known things change, and the camera's own tables
 * come back. The firmware is a few pieces of memory here. */
#include "module_services/services.h"
#include "port_ui_theme.h"
#include <assert.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

/* The other row of the service table; not used here. */
const FxZ63ModuleService fx_z63_power_status_service = {0};

enum { W = 720, H = 480, PIXELS = W * H * 3, ELEMENT = 68 };
#define ICON_VAR UINT64_C(0xa0305f8c0)
#define ICONS_AT UINT64_C(0x43315698)
#define COLOURS_AT UINT64_C(0x43aa8950)
#define GRADIENTS_AT UINT64_C(0x43aa9214)
#define FONTS_AT UINT64_C(0x42e99c88)
#define SIZES_AT UINT64_C(0x42e99d48)
#define PLACE(n) (0x452a0000u + 8u * (n))
#define PLACE_RAM(n) (UINT64_C(0x9bd613000) + PLACE(n))

uint32_t theme_test_crc[4];
static struct { uint64_t at; uint32_t bytes; uint8_t *data; } memory_map[400];
static uint32_t pieces, blocks, no_memory;
static void map(uint64_t at, uint32_t bytes, uint8_t *data)
{
    assert(pieces < 400u);
    memory_map[pieces].at = at; memory_map[pieces].bytes = bytes; memory_map[pieces++].data = data;
}
static uint8_t *have(uint64_t at, uint32_t bytes) { uint8_t *p = calloc(1u, bytes); map(at, bytes, p); return p; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    for (uint32_t i = 0; i < pieces; ++i)
        if (at >= memory_map[i].at && at + bytes <= memory_map[i].at + memory_map[i].bytes) return memory_map[i].data + (at - memory_map[i].at);
    return 0;
}
uint64_t fx_test_ticks(void) { return 0u; }
void *fx_z63_theme_alloc(uint32_t bytes)
{
    if (no_memory) return 0;
    uint8_t *p = malloc(bytes);
    memset(p, 0xa5, bytes); map((uintptr_t)p, bytes, p); ++blocks;
    return p;
}
void fx_z63_theme_free(void *p)
{
    uint32_t i = 0;
    while (i < pieces && memory_map[i].at != (uintptr_t)p) ++i;
    assert(i < pieces);                              /* never something else, never twice */
    memory_map[i] = memory_map[--pieces]; --blocks; free(p);
}
static uint32_t locked, flushes;
void fx_z63_theme_lock(uint64_t at) { assert(at == UINT64_C(0xa02fc1268) && !locked); locked = 1; }
void fx_z63_theme_unlock(uint64_t at) { assert(at == UINT64_C(0xa02fc1268) && locked); locked = 0; }
void fx_z63_theme_flush(void) { assert(locked); ++flushes; }
static struct { int32_t x, y, w, h; uint32_t bytes; } drawn[64];
static uint32_t draws;
void fx_z63_theme_draw_icon(int32_t icon, int32_t x, int32_t y, int32_t w, int32_t h, uint64_t zero, void *what, void *out)
{
    const uint64_t *v = what;
    const uint8_t *png = (const uint8_t *)(uintptr_t)v[0];
    assert(icon == -1 && !zero && out && v[1] >> 32 == 0xffffffffu && !v[4] && png[1] == 'P');
    assert(((uint32_t)png[18] << 8 | png[19]) == (uint32_t)w && ((uint32_t)png[22] << 8 | png[23]) == (uint32_t)h);
    drawn[draws % 64u].x = x; drawn[draws % 64u].y = y; drawn[draws % 64u].w = w; drawn[draws % 64u].h = h;
    drawn[draws++ % 64u].bytes = (uint32_t)v[1];
}
static uint8_t module[PIXELS + 65536];
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t at, void *data, uint32_t bytes, uint32_t to_module)
{
    (void)o; assert(!to_module);
    if (at < (uintptr_t)module || at + bytes > (uintptr_t)module + sizeof module) return FX_BOUNDS;
    memcpy(data, (void *)(uintptr_t)at, bytes);
    return FX_OK;
}
/* the other services are not part of this program */
#define NONE(name) const FxZ63ModuleService name = {0}
NONE(fx_z63_orientation_service); NONE(fx_z63_subjects_service); NONE(fx_z63_record_sound_service);
NONE(fx_z63_shutter_sound_service); NONE(fx_z63_photo_finish_service); NONE(fx_z63_photo_log_service);
NONE(fx_z63_app_session_service);
NONE(fx_z63_stabilizer_service); NONE(fx_z63_highlight_service);

typedef struct { uint64_t x[9], lr; } Frame;
extern void fx_z63_theme_draw(Frame *);
extern void fx_z63_theme_box(Frame *);
extern void fx_z63_theme_erased(uint64_t, uint64_t, uint32_t);
extern void fx_z63_theme_tile(Frame *);

static uint32_t crc(const void *data, uint32_t n)
{
    uint32_t c = 0xffffffffu;
    for (const uint8_t *p = data; n--; ++p) { c ^= *p; for (int k = 0; k < 8; ++k) c = c & 1u ? 0xedb88320u ^ (c >> 1) : c >> 1; }
    return ~c;
}
static uint64_t *q64(uint64_t at) { return (uint64_t *)(uintptr_t)fx_test_view(at, 8u); }
static uint32_t *q32(uint64_t at) { return (uint32_t *)(uintptr_t)fx_test_view(at, 4u); }
static void word(uint64_t at, uint32_t v) { *(uint32_t *)(void *)have(at, 4u) = v; }

static FxServiceRequest q;
static FxServiceReply a;
static FxResult ask(uint32_t op, const void *data, size_t bytes)
{
    memset(&q, 0, sizeof q); memset(&a, 0xee, sizeof a);
    q.arg[2] = op; q.bytes = (uint32_t)bytes;
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_module_service(FX_Z63_UI_THEME, FX_RESOURCE_CALL, 0, 7u, 1, &q, &a);
}
static PortThemeInfo info(void)
{
    PortThemeInfo i;
    assert(ask(PORT_THEME_QUERY, 0, 0) == FX_OK && a.bytes == sizeof i);
    memcpy(&i, a.data, sizeof i);
    return i;
}
static uint64_t begin(uint32_t key, uint32_t bytes)
{
    PortThemeBegin b = {.key = key, .data_bytes = bytes, .name = "test"};
    assert(ask(PORT_THEME_BEGIN, &b, sizeof b) == FX_OK && a.value[0]);
    return a.value[0];
}
static FxResult end(uint64_t t) { PortThemeEnd e = {t}; return ask(PORT_THEME_COMMIT, &e, sizeof e); }
static PortThemePiece piece(uint32_t at, uint32_t bytes) { return (PortThemePiece){(uintptr_t)module + at, bytes, 0}; }
static FxResult rest(uint64_t t, uint32_t at, uint32_t bytes)
{
    FxResult e = FX_OK;
    while (e == FX_OK && a.value[0]) {
        const uint32_t left = (uint32_t)a.value[0], n = left < 65536u ? left : 65536u;
        PortThemeData d = {t, piece(at + bytes - left, n)};
        e = ask(PORT_THEME_DATA, &d, sizeof d);
    }
    return e;
}
static uint32_t png(uint8_t *p, uint32_t w, uint32_t h, uint8_t kind, uint32_t bytes)
{
    static const uint8_t head[16] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    memset(p, 0x33, bytes); memcpy(p, head, 16);
    for (int i = 0; i < 4; ++i) { p[16 + i] = (uint8_t)(w >> (24 - 8 * i)); p[20 + i] = (uint8_t)(h >> (24 - 8 * i)); }
    p[24] = 8; p[25] = kind; p[26] = p[27] = p[28] = 0;
    return bytes;
}
static FxResult icon(uint64_t t, uint32_t n, uint32_t mask, uint32_t bytes, uint32_t wrong)
{
    PortThemeIcon m = {t, piece(0, bytes < 40u ? bytes : 40u), n, mask, bytes, crc(module, bytes) ^ wrong};
    const FxResult e = ask(PORT_THEME_ICON, &m, sizeof m);
    return e == FX_OK ? rest(t, 0, bytes) : e;
}
static FxResult layout(uint64_t t, uint32_t screen, uint32_t elements, uint32_t p0, uint32_t p1, int16_t left)
{
    PortThemeMove v[2] = {{1, 0, {left, 2, 3, 4}, {5, 6, 7, 8}}, {0, 0, {-9, 2, 3, 4}, {5, 6, 7, 2047}}};
    PortThemeLayout m = {.transaction = t, .screen = screen, .elements = elements, .moves = 2, .place_count = p1 ? 2 : 1, .place = {p0, p1}};
    memcpy(module, v, sizeof v); m.first = piece(0, 10);              /* in two pieces */
    m.crc = crc((const void *)(uintptr_t)fx_test_view(screen, (elements + 1u) * ELEMENT), (elements + 1u) * ELEMENT);
    const FxResult e = ask(PORT_THEME_LAYOUT, &m, sizeof m);
    return e == FX_OK ? rest(t, 0, sizeof v) : e;
}
static FxResult picture(uint64_t t, uint32_t part, uint32_t bytes)
{
    PortThemeBackground m = {t, piece(0, 65536u < bytes ? 65536u : bytes), part, bytes, crc(module, bytes), 77};
    const FxResult e = ask(PORT_THEME_BACKGROUND, &m, sizeof m);
    return e == FX_OK ? rest(t, 0, bytes) : e;
}
static void colour(uint64_t t, uint32_t n, uint32_t rgba)
{
    PortThemeColours m = {.transaction = t, .count = 1, .colour = {{n, rgba}}};
    assert(ask(PORT_THEME_COLOURS, &m, 24) == FX_OK);
}
static void frames(uint32_t n) { Frame f = {0}; while (n--) fx_z63_theme_draw(&f); }
static uint32_t stock_icons, stock_all;
static uint32_t firmware_crc(void)
{
    return crc((const void *)(uintptr_t)fx_test_view(ICONS_AT, 6626 * 24), 6626 * 24) ^ crc((const void *)(uintptr_t)fx_test_view(COLOURS_AT, 561 * 4), 561 * 4) ^
           crc((const void *)(uintptr_t)fx_test_view(0x43100000u, 5 * ELEMENT), 5 * ELEMENT);
}
static void stock(void)
{
    assert(*q64(ICON_VAR) == ICONS_AT && *q64(0xa0305f8d8) == COLOURS_AT && *q64(0xa0305f908) == GRADIENTS_AT &&
           *q64(0xa0305f958) == FONTS_AT && *q64(0xa0305f960) == SIZES_AT);
    assert(*q64(PLACE_RAM(10)) == 0x43100000u && *q64(PLACE_RAM(20)) == 0x43200000u && *q64(PLACE_RAM(30)) == 0x43100000u);
    assert(firmware_crc() == stock_all && info().look == PORT_THEME_LOOK_STOCK);
}

static void camera(void)
{
    static const uint64_t site[] = {0x402f9350, 0x406c89ac, 0x406c89c4, 0x403310ec, 0x40336590, 0x4032c7a0, 0x4032c7f0};
    for (uint32_t i = 0; i < 7; ++i) word(site[i], 0x14000001u);                        /* the Port's branches */
    have(ICON_VAR, 0x100);
    uint8_t *t = have(ICONS_AT, 6626 * 24), *f = have(FONTS_AT, 192 + 96);
    *q64(ICON_VAR) = ICONS_AT; *q64(0xa0305f8d8) = COLOURS_AT; *q64(0xa0305f908) = GRADIENTS_AT; *q32(0xa0305f900) = 0x2000u;
    *q64(0xa0305f958) = FONTS_AT; *q64(0xa0305f960) = SIZES_AT;
    for (uint32_t i = 0; i < 6626; ++i) { uint32_t w[6] = {i & 1u ? 0x100u : 0u, 50u, 0, 0, 0x43000000u + i % 2u * 64u, 0}; memcpy(t + 24 * i, w, 24); }
    png(have(0x43000000u, 64), 20, 10, 6, 64); png(have(0x43000040u, 64), 30, 30, 0, 64);
    uint8_t *c = have(COLOURS_AT, 561 * 4), *g = have(GRADIENTS_AT, 192);
    for (uint32_t i = 0; i < 561 * 4; ++i) c[i] = (uint8_t)(i * 7u);
    for (uint32_t i = 0; i < 192; ++i) g[i] = (uint8_t)i;
    for (uint32_t i = 0; i < 24; ++i) {
        *q64(FONTS_AT + 8 * i) = 0x42000000u + 256u * i; *q32(SIZES_AT + 4 * i) = 100u + i;
        memcpy(have(0x42000000u + 256u * i, 128), "hif\1", 4);
    }
    have(0xa02fc0d80, 0x10 + 40 * 24);
    memset(have(0x43100000u, 5 * ELEMENT), 0x11, 5 * ELEMENT); memset(have(0x43200000u, 3 * ELEMENT), 0x22, 3 * ELEMENT);
    *(uint64_t *)(void *)have(PLACE_RAM(10), 8) = 0x43100000u; *(uint64_t *)(void *)have(PLACE_RAM(20), 8) = 0x43200000u;
    *(uint64_t *)(void *)have(PLACE_RAM(30), 8) = 0x43100000u;
    theme_test_crc[0] = stock_icons = crc(t, 6626 * 24); theme_test_crc[1] = crc(c, 561 * 4); theme_test_crc[2] = crc(g, 192); theme_test_crc[3] = crc(f, 288);
    stock_all = firmware_crc();
}

static void whole_or_nothing(void)
{
    PortThemeInfo i = info();
    assert(i.abi == 1 && i.bytes == sizeof i && !i.why && i.parts == 31u && i.icons == 6626 && i.icon_table_crc == stock_icons && !i.key);
    stock();
    /* nothing shows before COMMIT */
    uint64_t t = begin(5, 4096);
    png(module, 20, 10, 6, 1000);
    assert(icon(t, 4, 0, 1000, 0) == FX_OK); colour(t, 3, 0x11223344u); colour(t, PORT_THEME_GRADIENT + 47u, 9u);
    assert(layout(t, 0x43100000u, 4, PLACE(10), PLACE(30), 1) == FX_OK && !a.value[0]);
    stock();
    PortThemeEnd e = {t};
    assert(end(t) == FX_OK && !a.value[0]);
    const uint64_t table = *q64(ICON_VAR);
    assert(table != ICONS_AT && *q32(table + 4 * 24 + 4) == 1000 && fx_test_view(*q64(table + 4 * 24 + 16), 1000));
    assert(*q64(table + 5 * 24 + 16) == 0x43000040u);
    assert(*q32(*q64(0xa0305f8d8) + 12) == 0x11223344u && *q32(*q64(0xa0305f908) + 47 * 4) == 9u);
    const uint64_t list = *q64(PLACE_RAM(10));
    const uint8_t *r = (const void *)(uintptr_t)fx_test_view(list, 5 * ELEMENT);
    assert(list != 0x43100000u && *q64(PLACE_RAM(30)) == list && *q64(PLACE_RAM(20)) == 0x43200000u);
    for (uint32_t k = 0; k < 5 * ELEMENT; ++k)                     /* rectangles of two elements, nothing else */
        assert(r[k] == 0x11 || (k < 2 * ELEMENT && k % ELEMENT >= 0x18 && k % ELEMENT < 0x28));
    assert(((const int16_t *)(const void *)(r + ELEMENT + 0x18))[0] == 1 && ((const int16_t *)(const void *)(r + 0x18))[7] == 2047);
    i = info(); assert(i.look == PORT_THEME_LOOK_THEME && i.key == 5 && !strcmp(i.name, "test"));
    assert(firmware_crc() == stock_all);
    assert(ask(PORT_THEME_COMMIT, &e, sizeof e) == FX_STALE && ask(PORT_THEME_ABORT, &e, sizeof e) == FX_STALE);
    /* two flushes for a change, then the drawing code is left alone */
    flushes = 0; frames(5); assert(flushes == 2);
    /* the next look: what it does not name is the camera's own; the old block goes after the flushes */
    const uint32_t before = blocks;
    t = begin(6, 0); assert(layout(t, 0x43200000u, 2, PLACE(20), 0, 1) == FX_OK && end(t) == FX_OK);
    assert(*q64(0xa0305f8d8) == COLOURS_AT && *q64(PLACE_RAM(10)) == 0x43100000u && *q64(PLACE_RAM(20)) != 0x43200000u);
    assert(blocks == before + 2); info(); assert(blocks == before + 2); frames(1); info(); assert(blocks == before + 2);
    frames(1); info(); assert(blocks == before + 1);
    /* the same screen again: the list is still there */
    t = begin(7, 0); assert(layout(t, 0x43100000u, 4, PLACE(10), 0, 1) == FX_OK && end(t) == FX_OK && *q64(PLACE_RAM(10)) == list);
    assert(ask(PORT_THEME_REVERT, 0, 0) == FX_OK); frames(20); stock(); assert(blocks == 2);      /* the two lists stay */
}

static void refusals(void)
{
    const uint32_t before = blocks;
    uint64_t t;
#define REFUSED(call, result, why_) do { t = begin(1, 4096); assert((call) == (result) && a.value[1] == (why_)); \
        PortThemeEnd e_ = {t}; assert(ask(PORT_THEME_COMMIT, &e_, sizeof e_) == FX_STALE); info(); assert(blocks == before); stock(); } while (0)
    png(module, 20, 11, 6, 100); REFUSED(icon(t, 4, 0, 100, 0), FX_INTEGRITY, PORT_THEME_WHY_ICON);
    png(module, 20, 10, 6, 100); REFUSED(icon(t, 4, 1, 100, 0), FX_INTEGRITY, PORT_THEME_WHY_ICON);
    REFUSED(icon(t, 4, 0, 100, 1), FX_INTEGRITY, PORT_THEME_WHY_CHECKSUM);
    REFUSED(icon(t, 6626, 0, 100, 0), FX_ARGUMENT, 0);
    REFUSED(icon(t, 4, 0, 4097, 0), FX_BUDGET, PORT_THEME_WHY_MEMORY);
    module[28] = 1; REFUSED(icon(t, 4, 0, 100, 0), FX_INTEGRITY, PORT_THEME_WHY_ICON);
    REFUSED(layout(t, 0x43100000u, 3, PLACE(10), 0, 1), FX_INTEGRITY, PORT_THEME_WHY_SCREEN);
    REFUSED(layout(t, 0x43100000u, 4, PLACE(20), 0, 1), FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
    REFUSED(layout(t, 0x43100000u, 4, PLACE(11), 0, 1), FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
    REFUSED(layout(t, 0x43100000u, 4, PLACE(10), PLACE(10), 1), FX_ARGUMENT, 0);
    REFUSED(layout(t, 0x43100000u, 4, PLACE(10), 0, -1025), FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
    PortThemeColours c = {.count = 1, .colour = {{561, 0}}};
    REFUSED((c.transaction = t, ask(PORT_THEME_COLOURS, &c, 24)), FX_ARGUMENT, 0);
    REFUSED((c.transaction = t, c.count = 95, ask(PORT_THEME_COLOURS, &c, sizeof c)), FX_ARGUMENT, 0);
    /* memory of somebody else, and an item that is not complete */
    PortThemeIcon m = {.first = {0x43000000u, 40, 0}, .icon = 4, .bytes = 100};
    REFUSED((m.transaction = t, ask(PORT_THEME_ICON, &m, sizeof m)), FX_BOUNDS, 0);
    png(module, 20, 10, 6, 100); m.first = piece(0, 40);
    REFUSED((m.transaction = t, assert(ask(PORT_THEME_ICON, &m, sizeof m) == FX_OK && a.value[0] == 60), end(t)), FX_STATE, 0);
    /* another tool's tables, code or no memory */
    *q64(ICON_VAR) = 0x1234u; PortThemeBegin b = {.key = 1};
    assert(ask(PORT_THEME_BEGIN, &b, sizeof b) == FX_STATE && a.value[1] == PORT_THEME_WHY_OTHER && info().look == PORT_THEME_LOOK_OTHER);
    assert(ask(PORT_THEME_REVERT, 0, 0) == FX_OK && *q64(ICON_VAR) == 0x1234u); *q64(ICON_VAR) = ICONS_AT;
    *q32(0x402f9350) = 0xd106c3ffu; assert(ask(PORT_THEME_BEGIN, &b, sizeof b) == FX_CAPABILITY && a.value[1] == PORT_THEME_WHY_CODE); *q32(0x402f9350) = 0x14000001u;
    no_memory = 1; assert(ask(PORT_THEME_BEGIN, &b, sizeof b) == FX_BUDGET && a.value[1] == PORT_THEME_WHY_MEMORY); no_memory = 0;
    /* another tool changed a screen or the palette meanwhile: that part is left out, the other tool's stays */
    t = begin(1, 0); colour(t, 1, 2); assert(layout(t, 0x43100000u, 4, PLACE(10), PLACE(30), 1) == FX_OK);
    *q64(PLACE_RAM(30)) = 0x999u; *q64(0xa0305f8d8) = 0x888u;
    assert(end(t) == FX_OK && a.value[0] == (PORT_THEME_LEFT_COLOURS | PORT_THEME_LEFT_LAYOUT_OTHER) && *q64(PLACE_RAM(30)) == 0x999u);
    assert(ask(PORT_THEME_REVERT, 0, 0) == FX_OK && *q64(PLACE_RAM(30)) == 0x999u && *q64(0xa0305f8d8) == 0x888u);
    *q64(PLACE_RAM(30)) = 0x43100000u; *q64(0xa0305f8d8) = COLOURS_AT; frames(20); stock();
}

static uint32_t send_fonts(uint64_t t, uint32_t bytes, uint32_t wrong)
{
    memset(module, 0x44, bytes); memcpy(module, "hif\1", 4);
    const uint32_t c = crc(module, bytes) ^ wrong;
    PortThemeFonts m = {.transaction = t, .count = 3, .font = {{4, 0, bytes, c}, {5, 0, bytes, c}, {7, PORT_THEME_FONT_CAMERA + 13u, 0, 0}}};
    assert(ask(PORT_THEME_FONTS, &m, 16 + 48) == FX_OK);
    const uint32_t wanted = (uint32_t)a.value[0];
    for (uint32_t i = 0; i < 3; ++i) if (wanted >> i & 1u) {
        PortThemeFont f = {t, piece(0, 100), i, 0};
        assert(ask(PORT_THEME_FONT, &f, sizeof f) == FX_OK && rest(t, 0, bytes) == FX_OK);
    }
    return wanted;
}
static void fonts(void)
{
    const uint32_t before = blocks;
    uint64_t t = begin(9, 0);
    assert(send_fonts(t, 70000, 0) == 3u && end(t) == FX_OK && !a.value[0]);
    const uint64_t table = *q64(0xa0305f958), sizes = *q64(0xa0305f960), font = *q64(table + 32);
    assert(table != FONTS_AT && *q32(font) == 0x01666968u && *q64(table + 40) == font && *q64(table + 56) == 0x42000000u + 256u * 13u);
    assert(*q32(sizes + 16) == 70000 && *q32(sizes + 28) == 113 && *q32(sizes) == 100 && *q64(table) == 0x42000000u);
    t = begin(10, 0); assert(end(t) == FX_OK && *q64(0xa0305f958) == FONTS_AT);            /* a look without fonts */
    t = begin(11, 0); assert(!send_fonts(t, 70000, 0) && end(t) == FX_OK && *q64(*q64(0xa0305f958) + 32) == font);   /* kept */
    t = begin(12, 0); assert(send_fonts(t, 5000, 1) == 3u && end(t) == FX_OK && a.value[0] == PORT_THEME_LEFT_FONT_BAD);
    *q32(0xa02fc0d80) = 19;                                      /* no room: all fonts are left out */
    t = begin(13, 0); assert(!send_fonts(t, 6000, 0) && end(t) == FX_OK && a.value[0] == PORT_THEME_LEFT_FONTS_FULL && *q64(0xa0305f958) == FONTS_AT);
    *q32(0xa02fc0d80) = 0;
    assert(ask(PORT_THEME_REVERT, 0, 0) == FX_OK); frames(20); stock(); assert(blocks == before + 1);
}

static uint8_t element[0x40], surface[4], area[8];
static void box(uint32_t colour_number, uint32_t right)
{
    Frame f = {.x = {(uintptr_t)element}};
    const uint32_t where[2] = {0, right | 480u << 16};
    memset(element, 0, sizeof element); element[0x3c] = 1; memcpy(element + 0x10, where, 8); memcpy(element + 0x30, &colour_number, 4);
    fx_z63_theme_box(&f);
}
static void erase(int16_t x0, int16_t y0, int16_t x1, int16_t y1)
{
    const int16_t r[4] = {x0, y0, x1, y1};
    memcpy(area, r, 8);
    fx_z63_theme_erased((uintptr_t)area, (uintptr_t)surface, (uint32_t)(x1 - x0) | (uint32_t)(y1 - y0) << 16);
}
static uint32_t tile(uint32_t n) { Frame f = {.x = {0, 0, n}}; fx_z63_theme_tile(&f); return (uint32_t)f.x[2]; }
static void background(void)
{
    const uint16_t size[2] = {W, H};
    memcpy(surface, size, 4); map((uintptr_t)element, 0x40, element); map((uintptr_t)surface, 4, surface); map((uintptr_t)area, 8, area);
    const uint32_t before = blocks;
    draws = 0; box(39, 72); erase(0, 0, 100, 100); assert(!draws);
    uint64_t t = begin(20, PIXELS + 20000 + 32);
    png(module, W, H, 6, 20000); assert(picture(t, PORT_THEME_PICTURE_PNG, 20000) == FX_OK);
    assert(end(t) == FX_STATE && a.value[1] == PORT_THEME_WHY_PICTURE);
    t = begin(20, PIXELS + 20000 + 32);
    assert(picture(t, PORT_THEME_PICTURE_PNG, 20000) == FX_OK);
    for (uint32_t i = 0; i < PIXELS; ++i) module[i] = (uint8_t)(i * 31u >> 3);
    assert(picture(t, PORT_THEME_PICTURE_PIXELS, PIXELS) == FX_OK && end(t) == FX_OK && !a.value[0]);
    draws = 0;
    erase(100, 100, 200, 200); assert(!draws && tile(0) == 0);            /* no menu yet */
    box(39, 71); box(38, 72); assert(!draws);
    box(39, 72); assert(draws == 1 && drawn[0].w == W && drawn[0].h == H && drawn[0].bytes == 20000);
    assert(tile(0) == 77 && tile(5) == 5);
    draws = 0; erase(-10, 400, 720, 500);
    uint32_t y = 400;
    for (uint32_t i = 0; i < draws; ++i) { assert(drawn[i].x == 0 && drawn[i].w == W && drawn[i].y == (int32_t)y && drawn[i].bytes < 66000u); y += (uint32_t)drawn[i].h; }
    assert(draws > 1 && y == H);
    draws = 0; erase(700, 10, 710, 10); erase(800, 10, 810, 20); assert(!draws);
    erase(0, 0, W, H); erase(100, 100, 200, 200); assert(!draws && tile(0) == 0);       /* another screen began */
    box(39, 72); draws = 0; box(1, W); erase(100, 100, 200, 200); assert(!draws);
    /* the picture goes away: black once where it was */
    box(39, 72); assert(ask(PORT_THEME_REVERT, 0, 0) == FX_OK); draws = 0;
    erase(100, 100, 200, 200); assert(!draws);
    box(39, 72); assert(draws == 36); box(39, 72); assert(draws == 36);
    frames(20); stock(); assert(blocks == before);
}

static void owner_and_restart(void)
{
    uint64_t t = begin(30, 0); colour(t, 1, 2); assert(layout(t, 0x43100000u, 4, PLACE(10), 0, 1) == FX_OK && end(t) == FX_OK);
    begin(31, 0);                                                                       /* open when the module stops */
    fx_z63_module_service(FX_Z63_UI_THEME, FX_RESOURCE_DETACH, 0, 7u, 1, 0, 0);
    assert(fx_z63_module_service(FX_Z63_UI_THEME, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK);
    frames(20); stock();
    /* loaded again and again without a restart: only the last look waits for its flushes, not every one before it */
    info();
    const uint32_t idle = blocks;
    for (uint32_t n = 0u; n < 5u; ++n) {
        t = begin(40u + n, 0); colour(t, 1, 2); assert(end(t) == FX_OK);
        assert(blocks <= idle + 2u);
        frames(5);                                      /* four flushes: two changes */
        fx_z63_module_service(FX_Z63_UI_THEME, FX_RESOURCE_DETACH, 0, 7u, 1, 0, 0);
        assert(fx_z63_module_service(FX_Z63_UI_THEME, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK);
        info(); assert(blocks == idle + 1u);
    }
    frames(3); info(); assert(blocks == idle);
    /* the camera started again under the Port: its variables are stock, its heap is empty, one place still has our list */
    t = begin(32, 0); assert(layout(t, 0x43100000u, 4, PLACE(10), PLACE(30), 1) == FX_OK && end(t) == FX_OK);
    *q64(ICON_VAR) = ICONS_AT; *q64(PLACE_RAM(30)) = 0x43100000u;
    const uint32_t before = blocks;
    info(); stock(); assert(blocks == before);                                          /* nothing of the old heap is freed */
    t = begin(33, 0); assert(layout(t, 0x43100000u, 4, PLACE(10), 0, 1) == FX_OK && end(t) == FX_OK && blocks == before + 2);
    assert(ask(PORT_THEME_REVERT, 0, 0) == FX_OK); frames(20); stock();
}

#define ATTACHED() assert(fx_z63_module_service(FX_Z63_UI_THEME, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK)
int main(void) { camera(); ATTACHED(); whole_or_nothing(); refusals(); fonts(); background(); owner_and_restart(); return 0; }
