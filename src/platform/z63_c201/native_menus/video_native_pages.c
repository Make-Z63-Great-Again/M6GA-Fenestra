/* PIE-safe native video menu overrides (0x116 file type, 0x117 tone mode) for
 * Nikon Z6III C2.01. Zero dependency on legacy item51 structs.
 *
 * - Builds owned copies of stock 0x116 (14 rows: ProRes/grades + single extra
 *   row e.g. R3D NE) and 0x117 (13 rows: SDR/N-Log + Log3G10/S-Log3).
 * - Preserves exact FNV-1a descriptor verification so any mismatched firmware
 *   fails closed to fx_z63_page_original().
 * - All raw firmware hex addresses live solely in video_native_pages_addrs.h
 *   (R-ARCH-11). Compiled with -fpie: zero absolute pointers in .data.rel.ro. */
#include "video_native_pages_internal.h"
#include "menu3_registry.h"
#include "fenestra_memory.h"

#include <stdatomic.h>

#define Z63_VN_M3_GROUP_GRADES 1u
#define Z63_VN_M3_GROUP_SINGLE 2u
#define Z63_VN_M3_GROUP_LOGS   1u

#pragma weak fx_z63_menu3_has_page_content
#pragma weak fx_z63_menu3_lookup_mutex_by_option
#pragma weak fx_z63_menu3_dispatch_mutex_pick
#pragma weak fx_z63_menu3_active_mutex
#pragma weak fx_z63_menu3_lookup_row_state
#pragma weak fx_z63_menu3_set_parent_row
#pragma weak fx_z63_menu3_notify_page

typedef FxNativePage *(*FxVideoPageOverrideFn)(void *owner, uint32_t page_id);

/* Supplied by Worker 1 (native_page_override.c) / Core / recording_state.c. */
__attribute__((weak)) extern int fx_z63_menu_register_page_override(uint32_t page_id,
                                                                    FxVideoPageOverrideFn fn);
__attribute__((weak)) extern FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);
__attribute__((weak)) extern int fx_z63_is_projection_of(const FxNativePage *, const FxNativePage *);
__attribute__((weak)) extern int fx_z63_port_master_on(void);
__attribute__((weak)) extern uint32_t fx_z63_recording_phase(void);

static _Atomic uint32_t s_vn_lock;
static _Atomic uint32_t s_vn_inited;
static _Atomic uint32_t s_vn_fault;
static FxZ63VideoNativeCallbacks s_vn_cbs;
static FxVideoNativeState s_vn;

static int vn_lock(void) {
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&s_vn_lock, 1u, memory_order_acquire) != 0u) {
        if (++spins >= 200000u)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void vn_unlock(void) {
    atomic_store_explicit(&s_vn_lock, 0u, memory_order_release);
}

/* --- Callback queries --- */
static int vn_master_on(void *owner) {
    if (s_vn_cbs.is_master_on)
        return s_vn_cbs.is_master_on(owner) != 0;
    if (fx_z63_port_master_on)
        return fx_z63_port_master_on() != 0;
    return 0;
}

static int vn_record_busy(void *owner) {
    if (s_vn_cbs.is_record_busy)
        return s_vn_cbs.is_record_busy(owner) != 0;
    if (fx_z63_recording_phase)
        return fx_z63_recording_phase() != 0u;
    return 0;
}

static uint32_t vn_file_type(void *owner) {
    if (s_vn_cbs.get_file_type)
        return s_vn_cbs.get_file_type(owner);
    return fxi_vn_stock_get(&s_vn_cbs, Z63_VN_KEY_FILE_TYPE);
}

static int vn_grades_avail(void *owner) {
    if (s_vn_cbs.grades_available && s_vn_cbs.grades_available(owner) != 0) return 1;
    if (fx_z63_menu3_lookup_mutex_by_option) {
        for (uint32_t i = 0u; i < 3u; ++i)
            if (fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                    Z63_VN_M3_GROUP_GRADES,
                                                    Z63_VN_FILE_EXTRA_BASE + i, 0))
                return 1;
    }
    return 0;
}

