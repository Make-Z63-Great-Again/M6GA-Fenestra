/* A look is one block of the camera's heap with copies of the tables that hold the module's replacements; COMMIT points
 * the camera's variables at it. After a change the cache of decoded icons is emptied under its own lock, twice: a
 * lookup made just before the change can bring an old icon back once.
 * A look that was replaced is freed when both of its flushes were done. Changed element lists and fonts are never freed: a
 * screen may be building from one, and the camera's font cache is never emptied. */
#include "ui_theme.h"
#include "fenestra_memory.h"
#include <stdatomic.h>
#include <stddef.h>

typedef uint8_t u8;
typedef uint32_t u32;
#include "theme_png.h"

#define ICONS fx_theme_camera.icons
#define COLOURS fx_theme_camera.colours
#define GRADIENTS fx_theme_camera.gradients
#define FONTS fx_theme_camera.fonts
#define RECORD fx_theme_camera.record_bytes
#define WIDTH fx_theme_camera.width
#define HEIGHT fx_theme_camera.height
#define PIXELS (WIDTH * HEIGHT * 3u)
enum {
    SCREENS_MAX = 64u, PLACES_MAX = 120u, COPIES_BYTES = 4u << 20,
    FONTS_MAX = 32u, FONTS_KEPT = 32u,
    DATA_BYTES = 16u << 20, PIECE = 65536u,
    STRIPE = 65535u, WORK = 1024u + STRIPE      /* row bytes of one PNG made here; a PNG with them */
};

typedef struct { uint32_t place, screen; uint8_t *records; } Change;
typedef struct Look {
    struct Look *before;
    uint32_t key, places, tab, png_bytes, has_colours, has_fonts, planned, used, flush; /* flush: the one after which nothing draws with it */
    char name[40];
    uint8_t *png, *pixels, *work;
    Change place[PLACES_MAX];
    uint8_t *icon;                              /* the tables, all in `room` */
    uint64_t *font;
    uint32_t *colour, *gradient, *font_bytes;
    uint8_t *data;
    uint64_t room[];
} Look;

/* shown: the look the camera draws with. old: replaced ones, freed after the flushes. trash: never shown. */
static Look *shown, *old, *trash;
static uint64_t font_home, size_home;           /* the font variables before the first look with fonts */
static Change changed[PLACES_MAX];
static uint32_t changes;
static struct { uint32_t screen, crc; uint8_t *records; } copies[SCREENS_MAX];
static uint32_t copy_count, copy_bytes;
static struct { uint32_t crc, bytes; uint8_t *data; } fonts[FONTS_KEPT];
static uint32_t font_count;
static _Atomic uint32_t flush_wanted, flush_done;
static uint32_t crc_table[256];
static uint32_t tables_good;

/* the transaction */
static struct {
    uint64_t number;                            /* 0: none */
    Look *look;
    uint32_t left, tab_known, fonts_known, fonts_wanted, screens;
    PortThemeFonts fonts;
    uint32_t new_bytes[FONTS_MAX];              /* 0: this slot stays as it is */
    uint8_t *new_font[FONTS_MAX];
    struct { uint32_t screen, crc, bytes; uint8_t *records; uint32_t fresh; } screen[SCREENS_MAX];
    /* the item that is arriving */
    uint32_t kind, index, bytes, got, crc;
    uint8_t *to, *temporary;
    PortThemeLayout layout;
} t;
static uint64_t numbers = UINT64_C(0x100000000);

/* the menu picture, as the drawing task sees it */
static struct {
    Look *_Atomic look;
    _Atomic uint32_t on, busy, wipe;            /* on: the menu's tab column was drawn, nothing ended the menu since */
} picture;

static uint64_t get64(uint64_t at) { const volatile uint8_t *p = fx_theme_memory(at, 8u); return p ? *(const volatile uint64_t *)(const volatile void *)p : 0u; }
static uint32_t get32(uint64_t at) { const volatile uint8_t *p = fx_theme_memory(at, 4u); return p ? *(const volatile uint32_t *)(const volatile void *)p : 0u; }
static void barrier(void) { atomic_thread_fence(memory_order_seq_cst); }
static uint64_t here(const void *p) { return (uint64_t)(uintptr_t)p; }

static uint32_t crc(uint32_t c, const volatile uint8_t *p, uint32_t n)
{
    if (!crc_table[255])
        for (uint32_t i = 0u; i < 256u; ++i) {
            uint32_t v = i;
            for (uint32_t k = 0u; k < 8u; ++k) v = v & 1u ? UINT32_C(0xedb88320) ^ v >> 1 : v >> 1;
            crc_table[i] = v;
        }
    for (c = ~c; n; --n) c = crc_table[(c ^ *p++) & 255u] ^ c >> 8;
    return ~c;
}
static uint32_t crc_of(const uint8_t *p, uint32_t n) { return crc(0u, p, n); }
static uint32_t crc_at(uint32_t c, uint64_t at, uint32_t n)
{
    const volatile uint8_t *p = fx_theme_memory(at, n);
    return p ? crc(c, p, n) : 0u;
}

