/* PIE-safe native Photo menu page projection for Nikon Z6III C2.01:
 *   - Page 43 (0x2B): Image quality / area entry (+ uncropped RAW row)
 *   - Page 44 (0x2C): Image area (stock FX/DX/4:3/1:1/16:9 + optional 2.39:1 & 65:24)
 *   - Page 45 (0x2D): Tone mode (SDR entry redirected to SDR JPEG/HEIF submenu)
 *   - Page 0x700D:    SDR submenu (JPEG / HEIF selection)
 *
 * Menu-place mapping (matching z63_ext_abi.h):
 *   FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE (14) -> FX_Z63_PHOTO_IMAGE_PAGE (43)
 *   FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA  (15) -> FX_Z63_PHOTO_AREA_PAGE  (44)
 *   FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE  (16) -> FX_Z63_PHOTO_TONE_PAGE  (45)
 *
 * Zero legacy item51 coupling; all policy and actions flow through
 * FxZ63PhotoNativeCallbacks with safe no-op/stock-fallback defaults. */
#ifndef FENESTRA_Z63_PHOTO_NATIVE_PAGES_H
#define FENESTRA_Z63_PHOTO_NATIVE_PAGES_H

#include "fenestra_native_menu.h"
#include "photo_native_pages_addrs.h"
#include <stdint.h>

#define FX_Z63_PHOTO_IMAGE_PAGE       Z63_PNP_PAGE_IMAGE_ID
#define FX_Z63_PHOTO_AREA_PAGE        Z63_PNP_PAGE_AREA_ID
#define FX_Z63_PHOTO_TONE_PAGE        Z63_PNP_PAGE_TONE_ID
#define FX_Z63_PHOTO_SDR_PAGE         Z63_PNP_PAGE_SDR_ID
#define FX_Z63_PHOTO_HANDLER_EVENTS   18u

#define FX_Z63_PHOTO_AREA_239_ROW_ID  Z63_PNP_ROW_AREA_239_ID
#define FX_Z63_PHOTO_AREA_6524_ROW_ID Z63_PNP_ROW_AREA_6524_ID
#define FX_Z63_PHOTO_RAW_ROW_ID       Z63_PNP_ROW_RAW_ID
#define FX_Z63_PHOTO_SDR_JPEG_ROW_ID  Z63_PNP_ROW_SDR_JPEG_ID
#define FX_Z63_PHOTO_SDR_HEIF_ROW_ID  Z63_PNP_ROW_SDR_HEIF_ID
#define FX_Z63_PHOTO_SDR_ULTRA_ROW_ID Z63_PNP_ROW_SDR_ULTRA_ID

/* Photo area selector values (matching port_photo_tools.h). */
enum {
    FX_Z63_PNP_AREA_FX   = 0u,
    FX_Z63_PNP_AREA_DX   = 1u,
    FX_Z63_PNP_AREA_43   = 2u, /* retired stock slot */
    FX_Z63_PNP_AREA_239  = 3u,
    FX_Z63_PNP_AREA_169  = 4u,
    FX_Z63_PNP_AREA_6524 = 6u,
    FX_Z63_PNP_AREA_11   = 8u,
};

/* Action IDs delegated to photo_tools plugin (matching 57fe7261). */
enum {
    FX_Z63_PNP_ACT_SDR_JPEG   = 1u,
    FX_Z63_PNP_ACT_SDR_HEIF   = 2u,
    FX_Z63_PNP_ACT_AREA_FX    = 3u,
    FX_Z63_PNP_ACT_AREA_DX    = 4u,
    FX_Z63_PNP_ACT_AREA_16_9  = 5u,
    FX_Z63_PNP_ACT_AREA_1_1   = 6u,
    FX_Z63_PNP_ACT_RAW_TOGGLE = 7u,
    FX_Z63_PNP_ACT_RESTORE    = 8u,
    FX_Z63_PNP_ACT_WIDE_239   = 9u,
    FX_Z63_PNP_ACT_WIDE_6524  = 10u,
    FX_Z63_PNP_ACT_AREA_ENTER = 11u,
    FX_Z63_PNP_ACT_SDR_ULTRA  = 13u,
};

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[3];
    uintptr_t events[3];
    FxNativeEvent handlers[1][FX_Z63_PHOTO_HANDLER_EVENTS];
} FxZ63PhotoImageAreaMenu;

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[7];
    uintptr_t events[7];
    FxNativeEvent handlers[7][FX_Z63_PHOTO_HANDLER_EVENTS];
    uintptr_t callbacks[5];
} FxZ63PhotoAreaMenu;

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    uint64_t tail[2]; /* Preserve C2.01's 80-byte descriptor on the stock Tone page. */
    FxNativeRow rows[2];
    uintptr_t events[2];
    FxNativeEvent handlers[1][FX_Z63_PHOTO_HANDLER_EVENTS];
} FxZ63PhotoToneMenu;

