#include "ui_theme_internal.h"

static uint64_t numbers = UINT64_C(0x100000000);

FxResult fx_th_begin(const PortThemeBegin *b, FxServiceReply *a)
{
    if (!b->key || b->reserved || b->name[39] || b->data_bytes > DATA_BYTES) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    const uint32_t why = fx_th_trouble();
    if (why) return fx_th_refuse(a, why == PORT_THEME_WHY_OTHER ? FX_STATE : FX_CAPABILITY, why);
    const uint32_t work = b->data_bytes >= PIXELS ? WORK : 0u, tables = ICONS * fx_theme_camera.icon_bytes + FONTS * 8u + (COLOURS + GRADIENTS + FONTS + 1u) * 4u,
                   mask_bytes = (((COLOURS + 7u) / 8u) + 15u) & ~15u,
                   bytes = (uint32_t)sizeof(Look) + tables + mask_bytes + b->data_bytes + 64u + work;
    Look *l = fx_theme_alloc(bytes);
    if (!l) return fx_th_refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
    if ((fx_th_here(l) & 7u) || !fx_theme_memory(fx_th_here(l), bytes)) { fx_theme_free(l); return fx_th_refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY); }
    memset(l, 0, offsetof(Look, room));
    l->icon = (uint8_t *)l->room; l->font = (uint64_t *)(void *)(l->icon + ICONS * fx_theme_camera.icon_bytes);
    l->colour = (uint32_t *)(void *)(l->font + FONTS); l->gradient = l->colour + COLOURS; l->font_bytes = l->gradient + GRADIENTS;
    /* The heap guarantees only 8-byte alignment. Both ends share the 64 bytes of slack. */
    fx_th_tx.colour_set = (uint8_t *)(((uintptr_t)l->room + tables + 15u) & ~(uintptr_t)15u);
    memset(fx_th_tx.colour_set, 0, mask_bytes);
    l->data = fx_th_tx.colour_set + mask_bytes;
    l->key = b->key; l->planned = b->data_bytes; memcpy(l->name, b->name, sizeof l->name);
    if (work) l->work = (uint8_t *)(((uintptr_t)l + bytes - work) & ~(uintptr_t)15u);
    memcpy(l->icon, (const void *)(uintptr_t)fx_theme_memory(fx_theme_stock(FX_THEME_ICONS), ICONS * fx_theme_camera.icon_bytes), ICONS * fx_theme_camera.icon_bytes);
    memcpy(l->colour, (const void *)(uintptr_t)fx_theme_memory(fx_theme_stock(FX_THEME_COLOURS), COLOURS * 4u), COLOURS * 4u);
    memcpy(l->gradient, (const void *)(uintptr_t)fx_theme_memory(fx_theme_stock(FX_THEME_GRADIENTS), GRADIENTS * 4u), GRADIENTS * 4u);
    fx_th_tx.look = l; a->value[0] = fx_th_tx.number = ++numbers;
    return FX_OK;
}