/* ---- what can be changed now ---- */
static int ours(uint64_t table) { return shown && table == here(shown->icon); }
static uint32_t trouble(void)
{
    if (!fx_theme_parts()) return PORT_THEME_WHY_CODE;
    if (!tables_good)
        tables_good = crc_at(0u, fx_theme_stock(FX_THEME_ICONS), ICONS * fx_theme_camera.icon_bytes) == fx_theme_stock_crc(FX_THEME_ICONS) &&
                      crc_at(0u, fx_theme_stock(FX_THEME_COLOURS), COLOURS * 4u) == fx_theme_stock_crc(FX_THEME_COLOURS) &&
                      crc_at(0u, fx_theme_stock(FX_THEME_GRADIENTS), GRADIENTS * 4u) == fx_theme_stock_crc(FX_THEME_GRADIENTS) &&
                      crc_at(crc_at(0u, fx_theme_stock(FX_THEME_FONTS), FONTS * 8u), fx_theme_stock(FX_THEME_FONT_SIZES), FONTS * 4u) == fx_theme_stock_crc(FX_THEME_FONTS);
    if (!tables_good) return PORT_THEME_WHY_TABLES;
    const uint64_t now = fx_theme_now(FX_THEME_ICONS);
    return now == fx_theme_stock(FX_THEME_ICONS) || ours(now) ? PORT_THEME_WHY_NONE : PORT_THEME_WHY_OTHER;
}

/* ---- memory ---- */
static void free_all(Look **list)
{
    while (*list) { Look *next = (*list)->before; fx_theme_free(*list); *list = next; }
}
static void collect(void)
{
    free_all(&trash);
    const uint32_t done = atomic_load(&flush_done);
    for (Look **at = &old; *at;) {
        Look *l = *at;
        if ((int32_t)(done - l->flush) < 0) { at = &l->before; continue; }
        *at = l->before;
        fx_theme_free(l);
    }
}
/* the firmware started again under us: its heap and its variables are new, only the Port's memory is not */
static void restarted(void)
{
    if (!shown || fx_theme_now(FX_THEME_ICONS) != fx_theme_stock(FX_THEME_ICONS)) return;
    for (uint32_t i = 0u; i < changes; ++i)
        if (fx_theme_place_now(changed[i].place) == here(changed[i].records)) fx_theme_place_use(changed[i].place, changed[i].screen);
    atomic_store(&picture.look, (Look *)0);
    shown = old = trash = 0;
    changes = copy_count = copy_bytes = font_count = 0u;
    font_home = size_home = 0u;
}
/* forgets the transaction. Frees nothing itself: this also runs when a module is taken down. */
static void drop(void)
{
    if (t.look) { t.look->before = trash; trash = t.look; }
    t.look = 0; t.number = 0u;
}
static void clean(void)                         /* the pieces of a dropped transaction that are not in its look */
{
    if (t.temporary) fx_theme_free(t.temporary);
    for (uint32_t i = 0u; i < t.screens; ++i) if (t.screen[i].fresh) fx_theme_free(t.screen[i].records);
    memset(&t, 0, sizeof t);
}
static FxResult refuse(FxServiceReply *a, FxResult e, uint32_t why) { drop(); a->value[1] = why; return e; }

/* ---- changing ---- */
static int our_copy(uint32_t screen, uint64_t records)
{
    for (uint32_t i = 0u; i < copy_count; ++i) if (copies[i].screen == screen && here(copies[i].records) == records) return 1;
    return 0;
}
static void ask_flush(void) { barrier(); atomic_fetch_add(&flush_wanted, 2u); }
static void retire(Look *l) { l->flush = atomic_load(&flush_wanted); l->before = old; old = l; }
static void home_colours(void)
{
    if (!shown || fx_theme_now(FX_THEME_COLOURS) != here(shown->colour)) return;
    fx_theme_use(FX_THEME_COLOURS, fx_theme_stock(FX_THEME_COLOURS)); fx_theme_use(FX_THEME_GRADIENTS, fx_theme_stock(FX_THEME_GRADIENTS));
}
static void home_fonts(void)
{
    if (!shown || !font_home || fx_theme_now(FX_THEME_FONTS) != here(shown->font)) return;
    fx_theme_use(FX_THEME_FONT_SIZES, size_home); barrier(); fx_theme_use(FX_THEME_FONTS, font_home);
}
/* screens back to the camera's list, except the places the next look changes as well */
static void home_places(const Look *next)
{
    for (uint32_t i = 0u; i < changes; ++i) {
        uint32_t stays = 0u;
        for (uint32_t k = 0u; next && k < next->places; ++k) stays |= next->place[k].place == changed[i].place;
        if (!stays && fx_theme_place_now(changed[i].place) == here(changed[i].records)) fx_theme_place_use(changed[i].place, changed[i].screen);
    }
}
static void picture_off(void)
{
    if (atomic_exchange(&picture.look, (Look *)0)) atomic_store(&picture.wipe, 1u);
    atomic_store(&picture.on, 0u);
}
static void revert(void)
{
    if (!shown) return;
    home_colours(); home_fonts(); home_places(0); changes = 0u;
    picture_off();
    if (ours(fx_theme_now(FX_THEME_ICONS))) { barrier(); fx_theme_use(FX_THEME_ICONS, fx_theme_stock(FX_THEME_ICONS)); }
    ask_flush();
    retire(shown); shown = 0;
}

