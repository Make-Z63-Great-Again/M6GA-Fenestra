#ifndef FENESTRA_Z63_UI_THEME_INTERNAL_H
#define FENESTRA_Z63_UI_THEME_INTERNAL_H
#include "ui_theme.h"
#include "fenestra_memory.h"
#include <stdatomic.h>
#include <stddef.h>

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
    STRIPE = 65535u, WORK = 1024u + STRIPE
};

typedef struct { uint32_t place, screen; uint8_t *records; } ThemeChange;
typedef struct Look {
    struct Look *before;
    uint32_t key, places, tab, png_bytes, has_colours, has_fonts, planned, used, flush;
    char name[40];
    uint8_t *png, *pixels, *work;
    ThemeChange place[PLACES_MAX];
    uint8_t *icon;
    uint64_t *font;
    uint32_t *colour, *gradient, *font_bytes;
    PortThemeMotion motion;
    uint32_t target[PORT_THEME_MOTION_MAX];
    uint64_t start_ms;
    uint8_t *data;
    uint64_t room[];
} Look;

typedef struct {
    uint64_t number;
    Look *look;
    uint8_t *colour_set;
    uint32_t left, tab_known, fonts_known, fonts_wanted, screens;
    PortThemeFonts fonts;
    uint32_t new_bytes[FONTS_MAX];
    uint8_t *new_font[FONTS_MAX];
    struct { uint32_t screen, crc, bytes; uint8_t *records; uint32_t fresh; } screen[SCREENS_MAX];
    uint32_t kind, index, bytes, got, crc;
    uint8_t *to, *temporary;
    PortThemeLayout layout;
} ThemeTx;

typedef struct { uint32_t screen, crc; uint8_t *records; } ThemeCopy;
typedef struct { uint32_t crc, bytes; uint8_t *data; } ThemeFont;

extern Look *fx_th_shown;
extern ThemeCopy fx_th_copies[SCREENS_MAX];
extern uint32_t fx_th_copy_count, fx_th_copy_bytes;
extern ThemeFont fx_th_fonts[FONTS_KEPT];
extern uint32_t fx_th_font_count;
extern ThemeTx fx_th_tx;

uint64_t fx_th_get64(uint64_t at);
uint32_t fx_th_get32(uint64_t at);
uint64_t fx_th_here(const void *p);
uint32_t fx_th_crc_of(const uint8_t *p, uint32_t n);
uint32_t fx_th_crc_at(uint32_t c, uint64_t at, uint32_t n);
int fx_th_ours(uint64_t table);
uint32_t fx_th_trouble(void);
void fx_th_drop(void);
FxResult fx_th_refuse(FxServiceReply *a, FxResult e, uint32_t why);

FxResult fx_th_begin(const PortThemeBegin *b, FxServiceReply *a);
FxResult fx_th_arrived(FxServiceReply *a);
FxResult fx_th_more(FxPlatformOwner *owner, const PortThemePiece *p, FxServiceReply *a);
FxResult fx_th_icon(FxPlatformOwner *owner, const PortThemeIcon *m, FxServiceReply *a);
FxResult fx_th_background(FxPlatformOwner *owner, const PortThemeBackground *m, FxServiceReply *a);
FxResult fx_th_layout(FxPlatformOwner *owner, const PortThemeLayout *m, FxServiceReply *a);
FxResult fx_th_font_list(const FxServiceRequest *q, FxServiceReply *a);
FxResult fx_th_font(FxPlatformOwner *owner, const PortThemeFont *m, FxServiceReply *a);
FxResult fx_th_colours(const FxServiceRequest *q, FxServiceReply *a);
FxResult fx_th_query(FxServiceReply *a);

#endif