static int vn_single_avail(void *owner) {
    if (s_vn_cbs.single_available && s_vn_cbs.single_available(owner) != 0) return 1;
    if (s_vn_cbs.r3d_ne_available && s_vn_cbs.r3d_ne_available(owner) != 0) return 1;
    if (fx_z63_menu3_lookup_mutex_by_option &&
        fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                            Z63_VN_M3_GROUP_SINGLE, Z63_VN_FILE_SINGLE_ID, 0))
        return 1;
    return 0;
}

static int vn_logs_mask(void *owner) {
    int mask = s_vn_cbs.logs_mask ? s_vn_cbs.logs_mask(owner) : 0;
    if (fx_z63_menu3_lookup_mutex_by_option) {
        if (fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                                Z63_VN_M3_GROUP_LOGS, Z63_VN_TONE_EXTRA_A, 0) ||
            fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                                Z63_VN_M3_GROUP_LOGS, Z63_VN_TONE_EXTRA_B, 0))
            mask |= (1 << 1);
        if (fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                                Z63_VN_M3_GROUP_LOGS, Z63_VN_TONE_EXTRA_A + 1u, 0) ||
            fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                                Z63_VN_M3_GROUP_LOGS, Z63_VN_TONE_EXTRA_B2, 0))
            mask |= (1 << 2);
    }
    return mask;
}

/* --- Runtime UI callbacks --- */
static void vn_sync_file_texts(void *owner) {
    if (s_vn_cbs.grades_option_text_id) {
        for (unsigned i = 0u; i < 3u; ++i) {
            uint32_t tid = s_vn_cbs.grades_option_text_id(owner, i + 1u);
            if (tid)
                s_vn.files.rows[4u + i].word[0] = tid;
        }
    }
    if (s_vn_cbs.single_title_text_id) {
        uint32_t tid = s_vn_cbs.single_title_text_id(owner);
        if (tid)
            s_vn.files.rows[13u].word[0] = tid;
    }
}

static void vn_sync_tone_texts(void *owner) {
    if (!s_vn_cbs.logs_option_text_id)
        return;
    for (unsigned i = 0u; i < 2u; ++i) {
        uint32_t tid = s_vn_cbs.logs_option_text_id(owner, i + 1u);
        if (tid) {
            s_vn.tones.rows[9u + i].word[0] = tid;
            s_vn.tones.rows[11u + i].word[0] = tid;
        }
    }
}

static void vn_help(FxNativePage *p) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    uint32_t row = fx_native_page_row_index(p);
    if (!d || row >= d->count)
        return;
    uint32_t id = ((const FxNativeRow *)d->rows)[row].word[6];
    uint32_t help_tid = 0u;
    int tone = (p->identity == Z63_VN_IDENT_TONE);
    if (!tone) {
        if (id == Z63_VN_FILE_SINGLE_ID && s_vn_cbs.single_help_text_id)
            help_tid = s_vn_cbs.single_help_text_id(s_vn.active_owner);
        else if (id >= Z63_VN_FILE_EXTRA_BASE && id < Z63_VN_FILE_EXTRA_BASE + 3u &&
                 s_vn_cbs.grades_help_text_id)
            help_tid = s_vn_cbs.grades_help_text_id(s_vn.active_owner);
    } else if (id >= Z63_VN_TONE_EXTRA_A && s_vn_cbs.logs_help_text_id) {
        help_tid = s_vn_cbs.logs_help_text_id(s_vn.active_owner);
    }
    if (help_tid)
        fxi_vn_stock_help(p, help_tid, tone);
}

static void vn_move(FxNativePage **nav) {
    if (!nav || !*nav)
        return;
    int tone = ((*nav)->identity == Z63_VN_IDENT_TONE);
    int touch = (((const uint32_t *)(const void *)nav)[2] == Z63_VN_NAV_TOUCH_TAG);
    fxi_vn_stock_move_call(nav, tone, touch);
    vn_help(*nav);
    fxi_vn_stock_move_sound();
}