static int sane_fonts(uint64_t table, uint64_t sizes)
{
    if ((table & 7u) || (sizes & 3u) || !fx_theme_memory(table, FONTS * 8u) || !fx_theme_memory(sizes, FONTS * 4u)) return 0;
    for (uint32_t i = 0u; i < FONTS; ++i) {
        const uint64_t p = get64(table + 8u * i);
        const uint32_t n = get32(sizes + 4u * i);
        if (!n || n > fx_theme_camera.font_bytes_max || !fx_theme_memory(p, 4u) || get32(p) != fx_theme_camera.font_magic) return 0;
    }
    return 1;
}
static void commit_fonts(Look *l)
{
    const int mine = shown && font_home && fx_theme_now(FX_THEME_FONTS) == here(shown->font);
    const uint64_t table = mine ? font_home : fx_theme_now(FX_THEME_FONTS), sizes = mine ? size_home : fx_theme_now(FX_THEME_FONT_SIZES);
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < FONTS; ++i) any |= t.new_bytes[i];
    if (any && !sane_fonts(table, sizes)) { t.left |= PORT_THEME_LEFT_FONT_BAD; any = 0u; }
    if (!any) { home_fonts(); return; }
    for (uint32_t i = 0u; i < FONTS; ++i) {
        l->font[i] = t.new_bytes[i] ? here(t.new_font[i]) : get64(table + 8u * i);
        l->font_bytes[i] = t.new_bytes[i] ? t.new_bytes[i] : get32(sizes + 4u * i);
    }
    font_home = table; size_home = sizes; l->has_fonts = 1u;
    barrier();
    /* sizes and table live at neighbouring variables; the sizes first, as a larger size is what must not be missed */
    fx_theme_use(FX_THEME_FONT_SIZES, here(l->font_bytes)); barrier(); fx_theme_use(FX_THEME_FONTS, here(l->font));
}
static void commit_places(Look *l)
{
    home_places(l);
    changes = 0u;
    for (uint32_t i = 0u; i < t.screens; ++i) {
        if (!t.screen[i].fresh) continue;
        copies[copy_count].screen = t.screen[i].screen; copies[copy_count].crc = t.screen[i].crc;
        copies[copy_count++].records = t.screen[i].records; copy_bytes += t.screen[i].bytes;
        t.screen[i].fresh = 0u;
    }
    barrier();
    for (uint32_t i = 0u; i < l->places; ++i) {
        const Change *c = &l->place[i];
        const uint64_t now = fx_theme_place_now(c->place);
        if (now != c->screen && !our_copy(c->screen, now)) { t.left |= PORT_THEME_LEFT_LAYOUT_OTHER; continue; }
        fx_theme_place_use(c->place, here(c->records));
        changed[changes++] = *c;
    }
}
static FxResult commit(FxServiceReply *a)
{
    Look *l = t.look;
    if (t.kind || t.fonts_wanted) return refuse(a, FX_STATE, PORT_THEME_WHY_NONE);
    if (l->png && !l->pixels) return refuse(a, FX_STATE, PORT_THEME_WHY_PICTURE);
    const uint32_t why = trouble(), can = fx_theme_parts();
    if (why) return refuse(a, FX_STATE, why);
    if (l->has_colours) {
        const uint64_t now = fx_theme_now(FX_THEME_COLOURS);
        const int free = (now == fx_theme_stock(FX_THEME_COLOURS) && fx_theme_now(FX_THEME_GRADIENTS) == fx_theme_stock(FX_THEME_GRADIENTS)) || (shown && now == here(shown->colour));
        if (!free || !(can & PORT_THEME_PART_COLOURS) || !fx_theme_colours_usual()) {
            t.left |= PORT_THEME_LEFT_COLOURS; l->has_colours = 0u;
        }
    }
    barrier();
    if (l->has_colours) { fx_theme_use(FX_THEME_COLOURS, here(l->colour)); fx_theme_use(FX_THEME_GRADIENTS, here(l->gradient)); }
    else home_colours();
    commit_fonts(l);
    commit_places(l);
    if (l->pixels && !(can & PORT_THEME_PART_BACKGROUND)) { t.left |= PORT_THEME_LEFT_BACKGROUND; a->value[1] = PORT_THEME_WHY_CODE; l->pixels = 0; }
    picture_off();
    if (l->pixels) { atomic_store(&picture.wipe, 0u); atomic_store(&picture.look, l); }     /* idle until the table is in use */
    barrier();
    fx_theme_use(FX_THEME_ICONS, here(l->icon));
    ask_flush();
    if (shown) retire(shown);
    shown = l;
    a->value[0] = t.left;
    t.look = 0; t.number = 0u;
    return FX_OK;
}

