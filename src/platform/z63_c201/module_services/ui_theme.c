/* camera.ui.theme v1 on Z6III C2.01; core logic in core/ui_theme*.c. */
#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "ui_theme.h"
#include "z63_theme_profile.h"

#define HIF_MAGIC UINT32_C(0x01666968)
enum { WIDTH = 720u, HEIGHT = 480u, TAB_COLUMN = 39u };
typedef struct { uint32_t flags, bytes; uint64_t reserved, png; } Icon;
_Static_assert(sizeof(Icon) == 24u, "the firmware's icon table");

const FxThemeCamera fx_theme_camera = {
    .icons = 6626u, .colours = 561u, .gradients = 48u, .fonts = 24u, .icon_bytes = (uint32_t)sizeof(Icon),
    .record_bytes = 68u, .rectangles_at = 0x18u, .font_magic = HIF_MAGIC, .font_bytes_max = 4u << 20, .font_room = 20u,
    .width = WIDTH, .height = HEIGHT
};

static uint64_t get64(uint64_t at) { return FW_AT(uint64_t, at); }
static void put64(uint64_t at, uint64_t v)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    *(volatile uint64_t *)(uintptr_t)at = v;
#else
    const volatile uint8_t *p = fx_test_view(at, 8u);
    if (p) *(volatile uint64_t *)(uintptr_t)p = v;
#endif
}

static const struct { uint64_t variable, stock; } tables[] = {
    [FX_THEME_ICONS] = {Z63_THEME_ICON_VAR, Z63_THEME_ICON_TABLE},
    [FX_THEME_COLOURS] = {Z63_THEME_COLOUR_VAR, Z63_THEME_COLOUR_TABLE},
    [FX_THEME_GRADIENTS] = {Z63_THEME_GRADIENT_VAR, Z63_THEME_GRADIENT_TABLE},
    [FX_THEME_FONTS] = {Z63_THEME_FONT_VAR, Z63_THEME_FONT_TABLE},
    [FX_THEME_FONT_SIZES] = {Z63_THEME_FONT_SIZE_VAR, Z63_THEME_FONT_SIZES},
};
uint64_t fx_theme_stock(uint32_t table) { return tables[table].stock; }
uint32_t fx_theme_stock_crc(uint32_t table)
{
    return table == FX_THEME_ICONS ? THEME_ICON_CRC :
           table == FX_THEME_COLOURS ? THEME_COLOUR_CRC :
           table == FX_THEME_GRADIENTS ? THEME_GRADIENT_CRC : THEME_FONT_CRC;
}
uint64_t fx_theme_now(uint32_t table) { return get64(tables[table].variable); }
void fx_theme_use(uint32_t table, uint64_t at) { put64(tables[table].variable, at); }
int fx_theme_colours_usual(void)
{
    return !FW_AT(uint32_t, Z63_THEME_COLOUR_TYPE) && FW_AT(uint32_t, Z63_THEME_GRADIENT_TYPE) == 0x2000u;
}
const volatile uint8_t *fx_theme_memory(uint64_t at, uint64_t bytes) { return fw_view(at, bytes); }

static const struct { uint32_t part; uint64_t at; uint32_t stock; } sites[] = {
    {PORT_THEME_PART_ICONS, Z63_THEME_DRAW_SITE, Z63_THEME_DRAW_STOCK},
    {PORT_THEME_PART_COLOURS, Z63_THEME_COLOUR_SITE, Z63_THEME_COLOUR_STOCK},
    {PORT_THEME_PART_COLOURS, Z63_THEME_FADED_SITE, Z63_THEME_FADED_STOCK},
    {PORT_THEME_PART_BACKGROUND, Z63_THEME_BOX_SITE, Z63_THEME_BOX_STOCK},
    {PORT_THEME_PART_BACKGROUND, Z63_THEME_ERASE_SITE, Z63_THEME_ERASE_STOCK},
    {PORT_THEME_PART_BACKGROUND, Z63_THEME_TILE0_SITE, Z63_THEME_TILE0_STOCK},
    {PORT_THEME_PART_BACKGROUND, Z63_THEME_TILE1_SITE, Z63_THEME_TILE1_STOCK},
};
uint32_t fx_theme_parts(void)
{
    uint32_t p = 31u;
    for (uint32_t i = 0u; i < sizeof sites / sizeof *sites; ++i)
        if (fw_route(sites[i].at, sites[i].stock)) p &= ~sites[i].part;
    if (p & PORT_THEME_PART_COLOURS) p |= PORT_THEME_PART_MOTION;
    return (p & PORT_THEME_PART_ICONS) ? p : 0u;
}

uint64_t fx_theme_ms(void) { return fw_ticks() * 1000u / fw_rate(); }

const volatile uint8_t *fx_theme_icon_stock(uint32_t icon, uint32_t *mask)
{
    const uint64_t entry = Z63_THEME_ICON_TABLE + (uint64_t)icon * sizeof(Icon);
    *mask = (FW_AT(uint32_t, entry) >> 8) & 1u;
    return fw_view(get64(entry + 16u), 33u);
}
void fx_theme_icon_entry(void *table, uint32_t icon, const uint8_t *png, uint32_t bytes)
{
    Icon *i = (Icon *)table + icon;
    i->bytes = bytes; i->png = (uint64_t)(uintptr_t)png;
}

