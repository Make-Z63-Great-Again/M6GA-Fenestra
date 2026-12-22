/* camera.ui.theme v1 on the Z6III C2.01; the service itself is src/services/ui_theme.c.
 *
 * The camera finds its icon table, palette, gradients and fonts through variables, and the element list of a screen
 * through a descriptor. Handlers in the drawing code
 *   - let the service empty the cache of decoded icons;
 *   - read the palette through its variable in the two functions that do not;
 *   - tell the service when the menu draws its tab column and which rectangles it erases. */
#include "services.h"
#include "firmware.h"
#include "services/ui_theme.h"
#include "z63_theme_profile.h"

#define ICON_VAR     UINT64_C(0xa0305f8c0)
#define ICON_TABLE   UINT64_C(0x43315698)
#define COLOUR_TYPE  UINT64_C(0xa0305f8d0)      /* 0: 32-bit colours */
#define COLOUR_VAR   UINT64_C(0xa0305f8d8)
#define COLOUR_TABLE UINT64_C(0x43aa8950)
#define GRADIENT_TYPE UINT64_C(0xa0305f900)     /* 0x2000 */
#define GRADIENT_VAR UINT64_C(0xa0305f908)
#define GRADIENT_TABLE UINT64_C(0x43aa9214)
#define FONT_VAR     UINT64_C(0xa0305f958)
#define FONT_SIZE_VAR UINT64_C(0xa0305f960)
#define FONT_TABLE   UINT64_C(0x42e99c88)
#define FONT_SIZES   UINT64_C(0x42e99d48)
#define FONT_CACHE   UINT64_C(0xa02fc0d80)      /* count, then 24 entries of 40 bytes from +0x10 */
#define ICON_LOCK    UINT64_C(0xa02fc1268)
#define DESCRIPTORS  UINT32_C(0x452a0000)       /* the screens' descriptors in the firmware file ... */
#define DESCRIPTORS_RAM UINT64_C(0x9bd613000)   /* ... and what to add for the ones the camera uses */
#define HIF_MAGIC    UINT32_C(0x01666968)       /* a font file */

enum {
    WIDTH = 720u, HEIGHT = 480u,
    TAB_COLUMN = 39u                            /* the palette number of the menu's tab column */
};
typedef struct { uint32_t flags, bytes; uint64_t reserved, png; } Icon;
_Static_assert(sizeof(Icon) == 24u, "the firmware's icon table");

const FxThemeCamera fx_theme_camera = {
    .icons = 6626u, .colours = 561u, .gradients = 48u, .fonts = 24u, .icon_bytes = (uint32_t)sizeof(Icon),
    .record_bytes = 68u, .rectangles_at = 0x18u, .font_magic = HIF_MAGIC, .font_bytes_max = 4u << 20, .font_room = 20u,
    .width = WIDTH, .height = HEIGHT};

extern void *fx_z63_theme_alloc(uint32_t bytes);
extern void fx_z63_theme_free(void *block);
extern void fx_z63_theme_lock(uint64_t lock);
extern void fx_z63_theme_unlock(uint64_t lock);
extern void fx_z63_theme_flush(void);
extern void fx_z63_theme_draw_icon(int32_t icon, int32_t x, int32_t y, int32_t w, int32_t h, uint64_t zero, void *what, void *out);

static uint64_t get64(uint64_t at) { return FW_AT(uint64_t, at); }
static void put64(uint64_t at, uint64_t v)
{
#if defined(__aarch64__)
    *(volatile uint64_t *)(uintptr_t)at = v;
#else
    *(volatile uint64_t *)(volatile void *)(uintptr_t)fx_test_view(at, 8u) = v;
#endif
}