static FxResult begin(const PortThemeBegin *b, FxServiceReply *a)
{
    if (!b->key || b->reserved || b->name[39] || b->data_bytes > DATA_BYTES) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    const uint32_t why = trouble();
    if (why) return refuse(a, why == PORT_THEME_WHY_OTHER ? FX_STATE : FX_CAPABILITY, why);
    const uint32_t work = b->data_bytes >= PIXELS ? WORK : 0u, tables = ICONS * fx_theme_camera.icon_bytes + FONTS * 8u + (COLOURS + GRADIENTS + FONTS + 1u) * 4u,
                   bytes = (uint32_t)sizeof(Look) + tables + b->data_bytes + 64u + work;
    Look *l = fx_theme_alloc(bytes);
    if (!l) return refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
    if ((here(l) & 7u) || !fx_theme_memory(here(l), bytes)) { fx_theme_free(l); return refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY); }
    memset(l, 0, offsetof(Look, room));
    l->icon = (uint8_t *)l->room; l->font = (uint64_t *)(void *)(l->icon + ICONS * fx_theme_camera.icon_bytes);
    l->colour = (uint32_t *)(void *)(l->font + FONTS); l->gradient = l->colour + COLOURS; l->font_bytes = l->gradient + GRADIENTS;
    l->data = (uint8_t *)l->room + tables;
    l->key = b->key; l->planned = b->data_bytes; memcpy(l->name, b->name, sizeof l->name);
    if (work) l->work = l->data + b->data_bytes + 64u;
    memcpy(l->icon, (const void *)(uintptr_t)fx_theme_memory(fx_theme_stock(FX_THEME_ICONS), ICONS * fx_theme_camera.icon_bytes), ICONS * fx_theme_camera.icon_bytes);
    memcpy(l->colour, (const void *)(uintptr_t)fx_theme_memory(fx_theme_stock(FX_THEME_COLOURS), COLOURS * 4u), COLOURS * 4u);
    memcpy(l->gradient, (const void *)(uintptr_t)fx_theme_memory(fx_theme_stock(FX_THEME_GRADIENTS), GRADIENTS * 4u), GRADIENTS * 4u);
    t.look = l; a->value[0] = t.number = ++numbers;
    return FX_OK;
}

