/* Internal shared declarations for z63.opengate v2 split units. */
#ifndef FENESTRA_Z63_OPENGATE_INTERNAL_H
#define FENESTRA_Z63_OPENGATE_INTERNAL_H

#include "firmware.h"
#include "recording_state.h"
#include "opengate_addrs.h"
#include "port_opengate.h"
#include <stdatomic.h>
#include <stddef.h>

#define OG_RECORD_BLOCK_OFF  0x202u
#define OG_NRAW_BUFFER_SIZE  0x400u
#define OG_FOURCC(a, b, c, d) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

typedef uint64_t (*OgStockFn)(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);

typedef struct {
    _Atomic uint32_t sequence, valid, revision;
    _Atomic uint32_t owner, generation, detached;
    _Atomic uint64_t lease;
    _Atomic uint32_t words[sizeof(FxZ63OpenGatePolicy) / sizeof(uint32_t)];
} OgPolicyHook;

typedef struct {
    OgPolicyHook hook;
    _Atomic uint32_t kind, rate, file_type;
    _Atomic uint32_t latch, plan_mode;
    _Atomic uint32_t prores_row_hits, prores_container_hits;
} OgState;

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[FX_Z63_OG_FRAME_ROWS];
    uintptr_t events[FX_Z63_OG_FRAME_ROWS];
    uint32_t installed;
} OgFramePage;

typedef struct {
    uintptr_t address;
    uint16_t stock, open;
    uint8_t kind; /* 0: either, 4: 4K only, 6: 6K only */
} OgSyncWord;

/* Shared internal state (owned by opengate_svc.c) */
extern OgState og_i_state;
extern FxZ63OpenGateCallbacks og_i_cbs;
extern _Atomic uint32_t og_i_cls_in0, og_i_cls_in4, og_i_cls_stock, og_i_cls_out, og_i_cls_hits;

/* Low-level memory helpers (opengate_svc.c) */
void og_i_copy(void *dst, const void *src, size_t bytes);
void og_i_zero(void *dst, size_t bytes);
uintptr_t og_i_addr(uintptr_t address);
uint8_t og_i_in8(uintptr_t address);
uint16_t og_i_ld16(uintptr_t address);
uint32_t og_i_ld32(uintptr_t address);
void og_i_st16(uintptr_t address, uint16_t value);

/* Callback & availability helpers (opengate_svc.c) */
int og_i_h265_active(void);
int og_i_record_busy(void);
uint32_t og_i_menu_file_type(void);
int og_i_kind_allowed(uint32_t file_type, uint32_t kind);
int og_i_available(uint32_t file_type);

/* Policy seqlock, latch & restore (opengate_svc.c) */
void og_i_policy_store(const FxZ63OpenGatePolicy *p);
void og_i_policy_clear(void);
int og_i_policy_load(FxZ63OpenGatePolicy *out);
int og_i_policy_ready(void);
int og_i_policy_valid(const FxZ63OpenGatePolicy *p);
uint32_t og_i_revision_bump(void);
int og_i_fix_enter(void);
void og_i_fix_leave(void);
int og_i_running_movie(const FxZ63OpenGatePolicy *p);
void og_i_latch(uint32_t kind, uint32_t mode);
void og_i_restore_plans(uint32_t keep_kind);
void og_i_reset_geometry(void);
int og_i_policy_restore(void);

/* Selection & service dispatch (opengate_ops.c) */
void og_i_clear_selection(void);
int og_i_select_for_file(uint32_t file_type, uint32_t kind, uint32_t rate);
int og_i_nraw_lookup_accepted(uint32_t row);
int og_i_choose_row(uint32_t file_type, uint32_t row);
uint32_t og_i_frame_text(uint32_t kind, uint32_t rate);
int og_i_chosen(uint32_t file_type, uint32_t *kind, uint32_t *rate);
uint64_t og_i_prores_row_bps(volatile uint64_t *row, uint64_t bps, uint32_t file_type);
int og_i_frame_row_allowed(void *context, uint32_t index);
uint32_t og_i_frame_map_id(void *context, uint32_t id);
void og_i_frame_page_invalidate(void);
FxResult og_i_svc_call(FxPlatformOwner *owner, uint32_t op,
                       const FxServiceRequest *q, FxServiceReply *a);
void og_i_svc_stop(void);
FxResult og_i_svc_shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                         const FxServiceRequest *q, FxServiceReply *a);

/* Geometry record & N-RAW helpers (opengate_nraw.c) */
uint32_t og_i_plan_path(uintptr_t spec, const FxZ63OpenGatePolicy *p);
int og_i_block_known(uintptr_t dst, uintptr_t stock, uintptr_t open);
void og_i_put_block(uintptr_t to, uintptr_t from);
int og_i_row_mixed(uintptr_t address);

#endif