/* ---- tables ---- */
static const struct { uint64_t variable, stock; } tables[] = {
    [FX_THEME_ICONS] = {ICON_VAR, ICON_TABLE}, [FX_THEME_COLOURS] = {COLOUR_VAR, COLOUR_TABLE}, [FX_THEME_GRADIENTS] = {GRADIENT_VAR, GRADIENT_TABLE},
    [FX_THEME_FONTS] = {FONT_VAR, FONT_TABLE}, [FX_THEME_FONT_SIZES] = {FONT_SIZE_VAR, FONT_SIZES},
};
uint64_t fx_theme_stock(uint32_t table) { return tables[table].stock; }
uint32_t fx_theme_stock_crc(uint32_t table)
{
    return table == FX_THEME_ICONS ? THEME_ICON_CRC : table == FX_THEME_COLOURS ? THEME_COLOUR_CRC : table == FX_THEME_GRADIENTS ? THEME_GRADIENT_CRC : THEME_FONT_CRC;
}
uint64_t fx_theme_now(uint32_t table) { return get64(tables[table].variable); }
void fx_theme_use(uint32_t table, uint64_t at) { put64(tables[table].variable, at); }
int fx_theme_colours_usual(void) { return !FW_AT(uint32_t, COLOUR_TYPE) && FW_AT(uint32_t, GRADIENT_TYPE) == 0x2000u; }
const volatile uint8_t *fx_theme_memory(uint64_t at, uint64_t bytes) { return fw_view(at, bytes); }

static const struct { uint32_t part; uint64_t at; uint32_t stock; } sites[] = {
    {PORT_THEME_PART_ICONS, UINT64_C(0x402f9350), UINT32_C(0xd106c3ff)},
    {PORT_THEME_PART_COLOURS, UINT64_C(0x406c89ac), UINT32_C(0xd2912a08)},
    {PORT_THEME_PART_COLOURS, UINT64_C(0x406c89c4), UINT32_C(0xd2912a08)},
    {PORT_THEME_PART_BACKGROUND, UINT64_C(0x403310ec), UINT32_C(0xd10103ff)},
    {PORT_THEME_PART_BACKGROUND, UINT64_C(0x40336590), UINT32_C(0xa9434ff4)},
    {PORT_THEME_PART_BACKGROUND, UINT64_C(0x4032c7a0), UINT32_C(0x9400351c)},
    {PORT_THEME_PART_BACKGROUND, UINT64_C(0x4032c7f0), UINT32_C(0x94003508)},
};
uint32_t fx_theme_parts(void)
{
    uint32_t p = 31u;
    for (uint32_t i = 0u; i < sizeof sites / sizeof *sites; ++i) if (fw_route(sites[i].at, sites[i].stock)) p &= ~sites[i].part;
    return p & PORT_THEME_PART_ICONS ? p : 0u;                /* without the flush no change would be seen whole */
}

const volatile uint8_t *fx_theme_icon_stock(uint32_t icon, uint32_t *mask)
{
    const uint64_t entry = ICON_TABLE + icon * sizeof(Icon);
    *mask = FW_AT(uint32_t, entry) >> 8 & 1u;
    return fw_view(get64(entry + 16u), 33u);
}
void fx_theme_icon_entry(void *table, uint32_t icon, const uint8_t *png, uint32_t bytes)
{
    Icon *i = (Icon *)table + icon;
    i->bytes = bytes; i->png = (uint64_t)(uintptr_t)png;
}

/* ---- screens: a place is the address of a descriptor in the firmware file ---- */
uint32_t fx_theme_screen_of(uint32_t place, uint32_t *elements)
{
    uint32_t lo = 0u, hi = THEME_PLACES;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2u, at = DESCRIPTORS + 8u * theme_place[mid].at;
        if (at == place) { *elements = theme_screen[theme_place[mid].screen].elements; return theme_screen[theme_place[mid].screen].at; }
        if (at < place) lo = mid + 1u; else hi = mid;
    }
    return 0u;
}
int fx_theme_screen_known(uint32_t screen, uint32_t elements)
{
    for (uint32_t i = 0u; i < THEME_SCREENS; ++i) if (theme_screen[i].at == screen && theme_screen[i].elements == elements) return 1;
    return 0;
}
uint64_t fx_theme_place_now(uint32_t place) { return get64(place + DESCRIPTORS_RAM); }
void fx_theme_place_use(uint32_t place, uint64_t elements) { put64(place + DESCRIPTORS_RAM, elements); }

