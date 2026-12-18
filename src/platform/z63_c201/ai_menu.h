#ifndef FENESTRA_Z63_AI_MENU_H
#define FENESTRA_Z63_AI_MENU_H

#include "fenestra_native_menu.h"
#include <stdint.h>

struct FxZ63PortState;

enum {
    FX_Z63_AI_MODEL_PAGE = 0x7010u,
    FX_Z63_AI_ROW_ID = 0x7f80u,
    FX_Z63_AI_ROW_BASE = 0x7f81u,
    FX_Z63_AI_TEXT_ROW = 3359u,
    FX_Z63_AI_TEXT_TITLE,
    FX_Z63_AI_TEXT_STOCK,
    FX_Z63_AI_TEXT_OPT,
    FX_Z63_AI_TEXT_BIRD_V2,
    FX_Z63_AI_TEXT_BIRD_V3,
    FX_Z63_AI_TEXT_BIRD_V3_CAL,
    FX_Z63_AI_TEXT_BIRD_V4,
    FX_Z63_AI_TEXT_BACK,
    FX_Z63_AI_TEXT_END
};

#define FX_Z63_AI_EVENT_MAX 20u
#define FX_Z63_AI_ROWS_MAX 8u
#define FX_Z63_AI_SUBJECT_ROWS 7u

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[FX_Z63_AI_ROWS_MAX];
    uintptr_t events[FX_Z63_AI_ROWS_MAX];
    FxNativeEvent handlers[FX_Z63_AI_ROWS_MAX][FX_Z63_AI_EVENT_MAX];
    uint32_t base_count;
    uint32_t built;
} FxZ63AiStockPage;

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    uint8_t header[340];
    FxNativeRow rows[FX_Z63_AI_ROWS_MAX];
    uintptr_t events[FX_Z63_AI_ROWS_MAX];
    FxNativeEvent handlers[FX_Z63_AI_ROWS_MAX][FX_Z63_AI_EVENT_MAX];
    uintptr_t callbacks[5];
    uint32_t built;
} FxZ63AiModelPage;

typedef struct FxZ63AiMenu {
    FxZ63AiStockPage photo;
    FxZ63AiStockPage imenu;
    FxZ63AiStockPage video169;
    FxZ63AiStockPage video16a;
    FxZ63AiModelPage model;
    FxNativeEvent nav_template[FX_Z63_AI_EVENT_MAX];
    uint32_t nav_count;
    FxNativeRow row_donor;
    uint32_t donor_ready;
    struct FxZ63PortState *owner;
} FxZ63AiMenu;

FxNativePage *fx_z63_ai_menu_page(FxZ63AiMenu **slot,
                                  struct FxZ63PortState *owner,
                                  uint32_t page_id);

#endif