static uint64_t vn_file_entry(FxNativePage *p) {
    void *owner = s_vn.active_owner;
    if (fx_z63_menu3_notify_page)
        fx_z63_menu3_notify_page(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, 1);
    uint64_t r = fxi_vn_stock_file_entry(p);
    int grades = vn_grades_avail(owner);
    int single = vn_single_avail(owner);
    for (unsigned i = 4u; i <= 6u; ++i) {
        int vis = grades, en = grades;
        if (fx_z63_menu3_lookup_row_state)
            (void)fx_z63_menu3_lookup_row_state(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                Z63_VN_FILE_EXTRA_BASE + (i - 4u), &vis, &en);
        fxi_vn_stock_row_state((uintptr_t)p, i, (vis && en) ? 0u : 1u);
    }
    fxi_vn_stock_row_state((uintptr_t)p, 13u, single ? 0u : 1u);
    if (grades && vn_file_type(owner) == 4u && s_vn_cbs.grades_current) {
        uint32_t grade = s_vn_cbs.grades_current(owner);
        if (grade >= 1u && grade <= 3u) {
            (void)fxi_vn_stock_mark(p, Z63_VN_STOCK_PR_HQ, 0u);
            r = fxi_vn_stock_mark(p, Z63_VN_FILE_EXTRA_BASE + grade - 1u, 1u);
        }
    } else if (grades && fx_z63_menu3_active_mutex) {
        uint32_t opt = fx_z63_menu3_active_mutex(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                 Z63_VN_M3_GROUP_GRADES);
        if (opt >= Z63_VN_FILE_EXTRA_BASE && opt < Z63_VN_FILE_EXTRA_BASE + 3u) {
            (void)fxi_vn_stock_mark(p, Z63_VN_STOCK_PR_HQ, 0u);
            r = fxi_vn_stock_mark(p, opt, 1u);
        }
    }
    vn_help(p);
    return r;
}

static int vn_matches(const FxNativePage *page, const FxNativePage *source) {
    return page == source || (fx_z63_is_projection_of && fx_z63_is_projection_of(page, source));
}

static void vn_file_pick(FxNativePage **nav) {
    void *owner = s_vn.active_owner;
    if (nav && vn_matches(*nav, &s_vn.files.page) &&
        !atomic_load_explicit(&s_vn_fault, memory_order_acquire) &&
        vn_master_on(owner) && !vn_record_busy(owner)) {
        uint32_t row = fx_native_page_row_index(*nav);
        int grade = (row == 3u) ? 0 : ((row >= 4u && row <= 6u) ? (int)(row - 3u) : -1);
        if (fx_z63_menu3_dispatch_mutex_pick) {
            if (row == 3u)
                (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                       Z63_VN_M3_GROUP_GRADES, 0u, 1);
            else if (row >= 4u && row <= 6u)
                (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                       Z63_VN_M3_GROUP_GRADES,
                                                       Z63_VN_FILE_EXTRA_BASE + (row - 4u), 0);
            if (row == 13u)
                (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                       Z63_VN_M3_GROUP_SINGLE, Z63_VN_FILE_SINGLE_ID, 0);
            else
                (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                                       Z63_VN_M3_GROUP_SINGLE, 0u, 1);
        }
        if (grade >= 0 && s_vn_cbs.grades_apply) {
            uint32_t prior = s_vn_cbs.grades_current ? s_vn_cbs.grades_current(owner) : 0u;
            if ((uint32_t)grade != prior && !s_vn_cbs.grades_apply(owner, (uint32_t)grade)) {
                atomic_store_explicit(&s_vn_fault, 1u, memory_order_release);
                return;
            }
        }
    }
    fxi_vn_stock_file_confirm(nav);
}

