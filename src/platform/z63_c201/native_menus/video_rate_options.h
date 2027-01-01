/* Native file-type option bindings shared by file and tone callbacks. */
#ifndef FENESTRA_Z63_VIDEO_RATE_OPTIONS_H
#define FENESTRA_Z63_VIDEO_RATE_OPTIONS_H

#include "video_native_pages_internal.h"
#include "menu3_projection.h"
#include "../module_services/rewrite_port.h"
#pragma weak fx_z63_video_grade_binding
#pragma weak fx_z63_video_grade_begin
#pragma weak fx_z63_video_grade_end
#pragma weak fx_z63_video_grade_reserved
#pragma weak fx_z63_menu3_dispatch_grade
#pragma weak fx_z63_menu3_prepare_grade
#pragma weak fx_z63_m3_proj_bind_mutex_label


/* One shared rate applies to both H.265 depths. Admit only a complete
 * set from one binding. A partial registration must not clone stock labels. */
static int vn_rate_labels(FxNativePage *page) {
    if (!fx_z63_menu3_lookup_mutex_by_option || !fx_z63_m3_proj_bind_mutex_label) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    if (!d || !d->rows || d->count < Z63_VN_FILE_PROJ_COUNT) return 0;
    FxNativeRow *rows = (FxNativeRow *)d->rows;
    uint64_t token = 0u;
    for (unsigned i = 0; i < Z63_VN_RATE_COUNT; ++i) {
        unsigned donor = i < Z63_VN_RATE_STEPS ? Z63_VN_HV10_INDEX : Z63_VN_HV8_INDEX;
        FxNativeRow *r = &rows[donor + 1u + i % Z63_VN_RATE_STEPS];
        FxZ63Menu3MutexLabel opt;
        uint32_t id = Z63_VN_RATE_BASE + i;
        if (r->word[6] != id || !fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP,
            Z63_VN_PAGE_FILE, Z63_VN_M3_GROUP_RATES, id, &opt) || !opt.token ||
            (i && opt.token != token) || !opt.has_help ||
            !fx_z63_m3_proj_bind_mutex_label(r, Z63_VN_PAGE_FILE, &opt)) return 0;
        token = opt.token;
    }
    return 1;
}

static void vn_sync_rates(FxNativePage *p, uint32_t type, int available, int entering) {
    for (unsigned i = 0; i < Z63_VN_RATE_COUNT; ++i) {
        unsigned donor = i < Z63_VN_RATE_STEPS ? Z63_VN_HV10_INDEX : Z63_VN_HV8_INDEX;
        fxi_vn_stock_row_state((uintptr_t)p, donor + 1u + i % Z63_VN_RATE_STEPS, available ? 0u : 1u);
    }
    if (!entering || !available || (type != 3u && type != 2u) || !fx_z63_menu3_active_mutex) return;
    uint32_t active = fx_z63_menu3_active_mutex(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, Z63_VN_M3_GROUP_RATES);
    if (!fxi_vn_rate_id(active)) return;
    uint32_t id = Z63_VN_RATE_BASE + (type == 2u ? Z63_VN_RATE_STEPS : 0u)
                  + (active - Z63_VN_RATE_BASE) % Z63_VN_RATE_STEPS;
    (void)fxi_vn_stock_mark(p, fxi_vn_rate_parent(id), 0u);
    (void)fxi_vn_stock_mark(p, id, 1u);
}

static void vn_single_stock(uint32_t id) {
    if (fx_z63_r3d_ne_stock_selected) fx_z63_r3d_ne_stock_selected();
    if (fx_z63_menu3_dispatch_mutex_pick)
        (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
            Z63_VN_M3_GROUP_SINGLE, id, 1);
}

static void vn_rate_selected(uint32_t id) {
    if (!fx_z63_menu3_dispatch_mutex_pick) return;
    uint32_t type = fxi_vn_stock_file_type(fxi_vn_rate_parent(id));
    if (type == 2u || type == 3u)
        (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                               Z63_VN_M3_GROUP_RATES, id, !fxi_vn_rate_id(id));
}

static int vn_valid_tone_parent(uint32_t id, FxNativePage *files) {
    if (!fxi_vn_rate_id(id)) return id != 0u;
    return fxi_vn_rate_parent(id) == Z63_VN_STOCK_HV10 && vn_rate_labels(files);
}