static uint32_t be(const volatile uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int png_head(const uint8_t *p)
{
    static const uint8_t head[16] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    return !memcmp(p, head, 16u);
}

/* the item has arrived */
static void take_font(uint32_t entry, uint8_t *data)
{
    const PortThemeFontUse *u = &t.fonts.font[entry];
    t.new_font[u->slot] = data; t.new_bytes[u->slot] = u->bytes;
}
static FxResult layout_done(FxServiceReply *a)
{
    const PortThemeLayout *m = &t.layout;
    const uint32_t bytes = (m->elements + 1u) * RECORD;
    const volatile uint8_t *stock = fx_theme_memory(m->screen, bytes);
    for (uint32_t i = 0u; i < m->moves; ++i) {
        PortThemeMove v;
        memcpy(&v, t.temporary + i * sizeof v, sizeof v);
        if (v.element >= m->elements || v.reserved) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
        for (uint32_t c = 0u; c < 8u; ++c) {
            const int16_t n = c < 4u ? v.landscape[c] : v.portrait[c - 4u];
            if (n < -1024 || n > 2047) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
        }
    }
    uint8_t *records = stock ? fx_theme_alloc((bytes + 15u) & ~15u) : 0;
    if (!records) { t.left |= PORT_THEME_LEFT_LAYOUT_FULL; return FX_OK; }
    memcpy(records, (const void *)(uintptr_t)stock, bytes);
    for (uint32_t i = 0u; i < m->moves; ++i) {
        PortThemeMove v;
        memcpy(&v, t.temporary + i * sizeof v, sizeof v);
        memcpy(records + v.element * RECORD + fx_theme_camera.rectangles_at, v.landscape, 16u);
    }
    const uint32_t sum = crc_of(records, bytes);
    uint32_t fresh = 1u, fresh_count = 0u, fresh_bytes = 0u;
    for (uint32_t i = 0u; i < copy_count; ++i)
        if (fresh && copies[i].screen == m->screen && copies[i].crc == sum && !memcmp(copies[i].records, records, bytes)) {
            fx_theme_free(records); records = copies[i].records; fresh = 0u;
        }
    for (uint32_t i = 0u; i < t.screens; ++i) if (t.screen[i].fresh) { ++fresh_count; fresh_bytes += t.screen[i].bytes; }
    if (t.look->places + m->place_count > PLACES_MAX ||
        (fresh && (copy_count + fresh_count >= SCREENS_MAX || copy_bytes + fresh_bytes + bytes > COPIES_BYTES))) {
        if (fresh) fx_theme_free(records);
        t.left |= PORT_THEME_LEFT_LAYOUT_FULL;
        return FX_OK;
    }
    t.screen[t.screens - 1u].records = records; t.screen[t.screens - 1u].crc = sum;
    t.screen[t.screens - 1u].bytes = bytes; t.screen[t.screens - 1u].fresh = fresh;
    for (uint32_t i = 0u; i < m->place_count; ++i) t.look->place[t.look->places++] = (Change){m->place[i], m->screen, records};
    return FX_OK;
}
static FxResult arrived(FxServiceReply *a)
{
    const uint32_t kind = t.kind;
    FxResult e = FX_OK;
    t.kind = 0u;
    if (kind == PORT_THEME_LAYOUT) e = layout_done(a);
    else if (crc_of(t.to, t.bytes) != t.crc && kind != PORT_THEME_FONT) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_CHECKSUM);
    else if (kind == PORT_THEME_ICON) {
        fx_theme_icon_entry(t.look->icon, t.index, t.to, t.bytes);
    } else if (kind == PORT_THEME_BACKGROUND) {
        if (t.index == PORT_THEME_PICTURE_PIXELS) t.look->pixels = t.to;
        else { t.look->png = t.to; t.look->png_bytes = t.bytes; }
    } else if (font_count < FONTS_KEPT && crc_of(t.to, t.bytes) == t.crc && get32(here(t.to)) == fx_theme_camera.font_magic) {
        fonts[font_count].crc = t.crc; fonts[font_count].bytes = t.bytes; fonts[font_count++].data = t.to;
        take_font(t.index, t.to);
        t.temporary = 0;                                       /* it stays until the camera is switched off */
    } else t.left |= PORT_THEME_LEFT_FONT_BAD;
    if (t.temporary) { fx_theme_free(t.temporary); t.temporary = 0; }
    return e;
}
static FxResult more(FxPlatformOwner *owner, const PortThemePiece *p, FxServiceReply *a)
{
    if (p->reserved || p->bytes > PIECE || p->bytes > t.bytes - t.got) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    if (p->bytes && fx_platform_module_transfer(owner, p->address, t.to + t.got, p->bytes, 0u) != FX_OK) return refuse(a, FX_BOUNDS, PORT_THEME_WHY_NONE);
    t.got += p->bytes;
    a->value[0] = t.bytes - t.got;
    return FX_OK;
}
/* room for an item: in the look for icons and pictures, else on its own until it is complete */
static FxResult start(uint32_t kind, uint32_t index, uint32_t bytes, uint32_t sum, FxServiceReply *a)
{
    if (kind == PORT_THEME_ICON || kind == PORT_THEME_BACKGROUND) {
        if (bytes > t.look->planned || ((bytes + 15u) & ~15u) > t.look->planned - t.look->used) return refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
        t.to = (uint8_t *)(((uintptr_t)t.look->data + 15u) & ~(uintptr_t)15u) + t.look->used;
        t.look->used += (bytes + 15u) & ~15u;
    } else if (!(t.to = t.temporary = fx_theme_alloc((bytes + 15u) & ~15u))) {
        if (kind != PORT_THEME_FONT) return refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
        t.left |= PORT_THEME_LEFT_FONT_BAD;                    /* the look goes on without this font */
        return FX_OK;
    }
    t.kind = kind; t.index = index; t.bytes = bytes; t.crc = sum; t.got = 0u;
    return FX_OK;
}

