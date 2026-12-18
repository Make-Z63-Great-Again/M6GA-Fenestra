#ifndef FENESTRA_Z63_PHOTO_MENU_H
#define FENESTRA_Z63_PHOTO_MENU_H

#include "fenestra_native_menu.h"
#include <stdint.h>

#define FX_Z63_PHOTO_IMAGE_PAGE 43u
#define FX_Z63_PHOTO_AREA_PAGE 44u
#define FX_Z63_PHOTO_TONE_PAGE 45u
#define FX_Z63_PHOTO_SDR_PAGE 0x700Du
#define FX_Z63_PHOTO_HANDLER_EVENTS 18u

#define FX_Z63_PHOTO_AREA_43_ROW_ID 0x2c59u
#define FX_Z63_PHOTO_AREA_239_ROW_ID 0x7f70u
#define FX_Z63_PHOTO_AREA_6524_ROW_ID 0x7f71u
#define FX_Z63_PHOTO_RAW_ROW_ID 0x7f72u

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
    FxNativeRow rows[2];
    uintptr_t events[2];
    FxNativeEvent handlers[1][FX_Z63_PHOTO_HANDLER_EVENTS];
} FxZ63PhotoToneMenu;

FxResult fx_z63_photo_image_area_layout(
    FxZ63PhotoImageAreaMenu *, const FxNativePage *, const FxNativeDescriptor *,
    const FxNativeRow *, const uintptr_t *, const FxNativeEvent *, const uintptr_t *,
    uint32_t raw_text, uint32_t raw_row);
FxResult fx_z63_photo_area_layout(
    FxZ63PhotoAreaMenu *, const FxNativePage *, const FxNativeDescriptor *,
    const FxNativeRow *, const uintptr_t *, const FxNativeEvent *, const uintptr_t *,
    uint32_t text_43, uint32_t text_239, uint32_t text_xpan);
FxResult fx_z63_photo_tone_layout(
    FxZ63PhotoToneMenu *, const FxNativePage *, const FxNativeDescriptor *,
    const FxNativeRow *, const uintptr_t *, const FxNativeEvent *,
    uint32_t sdr_text, uint32_t sdr_page);

uint64_t fx_z63_photo_area_item(uint32_t setting);
uint32_t fx_z63_photo_area_enter(void *);
uint32_t fx_z63_photo_sdr_open(void *);
uint32_t fx_z63_photo_select_jpeg(void *);
uint32_t fx_z63_photo_select_heif(void *);

#endif