static uint64_t vn_tone_entry(FxNativePage *p) {
    if (!vn_matches(p, &s_vn.tones.page))
        return 0u;
    void *owner = s_vn.active_owner;
    uint32_t parent = fxi_vn_stock_parent();
    if (fx_z63_menu3_set_parent_row) fx_z63_menu3_set_parent_row(parent);
    if (fx_z63_menu3_notify_page)
        fx_z63_menu3_notify_page(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE, 1);
    if (parent == Z63_VN_FILE_SINGLE_ID) {
        uint64_t r = fxi_vn_stock_tone_entry_base(p);
        for (unsigned i = 1u; i < Z63_VN_TONE_PROJ_COUNT; ++i)
            fxi_vn_stock_row_state((uintptr_t)p, i, 1u);
        fxi_vn_stock_row_state((uintptr_t)p, 0u, 0u);
        (void)fxi_vn_stock_mark(p, s_vn.tones.rows[0].word[6], 1u);
        vn_help(p);
        return r;
    }
    if (fxi_vn_grade(parent) < 0 && parent != Z63_VN_STOCK_HV10) {
        uint64_t r = fxi_vn_stock_tone_entry_base(p);
        for (unsigned i = Z63_VN_TONE_STOCK_COUNT; i < Z63_VN_TONE_PROJ_COUNT; ++i)
            fxi_vn_stock_row_state((uintptr_t)p, i, 1u);
        return r;
    }
    int logs = vn_logs_mask(owner);
    for (unsigned i = 0u; i < Z63_VN_TONE_PROJ_COUNT; ++i)
        fxi_vn_stock_row_state((uintptr_t)p, i, fxi_vn_visible(parent, i, logs) ? 0u : 1u);
    uint32_t key = (parent == Z63_VN_STOCK_HV10)
        ? Z63_VN_KEY_TONE_H265 : Z63_VN_KEY_TONE_PRORES;
    uint32_t tone = fxi_vn_stock_get(&s_vn_cbs, key);
    uint32_t idx = (parent == Z63_VN_STOCK_HV10)
        ? (tone <= 2u ? (6u + tone) : 6u) : (tone == 2u ? 5u : 4u);
    if (s_vn_cbs.logs_refresh_view)
        s_vn_cbs.logs_refresh_view(owner, fxi_vn_stock_get(&s_vn_cbs, Z63_VN_KEY_FILE_TYPE));
    uint32_t log = s_vn_cbs.logs_current ? s_vn_cbs.logs_current(owner) : 0u;
    if (log > 0u && log < 3u && ((uint32_t)logs & (1u << log)) != 0u && tone == 2u)
        idx = (parent == Z63_VN_STOCK_HV10 ? 10u : 8u) + log;
    if (!fxi_vn_visible(parent, idx, logs))
        return 0u;
    (void)fxi_vn_stock_mark(p, s_vn.tones.rows[idx].word[6], 1u);
    uint64_t r = fxi_vn_stock_tone_entry_active(p);
    vn_help(p);
    return r;
}

static void vn_tone_pick(FxNativePage **nav) {
    void *owner = s_vn.active_owner;
    if (!nav || !vn_matches(*nav, &s_vn.tones.page) ||
        atomic_load_explicit(&s_vn_fault, memory_order_acquire) ||
        !vn_master_on(owner) || vn_record_busy(owner))
        return;
    uint32_t parent = fxi_vn_stock_parent();
    uint32_t row = fx_native_page_row_index(*nav);
    if (parent == Z63_VN_FILE_SINGLE_ID) {
        if (row == 0u && vn_single_avail(owner) && s_vn_cbs.single_apply)
            (void)s_vn_cbs.single_apply(owner);
        return;
    }
    if (fxi_vn_stock_fallback(parent, row)) {
        fxi_vn_stock_tone_pick(nav);
        return;
    }
    int logs = vn_logs_mask(owner);
    int grades = vn_grades_avail(owner);
    if (!fxi_vn_admit(parent, row, logs, grades, 0))
        return;
    if (fxi_vn_raw_parent(parent)) {
        fxi_vn_stock_tone_pick(nav);
        return;
    }
    uint32_t key = (parent == Z63_VN_STOCK_HV10)
        ? Z63_VN_KEY_TONE_H265 : Z63_VN_KEY_TONE_PRORES;
    uint32_t type = (parent == Z63_VN_STOCK_HV10) ? 3u : 4u;
    uint32_t tone = fxi_vn_row_tone(row);
    uint32_t log = fxi_vn_row_log(row);
    uint32_t prior = fxi_vn_stock_get(&s_vn_cbs, Z63_VN_KEY_FILE_TYPE);
    uint32_t before = fxi_vn_stock_get(&s_vn_cbs, key);
    if (prior < 1u || prior > 6u || before > (parent == Z63_VN_STOCK_HV10 ? 3u : 2u))
        return;
    if (log != 0u) {
        if (fx_z63_menu3_dispatch_mutex_pick && row >= 9u && row <= 12u) {
            static const uint32_t k_opt[4] = {
                Z63_VN_TONE_EXTRA_A, Z63_VN_TONE_EXTRA_A + 1u,
                Z63_VN_TONE_EXTRA_B, Z63_VN_TONE_EXTRA_B2,
            };
            (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                                   Z63_VN_M3_GROUP_LOGS, k_opt[row - 9u], 0);
        }
        if (s_vn_cbs.logs_select && (((uint32_t)logs & (1u << log)) != 0u))
            (void)s_vn_cbs.logs_select(owner, log);
        return;
    }
    if (fx_z63_menu3_dispatch_mutex_pick)
        (void)fx_z63_menu3_dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE,
                                               Z63_VN_M3_GROUP_LOGS, 0u, 1);
    if (s_vn_cbs.logs_stock_tone) {
        (void)s_vn_cbs.logs_stock_tone(owner, tone);
        return;
    }
    int grade = fxi_vn_grade(parent);
    int graded = 0;
    int applied = 1;
    if (grade >= 0 && grades && s_vn_cbs.grades_apply) {
        graded = s_vn_cbs.grades_apply(owner, (uint32_t)grade) != 0;
        if (!graded) {
            applied = 0;
            atomic_store_explicit(&s_vn_fault, 1u, memory_order_release);
        }
    }
    if (applied)
        applied = fxi_vn_stock_pair(&s_vn_cbs, Z63_VN_KEY_FILE_TYPE, type, key, tone);
    if (!applied) {
        if (graded && s_vn_cbs.grades_revert)
            s_vn_cbs.grades_revert(owner);
        if (!fxi_vn_stock_pair(&s_vn_cbs, Z63_VN_KEY_FILE_TYPE, prior, key, before))
            atomic_store_explicit(&s_vn_fault, 1u, memory_order_release);
        return;
    }
    if (prior != type)
        fxi_vn_stock_commit_fx();
}