static void vn_notify_stock_tone(void *owner, uint32_t row, uint32_t tone) {
    int notified = fx_z63_menu3_dispatch_mutex_pick &&
        fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                         Z63_VN_M3_GROUP_LOGS, s_vn.tones.rows[row].word[6], 1);
    /* Only the stock-tone mailbox carries the SDR/HLG restore target. */
    if ((!notified || tone != 2u) && s_vn_cbs.logs_stock_tone)
        (void)s_vn_cbs.logs_stock_tone(owner, tone);
}

static int vn_grades_avail(void *owner) {
    if (s_vn_cbs.grades_available && s_vn_cbs.grades_available(owner) != 0) return 1;
    return fx_z63_m3_proj_grade_labels &&
           fx_z63_m3_proj_grade_labels(&s_vn.files.rows[4], Z63_VN_M3_GROUP_GRADES);
}

static uint64_t vn_grade_binding(void) {
    return fx_z63_video_grade_binding ? fx_z63_video_grade_binding() : 0u;
}

static int vn_reserve_grade(int grade, int grades, FxZ63Menu3GradePick *pick) {
    pick->commit = 0;
    pick->before_registration = 0u;
    if (grade < 0 || s_vn_cbs.grades_apply || !fx_z63_video_grade_begin ||
        !fx_z63_video_grade_end || !fx_z63_video_grade_reserved || !fx_z63_menu3_dispatch_grade) return 1;
    if (!fx_z63_menu3_prepare_grade) return 0;
    if (!grades) return grade == 0 && fx_z63_menu3_prepare_grade(0u, 0) == 0;
    if (!fx_z63_video_grade_begin(pick)) return 0;
    int prepared = fx_z63_menu3_prepare_grade((uint32_t)grade, pick);
    /* A bound module can restore Proxy before it registers its first row.
     * Re-read the lease under the service ticket. Never bypass a refused
     * or busy registry, and never publish a notice for a missing option. */
    uint64_t lease = !grade && !prepared ? vn_grade_binding() : 0u;
    if (lease) {
        pick->owner = (uint32_t)lease;
        pick->generation = (uint32_t)(lease >> 32);
        pick->grade = 0u;
        pick->before_registration = 1u;
    } else if (prepared != 1) {
        fx_z63_video_grade_end(pick);
        return 0;
    }
    pick->commit = fx_z63_video_grade_reserved;
    return 1;
}

static int vn_grade_selected(int grade, int registered, const FxZ63Menu3GradePick *pick) {
    if (grade < 0 || !fx_z63_menu3_dispatch_mutex_pick) return 1;
    uint32_t id = grade ? Z63_VN_FILE_EXTRA_BASE + (uint32_t)grade - 1u : Z63_VN_STOCK_PR_HQ;
    if (pick->before_registration)
        return pick->commit(pick->owner, pick->generation, 0u, pick) == FX_VIDEO_MENU_COMMITTED;
    if (pick->commit) return fx_z63_menu3_dispatch_grade(id, grade == 0, pick);
    int sent = fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                Z63_VN_M3_GROUP_GRADES, id, grade == 0);
    /* Stock HQ is also available without a grade module. */
    return sent || !registered || s_vn_cbs.grades_apply;
}

static int vn_log_registered(uint32_t id) {
    return fx_z63_menu3_lookup_mutex_by_option &&
        fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                            Z63_VN_M3_GROUP_LOGS, id, 0);
}

static int vn_logs_mask(void *owner) {
    if (s_vn_cbs.logs_mask) return s_vn_cbs.logs_mask(owner);
    return (vn_log_registered(Z63_VN_TONE_EXTRA_B) << 1) |
           (vn_log_registered(Z63_VN_TONE_EXTRA_B2) << 2);
}

/* A tone pick from a reduced H.265 row must carry its file choice.
 * A rejected request or navigation alone must not change the rate. */
static void vn_pick_log(void *owner, uint32_t parent, uint32_t id, uint32_t log) {
    int accepted = 0;
    if (fx_z63_menu3_dispatch_mutex_pick && vn_log_registered(id))
        accepted = fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                                     Z63_VN_M3_GROUP_LOGS, id, 0);
    else if (s_vn_cbs.logs_select) accepted = s_vn_cbs.logs_select(owner, log);
    if (accepted) vn_rate_selected(parent);
}

#endif