static uint32_t be(const volatile uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int png_head(const uint8_t *p)
{
    static const uint8_t head[16] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
    return !memcmp(p, head, 16u);
}

/* the item has fx_th_arrived */
static void take_font(uint32_t entry, uint8_t *data)
{
    const PortThemeFontUse *u = &fx_th_tx.fonts.font[entry];
    fx_th_tx.new_font[u->slot] = data; fx_th_tx.new_bytes[u->slot] = u->bytes;
}
static FxResult layout_done(FxServiceReply *a)
{
    const PortThemeLayout *m = &fx_th_tx.layout;
    const uint32_t bytes = (m->elements + 1u) * RECORD;
    const volatile uint8_t *stock = fx_theme_memory(m->screen, bytes);
    for (uint32_t i = 0u; i < m->moves; ++i) {
        PortThemeMove v;
        memcpy(&v, fx_th_tx.temporary + i * sizeof v, sizeof v);
        if (v.element >= m->elements || v.reserved) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
        for (uint32_t c = 0u; c < 8u; ++c) {
            const int16_t n = c < 4u ? v.landscape[c] : v.portrait[c - 4u];
            if (n < -1024 || n > 2047) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
        }
    }
    uint8_t *records = stock ? fx_theme_alloc((bytes + 15u) & ~15u) : 0;
    if (!records) { fx_th_tx.left |= PORT_THEME_LEFT_LAYOUT_FULL; return FX_OK; }
    memcpy(records, (const void *)(uintptr_t)stock, bytes);
    for (uint32_t i = 0u; i < m->moves; ++i) {
        PortThemeMove v;
        memcpy(&v, fx_th_tx.temporary + i * sizeof v, sizeof v);
        memcpy(records + v.element * RECORD + fx_theme_camera.rectangles_at, v.landscape, 16u);
    }
    const uint32_t sum = fx_th_crc_of(records, bytes);
    uint32_t fresh = 1u, fresh_count = 0u, fresh_bytes = 0u;
    for (uint32_t i = 0u; i < fx_th_copy_count; ++i)
        if (fresh && fx_th_copies[i].screen == m->screen && fx_th_copies[i].crc == sum && !memcmp(fx_th_copies[i].records, records, bytes)) {
            fx_theme_free(records); records = fx_th_copies[i].records; fresh = 0u;
        }
    for (uint32_t i = 0u; i < fx_th_tx.screens; ++i) if (fx_th_tx.screen[i].fresh) { ++fresh_count; fresh_bytes += fx_th_tx.screen[i].bytes; }
    if (fx_th_tx.look->places + m->place_count > PLACES_MAX ||
        (fresh && (fx_th_copy_count + fresh_count >= SCREENS_MAX || fx_th_copy_bytes + fresh_bytes + bytes > COPIES_BYTES))) {
        if (fresh) fx_theme_free(records);
        fx_th_tx.left |= PORT_THEME_LEFT_LAYOUT_FULL;
        return FX_OK;
    }
    fx_th_tx.screen[fx_th_tx.screens - 1u].records = records; fx_th_tx.screen[fx_th_tx.screens - 1u].crc = sum;
    fx_th_tx.screen[fx_th_tx.screens - 1u].bytes = bytes; fx_th_tx.screen[fx_th_tx.screens - 1u].fresh = fresh;
    for (uint32_t i = 0u; i < m->place_count; ++i) fx_th_tx.look->place[fx_th_tx.look->places++] = (ThemeChange){m->place[i], m->screen, records};
    return FX_OK;
}
FxResult fx_th_arrived(FxServiceReply *a)
{
    const uint32_t kind = fx_th_tx.kind;
    FxResult e = FX_OK;
    fx_th_tx.kind = 0u;
    if (kind == PORT_THEME_LAYOUT) e = layout_done(a);
    else if (fx_th_crc_of(fx_th_tx.to, fx_th_tx.bytes) != fx_th_tx.crc && kind != PORT_THEME_FONT) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_CHECKSUM);
    else if (kind == PORT_THEME_ICON) {
        fx_theme_icon_entry(fx_th_tx.look->icon, fx_th_tx.index, fx_th_tx.to, fx_th_tx.bytes);
    } else if (kind == PORT_THEME_BACKGROUND) {
        if (fx_th_tx.index == PORT_THEME_PICTURE_PIXELS) fx_th_tx.look->pixels = fx_th_tx.to;
        else { fx_th_tx.look->png = fx_th_tx.to; fx_th_tx.look->png_bytes = fx_th_tx.bytes; }
    } else if (fx_th_font_count < FONTS_KEPT && fx_th_crc_of(fx_th_tx.to, fx_th_tx.bytes) == fx_th_tx.crc && fx_th_get32(fx_th_here(fx_th_tx.to)) == fx_theme_camera.font_magic) {
        fx_th_fonts[fx_th_font_count].crc = fx_th_tx.crc; fx_th_fonts[fx_th_font_count].bytes = fx_th_tx.bytes; fx_th_fonts[fx_th_font_count++].data = fx_th_tx.to;
        take_font(fx_th_tx.index, fx_th_tx.to);
        fx_th_tx.temporary = 0;                                       /* it stays until the camera is switched off */
    } else fx_th_tx.left |= PORT_THEME_LEFT_FONT_BAD;
    if (fx_th_tx.temporary) { fx_theme_free(fx_th_tx.temporary); fx_th_tx.temporary = 0; }
    return e;
}
FxResult fx_th_more(FxPlatformOwner *owner, const PortThemePiece *p, FxServiceReply *a)
{
    if (p->reserved || p->bytes > PIECE || p->bytes > fx_th_tx.bytes - fx_th_tx.got) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    if (p->bytes && fx_platform_module_transfer(owner, p->address, fx_th_tx.to + fx_th_tx.got, p->bytes, 0u) != FX_OK) return fx_th_refuse(a, FX_BOUNDS, PORT_THEME_WHY_NONE);
    fx_th_tx.got += p->bytes;
    a->value[0] = fx_th_tx.bytes - fx_th_tx.got;
    return FX_OK;
}
/* room for an item: in the look for icons and pictures, else on its own until it is complete */
static FxResult start(uint32_t kind, uint32_t index, uint32_t bytes, uint32_t sum, FxServiceReply *a)
{
    if (kind == PORT_THEME_ICON || kind == PORT_THEME_BACKGROUND) {
        if (bytes > fx_th_tx.look->planned || ((bytes + 15u) & ~15u) > fx_th_tx.look->planned - fx_th_tx.look->used) return fx_th_refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
        fx_th_tx.to = fx_th_tx.look->data + fx_th_tx.look->used;
        fx_th_tx.look->used += (bytes + 15u) & ~15u;
    } else if (!(fx_th_tx.to = fx_th_tx.temporary = fx_theme_alloc((bytes + 15u) & ~15u))) {
        if (kind != PORT_THEME_FONT) return fx_th_refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
        fx_th_tx.left |= PORT_THEME_LEFT_FONT_BAD;                    /* the look goes on without this font */
        return FX_OK;
    }
    fx_th_tx.kind = kind; fx_th_tx.index = index; fx_th_tx.bytes = bytes; fx_th_tx.crc = sum; fx_th_tx.got = 0u;
    return FX_OK;
}

