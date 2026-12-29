#ifndef FENESTRA_Z63_MENU3_REGISTRY_H
#define FENESTRA_Z63_MENU3_REGISTRY_H

/* Internal Port registry for z63.menu v3 declarative native menu primitives.
 * Pure static .bss (zero heap allocation, zero raw firmware addresses). */

#include "fenestra_platform.h"
#include "fenestra_services.h"
#include "../z63_menu3_abi.h"

#define M3_COND_BIT(kind) (1u << (kind))
#define M3_CONDS_SUPPORTED (((1u << FX_Z63_M3_COND_KIND_COUNT) - 1u) & ~M3_COND_BIT(FX_Z63_M3_COND_PLAYBACK_MODE))
#define M3_CONTEXTS ((1u << FX_Z63_M3_CTX_ANY) | (1u << FX_Z63_M3_CTX_PHOTO) | (1u << FX_Z63_M3_CTX_VIDEO))
#define M3_KEYS ((1u << FX_Z63_M3_KEY_RIGHT) | (1u << FX_Z63_M3_KEY_FN3))
#define M3_IMENU_PAGES (1u << FX_Z63_M3_IMENU_VIDEO)

typedef struct {
    uint32_t master_on, recording_active, playback_mode, locale;
    uint32_t video_file_type, video_tone;
    uint32_t photo_area, photo_quality, af_mode, af_subject;
    uint32_t valid_mask; /* Per predicate. A successful reading of zero is valid. */
} FxZ63Menu3Facts;

typedef int (*FxZ63Menu3FactsFn)(FxZ63Menu3Facts *out, uint32_t requested);
/* Gate providers return -1 for an unknown code or an unavailable reading. */
typedef int (*FxZ63Menu3GateFn)(uint32_t code);

void fx_z63_menu3_reset(void);
void fx_z63_menu3_set_providers(FxZ63Menu3FactsFn facts_fn, FxZ63Menu3GateFn gate_fn);

/* Service dispatch entry for (cmd >> 8) == FX_Z63_MENU3_VERSION. */
FxResult fx_z63_menu3_call(FxPlatformOwner *owner, uint64_t token, uint32_t op,
                           const FxServiceRequest *q, FxServiceReply *a);

/* Remove every v3 binding owned by token (called on DETACH / PANIC / STOP). */
FxResult fx_z63_menu3_detach_token(uint64_t token);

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
/* Synchronous only. The registry passes the same object back to its creator. */
typedef struct {
    int (*commit)(uint32_t owner, uint32_t generation, uint32_t grade, const void *ticket);
    uint32_t owner, generation, grade;
    uint32_t before_registration; /* No Menu3 option to notify yet. */
} FxZ63Menu3GradePick;
/* Negative on contention or invalid selection, zero only for unregistered HQ. */
int fx_z63_menu3_prepare_grade(uint32_t grade, FxZ63Menu3GradePick *ticket);
int fx_z63_menu3_dispatch_grade(uint32_t option_id, int is_stock, const FxZ63Menu3GradePick *ticket);
int fx_z63_menu3_dispatch_shortcut(uint32_t context, uint32_t key_role);
int fx_z63_menu3_dispatch_list_pick(uint32_t target_kind, uint32_t group, uint32_t page_id,
                                    uint32_t stock_row_id, uint32_t value);
void fx_z63_menu3_notify_page(uint32_t group, uint32_t page_id, int enter);
uint32_t fx_z63_menu3_active_mutex(uint32_t group, uint32_t page_id, uint32_t group_key);
typedef struct {
    uint32_t handle, kind, owner, generation;
    uint64_t token;
    uint32_t group, page_id, anchor_row_id, position, control;
    int32_t order, value, min_val, max_val, step;
    uint32_t option_count, visible, enabled, flags, active, splice_anchor;
    char id[FX_Z63_MENU3_ID_BYTES];
    char badge[FX_Z63_MENU3_BADGE_BYTES];
    uint16_t title[2][FX_Z63_MENU3_TITLE_UTF16];
    uint16_t help[2][FX_Z63_MENU3_HELP_UTF16];
    uint16_t options[FX_Z63_MENU3_OPTIONS][FX_Z63_MENU3_OPT_UTF16];
    uint16_t unit[FX_Z63_MENU3_UNIT_UTF16];
} FxZ63Menu3RenderRow;

