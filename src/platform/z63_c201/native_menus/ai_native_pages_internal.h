/* Internal declarations shared between ai_native_pages.c and ai_native_pages_build.c.
 * Zero raw firmware hex addresses live here (addresses stay in ai_native_pages_addrs.h). */
#ifndef FENESTRA_Z63_AI_NATIVE_PAGES_INTERNAL_H
#define FENESTRA_Z63_AI_NATIVE_PAGES_INTERNAL_H

#include "ai_native_pages.h"

#define FXI_AI_HIDDEN __attribute__((visibility("hidden")))

enum {
    AI_KIND_PHOTO = 0u,
    AI_KIND_IMENU = 1u,
    AI_KIND_VIDEO169 = 2u,
    AI_KIND_VIDEO16A = 3u,
    AI_KIND_COUNT = 4u
};

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[Z63_AI_NAT_ROWS_MAX];
    uintptr_t events[Z63_AI_NAT_ROWS_MAX];
    FxNativeEvent handlers[Z63_AI_NAT_ROWS_MAX][Z63_AI_NAT_EVENT_MAX];
    uint32_t base_count;
    uint32_t built;
} FxAiStockPage;

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    uint8_t header[Z63_AI_NAT_HEADER_BYTES + 68u];
    FxNativeRow rows[Z63_AI_NAT_ROWS_MAX];
    uintptr_t events[Z63_AI_NAT_ROWS_MAX];
    FxNativeEvent handlers[Z63_AI_NAT_ROWS_MAX][Z63_AI_NAT_EVENT_MAX];
    uintptr_t callbacks[5];
    uint32_t built;
} FxAiModelPage;

typedef struct {
    FxAiStockPage pages[AI_KIND_COUNT];
    FxAiModelPage model;
    FxNativeEvent nav_template[Z63_AI_NAT_EVENT_MAX];
    uint32_t nav_count;
    FxNativeRow row_donor;
    uint32_t donor_ready;
    void *active_owner;
} FxAiNativeState;

/* Callback / state-access helpers defined in ai_native_pages.c. */
FXI_AI_HIDDEN int fxi_ai_subject_slot(uint32_t subject);
FXI_AI_HIDDEN FxNativePage *fxi_ai_stock_original(uint32_t page_id);
FXI_AI_HIDDEN uint32_t fxi_ai_action_handled(void *context);
FXI_AI_HIDDEN uint32_t fxi_ai_action_open_model(void *context);
FXI_AI_HIDDEN uint32_t fxi_ai_current_subject(void);
FXI_AI_HIDDEN uint32_t fxi_ai_pick_stock(void *context);
FXI_AI_HIDDEN uint32_t fxi_ai_pick_opt_or_v2(void *context);
FXI_AI_HIDDEN uint32_t fxi_ai_pick_bird_v3(void *context);
FXI_AI_HIDDEN uint32_t fxi_ai_pick_bird_v3_cal(void *context);
FXI_AI_HIDDEN uint32_t fxi_ai_pick_bird_v4(void *context);
FXI_AI_HIDDEN uintptr_t fxi_ai_subject_wrapper(uint32_t kind, uint32_t row);

/* Page validation and projection builders defined in ai_native_pages_build.c. */
FXI_AI_HIDDEN int fxi_ai_build_stock_page(FxAiNativeState *st, uint32_t kind);
FXI_AI_HIDDEN int fxi_ai_build_model_page(FxAiNativeState *st);

#endif /* FENESTRA_Z63_AI_NATIVE_PAGES_INTERNAL_H */
