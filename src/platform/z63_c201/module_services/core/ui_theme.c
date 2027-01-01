#include "ui_theme_internal.h"
typedef uint8_t u8;
typedef uint32_t u32;
#include "theme_png.h"

Look *fx_th_shown;
static Look *old, *trash;
static uint64_t font_home, size_home;
static ThemeChange changed[PLACES_MAX];
static uint32_t changes;
ThemeCopy fx_th_copies[SCREENS_MAX];
uint32_t fx_th_copy_count, fx_th_copy_bytes;
ThemeFont fx_th_fonts[FONTS_KEPT];
uint32_t fx_th_font_count;
static _Atomic uint32_t flush_wanted, flush_done;
static uint32_t crc_table[256];
static uint32_t tables_good;
ThemeTx fx_th_tx;
static struct { Look *_Atomic look; _Atomic uint32_t on, busy, wipe; } picture;
static struct { Look *_Atomic look; _Atomic uint32_t busy; } motion;

uint64_t fx_th_get64(uint64_t at) { const volatile uint8_t *p = fx_theme_memory(at, 8u); return p ? *(const volatile uint64_t *)(const volatile void *)p : 0u; }
uint32_t fx_th_get32(uint64_t at) { const volatile uint8_t *p = fx_theme_memory(at, 4u); return p ? *(const volatile uint32_t *)(const volatile void *)p : 0u; }
static void barrier(void) { atomic_thread_fence(memory_order_seq_cst); }
uint64_t fx_th_here(const void *p) { return (uint64_t)(uintptr_t)p; }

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
uint32_t fx_th_crc_of(const uint8_t *p, uint32_t n) { return crc(0u, p, n); }
uint32_t fx_th_crc_at(uint32_t c, uint64_t at, uint32_t n)
{
    const volatile uint8_t *p = fx_theme_memory(at, n);
    return p ? crc(c, p, n) : 0u;
}

/* ---- what can be changed now ---- */
int fx_th_ours(uint64_t table) { return fx_th_shown && table == fx_th_here(fx_th_shown->icon); }
uint32_t fx_th_trouble(void)
{
    if (!fx_theme_parts()) return PORT_THEME_WHY_CODE;
    if (!tables_good)
        tables_good = fx_th_crc_at(0u, fx_theme_stock(FX_THEME_ICONS), ICONS * fx_theme_camera.icon_bytes) == fx_theme_stock_crc(FX_THEME_ICONS) &&
                      fx_th_crc_at(0u, fx_theme_stock(FX_THEME_COLOURS), COLOURS * 4u) == fx_theme_stock_crc(FX_THEME_COLOURS) &&
                      fx_th_crc_at(0u, fx_theme_stock(FX_THEME_GRADIENTS), GRADIENTS * 4u) == fx_theme_stock_crc(FX_THEME_GRADIENTS) &&
                      fx_th_crc_at(fx_th_crc_at(0u, fx_theme_stock(FX_THEME_FONTS), FONTS * 8u), fx_theme_stock(FX_THEME_FONT_SIZES), FONTS * 4u) == fx_theme_stock_crc(FX_THEME_FONTS);
    if (!tables_good) return PORT_THEME_WHY_TABLES;
    const uint64_t now = fx_theme_now(FX_THEME_ICONS);
    return now == fx_theme_stock(FX_THEME_ICONS) || fx_th_ours(now) ? PORT_THEME_WHY_NONE : PORT_THEME_WHY_OTHER;
}

