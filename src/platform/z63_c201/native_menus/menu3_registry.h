#ifndef FENESTRA_Z63_MENU3_REGISTRY_H
#define FENESTRA_Z63_MENU3_REGISTRY_H

/* Internal Port registry for z63.menu v3 declarative native menu primitives.
 * Pure static .bss (zero heap allocation, zero raw firmware addresses). */

#include "fenestra_platform.h"
#include "fenestra_services.h"
#include "../z63_menu3_abi.h"

typedef struct {
    uint32_t master_on, recording_active, playback_mode, locale;
    uint32_t parent_row_id, video_file_type, video_tone;
    uint32_t photo_area, photo_quality, af_mode, af_subject;
} FxZ63Menu3Facts;

typedef int (*FxZ63Menu3FactsFn)(FxZ63Menu3Facts *out);
typedef int (*FxZ63Menu3GateFn)(uint32_t code);

void fx_z63_menu3_reset(void);
void fx_z63_menu3_set_providers(FxZ63Menu3FactsFn facts_fn, FxZ63Menu3GateFn gate_fn);

/* Service dispatch entry for (cmd >> 8) == FX_Z63_MENU3_VERSION. */
FxResult fx_z63_menu3_call(FxPlatformOwner *owner, uint64_t token, uint32_t op,
                           const FxServiceRequest *q, FxServiceReply *a);

/* Remove every v3 binding owned by token (called on DETACH / PANIC / STOP). */
void fx_z63_menu3_detach_token(uint64_t token);

/* Evaluate declarative condition array against live camera facts & row values. */
int fx_z63_menu3_eval_conds(const FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX]);

/* Runtime lookup helpers consumed by menu2_projection.c / native page hooks. */
int fx_z63_menu3_lookup_subpage(uint32_t group, uint32_t page_id, uint32_t stock_row_id,
                                uint32_t *target_kind, uint32_t *target_handle,
                                uint64_t *owner_token);
int fx_z63_menu3_lookup_text_override(uint32_t group, uint32_t page_id, uint32_t stock_row_id,
                                      uint32_t lang, const uint16_t **title,
                                      const uint16_t **help);
int fx_z63_menu3_lookup_row_state(uint32_t group, uint32_t page_id, uint32_t stock_row_id,
                                  int *visible, int *enabled);
int fx_z63_menu3_lookup_badge(uint32_t group, uint32_t page_id, uint32_t row_id,
                              uint16_t out[FX_Z63_MENU3_LIST_LABEL_UTF16]);
int fx_z63_menu3_dispatch_mutex_pick(uint32_t group, uint32_t page_id, uint32_t group_key,
                                     uint32_t option_id, int is_stock);
int fx_z63_menu3_dispatch_shortcut(uint32_t context, uint32_t key_role);
int fx_z63_menu3_dispatch_list_pick(uint32_t target_kind, uint32_t group, uint32_t page_id,
                                    uint32_t stock_row_id, uint32_t value);
void fx_z63_menu3_notify_page(uint32_t group, uint32_t page_id, int enter);
uint32_t fx_z63_menu3_active_mutex(uint32_t group, uint32_t page_id, uint32_t group_key);
uint32_t fx_z63_menu3_list_items(uint32_t target_kind, uint32_t group, uint32_t page_id,
                                 uint32_t stock_row_id, uint32_t *out_values,
                                 uint16_t out_labels[][FX_Z63_MENU3_LIST_LABEL_UTF16],
                                 uint32_t cap);

#endif /* FENESTRA_Z63_MENU3_REGISTRY_H */