static FxResult icon(FxPlatformOwner *owner, const PortThemeIcon *m, FxServiceReply *a)
{
    if (m->icon >= ICONS || m->mask > 1u || m->first.bytes < 33u || m->bytes < 33u) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    FxResult e = start(PORT_THEME_ICON, m->icon, m->bytes, m->crc, a);
    if (e != FX_OK || (e = more(owner, &m->first, a)) != FX_OK) return e;
    uint32_t mask = 0u;
    const volatile uint8_t *s = fx_theme_icon_stock(m->icon, &mask);
    uint32_t same = s && png_head(t.to) && !t.to[28] && m->mask == mask;
    for (uint32_t i = 16u; same && i < 26u; ++i) same = t.to[i] == s[i];    /* width, height, bit depth, colour type */
    if (!same) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_ICON);
    return t.got == t.bytes ? arrived(a) : FX_OK;
}
static FxResult background(FxPlatformOwner *owner, const PortThemeBackground *m, FxServiceReply *a)
{
    const int png = m->part == PORT_THEME_PICTURE_PNG;
    if ((!png && m->part != PORT_THEME_PICTURE_PIXELS) || m->tab_colour >= COLOURS || (t.tab_known && t.look->tab != m->tab_colour) ||
        (png ? t.look->png : t.look->pixels)) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    if (png ? m->first.bytes < 33u || m->bytes < 57u : m->bytes != PIXELS) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_PICTURE);
    if (!t.look->work) return refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
    t.look->tab = m->tab_colour; t.tab_known = 1u;
    FxResult e = start(PORT_THEME_BACKGROUND, m->part, m->bytes, m->crc, a);
    if (e != FX_OK || (e = more(owner, &m->first, a)) != FX_OK) return e;
    if (png && (!png_head(t.to) || be(t.to + 16) != WIDTH || be(t.to + 20) != HEIGHT || t.to[24] != 8u || t.to[25] != 6u ||
                t.to[26] || t.to[27] || t.to[28])) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_PICTURE);
    return t.got == t.bytes ? arrived(a) : FX_OK;
}
static FxResult layout(FxPlatformOwner *owner, const PortThemeLayout *m, FxServiceReply *a)
{
    if (m->reserved || !m->place_count || m->place_count > PORT_THEME_PLACES_MAX || !m->moves || m->moves > m->elements) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    for (uint32_t i = 0u; i < PORT_THEME_PLACES_MAX; ++i) {
        uint32_t twice = i >= m->place_count && m->place[i];
        for (uint32_t k = 0u; i < m->place_count && k < i; ++k) twice |= m->place[k] == m->place[i];
        if (twice) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    }
    for (uint32_t i = 0u; i < t.screens; ++i) if (t.screen[i].screen == m->screen) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    if (t.screens == SCREENS_MAX) { t.left |= PORT_THEME_LEFT_LAYOUT_FULL; return FX_OK; }
    if (!fx_theme_screen_known(m->screen, m->elements) || crc_at(0u, m->screen, (m->elements + 1u) * RECORD) != m->crc) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_SCREEN);
    for (uint32_t i = 0u; i < m->place_count; ++i) {
        uint32_t n = 0u;
        if (fx_theme_screen_of(m->place[i], &n) != m->screen || n != m->elements) return refuse(a, FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
    }
    FxResult e = start(PORT_THEME_LAYOUT, 0u, m->moves * (uint32_t)sizeof(PortThemeMove), 0u, a);
    if (e != FX_OK) return e;
    t.layout = *m;
    memset(&t.screen[t.screens], 0, sizeof t.screen[0]);
    t.screen[t.screens++].screen = m->screen;
    if ((e = more(owner, &m->first, a)) != FX_OK) return e;
    return t.got == t.bytes ? arrived(a) : FX_OK;
}

