/* camera.ui.theme v1 (port_ui_theme.h), the part that is the same on every camera: the transaction, checksums and
 * limits, the looks and their life, the order in which tables are switched, the picture behind the menus.
 *
 * It fits a camera whose interface finds these through variables or descriptors that can be changed while it runs:
 *   icons      a table with one entry for each icon, each with a PNG;
 *   colours    a table of 32-bit colours, and one for gradients;
 *   fonts      a table of 64-bit addresses and one of 32-bit lengths;
 *   screens    a list of elements of one size, each with two rectangles of 4 int16_t next to each other.
 * A Port adds the binding, places in the drawing code, and what the last section names. Tables and lists are named by
 * their 64-bit address in the camera; the service never makes one up. */
#ifndef FENESTRA_UI_THEME_H
#define FENESTRA_UI_THEME_H
#include "fenestra_platform.h"
#include "port_ui_theme.h"

FxResult fx_theme_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_theme_stop(void);
void fx_theme_tick(void);

/* ---- for the Port's places in the drawing code, all on the drawing tasks ---- */
void fx_theme_before_icon(void);             /* an icon is about to be drawn: empties the cache of decoded icons after a change */
/* The picture. TAB_COLUMN: the menu is about to draw its tab column, which it does on every full redraw and which no
 * other screen has. MENU_ENDS: a box over the whole screen begins another one. */
int fx_theme_picture_wanted(void);           /* 0: the two need not be called */
void fx_theme_tab_column(void);
void fx_theme_menu_ends(void);
int fx_theme_menu_shown(void);               /* 0: ERASED need not be called */
void fx_theme_erased(const int32_t rectangle[4]);     /* left, top, right, bottom of the screen were made transparent */
uint32_t fx_theme_tab_colour(void);          /* the palette number behind a tab tile, or 0: the camera's */

/* ---- from the Port ---- */
typedef struct {
    uint32_t icons, colours, gradients, fonts;        /* entries of the tables; at most 32 fonts */
    uint32_t icon_bytes;                     /* one entry of the icon table, a multiple of 8 */
    uint32_t record_bytes, rectangles_at;    /* one element of a screen */
    uint32_t font_magic, font_bytes_max;     /* a font file's first word, and its longest length */
    uint32_t font_room;                      /* entries the camera's font cache may get to */
    uint32_t width, height;                  /* the interface */
} FxThemeCamera;
extern const FxThemeCamera fx_theme_camera;

enum { FX_THEME_ICONS, FX_THEME_COLOURS, FX_THEME_GRADIENTS, FX_THEME_FONTS, FX_THEME_FONT_SIZES };
uint64_t fx_theme_stock(uint32_t table);     /* the camera's own table */
/* CRC-32 of the camera's own table, known when the Port is built; FONTS: the addresses, then the lengths */
uint32_t fx_theme_stock_crc(uint32_t table);
uint64_t fx_theme_now(uint32_t table);       /* the one its variable names now */
void fx_theme_use(uint32_t table, uint64_t at);
int fx_theme_colours_usual(void);            /* the camera draws with the kind of colours these tables have */
uint32_t fx_theme_parts(void);               /* PORT_THEME_PART_... whose places are there; 0 without the one for icons */
uint64_t fx_theme_ms(void);
/* the memory when all of it is ordinary and readable, else 0 */
const volatile uint8_t *fx_theme_memory(uint64_t at, uint64_t bytes);

const volatile uint8_t *fx_theme_icon_stock(uint32_t icon, uint32_t *mask);     /* the first 33 bytes of its PNG, or 0 */
void fx_theme_icon_entry(void *table, uint32_t icon, const uint8_t *png, uint32_t bytes);     /* in a copy of the table */

/* A screen is named by its list of elements, a place by what the contract calls so: something that names a screen. */
uint32_t fx_theme_screen_of(uint32_t place, uint32_t *elements);     /* 0: no such place */
int fx_theme_screen_known(uint32_t screen, uint32_t elements);
uint64_t fx_theme_place_now(uint32_t place);
void fx_theme_place_use(uint32_t place, uint64_t elements);

uint32_t fx_theme_fonts_cached(void);        /* entries of the camera's font cache; it is never emptied */
int fx_theme_font_cached(uint32_t slot, uint64_t font);

void *fx_theme_alloc(uint32_t bytes);
void fx_theme_free(void *block);
void fx_theme_icon_lock(void);               /* the lock of the camera's cache of decoded icons */
void fx_theme_icon_unlock(void);
void fx_theme_icon_flush(void);              /* empties it; locked */
void fx_theme_draw_png(const uint8_t *png, uint32_t bytes, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
#endif
