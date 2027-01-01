#ifndef FENESTRA_Z63_MENU3_INTERNAL_H
#define FENESTRA_Z63_MENU3_INTERNAL_H

#include "menu3_registry.h"
#include "fenestra_memory.h"

#define M3_MAX_BINDINGS 48u
#define M3_MAX_LISTS    8u
#define M3_MAX_EXTRAS   16u
#define M3_LIST_CAP     16u
#define M3_MAX_EVENTS   64u
#define M3_MAX_BATCH    16u
#define M3_NO_INDEX     UINT32_MAX

typedef struct {
    uint32_t in_use, option_count;
    uint16_t options[FX_Z63_MENU3_OPTIONS][FX_Z63_MENU3_OPT_UTF16];
} M3InsertExtra;

typedef struct {
    uint32_t in_use, kind, handle, owner, generation;
    uint64_t token;
    uint32_t group, page_id, key0, key1, flags, control;
    int32_t value, min_val, max_val, step, order;
    uint32_t visible, enabled, active, list_idx, extra_idx, splice_anchor, native_confirmed;
    char id[FX_Z63_MENU3_ID_BYTES], badge[FX_Z63_MENU3_BADGE_BYTES];
    uint16_t title[2][FX_Z63_MENU3_TITLE_UTF16];
    uint16_t help[2][FX_Z63_MENU3_HELP_UTF16];
    uint16_t unit[FX_Z63_MENU3_UNIT_UTF16];
    FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX];
} M3Slot;

typedef struct {
    uint32_t in_use, total;
    uint32_t values[M3_LIST_CAP];
    uint16_t labels[M3_LIST_CAP][FX_Z63_MENU3_LIST_LABEL_UTF16];
} M3List;

typedef struct {
    M3Slot slots[M3_MAX_BINDINGS];
    M3List lists[M3_MAX_LISTS];
    M3InsertExtra extras[M3_MAX_EXTRAS];
    uint32_t next_handle;
    uint32_t dirty;
    uint32_t parent_row_id;
} M3Table;

extern M3Table fxi_m3_tab;

int fxi_m3_lock(void);
void fxi_m3_unlock(void);
int fxi_m3_valid_native(uint32_t group, uint32_t page_id);
int fxi_m3_valid_conds(const FxZ63Menu3Cond c[FX_Z63_MENU3_COND_MAX]);
int fxi_m3_eval_conds_locked(const FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX]);
FxResult fxi_m3_query_target(const FxServiceRequest *q, FxServiceReply *a);
void fxi_m3_push_ev(uint64_t token, uint32_t handle, uint32_t kind, uint32_t group,
                    uint32_t page_id, uint32_t row_or_opt, uint32_t value);
void fxi_m3_free_slot(M3Slot *sl);
M3Slot *fxi_m3_alloc_slot(FxPlatformOwner *owner, uint64_t token, uint32_t kind);
M3Slot *fxi_m3_find_excl(uint32_t kind, uint32_t group, uint32_t page_id,
                         uint32_t key0, uint32_t key1);
M3Slot *fxi_m3_find_by_id(uint64_t token, uint32_t kind, const char id[FX_Z63_MENU3_ID_BYTES]);
FxResult fxi_m3_register_op(FxPlatformOwner *owner, uint64_t token, uint32_t op,
                            const FxServiceRequest *q, FxServiceReply *a);

#endif