/* ---- memory ---- */
static void free_all(Look **list)
{
    while (*list) { Look *next = (*list)->before; fx_theme_free(*list); *list = next; }
}
static void collect(void)
{
    free_all(&trash);
    if (atomic_load(&motion.busy)) return;  /* A tick may still hold a retired look. */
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
    if (!fx_th_shown || fx_theme_now(FX_THEME_ICONS) != fx_theme_stock(FX_THEME_ICONS)) return;
    atomic_store(&motion.look, NULL);
    for (uint32_t i = 0u; i < changes; ++i)
        if (fx_theme_place_now(changed[i].place) == fx_th_here(changed[i].records)) fx_theme_place_use(changed[i].place, changed[i].screen);
    atomic_store(&picture.look, (Look *)0);
    fx_th_shown = old = trash = 0;
    changes = fx_th_copy_count = fx_th_copy_bytes = fx_th_font_count = 0u;
    font_home = size_home = 0u;
}
/* forgets the transaction. Frees nothing itself: this also runs when a module is taken down. */
void fx_th_drop(void)
{
    if (fx_th_tx.look) { fx_th_tx.look->before = trash; trash = fx_th_tx.look; }
    fx_th_tx.look = 0; fx_th_tx.number = 0u;
}
static void clean(void)                         /* the pieces of a dropped transaction that are not in its look */
{
    if (fx_th_tx.temporary) fx_theme_free(fx_th_tx.temporary);
    for (uint32_t i = 0u; i < fx_th_tx.screens; ++i) if (fx_th_tx.screen[i].fresh) fx_theme_free(fx_th_tx.screen[i].records);
    memset(&fx_th_tx, 0, sizeof fx_th_tx);
}
FxResult fx_th_refuse(FxServiceReply *a, FxResult e, uint32_t why) { fx_th_drop(); a->value[1] = why; return e; }

/* ---- changing ---- */
static int our_copy(uint32_t screen, uint64_t records)
{
    for (uint32_t i = 0u; i < fx_th_copy_count; ++i) if (fx_th_copies[i].screen == screen && fx_th_here(fx_th_copies[i].records) == records) return 1;
    return 0;
}
static void ask_flush(void) { barrier(); atomic_fetch_add(&flush_wanted, 2u); }
static void retire(Look *l) { l->flush = atomic_load(&flush_wanted); l->before = old; old = l; }
static void home_colours(void)
{
    if (!fx_th_shown || !fx_th_shown->has_colours) return;
    if (fx_theme_now(FX_THEME_COLOURS) == fx_th_here(fx_th_shown->colour))
        fx_theme_use(FX_THEME_COLOURS, fx_theme_stock(FX_THEME_COLOURS));
    if (fx_theme_now(FX_THEME_GRADIENTS) == fx_th_here(fx_th_shown->gradient))
        fx_theme_use(FX_THEME_GRADIENTS, fx_theme_stock(FX_THEME_GRADIENTS));
}
static void home_fonts(void)
{
    if (!fx_th_shown || !font_home || fx_theme_now(FX_THEME_FONTS) != fx_th_here(fx_th_shown->font)) return;
    fx_theme_use(FX_THEME_FONT_SIZES, size_home); barrier(); fx_theme_use(FX_THEME_FONTS, font_home);
}
/* screens back to the camera's list, except the places the next look changes as well */
static void home_places(const Look *next)
{
    for (uint32_t i = 0u; i < changes; ++i) {
        uint32_t stays = 0u;
        for (uint32_t k = 0u; next && k < next->places; ++k) stays |= next->place[k].place == changed[i].place;
        if (!stays && fx_theme_place_now(changed[i].place) == fx_th_here(changed[i].records)) fx_theme_place_use(changed[i].place, changed[i].screen);
    }
}
static void picture_off(void)
{
    if (atomic_exchange(&picture.look, (Look *)0)) atomic_store(&picture.wipe, 1u);
    atomic_store(&picture.on, 0u);
}
static void revert(void)
{
    if (!fx_th_shown) return;
    atomic_store(&motion.look, NULL);
    home_colours(); home_fonts(); home_places(0); changes = 0u;
    picture_off();
    if (fx_th_ours(fx_theme_now(FX_THEME_ICONS))) { barrier(); fx_theme_use(FX_THEME_ICONS, fx_theme_stock(FX_THEME_ICONS)); }
    ask_flush();
    retire(fx_th_shown); fx_th_shown = 0;
}