uint32_t fx_theme_screen_of(uint32_t place, uint32_t *elements)
{
    uint32_t lo = 0u, hi = THEME_PLACES;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2u, at = Z63_THEME_DESCRIPTORS + 8u * theme_place[mid].at;
        if (at == place) {
            *elements = theme_screen[theme_place[mid].screen].elements;
            return theme_screen[theme_place[mid].screen].at;
        }
        if (at < place) lo = mid + 1u; else hi = mid;
    }
    return 0u;
}
int fx_theme_screen_known(uint32_t screen, uint32_t elements)
{
    for (uint32_t i = 0u; i < THEME_SCREENS; ++i)
        if (theme_screen[i].at == screen && theme_screen[i].elements == elements) return 1;
    return 0;
}
uint64_t fx_theme_place_now(uint32_t place) { return get64((uint64_t)place + Z63_THEME_DESCRIPTORS_RAM); }
void fx_theme_place_use(uint32_t place, uint64_t elements) { put64((uint64_t)place + Z63_THEME_DESCRIPTORS_RAM, elements); }

uint32_t fx_theme_fonts_cached(void) { return FW_AT(uint32_t, Z63_THEME_FONT_CACHE); }
int fx_theme_font_cached(uint32_t slot, uint64_t font)
{
    const uint32_t n = FW_AT(uint32_t, Z63_THEME_FONT_CACHE);
    for (uint32_t i = 0u; font && i < n && i < 24u; ++i) {
        const uint64_t e = Z63_THEME_FONT_CACHE + 0x10u + 40u * i;
        if (get64(e) && FW_AT(uint32_t, e + 8u) == slot && get64(e + 16u) == font) return 1;
    }
    return 0;
}

void *fx_theme_alloc(uint32_t bytes)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((void *(*)(uint32_t))(uintptr_t)Z63_THEME_ALLOC)(bytes);
#else
    (void)bytes;
    return 0;
#endif
}
void fx_theme_free(void *block)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(void *))(uintptr_t)Z63_THEME_FREE)(block);
#else
    (void)block;
#endif
}
void fx_theme_icon_lock(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(uint64_t))(uintptr_t)Z63_THEME_LOCK)(Z63_THEME_ICON_LOCK);
#endif
}
void fx_theme_icon_unlock(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(uint64_t))(uintptr_t)Z63_THEME_UNLOCK)(Z63_THEME_ICON_LOCK);
#endif
}
void fx_theme_icon_flush(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(void))(uintptr_t)Z63_THEME_FLUSH)();
#endif
}
void fx_theme_draw_png(const uint8_t *png, uint32_t bytes, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    uint64_t what[8] = {(uint64_t)(uintptr_t)png, (uint64_t)bytes | UINT64_C(0xffffffff00000000)}, out[2] = {0};
    ((void (*)(int32_t, int32_t, int32_t, int32_t, int32_t, uint64_t, void *, void *))(uintptr_t)Z63_THEME_DRAW_ICON)(
        -1, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h, 0u, what, out);
#else
    (void)png; (void)bytes; (void)x; (void)y; (void)w; (void)h;
#endif
}

typedef struct { uint64_t x[9], lr; } Frame;
void fx_z63_theme_draw(Frame *f) { (void)f; fx_theme_before_icon(); }

static uint64_t box(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
    return x0 | (y0 << 16) | ((uint64_t)(x1 | (y1 << 16)) << 32);
}
void fx_z63_theme_box(Frame *f)
{
    if (!fx_theme_picture_wanted() || !FW_AT(uint8_t, f->x[0] + 0x3cu)) return;
    const uint64_t where = get64(f->x[0] + 0x10u);
    if (where == box(0u, 0u, WIDTH, HEIGHT)) { fx_theme_menu_ends(); return; }
    if (FW_AT(uint32_t, f->x[0] + 0x2cu) || FW_AT(uint32_t, f->x[0] + 0x30u) != TAB_COLUMN ||
        where != box(0u, 0u, 72u, HEIGHT)) return;
    fx_theme_tab_column();
}
void fx_z63_theme_erased(uint64_t rectangle, uint64_t surface, uint32_t size)
{
    if (!fx_theme_menu_shown() || !(size & 0xffffu) || !(size >> 16)) return;
    if (FW_AT(uint16_t, surface) != WIDTH || FW_AT(uint16_t, surface + 2u) != HEIGHT) return;
    int32_t r[4];
    for (uint32_t i = 0u; i < 4u; ++i) r[i] = FW_AT(int16_t, rectangle + 2u * i);
    fx_theme_erased(r);
}
void fx_z63_theme_tile(Frame *f)
{
    if ((uint32_t)f->x[0] || (uint32_t)f->x[2]) return;
    const uint32_t colour = fx_theme_tab_colour();
    if (colour) f->x[2] = colour;
}

const FxZ63ModuleService fx_z63_ui_theme_service = {.call = fx_theme_call, .stop = fx_theme_stop};