static uint64_t vn_file_refresh(FxNativePage *p) {
    uint64_t r = fxi_vn_stock_file_refresh(p);
    if (!vn_matches(p, &s_vn.files.page))
        return r;
    void *owner = s_vn.active_owner;
    vn_sync_file_texts(owner);
    int grades = vn_grades_avail(owner);
    int single = vn_single_avail(owner);
    for (unsigned i = 4u; i <= 6u; ++i)
        fxi_vn_stock_row_state((uintptr_t)p, i, grades ? 0u : 1u);
    fxi_vn_stock_row_state((uintptr_t)p, 13u, single ? 0u : 1u);
    uint32_t ft = fxi_vn_stock_get(&s_vn_cbs, Z63_VN_KEY_FILE_TYPE);
    if (s_vn_cbs.logs_refresh_view)
        s_vn_cbs.logs_refresh_view(owner, ft);
    char badge_buf[16];
    const char *badge = "SDR";
    uint32_t tone = fxi_vn_stock_get(&s_vn_cbs,
        ft == 3u ? Z63_VN_KEY_TONE_H265 : Z63_VN_KEY_TONE_PRORES);
    if (tone == 2u) {
        uint32_t log = s_vn_cbs.logs_current ? s_vn_cbs.logs_current(owner) : 0u;
        if (s_vn_cbs.logs_badge_label &&
            s_vn_cbs.logs_badge_label(owner, log, badge_buf, (uint32_t)sizeof(badge_buf))) {
            badge_buf[sizeof(badge_buf) - 1u] = '\0';
            badge = badge_buf;
        } else {
            badge = "Log";
        }
    }
    fxi_vn_stock_badge_draw(p, badge);
    return r;
}