static int sane_fonts(uint64_t table, uint64_t sizes)
{
    if ((table & 7u) || (sizes & 3u) || !fx_theme_memory(table, FONTS * 8u) || !fx_theme_memory(sizes, FONTS * 4u)) return 0;
    for (uint32_t i = 0u; i < FONTS; ++i) {
        const uint64_t p = fx_th_get64(table + 8u * i);
        const uint32_t n = fx_th_get32(sizes + 4u * i);
        if (!n || n > fx_theme_camera.font_bytes_max || !fx_theme_memory(p, 4u) || fx_th_get32(p) != fx_theme_camera.font_magic) return 0;
    }
    return 1;
}
static void commit_fonts(Look *l)
{
    const int mine = fx_th_shown && font_home && fx_theme_now(FX_THEME_FONTS) == fx_th_here(fx_th_shown->font);
    const uint64_t table = mine ? font_home : fx_theme_now(FX_THEME_FONTS), sizes = mine ? size_home : fx_theme_now(FX_THEME_FONT_SIZES);
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < FONTS; ++i) any |= fx_th_tx.new_bytes[i];
    if (any && !sane_fonts(table, sizes)) { fx_th_tx.left |= PORT_THEME_LEFT_FONT_BAD; any = 0u; }
    if (!any) { home_fonts(); return; }
    for (uint32_t i = 0u; i < FONTS; ++i) {
        l->font[i] = fx_th_tx.new_bytes[i] ? fx_th_here(fx_th_tx.new_font[i]) : fx_th_get64(table + 8u * i);
        l->font_bytes[i] = fx_th_tx.new_bytes[i] ? fx_th_tx.new_bytes[i] : fx_th_get32(sizes + 4u * i);
    }
    font_home = table; size_home = sizes; l->has_fonts = 1u;
    barrier();
    /* sizes and table live at neighbouring variables; the sizes first, as a larger size is what must not be missed */
    fx_theme_use(FX_THEME_FONT_SIZES, fx_th_here(l->font_bytes)); barrier(); fx_theme_use(FX_THEME_FONTS, fx_th_here(l->font));
}
static void commit_places(Look *l)
{
    home_places(l);
    changes = 0u;
    for (uint32_t i = 0u; i < fx_th_tx.screens; ++i) {
        if (!fx_th_tx.screen[i].fresh) continue;
        fx_th_copies[fx_th_copy_count].screen = fx_th_tx.screen[i].screen; fx_th_copies[fx_th_copy_count].crc = fx_th_tx.screen[i].crc;
        fx_th_copies[fx_th_copy_count++].records = fx_th_tx.screen[i].records; fx_th_copy_bytes += fx_th_tx.screen[i].bytes;
        fx_th_tx.screen[i].fresh = 0u;
    }
    barrier();
    for (uint32_t i = 0u; i < l->places; ++i) {
        const ThemeChange *c = &l->place[i];
        const uint64_t now = fx_theme_place_now(c->place);
        if (now != c->screen && !our_copy(c->screen, now)) { fx_th_tx.left |= PORT_THEME_LEFT_LAYOUT_OTHER; continue; }
        fx_theme_place_use(c->place, fx_th_here(c->records));
        changed[changes++] = *c;
    }
}
static FxResult stage_motion(const PortThemeMotion *m, FxServiceReply *a)
{
    if (!(fx_theme_parts() & PORT_THEME_PART_MOTION)) return fx_th_refuse(a, FX_CAPABILITY, PORT_THEME_WHY_CODE);
    if (m->reserved || !m->count || m->count > PORT_THEME_MOTION_MAX || fx_th_tx.look->motion.count)
        return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    for (uint32_t i = 0u; i < m->count; ++i) {
        const PortThemeMotionItem *v = &m->item[i];
        if (v->slot >= COLOURS || !(fx_th_tx.colour_set[v->slot / 8u] & (1u << (v->slot % 8u))) ||
            v->duration < 16u || v->duration > 3000u || (v->flags & ~3u))
            return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        for (uint32_t j = 0u; j < i; ++j)
            if (m->item[j].slot == v->slot) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
    }
    fx_th_tx.look->motion = *m;
    return FX_OK;
}