static uint8_t *font_kept(uint32_t sum, uint32_t bytes)
{
    for (uint32_t i = 0u; i < font_count; ++i) if (fonts[i].crc == sum && fonts[i].bytes == bytes) return fonts[i].data;
    return 0;
}
static FxResult font_list(const FxServiceRequest *q, FxServiceReply *a)
{
    PortThemeFonts *m = &t.fonts;
    if (t.fonts_known || q->bytes < 32u || q->bytes > sizeof *m) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    memset(m, 0, sizeof *m); memcpy(m, q->data, q->bytes);
    if (m->reserved || !m->count || m->count > FONTS || q->bytes != 16u + 16u * m->count) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    uint32_t slots = 0u, need = 0u, wanted = 0u;
    for (uint32_t i = 0u; i < m->count; ++i) {
        const PortThemeFontUse *u = &m->font[i];
        const uint32_t n = u->source & ~PORT_THEME_FONT_CAMERA, camera = u->source != n;
        if (u->slot >= FONTS || (slots >> u->slot & 1u) || (camera ? n >= FONTS || u->bytes || u->crc : n || u->bytes < 64u || u->bytes > fx_theme_camera.font_bytes_max))
            return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        slots |= 1u << u->slot;
        need += !fx_theme_font_cached(u->slot, camera ? get64(fx_theme_stock(FX_THEME_FONTS) + 8u * n) : here(font_kept(u->crc, u->bytes)));
    }
    t.fonts_known = 1u;
    if (fx_theme_fonts_cached() + need > fx_theme_camera.font_room) { t.left |= PORT_THEME_LEFT_FONTS_FULL; return FX_OK; }
    for (uint32_t i = 0u; i < m->count; ++i) {
        const PortThemeFontUse *u = &m->font[i];
        const uint32_t n = u->source & ~PORT_THEME_FONT_CAMERA;
        uint8_t *kept;
        if (u->source != n) {
            t.new_font[u->slot] = (uint8_t *)(uintptr_t)get64(fx_theme_stock(FX_THEME_FONTS) + 8u * n);
            t.new_bytes[u->slot] = get32(fx_theme_stock(FX_THEME_FONT_SIZES) + 4u * n);
        } else if ((kept = font_kept(u->crc, u->bytes)) != 0) take_font(i, kept);
        else wanted |= 1u << i;
    }
    a->value[0] = t.fonts_wanted = wanted;
    return FX_OK;
}
static FxResult font(FxPlatformOwner *owner, const PortThemeFont *m, FxServiceReply *a)
{
    if (m->reserved || m->entry >= t.fonts.count || !(t.fonts_wanted >> m->entry & 1u)) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    const PortThemeFontUse *u = &t.fonts.font[m->entry];
    t.fonts_wanted &= ~(1u << m->entry);
    uint8_t *kept = font_kept(u->crc, u->bytes);
    if (kept) { take_font(m->entry, kept); return FX_OK; }
    FxResult e = start(PORT_THEME_FONT, m->entry, u->bytes, u->crc, a);
    if (e != FX_OK || !t.kind || (e = more(owner, &m->first, a)) != FX_OK) return e;
    return t.got == t.bytes ? arrived(a) : FX_OK;
}
static FxResult colours(const FxServiceRequest *q, FxServiceReply *a)
{
    PortThemeColours m;
    memset(&m, 0, 16u);
    if (q->bytes < 24u || q->bytes > sizeof m) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    memcpy(&m, q->data, q->bytes);
    if (m.reserved || !m.count || m.count > PORT_THEME_COLOURS_MAX || q->bytes != 16u + 8u * m.count) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    for (uint32_t i = 0u; i < m.count; ++i) {
        const uint32_t g = m.colour[i].number >= PORT_THEME_GRADIENT, n = m.colour[i].number - (g ? PORT_THEME_GRADIENT : 0u);
        if (n >= (g ? GRADIENTS : COLOURS)) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        (g ? t.look->gradient : t.look->colour)[n] = m.colour[i].rgba;
    }
    t.look->has_colours = 1u;
    return FX_OK;
}
static FxResult query(FxServiceReply *a)
{
    const uint64_t now = fx_theme_now(FX_THEME_ICONS);
    PortThemeInfo i = {.abi = 1u, .bytes = (uint32_t)sizeof i, .why = trouble(), .parts = fx_theme_parts(), .icons = ICONS, .icon_table_crc = fx_theme_stock_crc(FX_THEME_ICONS),
                       .colours = COLOURS, .gradient_colours = GRADIENTS, .fonts = FONTS, .screens_max = SCREENS_MAX, .places_max = PLACES_MAX,
                       .picture_width = WIDTH, .picture_height = HEIGHT, .piece_max = PIECE,
                       .look = now == fx_theme_stock(FX_THEME_ICONS) ? PORT_THEME_LOOK_STOCK : ours(now) ? PORT_THEME_LOOK_THEME : PORT_THEME_LOOK_OTHER};
    if (i.look == PORT_THEME_LOOK_THEME) { i.key = shown->key; memcpy(i.name, shown->name, sizeof i.name); }
    memcpy(a->data, &i, sizeof i);
    a->bytes = (uint32_t)sizeof i;
    return FX_OK;
}

FxResult fx_theme_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    a->value[0] = a->value[1] = 0u;
    restarted();
    if (!t.number) clean();
    collect();
    if (op == PORT_THEME_QUERY || op == PORT_THEME_REVERT) {
        if (q->bytes) return FX_ARGUMENT;
        if (op == PORT_THEME_QUERY) return query(a);
        drop(); revert();
        return FX_OK;
    }
    if (op == PORT_THEME_BEGIN) {
        PortThemeBegin m;
        drop(); clean(); collect();
        if (q->bytes != sizeof m) return FX_ARGUMENT;
        memcpy(&m, q->data, sizeof m);
        return begin(&m, a);
    }
    uint64_t number;
    if (op < PORT_THEME_COLOURS || op > PORT_THEME_ABORT || q->bytes < sizeof number) return FX_ARGUMENT;
    memcpy(&number, q->data, sizeof number);
    if (!t.number || number != t.number) return FX_STALE;
    if (t.kind && op != PORT_THEME_DATA && op != PORT_THEME_ABORT) return refuse(a, op == PORT_THEME_COMMIT ? FX_STATE : FX_ARGUMENT, PORT_THEME_WHY_NONE);
