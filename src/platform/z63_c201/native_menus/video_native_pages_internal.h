/* Internal declarations shared between video_native_pages.c and
 * video_native_pages_build.c.
 * Zero raw firmware hex addresses live here (addresses stay in video_native_pages_addrs.h). */
#ifndef FENESTRA_Z63_VIDEO_NATIVE_PAGES_INTERNAL_H
#define FENESTRA_Z63_VIDEO_NATIVE_PAGES_INTERNAL_H

#include "video_native_pages.h"

#define FXI_VN_HIDDEN __attribute__((visibility("hidden")))

typedef struct {
    FxNativePage page;
    FxNativeDescriptor desc;
    uint64_t tail[2];
    FxNativeRow rows[Z63_VN_FILE_PROJ_COUNT];
    uintptr_t events[Z63_VN_FILE_PROJ_COUNT];
    uintptr_t callbacks[5];
    FxNativeEvent actions[Z63_VN_EVENT_COUNT];
    FxNativeEvent log_events[Z63_VN_EVENT_COUNT];
    FxNativeEvent stock[2][Z63_VN_EVENT_COUNT];
} FxVideoList;

typedef struct {
    FxVideoList files;
    FxVideoList tones;
    void *active_owner;
    uint32_t ready;
} FxVideoNativeState;

/* Firmware call wrappers defined in video_native_pages_build.c. */
FXI_VN_HIDDEN void fxi_vn_release_row_flags(void);
FXI_VN_HIDDEN uint32_t fxi_vn_stock_get(const FxZ63VideoNativeCallbacks *cbs, uint32_t key);
FXI_VN_HIDDEN int fxi_vn_stock_set_file(uint32_t type);
FXI_VN_HIDDEN int fxi_vn_stock_pair(const FxZ63VideoNativeCallbacks *cbs,
                                    uint32_t k0, uint32_t v0, uint32_t k1, uint32_t v1);
FXI_VN_HIDDEN uint32_t fxi_vn_stock_parent(void);
FXI_VN_HIDDEN void fxi_vn_stock_row_state(uintptr_t page, uint32_t row, uint32_t disabled);
FXI_VN_HIDDEN void fxi_vn_sync_tone_extra(FxNativePage *p, FxVideoList *v);
FXI_VN_HIDDEN uint64_t fxi_vn_stock_mark(FxNativePage *p, uint32_t id, uint32_t on);
FXI_VN_HIDDEN void fxi_vn_stock_help(FxNativePage *p, uint32_t text_id, int tone);
FXI_VN_HIDDEN void fxi_vn_stock_move_sound(void);
FXI_VN_HIDDEN void fxi_vn_stock_commit_fx(void);
FXI_VN_HIDDEN void fxi_vn_stock_badge_draw(FxNativePage *p, int grades, int rates);
FXI_VN_HIDDEN uint64_t fxi_vn_stock_file_entry(FxNativePage *p);
FXI_VN_HIDDEN void fxi_vn_stock_file_pick(FxNativePage **nav, uint32_t donor);
FXI_VN_HIDDEN uint64_t fxi_vn_stock_file_refresh(FxNativePage *p);
FXI_VN_HIDDEN uint64_t fxi_vn_stock_tone_entry_base(FxNativePage *p);
FXI_VN_HIDDEN uint64_t fxi_vn_stock_tone_entry_active(FxNativePage *p);
FXI_VN_HIDDEN void fxi_vn_stock_tone_pick(FxNativePage **nav);
FXI_VN_HIDDEN int fxi_vn_stock_tone_matches(const FxZ63VideoNativeCallbacks *cbs,
                                           uint32_t parent, unsigned row, uint32_t type);
FXI_VN_HIDDEN void fxi_vn_stock_move_call(FxNativePage **nav, int tone, int touch);

static inline int fxi_vn_rate_id(uint32_t id) {
    return id >= Z63_VN_RATE_BASE && id < Z63_VN_RATE_BASE + Z63_VN_RATE_COUNT;
}
static inline uint32_t fxi_vn_rate_parent(uint32_t id) {
    if (!fxi_vn_rate_id(id)) return id;
    return id < Z63_VN_RATE_BASE + Z63_VN_RATE_STEPS ? Z63_VN_STOCK_HV10 : Z63_VN_STOCK_HV8;
}

/* Pure row policy helpers and projected list builders defined in video_native_pages_build.c. */
FXI_VN_HIDDEN int fxi_vn_grade(uint32_t id);
FXI_VN_HIDDEN uint32_t fxi_vn_stock_file_type(uint32_t id);
FXI_VN_HIDDEN int fxi_vn_raw_parent(uint32_t parent);
FXI_VN_HIDDEN uint32_t fxi_vn_row_tone(unsigned row);
FXI_VN_HIDDEN uint32_t fxi_vn_row_log(unsigned row);
FXI_VN_HIDDEN int fxi_vn_visible(uint32_t parent, unsigned row, int logs);
FXI_VN_HIDDEN int fxi_vn_stock_fallback(uint32_t parent, unsigned row);
FXI_VN_HIDDEN int fxi_vn_admit(uint32_t parent, unsigned row, int logs, int grades, int busy);
FXI_VN_HIDDEN int fxi_vn_custom_page(uint32_t page, int master, int ready, int fault,
                                   int grades, int logs, int single_row, int m3_active);
FXI_VN_HIDDEN void fxi_vn_build_list(FxVideoList *v, const FxNativePage *p,
                                     uint32_t own_page, uintptr_t entry, uintptr_t pick);
FXI_VN_HIDDEN void fxi_vn_bind_moves(FxVideoList *v, int tone, uintptr_t move);

#endif /* FENESTRA_Z63_VIDEO_NATIVE_PAGES_INTERNAL_H */