static uint32_t interpolate(const PortThemeMotionItem *v, uint32_t target, uint64_t elapsed)
{
    const uint64_t d = v->duration;
    if (v->flags & PORT_THEME_MOTION_PULSE) {
        elapsed %= 2u * d;
        if (elapsed > d) elapsed = 2u * d - elapsed;
    } else if (elapsed >= d) return target;
    uint64_t t = elapsed, scale = d;
    if (v->flags & PORT_THEME_MOTION_SMOOTH) {
        t = elapsed * elapsed * (3u * d - 2u * elapsed);
        scale = d * d * d;
    }
    uint32_t rgba = 0u;
    for (uint32_t shift = 0u; shift < 32u; shift += 8u) {
        const uint32_t from = (v->from >> shift) & 255u, to = (target >> shift) & 255u;
        rgba |= (uint32_t)((from * (scale - t) + to * t + scale / 2u) / scale) << shift;
    }
    return rgba;
}

void fx_theme_tick(void)
{
    if (!atomic_load(&motion.look) || atomic_exchange(&motion.busy, 1u)) return;
    Look *l = atomic_load(&motion.look);
    /* Check the icon variable before dereferencing a possibly pre-restart heap address. */
    if (l && fx_theme_now(FX_THEME_ICONS) == fx_th_here(l) + offsetof(Look, room) &&
        fx_theme_now(FX_THEME_COLOURS) == fx_th_here(l->colour) && fx_theme_colours_usual()) {
        const uint64_t elapsed = fx_theme_ms() - l->start_ms;
        int done = 1;
        for (uint32_t i = 0u; i < l->motion.count; ++i) {
            const PortThemeMotionItem *v = &l->motion.item[i];
            if ((v->flags & PORT_THEME_MOTION_PULSE) || elapsed < v->duration) done = 0;
            __atomic_store_n(&l->colour[v->slot], interpolate(v, l->target[i], elapsed), __ATOMIC_RELAXED);
        }
        if (done) atomic_compare_exchange_strong(&motion.look, &l, NULL);
    }
    atomic_store(&motion.busy, 0u);
}

static FxResult commit(FxServiceReply *a)
{
    Look *l = fx_th_tx.look;
    if (fx_th_tx.kind || fx_th_tx.fonts_wanted) return fx_th_refuse(a, FX_STATE, PORT_THEME_WHY_NONE);
    if (l->png && !l->pixels) return fx_th_refuse(a, FX_STATE, PORT_THEME_WHY_PICTURE);
    const uint32_t why = fx_th_trouble(), can = fx_theme_parts();
    if (why) return fx_th_refuse(a, FX_STATE, why);
    if (l->motion.count && !(can & PORT_THEME_PART_MOTION)) return fx_th_refuse(a, FX_CAPABILITY, PORT_THEME_WHY_CODE);
    if (l->has_colours) {
        const uint64_t now = fx_theme_now(FX_THEME_COLOURS), gradients = fx_theme_now(FX_THEME_GRADIENTS);
        const int free = (now == fx_theme_stock(FX_THEME_COLOURS) && gradients == fx_theme_stock(FX_THEME_GRADIENTS)) ||
                         (fx_th_shown && now == fx_th_here(fx_th_shown->colour) && gradients == fx_th_here(fx_th_shown->gradient));
        if (!free || !(can & PORT_THEME_PART_COLOURS) || !fx_theme_colours_usual()) {
            if (l->motion.count) return fx_th_refuse(a, FX_STATE, PORT_THEME_WHY_OTHER);
            fx_th_tx.left |= PORT_THEME_LEFT_COLOURS; l->has_colours = 0u;
        }
    }
    atomic_store(&motion.look, NULL);
    for (uint32_t i = 0u; i < l->motion.count; ++i) {
        const PortThemeMotionItem *v = &l->motion.item[i];
        l->target[i] = l->colour[v->slot];
        l->colour[v->slot] = v->from;
    }
    barrier();
    if (l->has_colours) { fx_theme_use(FX_THEME_COLOURS, fx_th_here(l->colour)); fx_theme_use(FX_THEME_GRADIENTS, fx_th_here(l->gradient)); }
    else home_colours();
    commit_fonts(l);
    commit_places(l);
    if (l->pixels && !(can & PORT_THEME_PART_BACKGROUND)) { fx_th_tx.left |= PORT_THEME_LEFT_BACKGROUND; a->value[1] = PORT_THEME_WHY_CODE; l->pixels = 0; }
    picture_off();
    if (l->pixels) { atomic_store(&picture.wipe, 0u); atomic_store(&picture.look, l); }     /* idle until the table is in use */
    barrier();
    fx_theme_use(FX_THEME_ICONS, fx_th_here(l->icon));
    ask_flush();
    if (fx_th_shown) retire(fx_th_shown);
    fx_th_shown = l;
    if (l->motion.count) {
        l->start_ms = fx_theme_ms();
        atomic_store(&motion.look, l);
    }
    a->value[0] = fx_th_tx.left;
    fx_th_tx.look = 0; fx_th_tx.number = 0u;
    return FX_OK;
}