#define MESSAGE(type) type m; if (q->bytes != sizeof m) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE); memcpy(&m, q->data, sizeof m)
    switch (op) {
    case PORT_THEME_COLOURS: return colours(q, a);
    case PORT_THEME_FONTS: return font_list(q, a);
    case PORT_THEME_ICON: { MESSAGE(PortThemeIcon); return icon(owner, &m, a); }
    case PORT_THEME_LAYOUT: { MESSAGE(PortThemeLayout); return layout(owner, &m, a); }
    case PORT_THEME_BACKGROUND: { MESSAGE(PortThemeBackground); return background(owner, &m, a); }
    case PORT_THEME_FONT: { MESSAGE(PortThemeFont); return font(owner, &m, a); }
    case PORT_THEME_DATA: {
        MESSAGE(PortThemeData);
        if (!t.kind || !m.piece.bytes) return refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        const FxResult e = more(owner, &m.piece, a);
        return e == FX_OK && t.got == t.bytes ? arrived(a) : e; }
    case PORT_THEME_COMMIT: { MESSAGE(PortThemeEnd); return commit(a); }
    default: { MESSAGE(PortThemeEnd); drop(); return FX_OK; }
    }
}
void fx_theme_stop(void) { drop(); revert(); }

/* ---- the camera's drawing code ---- */
void fx_theme_before_icon(void)
{
    if (atomic_load(&flush_wanted) == atomic_load(&flush_done)) return;
    fx_theme_icon_lock();
    if (atomic_load(&flush_wanted) != atomic_load(&flush_done)) {      /* another drawing may have done it */
        fx_theme_icon_flush();
        atomic_fetch_add(&flush_done, 1u);
    }
    fx_theme_icon_unlock();
}

/* The part x0,y0..x1,y1 of the picture, as PNGs made from its pixels: the camera's graphics engine leaves out a crop
 * that does not start at the PNG's own corner. */
static void draw_part(const Look *l, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
    const uint32_t w = x1 - x0, most = STRIPE / (1u + 3u * w);
    for (uint32_t y = y0, h; y < y1; y += h) {
        h = y1 - y < most ? y1 - y : most;
        fx_theme_draw_png(l->work, tp_make(crc_table, l->work, l->pixels, WIDTH, x0, y, w, h), x0, y, w, h);
    }
}
static const Look *live(void)
{
    const Look *l = atomic_load(&picture.look);
    return l && fx_theme_now(FX_THEME_ICONS) == here(l->icon) ? l : 0;
}

int fx_theme_picture_wanted(void) { return (atomic_load(&picture.look) || atomic_load(&picture.wipe)) && !atomic_load(&picture.busy); }
void fx_theme_menu_ends(void) { atomic_store(&picture.on, 0u); }
void fx_theme_tab_column(void)
{
    const Look *l = live();
    atomic_store(&picture.busy, 1u);
    if (l) {
        atomic_store(&picture.on, 1u);
        if (l->png) fx_theme_draw_png(l->png, l->png_bytes, 0u, 0u, WIDTH, HEIGHT); else draw_part(l, 0u, 0u, WIDTH, HEIGHT);
    } else if (atomic_exchange(&picture.wipe, 0u)) {
        /* a picture was here and is gone: black, as the menu's own backdrop would have been */
        enum { TILE_W = 120u, TILE_H = 80u };
        static uint8_t dark[TILE_W * 3u * TILE_H], png[(1u + TILE_W * 3u) * TILE_H + 80u];
        const uint32_t n = tp_make(crc_table, png, dark, TILE_W, 0u, 0u, TILE_W, TILE_H);
        /* the last ones overlap when the screen is no multiple of a tile */
        for (uint32_t y = 0u; y < HEIGHT; y += TILE_H) for (uint32_t x = 0u; x < WIDTH; x += TILE_W)
            fx_theme_draw_png(png, n, x + TILE_W > WIDTH ? WIDTH - TILE_W : x, y + TILE_H > HEIGHT ? HEIGHT - TILE_H : y, TILE_W, TILE_H);
    }
    atomic_store(&picture.busy, 0u);
}
int fx_theme_menu_shown(void) { return atomic_load(&picture.on) && !atomic_load(&picture.busy); }
/* before a see-through colour goes on the rectangle, the picture goes back */
void fx_theme_erased(const int32_t rectangle[4])
{
    if (!fx_theme_menu_shown()) return;
    int32_t r[4];
    for (uint32_t i = 0u; i < 4u; ++i) r[i] = rectangle[i];
    for (uint32_t i = 0u; i < 2u; ++i) {
        const int32_t end = i ? (int32_t)HEIGHT : (int32_t)WIDTH;
        if (r[i] < 0) r[i] = 0;
        if (r[i + 2u] > end) r[i + 2u] = end;
        if (r[i + 2u] <= r[i]) return;
    }
    if (!r[0] && !r[1] && r[2] == (int32_t)WIDTH && r[3] == (int32_t)HEIGHT) { atomic_store(&picture.on, 0u); return; }
    const Look *l = live();
    if (!l) return;
    atomic_store(&picture.busy, 1u);
    draw_part(l, (uint32_t)r[0], (uint32_t)r[1], (uint32_t)r[2], (uint32_t)r[3]);
    atomic_store(&picture.busy, 0u);
}
uint32_t fx_theme_tab_colour(void)
{
    const Look *l = atomic_load(&picture.on) ? live() : 0;
    return l ? l->tab : 0u;
}