uint32_t fx_z63_menu3_list_items(uint32_t target_kind, uint32_t group, uint32_t page_id,
                                 uint32_t stock_row_id, uint32_t *out_values,
                                 uint16_t out_labels[][FX_Z63_MENU3_LIST_LABEL_UTF16],
                                 uint32_t cap);

/* Extended query/dispatch helpers (menu3_query.c) consumed by native page hooks. */
uint32_t fx_z63_menu3_collect_inserted(uint32_t group, uint32_t page_id,
                                       FxZ63Menu3RenderRow *out, uint32_t cap);
typedef struct { uint32_t handle, subpage; int32_t order; } FxZ63Menu3Link;
uint32_t fx_z63_menu3_page_links(uint32_t group, uint32_t page_id, FxZ63Menu3Link *out, uint32_t cap);
typedef struct {
    uint32_t handle, kind, anchor_row_id, position, control, flags, splice_anchor;
    int32_t order, value;
} FxZ63Menu3ProjectionRow;
uint32_t fx_z63_menu3_projection_rows(uint32_t g, uint32_t p, FxZ63Menu3ProjectionRow *out, uint32_t cap);
uint32_t fx_z63_menu3_collect_page_slots(uint32_t group, uint32_t page_id,
                                         FxZ63Menu3RenderRow *out, uint32_t cap);
uint32_t fx_z63_menu3_collect_for_parent(uint32_t group, uint32_t page_id,
                                         uint32_t parent_row_id,
                                         FxZ63Menu3RenderRow *out, uint32_t cap);
uint32_t fx_z63_menu3_collect_mutex(uint32_t group, uint32_t page_id, uint32_t group_key,
                                    FxZ63Menu3RenderRow *out, uint32_t cap);
typedef struct {
    uint64_t token;
    uint32_t handle;
    uint8_t ready, has_help;
} FxZ63Menu3MutexLabel;
int fx_z63_menu3_lookup_mutex_by_option(uint32_t group, uint32_t page_id,
                                        uint32_t group_key, uint32_t option_id,
                                        FxZ63Menu3MutexLabel *out);
int fx_z63_menu3_handle_retired(uint32_t handle);
int fx_z63_menu3_get_row(uint32_t handle, FxZ63Menu3RenderRow *out);
int fx_z63_menu3_is_row_active(uint32_t handle, int *visible, int *enabled);
int fx_z63_menu3_dispatch_row_action(uint32_t handle);
int fx_z63_menu3_dispatch_own_action(uint32_t handle);
int fx_z63_menu3_has_page_content(uint32_t group, uint32_t page_id);
uint32_t fx_z63_menu3_has_child_for_row(uint32_t group, uint32_t page_id,
                                        uint32_t stock_row_id);
int fx_z63_menu3_lookup_imenu(uint32_t imenu_page, uint32_t slot_index,
                              uint32_t *target_kind, uint32_t *target_handle,
                              uint64_t *owner_token);
int fx_z63_menu3_dispatch_imenu(uint32_t imenu_page, uint32_t slot_index);
void fx_z63_menu3_set_parent_row(uint32_t row_id);
uint32_t fx_z63_menu3_get_parent_row(void);
uint32_t fx_z63_menu3_take_dirty(void);
int fx_z63_menu3_has_mutex_on_page(uint32_t group, uint32_t page_id);
/* Negative means the codec rejected this transaction. Zero means no event. */
int fx_z63_menu3_notify_stock_pick(uint32_t group, uint32_t page_id, uint32_t stock_row_id);
int fx_z63_menu3_has_parent_cond(uint32_t group, uint32_t page_id);
int fx_z63_menu3_row_targets_own_page(uint32_t handle, const uint32_t *page_row_ids, uint32_t count);
int fx_z63_menu3_get_list_meta(uint32_t handle, uint32_t *total, uint32_t *selected);
const uint16_t *fx_z63_menu3_list_label_at(uint32_t handle, uint32_t idx);
int fx_z63_menu3_pick_list_item(uint32_t handle, uint32_t idx);

#endif /* FENESTRA_Z63_MENU3_REGISTRY_H */