static int vn_ensure_built(void) {
    if (s_vn.ready)
        return 1;
    if (!fx_z63_page_original)
        return 0;
    const FxNativePage *ft = fx_z63_page_original(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE);
    const FxNativePage *tn = fx_z63_page_original(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE);
    if (!fx_z63_video_native_descriptor_ok(ft, 0) ||
        !fx_z63_video_native_descriptor_ok(tn, 1))
        return 0;
    const uint32_t own_page = s_vn_cbs.own_page_id
        ? s_vn_cbs.own_page_id : Z63_VN_OWN_PAGE_DEFAULT;
    fxi_vn_build_list(&s_vn.files, ft, own_page, (uintptr_t)vn_file_entry, 0u);
    fxi_vn_build_list(&s_vn.tones, tn, own_page,
                      (uintptr_t)vn_tone_entry, (uintptr_t)vn_tone_pick);
    s_vn.files.callbacks[4] = (uintptr_t)vn_file_refresh;
    for (unsigned i = 0u; i < Z63_VN_EVENT_COUNT; ++i) {
        uint32_t ev = (uint32_t)s_vn.files.actions[i].event & 0xffffu;
        if (ev == Z63_VN_EV_OK_0 || ev == Z63_VN_EV_OK_1)
            s_vn.files.actions[i].callback = (uintptr_t)vn_file_pick;
    }
    fxi_vn_bind_moves(&s_vn.files, 0, (uintptr_t)vn_move);
    fxi_vn_bind_moves(&s_vn.tones, 1, (uintptr_t)vn_move);
    s_vn.ready = 1u;
    return 1;
}

/* --- Public API --- */
void fx_z63_video_native_set_callbacks(const FxZ63VideoNativeCallbacks *cbs) {
    if (!vn_lock())
        return;
    if (cbs)
        s_vn_cbs = *cbs;
    else
        memset(&s_vn_cbs, 0, sizeof(s_vn_cbs));
    memset(&s_vn, 0, sizeof(s_vn));
    atomic_store_explicit(&s_vn_fault, 0u, memory_order_release);
    vn_unlock();
}

int fx_z63_video_native_init(void) {
    if (!fx_z63_menu_register_page_override)
        return 0;
    if (fx_z63_menu_register_page_override(Z63_VN_PAGE_FILE,
                                           fx_z63_video_native_project) != 0)
        return 0;
    if (fx_z63_menu_register_page_override(Z63_VN_PAGE_TONE,
                                           fx_z63_video_native_project) != 0) {
        (void)fx_z63_menu_register_page_override(Z63_VN_PAGE_FILE, 0);
        return 0;
    }
    atomic_store_explicit(&s_vn_inited, 1u, memory_order_release);
    return 1;
}

void fx_z63_video_native_stop(void) {
    if (fx_z63_menu_register_page_override) {
        (void)fx_z63_menu_register_page_override(Z63_VN_PAGE_FILE, 0);
        (void)fx_z63_menu_register_page_override(Z63_VN_PAGE_TONE, 0);
    }
    atomic_store_explicit(&s_vn_inited, 0u, memory_order_release);
    if (!vn_lock())
        return;
    memset(&s_vn, 0, sizeof(s_vn));
    vn_unlock();
}

FxNativePage *fx_z63_video_native_project(void *owner, uint32_t page_id) {
    if (page_id != Z63_VN_PAGE_FILE && page_id != Z63_VN_PAGE_TONE)
        return fx_z63_page_original
            ? fx_z63_page_original(Z63_VN_MENU_GROUP, page_id) : 0;
    FxNativePage *stock = fx_z63_page_original
        ? fx_z63_page_original(Z63_VN_MENU_GROUP, page_id) : 0;
    if (!vn_master_on(owner) ||
        atomic_load_explicit(&s_vn_fault, memory_order_acquire))
        return stock;
    if (!vn_lock())
        return stock;
    s_vn.active_owner = owner;
    int ready = vn_ensure_built();
    int grades = vn_grades_avail(owner);
    int logs = vn_logs_mask(owner);
    int single = vn_single_avail(owner);
    int fault = (int)atomic_load_explicit(&s_vn_fault, memory_order_acquire);
    int m3_active = fx_z63_menu3_has_page_content
        ? fx_z63_menu3_has_page_content(Z63_VN_MENU_GROUP, page_id) : 0;
    FxNativePage *out = stock;
    if (fxi_vn_custom_page(page_id, 1, ready, fault, grades, logs, single, m3_active)) {
        /* Set text IDs before the menu projection copies the override rows. */
        if (page_id == Z63_VN_PAGE_FILE) vn_sync_file_texts(owner);
        else vn_sync_tone_texts(owner);
        out = (page_id == Z63_VN_PAGE_FILE) ? &s_vn.files.page : &s_vn.tones.page;
    }
    vn_unlock();
    return out;
}

int fx_z63_video_native_faulted(void) {
    return atomic_load_explicit(&s_vn_fault, memory_order_acquire) != 0u;
}