FxResult fx_theme_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    a->value[0] = a->value[1] = 0u;
    restarted();
    if (!fx_th_tx.number) clean();
    collect();
    if (op == PORT_THEME_QUERY || op == PORT_THEME_REVERT) {
        if (q->bytes) return FX_ARGUMENT;
        if (op == PORT_THEME_QUERY) return fx_th_query(a);
        fx_th_drop(); revert();
        return FX_OK;
    }
    if (op == PORT_THEME_BEGIN) {
        PortThemeBegin m;
        fx_th_drop(); clean(); collect();
        if (q->bytes != sizeof m) return FX_ARGUMENT;
        memcpy(&m, q->data, sizeof m);
        return fx_th_begin(&m, a);
    }
    uint64_t number;
    if (op < PORT_THEME_COLOURS || op > PORT_THEME_MOTION) return FX_ARGUMENT;
    if (q->bytes < sizeof number) return op == PORT_THEME_MOTION ? fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE) : FX_ARGUMENT;
    memcpy(&number, q->data, sizeof number);
    if (!fx_th_tx.number || number != fx_th_tx.number) return FX_STALE;
    if (fx_th_tx.kind && op != PORT_THEME_DATA && op != PORT_THEME_ABORT) return fx_th_refuse(a, op == PORT_THEME_COMMIT ? FX_STATE : FX_ARGUMENT, PORT_THEME_WHY_NONE);
#define MESSAGE(type) type m; if (q->bytes != sizeof m) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE); memcpy(&m, q->data, sizeof m)
    switch (op) {
    case PORT_THEME_COLOURS: return fx_th_colours(q, a);
    case PORT_THEME_MOTION: { MESSAGE(PortThemeMotion); return stage_motion(&m, a); }
    case PORT_THEME_FONTS: return fx_th_font_list(q, a);
    case PORT_THEME_ICON: { MESSAGE(PortThemeIcon); return fx_th_icon(owner, &m, a); }
    case PORT_THEME_LAYOUT: { MESSAGE(PortThemeLayout); return fx_th_layout(owner, &m, a); }
    case PORT_THEME_BACKGROUND: { MESSAGE(PortThemeBackground); return fx_th_background(owner, &m, a); }
    case PORT_THEME_FONT: { MESSAGE(PortThemeFont); return fx_th_font(owner, &m, a); }
    case PORT_THEME_DATA: {
        MESSAGE(PortThemeData);
        if (!fx_th_tx.kind || !m.piece.bytes) return fx_th_refuse(a, FX_ARGUMENT, PORT_THEME_WHY_NONE);
        const FxResult e = fx_th_more(owner, &m.piece, a);
        return e == FX_OK && fx_th_tx.got == fx_th_tx.bytes ? fx_th_arrived(a) : e; }
    case PORT_THEME_COMMIT: { MESSAGE(PortThemeEnd); return commit(a); }
    default: { MESSAGE(PortThemeEnd); fx_th_drop(); return FX_OK; }
    }
}
void fx_theme_stop(void) { fx_th_drop(); revert(); }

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
    return l && fx_theme_now(FX_THEME_ICONS) == fx_th_here(l->icon) ? l : 0;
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
        /* a picture was fx_th_here and is gone: black, as the menu's own backdrop would have been */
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