FxResult fx_th_icon(FxPlatformOwner *owner, const PortThemeIcon *m, FxServiceReply *a)
{
    if (m->icon >= ICONS || m->mask > 1u || m->first.bytes < 33u || m->bytes < 33u) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    FxResult e = start(PORT_THEME_ICON, m->icon, m->bytes, m->crc, a);
    if (e != FX_OK || (e = fx_th_more(owner, &m->first, a)) != FX_OK) return e;
    uint32_t mask = 0u;
    const volatile uint8_t *s = fx_theme_icon_stock(m->icon, &mask);
    uint32_t same = s && png_head(fx_th_tx.to) && !fx_th_tx.to[28] && m->mask == mask;
    for (uint32_t i = 16u; same && i < 26u; ++i) same = fx_th_tx.to[i] == s[i];    /* width, height, bit depth, colour type */
    if (!same) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_ICON);
    return fx_th_tx.got == fx_th_tx.bytes ? fx_th_arrived(a) : FX_OK;
}
FxResult fx_th_background(FxPlatformOwner *owner, const PortThemeBackground *m, FxServiceReply *a)
{
    const int png = m->part == PORT_THEME_PICTURE_PNG;
    if ((!png && m->part != PORT_THEME_PICTURE_PIXELS) || m->tab_colour >= COLOURS || (fx_th_tx.tab_known && fx_th_tx.look->tab != m->tab_colour) ||
        (png ? fx_th_tx.look->png : fx_th_tx.look->pixels)) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    if (png ? m->first.bytes < 33u || m->bytes < 57u : m->bytes != PIXELS) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_PICTURE);
    if (!fx_th_tx.look->work) return fx_th_refuse(a, FX_BUDGET, PORT_THEME_WHY_MEMORY);
    fx_th_tx.look->tab = m->tab_colour; fx_th_tx.tab_known = 1u;
    FxResult e = start(PORT_THEME_BACKGROUND, m->part, m->bytes, m->crc, a);
    if (e != FX_OK || (e = fx_th_more(owner, &m->first, a)) != FX_OK) return e;
    if (png && (!png_head(fx_th_tx.to) || be(fx_th_tx.to + 16) != WIDTH || be(fx_th_tx.to + 20) != HEIGHT || fx_th_tx.to[24] != 8u || fx_th_tx.to[25] != 6u ||
                fx_th_tx.to[26] || fx_th_tx.to[27] || fx_th_tx.to[28])) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_PICTURE);
    return fx_th_tx.got == fx_th_tx.bytes ? fx_th_arrived(a) : FX_OK;
}
FxResult fx_th_layout(FxPlatformOwner *owner, const PortThemeLayout *m, FxServiceReply *a)
{
    if (m->reserved || !m->place_count || m->place_count > PORT_THEME_PLACES_MAX || !m->moves || m->moves > m->elements) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    for (uint32_t i = 0u; i < PORT_THEME_PLACES_MAX; ++i) {
        uint32_t twice = i >= m->place_count && m->place[i];
        for (uint32_t k = 0u; i < m->place_count && k < i; ++k) twice |= m->place[k] == m->place[i];
        if (twice) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    }
    for (uint32_t i = 0u; i < fx_th_tx.screens; ++i) if (fx_th_tx.screen[i].screen == m->screen) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    if (fx_th_tx.screens == SCREENS_MAX) { fx_th_tx.left |= PORT_THEME_LEFT_LAYOUT_FULL; return FX_OK; }
    if (!fx_theme_screen_known(m->screen, m->elements) || fx_th_crc_at(0u, m->screen, (m->elements + 1u) * RECORD) != m->crc) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_SCREEN);
    for (uint32_t i = 0u; i < m->place_count; ++i) {
        uint32_t n = 0u;
        if (fx_theme_screen_of(m->place[i], &n) != m->screen || n != m->elements) return fx_th_refuse(a, FX_INTEGRITY, PORT_THEME_WHY_LAYOUT);
    }
    FxResult e = start(PORT_THEME_LAYOUT, 0u, m->moves * (uint32_t)sizeof(PortThemeMove), 0u, a);
    if (e != FX_OK) return e;
    fx_th_tx.layout = *m;
    memset(&fx_th_tx.screen[fx_th_tx.screens], 0, sizeof fx_th_tx.screen[0]);
    fx_th_tx.screen[fx_th_tx.screens++].screen = m->screen;
    if ((e = fx_th_more(owner, &m->first, a)) != FX_OK) return e;
    return fx_th_tx.got == fx_th_tx.bytes ? fx_th_arrived(a) : FX_OK;
}