/* Text IDs supplied by caller (e.g., allocated inside Z63_TEXT_BASE bank so
 * they never collide with existing menu2/list slots). Legacy 57fe7261 IDs were
 * SDR_MODE=3351, SDR_TITLE=3352, SDR_JPEG=3353, SDR_HEIF=3354, 4:3=3355,
 * 2.39:1=3356, 65:24/XPAN=3357, RAW_UNCROP=3358. */
typedef struct {
    uint32_t raw_text;
    uint32_t text_43;
    uint32_t text_239;
    uint32_t text_6524;
    uint32_t sdr_row_text;
    uint32_t sdr_title_text;
    uint32_t sdr_jpeg_text;
    uint32_t sdr_heif_text;
    uint32_t enable_wide_rows;  /* 1 adds 2.39:1 & 65:24 rows (Route B). */
    uint32_t remap_43_label;    /* 1 replaces row[2] label with text_43; 0 keeps stock. */
    uintptr_t page_close_cb;    /* 0 defaults to Z63_PNP_PAGE_CLOSE_CB. */
    const FxNativeEvent *nav_events; /* Required compact Port navigation table. */
} FxZ63PhotoNativeConfig;

/* Optional callbacks decoupling Photo native menus from plugin/feature state.
 * Every field may be NULL (safe no-op / fail-closed stock fallback). */
typedef struct {
    int (*menu_allowed)(void *owner);
    int (*sdr_menu_allowed)(void *owner);
    int (*menu_action)(uint32_t action);
    uint32_t (*stock_enter)(FxNativePage *page);
    uintptr_t noop_cb;
} FxZ63PhotoNativeCallbacks;

/* Pure layout builders (reusable and host-unit-testable). */
FxResult fx_z63_photo_image_area_layout(
    FxZ63PhotoImageAreaMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_alert_handlers,
    const uintptr_t *stock_callbacks, uint32_t raw_text, uint32_t raw_row);

FxResult fx_z63_photo_area_layout(
    FxZ63PhotoAreaMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_handlers,
    const uintptr_t *stock_callbacks, uint32_t text_43, uint32_t text_239,
    uint32_t text_6524, uint32_t enable_wide_rows, uint32_t remap_43_label);

FxResult fx_z63_photo_tone_layout(
    FxZ63PhotoToneMenu *out, const FxNativePage *stock_page,
    const FxNativeDescriptor *stock_desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events, const FxNativeEvent *stock_sdr_handlers,
    uint32_t sdr_text, uint32_t sdr_page);

/* Lifecycle & page-override registration. */
int fx_z63_photo_native_init(const FxZ63PhotoNativeConfig *cfg,
                             const FxZ63PhotoNativeCallbacks *cbs);
void fx_z63_photo_native_set_callbacks(const FxZ63PhotoNativeCallbacks *cbs);
void fx_z63_photo_sdr_bind(FxZ63PhotoNativeConfig *cfg, FxZ63PhotoNativeCallbacks *cbs);
void fx_z63_photo_sdr_refresh(FxNativePage *page);
void fx_z63_photo_native_set_active(int active);
void fx_z63_photo_native_stop(void);
int fx_z63_photo_native_installed(void);
FxNativePage *fx_z63_photo_native_project(void *owner, uint32_t page_id);

/* Place-ID -> native Photo page-ID helper (returns 0 if not a photo place). */
uint32_t fx_z63_photo_native_place_to_page(uint32_t place);

/* Action & helper entrypoints. */
uint64_t fx_z63_photo_area_item(uint32_t setting);
uint32_t fx_z63_photo_area_enter(void *handle);
uint32_t fx_z63_photo_sdr_open(void *context);
uint32_t fx_z63_photo_select_jpeg(void *context);
uint32_t fx_z63_photo_select_heif(void *context);

#endif