/* ---- the font cache ---- */
uint32_t fx_theme_fonts_cached(void) { return FW_AT(uint32_t, FONT_CACHE); }
int fx_theme_font_cached(uint32_t slot, uint64_t font)
{
    const uint32_t n = FW_AT(uint32_t, FONT_CACHE);
    for (uint32_t i = 0u; font && i < n && i < 24u; ++i) {
        const uint64_t e = FONT_CACHE + 0x10u + 40u * i;
        if (get64(e) && FW_AT(uint32_t, e + 8u) == slot && get64(e + 16u) == font) return 1;
    }
    return 0;
}

/* ---- memory and drawing ---- */
void *fx_theme_alloc(uint32_t bytes) { return fx_z63_theme_alloc(bytes); }
void fx_theme_free(void *block) { fx_z63_theme_free(block); }
void fx_theme_icon_lock(void) { fx_z63_theme_lock(ICON_LOCK); }
void fx_theme_icon_unlock(void) { fx_z63_theme_unlock(ICON_LOCK); }
void fx_theme_icon_flush(void) { fx_z63_theme_flush(); }
void fx_theme_draw_png(const uint8_t *png, uint32_t bytes, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint64_t what[8] = {(uint64_t)(uintptr_t)png, bytes | UINT64_C(0xffffffff00000000)}, out[2] = {0};    /* its colours as they are, no crop */
    fx_z63_theme_draw_icon(-1, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h, 0u, what, out);
}

typedef struct { uint64_t x[9], lr; } Frame;
void fx_z63_theme_draw(Frame *f) { (void)f; fx_theme_before_icon(); }

static uint64_t box(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) { return x0 | y0 << 16 | (uint64_t)(x1 | y1 << 16) << 32; }
/* A filled box is about to be drawn; x0: its element. */
void fx_z63_theme_box(Frame *f)
{
    if (!fx_theme_picture_wanted() || !FW_AT(uint8_t, f->x[0] + 0x3cu)) return;       /* +0x3c: it needs drawing */
    const uint64_t where = get64(f->x[0] + 0x10u);
    if (where == box(0u, 0u, WIDTH, HEIGHT)) { fx_theme_menu_ends(); return; }
    if (FW_AT(uint32_t, f->x[0] + 0x2cu) || FW_AT(uint32_t, f->x[0] + 0x30u) != TAB_COLUMN || where != box(0u, 0u, 72u, HEIGHT)) return;
    fx_theme_tab_column();
}
/* A rectangle was made transparent. */
void fx_z63_theme_erased(uint64_t rectangle, uint64_t surface, uint32_t size)
{
    if (!fx_theme_menu_shown() || !(size & 0xffffu) || !(size >> 16)) return;
    if (FW_AT(uint16_t, surface) != WIDTH || FW_AT(uint16_t, surface + 2u) != HEIGHT) return;       /* another surface */
    int32_t r[4];
    for (uint32_t i = 0u; i < 4u; ++i) r[i] = FW_AT(int16_t, rectangle + 2u * i);
    fx_theme_erased(r);
}
/* the colour behind a tab tile (w0 kind, w2 number): colour 0 becomes the look's */
void fx_z63_theme_tile(Frame *f)
{
    if ((uint32_t)f->x[0] || (uint32_t)f->x[2]) return;
    const uint32_t colour = fx_theme_tab_colour();
    if (colour) f->x[2] = colour;
}

const FxZ63ModuleService fx_z63_ui_theme_service = {.call = fx_theme_call, .stop = fx_theme_stop};