static uint8_t *font_kept(uint32_t sum, uint32_t bytes)
{
    for (uint32_t i = 0u; i < fx_th_font_count; ++i) if (fx_th_fonts[i].crc == sum && fx_th_fonts[i].bytes == bytes) return fx_th_fonts[i].data;
    return 0;
}
FxResult fx_th_font_list(const FxServiceRequest *q, FxServiceReply *a)
{
    PortThemeFonts *m = &fx_th_tx.fonts;
    if (fx_th_tx.fonts_known || q->bytes < 32u || q->bytes > sizeof *m) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    memset(m, 0, sizeof *m); memcpy(m, q->data, q->bytes);
    if (m->reserved || !m->count || m->count > FONTS || q->bytes != 16u + 16u * m->count) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    uint32_t slots = 0u, need = 0u, wanted = 0u;
    for (uint32_t i = 0u; i < m->count; ++i) {
        const PortThemeFontUse *u = &m->font[i];
        const uint32_t n = u->source & ~PORT_THEME_FONT_CAMERA, camera = u->source != n;
        if (u->slot >= FONTS || (slots >> u->slot & 1u) || (camera ? n >= FONTS || u->bytes || u->crc : n || u->bytes < 64u || u->bytes > fx_theme_camera.font_bytes_max))
            return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        slots |= 1u << u->slot;
        need += !fx_theme_font_cached(u->slot, camera ? fx_th_get64(fx_theme_stock(FX_THEME_FONTS) + 8u * n) : fx_th_here(font_kept(u->crc, u->bytes)));
    }
    fx_th_tx.fonts_known = 1u;
    if (fx_theme_fonts_cached() + need > fx_theme_camera.font_room) { fx_th_tx.left |= PORT_THEME_LEFT_FONTS_FULL; return FX_OK; }
    for (uint32_t i = 0u; i < m->count; ++i) {
        const PortThemeFontUse *u = &m->font[i];
        const uint32_t n = u->source & ~PORT_THEME_FONT_CAMERA;
        uint8_t *kept;
        if (u->source != n) {
            fx_th_tx.new_font[u->slot] = (uint8_t *)(uintptr_t)fx_th_get64(fx_theme_stock(FX_THEME_FONTS) + 8u * n);
            fx_th_tx.new_bytes[u->slot] = fx_th_get32(fx_theme_stock(FX_THEME_FONT_SIZES) + 4u * n);
        } else if ((kept = font_kept(u->crc, u->bytes)) != 0) take_font(i, kept);
        else wanted |= 1u << i;
    }
    a->value[0] = fx_th_tx.fonts_wanted = wanted;
    return FX_OK;
}
FxResult fx_th_font(FxPlatformOwner *owner, const PortThemeFont *m, FxServiceReply *a)
{
    if (m->reserved || m->entry >= fx_th_tx.fonts.count || !(fx_th_tx.fonts_wanted >> m->entry & 1u)) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    const PortThemeFontUse *u = &fx_th_tx.fonts.font[m->entry];
    fx_th_tx.fonts_wanted &= ~(1u << m->entry);
    uint8_t *kept = font_kept(u->crc, u->bytes);
    if (kept) { take_font(m->entry, kept); return FX_OK; }
    FxResult e = start(PORT_THEME_FONT, m->entry, u->bytes, u->crc, a);
    if (e != FX_OK || !fx_th_tx.kind || (e = fx_th_more(owner, &m->first, a)) != FX_OK) return e;
    return fx_th_tx.got == fx_th_tx.bytes ? fx_th_arrived(a) : FX_OK;
}
FxResult fx_th_colours(const FxServiceRequest *q, FxServiceReply *a)
{
    PortThemeColours m;
    memset(&m, 0, 16u);
    if (q->bytes < 24u || q->bytes > sizeof m) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    memcpy(&m, q->data, q->bytes);
    if (m.reserved || !m.count || m.count > PORT_THEME_COLOURS_MAX || q->bytes != 16u + 8u * m.count) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    for (uint32_t i = 0u; i < m.count; ++i) {
        const uint32_t g = m.colour[i].number >= PORT_THEME_GRADIENT, n = m.colour[i].number - (g ? PORT_THEME_GRADIENT : 0u);
        if (n >= (g ? GRADIENTS : COLOURS)) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        (g ? fx_th_tx.look->gradient : fx_th_tx.look->colour)[n] = m.colour[i].rgba;
        if (!g) fx_th_tx.colour_set[n / 8u] |= (uint8_t)(1u << (n % 8u));
    }
    fx_th_tx.look->has_colours = 1u;
    return FX_OK;
}
FxResult fx_th_query(FxServiceReply *a)
{
    const uint64_t now = fx_theme_now(FX_THEME_ICONS);
    PortThemeInfo i = {.abi = 1u, .bytes = (uint32_t)sizeof i, .why = fx_th_trouble(), .parts = fx_theme_parts(), .icons = ICONS, .icon_table_crc = fx_theme_stock_crc(FX_THEME_ICONS),
                       .colours = COLOURS, .gradient_colours = GRADIENTS, .fonts = FONTS, .screens_max = SCREENS_MAX, .places_max = PLACES_MAX,
                       .picture_width = WIDTH, .picture_height = HEIGHT, .piece_max = PIECE,
                       .look = now == fx_theme_stock(FX_THEME_ICONS) ? PORT_THEME_LOOK_STOCK : fx_th_ours(now) ? PORT_THEME_LOOK_THEME : PORT_THEME_LOOK_OTHER};
    if (i.look == PORT_THEME_LOOK_THEME) { i.key = fx_th_shown->key; memcpy(i.name, fx_th_shown->name, sizeof i.name); }
    memcpy(a->data, &i, sizeof i);
    a->bytes = (uint32_t)sizeof i;
    return FX_OK;
}

