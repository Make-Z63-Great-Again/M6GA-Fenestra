/* Firmware call wrappers, descriptor verification, policy predicates, and
 * list builders for native video menu overrides (0x116 / 0x117) on Z6III C2.01.
 * All raw firmware hex addresses live solely in video_native_pages_addrs.h (R-ARCH-11). */
#include "video_native_pages_internal.h"
#include "menu3_projection.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#pragma weak fx_z63_m3_proj_is_row
#pragma weak fx_z63_m3_proj_enabled
#pragma weak fx_z63_menu3_has_child_for_row

static uint32_t vn_hash(const void *data, size_t n) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t h = UINT32_C(2166136261);
    while (n--)
        h = (h ^ (uint32_t)*bytes++) * UINT32_C(16777619);
    return h;
}

/* --- Firmware call wrappers (freestanding AArch64 vs host stand-ins) --- */
#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define VN_FN(address, type) ((type)(uintptr_t)(address))

FXI_VN_HIDDEN uint32_t fxi_vn_stock_get(const FxZ63VideoNativeCallbacks *cbs, uint32_t key) {
    (void)cbs;
    return VN_FN(Z63_VN_STOCK_VIDEO_GET, uint32_t (*)(uint32_t))(key);
}

FXI_VN_HIDDEN int fxi_vn_stock_pair(const FxZ63VideoNativeCallbacks *cbs,
                                    uint32_t k0, uint32_t v0, uint32_t k1, uint32_t v1) {
    uint32_t keys[2] = {k0, k1};
    uint32_t vals[2] = {v0, v1};
    uint32_t r = VN_FN(Z63_VN_STOCK_VIDEO_PAIR,
                       uint32_t (*)(uint32_t *, uint32_t *, uint32_t))(keys, vals, 2u);
    return (r & 1u) != 0u &&
           fxi_vn_stock_get(cbs, k0) == v0 &&
           fxi_vn_stock_get(cbs, k1) == v1;
}

FXI_VN_HIDDEN int fxi_vn_stock_set_file(uint32_t type) {
    return VN_FN(Z63_VN_STOCK_VIDEO_SET, uint32_t (*)(uint32_t, uint32_t))(
        Z63_VN_KEY_FILE_TYPE, type) == 1u;
}

FXI_VN_HIDDEN uint32_t fxi_vn_stock_parent(void) {
    FxNativePage *p = 0;
    VN_FN(Z63_VN_STOCK_PAGE_STACK, void (*)(FxNativePage **, uint32_t))(&p, 1u);
    if (!p || p->identity != Z63_VN_IDENT_FILE)
        return 0u;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    uint32_t i = fx_native_page_row_index(p);
    return (d && d->rows && i < d->count) ? ((const FxNativeRow *)d->rows)[i].word[6] : 0u;
}

/* The plugin IDs also belong to unrelated stock menus. Keep the stock flags
 * live until close, including during a refresh or a nested tone picker. */
static const uint16_t vn_shared_ids[2][4] = {
    {Z63_VN_FILE_EXTRA_BASE, Z63_VN_FILE_EXTRA_BASE + 1u, Z63_VN_FILE_EXTRA_BASE + 2u, Z63_VN_FILE_SINGLE_ID},
    {Z63_VN_TONE_EXTRA_A, Z63_VN_TONE_EXTRA_A + 1u, Z63_VN_TONE_EXTRA_B, Z63_VN_TONE_EXTRA_B2}
};
static _Atomic uint32_t vn_saved[2][4]; /* valid | last written byte | original byte */

static volatile uint8_t *vn_flag(uint32_t id) {
    return (volatile uint8_t *)(uintptr_t)Z63_VN_STOCK_ROW_FLAGS + (id - Z63_VN_STOCK_ROW_FIRST);
}

static void vn_save_row_flag(uint32_t identity, uint32_t id, uint32_t disabled) {
    unsigned tone = identity == Z63_VN_IDENT_TONE;
    if (!tone && identity != Z63_VN_IDENT_FILE) return;
    for (unsigned i = 0; i < 4; ++i) {
        if (vn_shared_ids[tone][i] != id) continue;
        uint8_t before = *vn_flag(id);
        uint32_t saved = atomic_load(&vn_saved[tone][i]);
        if (saved && before == (uint8_t)(saved >> 8)) before = (uint8_t)saved;
        atomic_store(&vn_saved[tone][i], 0x10000u | ((disabled & 1u) << 8) | before);
        return;
    }
}

static void vn_restore_row_flags(unsigned tone) {
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t saved = atomic_exchange(&vn_saved[tone][i], 0u);
        if (!saved) continue;
        uint8_t expected = (uint8_t)(saved >> 8);
        (void)__atomic_compare_exchange_n(vn_flag(vn_shared_ids[tone][i]), &expected,
                                          (uint8_t)saved, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    }
}

FXI_VN_HIDDEN void fxi_vn_release_row_flags(void) {
    vn_restore_row_flags(1);
    vn_restore_row_flags(0);
}

static uint64_t vn_close(FxNativePage *page) {
    if (!page || (page->identity != Z63_VN_IDENT_FILE && page->identity != Z63_VN_IDENT_TONE)) return 0;
    unsigned tone = page->identity == Z63_VN_IDENT_TONE;
    const uintptr_t *original = (const uintptr_t *)(uintptr_t)
        (tone ? Z63_VN_TONE_CALLBACKS_VA : Z63_VN_FILE_CALLBACKS_VA);
    vn_restore_row_flags(tone);
    return original[1] ? VN_FN(original[1], uint64_t (*)(FxNativePage *))(page) : 0;
}

FXI_VN_HIDDEN void fxi_vn_stock_row_state(uintptr_t page, uint32_t row, uint32_t disabled) {
    const FxNativePage *p = (const FxNativePage *)page;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    if (d && row < d->count && d->rows) {
        uint32_t id = ((const FxNativeRow *)d->rows)[row].word[6];
        vn_save_row_flag(p->identity, id, disabled);
    }
    (void)VN_FN(Z63_VN_STOCK_ROW_STATE,
                uint64_t (*)(uintptr_t, uint32_t, uint32_t))(page, row, disabled);
}

FXI_VN_HIDDEN uint64_t fxi_vn_stock_mark(FxNativePage *p, uint32_t id, uint32_t on) {
    if (on && VN_FN(Z63_VN_STOCK_CURSOR_MODE, uint32_t (*)(void))() != 1u)
        VN_FN(Z63_VN_STOCK_CURSOR_SET, void (*)(FxNativePage *, uint32_t))(p, id);
    return VN_FN(Z63_VN_STOCK_MARK,
                 uint64_t (*)(FxNativePage *, uint32_t, uint32_t))(p, id, on);
}

FXI_VN_HIDDEN void fxi_vn_stock_help(FxNativePage *p, uint32_t text_id, int tone) {
    void *list = (uint8_t *)p + 0x18u;
    void *(*find)(uint32_t, void *) =
        VN_FN(Z63_VN_STOCK_WIDGET_FIND, void *(*)(uint32_t, void *));
    void *label = find(tone ? Z63_VN_WIDGET_TONE_LABEL : Z63_VN_WIDGET_FILE_LABEL, list);
    void *frame = find(tone ? Z63_VN_WIDGET_TONE_FRAME : Z63_VN_WIDGET_FILE_FRAME, list);
    void *area = find(tone ? Z63_VN_WIDGET_TONE_AREA : Z63_VN_WIDGET_FILE_AREA, list);
    if (!label || !frame || !area)
        return;
    VN_FN(Z63_VN_STOCK_LABEL_TEXT, void (*)(void *, uint32_t))(label, text_id);
    VN_FN(Z63_VN_STOCK_LABEL_SHOW, void (*)(void *, uint32_t))(label, 1u);
    VN_FN(Z63_VN_STOCK_LABEL_GEOM, void (*)(void *, uint32_t, uint32_t))(label, 0u, 0x2au);
    VN_FN(Z63_VN_STOCK_FRAME_GEOM, void (*)(void *, uint32_t, uint32_t))(frame, 0u, 0x2au);
    VN_FN(Z63_VN_STOCK_AREA_STYLE, void (*)(void *, uint32_t))(area, 0xa5u);
    VN_FN(Z63_VN_STOCK_PAGE_REDRAW, void (*)(FxNativePage *))(p);
}

FXI_VN_HIDDEN void fxi_vn_stock_move_sound(void) {
    VN_FN(Z63_VN_STOCK_UI_SOUND, void (*)(uintptr_t, uint32_t, uint32_t))(
        (uintptr_t)Z63_VN_STOCK_UI_SOUND_CTX, 3u, 7u);
}

FXI_VN_HIDDEN void fxi_vn_stock_commit_fx(void) {
    VN_FN(Z63_VN_STOCK_COMMIT_SOUND, void (*)(uint32_t))(Z63_VN_SOUND_COMMIT);
    fxi_vn_stock_move_sound();
    VN_FN(Z63_VN_STOCK_COMMIT_WAIT, void (*)(uint32_t))(Z63_VN_COMMIT_DELAY);
    VN_FN(Z63_VN_STOCK_COMMIT_SYNC, void (*)(void))();
}

/* The native refresh fills a separate text slot for each format, including
 * the camera's HLG variant and any labels supplied by the Log display service.
 * Mirror the donor widget's slot only when that donor was present to fill it. */
static void vn_mirror_badge(FxNativePage *p, uint32_t donor, uint32_t slot,
                            uint32_t first, unsigned count) {
    void *(*widget)(FxNativePage *, uint32_t, uint32_t) =
        VN_FN(Z63_VN_STOCK_ROW_WIDGET, void *(*)(FxNativePage *, uint32_t, uint32_t));
    if (!widget(p, donor, Z63_VN_BADGE_ROW_TAG)) return;
    for (unsigned i = 0u; i < count; ++i) {
        void *row = widget(p, first + i, Z63_VN_BADGE_ROW_TAG);
        if (!row) continue;
        VN_FN(Z63_VN_STOCK_WIDGET_RESET, void (*)(void *))(row);
        VN_FN(Z63_VN_STOCK_WIDGET_DIRTY, void (*)(void *))(row);
        VN_FN(Z63_VN_STOCK_WIDGET_SET, void (*)(void *, uint32_t, uint32_t))(row, 3u, slot);
    }
}

FXI_VN_HIDDEN void fxi_vn_stock_badge_draw(FxNativePage *p, int grades, int rates) {
    if (grades) vn_mirror_badge(p, Z63_VN_STOCK_PR_HQ, Z63_VN_BADGE_PR_SLOT,
                                Z63_VN_FILE_EXTRA_BASE, 3u);
    if (rates) vn_mirror_badge(p, Z63_VN_STOCK_HV10, Z63_VN_BADGE_HV10_SLOT,
                               Z63_VN_RATE_BASE, Z63_VN_RATE_STEPS);
}

FXI_VN_HIDDEN uint64_t fxi_vn_stock_file_entry(FxNativePage *p) {
    return VN_FN(Z63_VN_STOCK_FILE_ENTRY, uint64_t (*)(FxNativePage *))(p);
}

FXI_VN_HIDDEN void fxi_vn_stock_file_pick(FxNativePage **nav, uint32_t donor) {
    if (!donor) {
        VN_FN(Z63_VN_STOCK_FILE_PICK, void (*)(FxNativePage **))(nav);
        return;
    }
    /* The stock picker maps an unknown row ID to H.265 8-bit. Pass the original format row. */
    FxNativePage view = **nav;
    FxNativePage *page = &view;
    view.selected = (uint16_t)donor;
    view.tail = 0u;
    VN_FN(Z63_VN_STOCK_FILE_PICK, void (*)(FxNativePage **))(&page);
}

FXI_VN_HIDDEN uint64_t fxi_vn_stock_file_refresh(FxNativePage *p) {
    return VN_FN(Z63_VN_STOCK_FILE_REFRESH, uint64_t (*)(FxNativePage *))(p);
}

FXI_VN_HIDDEN uint64_t fxi_vn_stock_tone_entry_base(FxNativePage *p) {
    return VN_FN(Z63_VN_STOCK_TONE_ENTRY_BASE, uint64_t (*)(FxNativePage *))(p);
}

FXI_VN_HIDDEN uint64_t fxi_vn_stock_tone_entry_active(FxNativePage *p) {
    return VN_FN(Z63_VN_STOCK_TONE_ENTRY_ACTIVE, uint64_t (*)(FxNativePage *))(p);
}

FXI_VN_HIDDEN void fxi_vn_stock_tone_pick(FxNativePage **nav) {
    VN_FN(Z63_VN_STOCK_TONE_PICK, void (*)(FxNativePage **))(nav);
}

FXI_VN_HIDDEN void fxi_vn_stock_move_call(FxNativePage **nav, int tone, int touch) {
    uintptr_t fn = tone
        ? (touch ? (uintptr_t)Z63_VN_STOCK_TONE_MOVE_TOUCH
                 : (uintptr_t)Z63_VN_STOCK_TONE_MOVE_KEY)
        : (touch ? (uintptr_t)Z63_VN_STOCK_FILE_MOVE_TOUCH
                 : (uintptr_t)Z63_VN_STOCK_FILE_MOVE_KEY);
    VN_FN(fn, void (*)(FxNativePage **))(nav);
}
#undef VN_FN
#else
FXI_VN_HIDDEN void fxi_vn_release_row_flags(void) {}
FXI_VN_HIDDEN uint32_t fxi_vn_stock_get(const FxZ63VideoNativeCallbacks *cbs, uint32_t key) {
    return (cbs && cbs->get_setting) ? cbs->get_setting(key) : 0u;
}

FXI_VN_HIDDEN int fxi_vn_stock_pair(const FxZ63VideoNativeCallbacks *cbs,
                                    uint32_t k0, uint32_t v0, uint32_t k1, uint32_t v1) {
    return (cbs && cbs->set_pair) ? cbs->set_pair(k0, v0, k1, v1) : 0;
}

FXI_VN_HIDDEN int fxi_vn_stock_set_file(uint32_t type) { (void)type; return 0; }
FXI_VN_HIDDEN uint32_t fxi_vn_stock_parent(void) { return 0u; }
FXI_VN_HIDDEN void fxi_vn_stock_row_state(uintptr_t page, uint32_t row, uint32_t disabled) {
    (void)page; (void)row; (void)disabled;
}

FXI_VN_HIDDEN uint64_t fxi_vn_stock_mark(FxNativePage *p, uint32_t id, uint32_t on) {
    (void)p; (void)id; (void)on; return 0u;
}
FXI_VN_HIDDEN void fxi_vn_stock_help(FxNativePage *p, uint32_t text_id, int tone) {
    (void)p; (void)text_id; (void)tone;
}
FXI_VN_HIDDEN void fxi_vn_stock_move_sound(void) {}
FXI_VN_HIDDEN void fxi_vn_stock_commit_fx(void) {}
FXI_VN_HIDDEN void fxi_vn_stock_badge_draw(FxNativePage *p, int grades, int rates) {
    (void)p; (void)grades; (void)rates;
}
FXI_VN_HIDDEN uint64_t fxi_vn_stock_file_entry(FxNativePage *p) { (void)p; return 0u; }
FXI_VN_HIDDEN void fxi_vn_stock_file_pick(FxNativePage **nav, uint32_t donor) { (void)nav; (void)donor; }
FXI_VN_HIDDEN uint64_t fxi_vn_stock_file_refresh(FxNativePage *p) { (void)p; return 0u; }
FXI_VN_HIDDEN uint64_t fxi_vn_stock_tone_entry_base(FxNativePage *p) { (void)p; return 0u; }
FXI_VN_HIDDEN uint64_t fxi_vn_stock_tone_entry_active(FxNativePage *p) { (void)p; return 0u; }
FXI_VN_HIDDEN void fxi_vn_stock_tone_pick(FxNativePage **nav) { (void)nav; }
FXI_VN_HIDDEN void fxi_vn_stock_move_call(FxNativePage **nav, int tone, int touch) {
    (void)nav; (void)tone; (void)touch;
}
#endif

FXI_VN_HIDDEN void fxi_vn_sync_tone_extra(FxNativePage *p, FxVideoList *v) {
    const FxNativeDescriptor *d = p ? (const FxNativeDescriptor *)p->descriptor : 0;
    FxNativeRow *rows = d ? (FxNativeRow *)d->rows : 0;
    if (!rows || !d->events || d->count < Z63_VN_TONE_PROJ_COUNT) return;
    /* A cached projection may outlive a child gate. Keep its ProRes N-Log
     * arrow and event pointer in sync with the owned list checked by vn_owns. */
    const unsigned donor = Z63_VN_TONE_DONOR_INDEX;
    int child = fx_z63_menu3_has_child_for_row &&
        fx_z63_menu3_has_child_for_row(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE, v->rows[donor].word[6]);
    uintptr_t route = (uintptr_t)(child ? v->log_events : v->actions);
    v->events[donor] = route;
    ((uintptr_t *)d->events)[donor] = route;
    if (child) rows[donor].word[4] |= UINT32_C(0x40);
    else rows[donor].word[4] &= ~UINT32_C(0x40);
    for (uint32_t i = Z63_VN_TONE_PROJ_COUNT; i < d->count; ++i) {
        uint32_t rid = rows[i].word[6];
        int en = 0;
        if (fx_z63_m3_proj_is_row && fx_z63_m3_proj_is_row(rid)) {
            int vis = fx_z63_m3_proj_enabled && fx_z63_m3_proj_enabled(rid, &en);
            fxi_vn_stock_row_state((uintptr_t)p, i, vis ? 0u : 1u);
        }
    }
}

/* --- Pure policy predicates --- */
FXI_VN_HIDDEN uint32_t fxi_vn_stock_file_type(uint32_t id) {
    /* The same format can appear with a separate ID for the tone subpage. */
    switch (id) {
    case Z63_VN_STOCK_RAW_A: return 6u;
    case Z63_VN_STOCK_RAW_B: return 5u;
    case Z63_VN_STOCK_PR_HQ:
    case 0x30f7u: return 4u;
    case Z63_VN_STOCK_HV10:
    case 0x30f8u: return 3u;
    case Z63_VN_STOCK_HV8:
    case 0x30f9u: return 2u;
    case 0x31bcu:
    case 0x30fau: return 1u;
    default: return 0u;
    }
}

FXI_VN_HIDDEN int fxi_vn_stock_tone_matches(const FxZ63VideoNativeCallbacks *cbs,
                                           uint32_t parent, unsigned row, uint32_t type) {
    if (!type || fxi_vn_stock_file_type(parent) != type) return 0;
    if (parent == 0x30f7u) parent = Z63_VN_STOCK_PR_HQ;
    if (parent == 0x30f8u) parent = Z63_VN_STOCK_HV10;
    if (!fxi_vn_visible(parent, row, 0)) return 0;
    uint32_t key = type == 4u ? Z63_VN_KEY_TONE_PRORES : Z63_VN_KEY_TONE_H265;
    uint32_t tone = fxi_vn_row_tone(row);
    if (fxi_vn_raw_parent(parent)) {
        key = parent == Z63_VN_STOCK_RAW_A ? 0x04000f4cu : 0x04000f4du;
        tone = (row & 1u) ? 2u : 0u;
    }
    return fxi_vn_stock_get(cbs, key) == tone;
}

FXI_VN_HIDDEN int fxi_vn_grade(uint32_t id) {
    if (id == Z63_VN_STOCK_PR_HQ)
        return 0;
    if (id >= Z63_VN_FILE_EXTRA_BASE && id < Z63_VN_FILE_EXTRA_BASE + 3u)
        return (int)(id - Z63_VN_FILE_EXTRA_BASE + 1u);
    return -1;
}

FXI_VN_HIDDEN int fxi_vn_raw_parent(uint32_t parent) {
    return parent == Z63_VN_STOCK_RAW_A || parent == Z63_VN_STOCK_RAW_B;
}

FXI_VN_HIDDEN uint32_t fxi_vn_row_tone(unsigned row) {
    return (row == 4u || row == 6u) ? 0u : (row == 7u ? 1u : 2u);
}

FXI_VN_HIDDEN uint32_t fxi_vn_row_log(unsigned row) {
    return row >= 9u ? 1u + (row - 9u) % 2u : 0u;
}

FXI_VN_HIDDEN int fxi_vn_visible(uint32_t parent, unsigned row, int logs) {
    if (parent == Z63_VN_FILE_SINGLE_ID)
        return row == 0u;
    if (fxi_vn_raw_parent(parent))
        return parent == Z63_VN_STOCK_RAW_A ? (row == 0u || row == 1u)
                                            : (row == 2u || row == 3u);
    if (fxi_vn_grade(parent) >= 0)
        return row == 4u || row == 5u ||
               ((row == 9u || row == 10u) &&
                (((uint32_t)logs & (1u << fxi_vn_row_log(row))) != 0u));
    return parent == Z63_VN_STOCK_HV10 &&
           ((row >= 6u && row <= 8u) ||
            ((row == 11u || row == 12u) &&
             (((uint32_t)logs & (1u << fxi_vn_row_log(row))) != 0u)));
}

FXI_VN_HIDDEN int fxi_vn_stock_fallback(uint32_t parent, unsigned row) {
    return row < Z63_VN_TONE_STOCK_COUNT && fxi_vn_grade(parent) < 0 &&
           parent != Z63_VN_STOCK_HV10 && parent != Z63_VN_FILE_SINGLE_ID;
}

FXI_VN_HIDDEN int fxi_vn_admit(uint32_t parent, unsigned row, int logs, int grades, int busy) {
    return !busy && fxi_vn_visible(parent, row, logs) && (grades || fxi_vn_grade(parent) <= 0);
}

FXI_VN_HIDDEN int fxi_vn_custom_page(uint32_t page, int master, int ready, int fault,
                                   int grades, int logs, int single_row, int m3_active) {
    if (!master || !ready || fault ||
        (page != Z63_VN_PAGE_FILE && page != Z63_VN_PAGE_TONE))
        return 0;
    if (m3_active) return 1;
    return page == Z63_VN_PAGE_FILE ? (grades != 0 || single_row != 0)
                                    : (grades != 0 || logs != 0 || single_row != 0);
}

int fx_z63_video_native_descriptor_ok(const FxNativePage *p, int tone) {
    if (!p)
        return 0;
    const uint32_t exp_id = tone ? Z63_VN_IDENT_TONE : Z63_VN_IDENT_FILE;
    const uintptr_t exp_desc = (uintptr_t)(tone ? Z63_VN_TONE_DESC_VA : Z63_VN_FILE_DESC_VA);
    const uintptr_t exp_cb = (uintptr_t)(tone ? Z63_VN_TONE_CALLBACKS_VA : Z63_VN_FILE_CALLBACKS_VA);
    if (p->identity != exp_id || p->descriptor != exp_desc || p->callbacks != exp_cb)
        return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    const uintptr_t rom_events =
        (uintptr_t)(tone ? Z63_VN_TONE_EVENTS_ROM_VA : Z63_VN_FILE_EVENTS_ROM_VA);
    return vn_hash(d, tone ? Z63_VN_TONE_DESC_BYTES : Z63_VN_FILE_DESC_BYTES) ==
               (tone ? Z63_VN_TONE_DESC_FNV : Z63_VN_FILE_DESC_FNV) &&
           vn_hash((const void *)p->callbacks,
                   tone ? Z63_VN_TONE_CB_BYTES : Z63_VN_FILE_CB_BYTES) ==
               (tone ? Z63_VN_TONE_CB_FNV : Z63_VN_FILE_CB_FNV) &&
           vn_hash((const void *)d->header,
                   tone ? Z63_VN_TONE_HEADER_BYTES : Z63_VN_FILE_HEADER_BYTES) ==
               (tone ? Z63_VN_TONE_HEADER_FNV : Z63_VN_FILE_HEADER_FNV) &&
           vn_hash((const void *)d->rows,
                   tone ? Z63_VN_TONE_ROWS_BYTES : Z63_VN_FILE_ROWS_BYTES) ==
               (tone ? Z63_VN_TONE_ROWS_FNV : Z63_VN_FILE_ROWS_FNV) &&
           vn_hash((const void *)d->events,
                   tone ? Z63_VN_TONE_EVENTS_BYTES : Z63_VN_FILE_EVENTS_BYTES) ==
               (tone ? Z63_VN_TONE_EVENTS_FNV : Z63_VN_FILE_EVENTS_FNV) &&
           vn_hash((const void *)rom_events,
                   tone ? Z63_VN_TONE_EVENTS_ROM_BYTES : Z63_VN_FILE_EVENTS_ROM_BYTES) ==
               (tone ? Z63_VN_TONE_EVENTS_ROM_FNV : Z63_VN_FILE_EVENTS_ROM_FNV);
}

FXI_VN_HIDDEN void fxi_vn_build_list(FxVideoList *v, const FxNativePage *p,
                                     uint32_t own_page, uintptr_t entry, uintptr_t pick) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    const uintptr_t *events = (const uintptr_t *)d->events;
    const int tone = (d->count == Z63_VN_TONE_STOCK_COUNT);
    const unsigned donor = tone ? Z63_VN_TONE_DONOR_INDEX : Z63_VN_FILE_DONOR_INDEX;

    memcpy(v->callbacks, (const void *)p->callbacks, sizeof(v->callbacks));
    v->callbacks[0] = entry;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    v->callbacks[1] = (uintptr_t)vn_close;
#endif
    fx_native_page_initialize(&v->page, p, p->identity, (uintptr_t)&v->desc, v->callbacks, 0);
    v->desc = *d;
    memcpy(v->tail, d + 1, sizeof(v->tail));
    v->desc.rows = (uintptr_t)v->rows;
    v->desc.events = (uintptr_t)v->events;

    memcpy(v->actions, (const void *)events[donor], sizeof(v->actions));
    for (unsigned i = 0u; i < Z63_VN_EVENT_COUNT; ++i) {
        FxNativeEvent *e = &v->actions[i];
        if (tone && e->callback == (uintptr_t)Z63_VN_STOCK_TONE_PICK)
            e->callback = pick;
        if (!tone && e->callback == (uintptr_t)Z63_VN_STOCK_FILE_PICK)
            e->callback = pick;
    }
    if (tone) {
        memcpy(v->log_events, v->actions, sizeof(v->log_events));
        for (unsigned i = 0u; i < Z63_VN_EVENT_COUNT; ++i) {
            uint32_t ev = (uint32_t)v->log_events[i].event & 0xffffu;
            if (ev == Z63_VN_EV_RIGHT_0 || ev == Z63_VN_EV_RIGHT_1) {
                v->log_events[i].callback = pick;
                v->log_events[i].condition = 0u;
                v->log_events[i].next = own_page;
            }
        }
    }

    for (unsigned i = 0u; i < d->count; ++i) {
        unsigned j = (!tone && i > donor) ? (i + 3u) : i;
        if (!tone && i > 5u) j += Z63_VN_RATE_STEPS;
        if (!tone && i > 7u) j += Z63_VN_RATE_STEPS;
        v->rows[j] = rows[i];
        v->events[j] = (tone || i == donor)
            ? (uintptr_t)v->actions : events[i];
        if (tone && i == 8u) {
            v->rows[j].word[4] |= UINT32_C(0x40);
            v->events[j] = (uintptr_t)v->log_events;
        }
    }

    const uint32_t tone_ids[4] = {
        Z63_VN_TONE_EXTRA_A, Z63_VN_TONE_EXTRA_A + 1u,
        Z63_VN_TONE_EXTRA_B, Z63_VN_TONE_EXTRA_B2,
    };
    const unsigned extra = tone ? 4u : 3u;
    for (unsigned i = 0u; i < extra; ++i) {
        unsigned j = tone ? (9u + i) : (4u + i);
        v->rows[j] = rows[(tone && i >= 2u) ? 8u : donor];
        v->rows[j].word[4] = (v->rows[j].word[4] & ~UINT32_C(0x221d)) |
                             (tone ? UINT32_C(0x40) : UINT32_C(0x0d));
        v->rows[j].word[6] = tone ? tone_ids[i] : (Z63_VN_FILE_EXTRA_BASE + i);
        v->events[j] = tone ? (uintptr_t)v->log_events : (uintptr_t)v->actions;
    }
    if (!tone) {
        for (unsigned i = 0u; i < Z63_VN_RATE_COUNT; ++i) {
            unsigned source = i < Z63_VN_RATE_STEPS ? Z63_VN_HV10_INDEX : Z63_VN_HV8_INDEX;
            unsigned at = source + 1u + i % Z63_VN_RATE_STEPS;
            v->rows[at] = v->rows[source];
            v->rows[at].word[6] = Z63_VN_RATE_BASE + i;
            v->events[at] = v->events[source];
        }
        unsigned j = Z63_VN_FILE_PROJ_COUNT - 1u;
        v->rows[j] = rows[donor];
        v->rows[j].word[0] = v->rows[j].word[1] = 0u;
        v->rows[j].word[4] = (v->rows[j].word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x0d);
        v->rows[j].word[6] = Z63_VN_FILE_SINGLE_ID;
        v->events[j] = (uintptr_t)v->actions;
        /* Both stock event families must report a confirmed return from R3D. */
        memcpy(v->stock[0], (const void *)v->events[0], sizeof(v->actions));
        memcpy(v->stock[1], (const void *)v->events[Z63_VN_HV8_INDEX], sizeof(v->actions));
        for (unsigned k = 0u; k < 2u; ++k)
            for (unsigned i = 0u; i < Z63_VN_EVENT_COUNT; ++i)
                if (v->stock[k][i].callback == (uintptr_t)Z63_VN_STOCK_FILE_PICK)
                    v->stock[k][i].callback = pick;
    }
    v->desc.count = (uint16_t)(tone ? Z63_VN_TONE_PROJ_COUNT : Z63_VN_FILE_PROJ_COUNT);
}

FXI_VN_HIDDEN void fxi_vn_bind_moves(FxVideoList *v, int tone, uintptr_t move) {
    if (!tone) {
        for (unsigned i = 0u; i < v->desc.count; ++i) {
            if (v->events[i] != (uintptr_t)v->actions)
                v->events[i] = (uintptr_t)v->stock[i > Z63_VN_HV10_INDEX + Z63_VN_RATE_STEPS ? 1u : 0u];
        }
    }
    const uintptr_t k0 = (uintptr_t)(tone ? Z63_VN_STOCK_TONE_MOVE_KEY : Z63_VN_STOCK_FILE_MOVE_KEY);
    const uintptr_t k1 = (uintptr_t)(tone ? Z63_VN_STOCK_TONE_MOVE_TOUCH : Z63_VN_STOCK_FILE_MOVE_TOUCH);
    for (unsigned j = 0u; j < (tone ? 1u : 3u); ++j) {
        FxNativeEvent *ev = j ? v->stock[j - 1u] : v->actions;
        for (unsigned i = 0u; i < Z63_VN_EVENT_COUNT; ++i) {
            if (ev[i].callback == k0 || ev[i].callback == k1)
                ev[i].callback = move;
        }
    }
    for (unsigned i = 0u; i < Z63_VN_EVENT_COUNT; ++i) {
        if (v->log_events[i].callback == k0 || v->log_events[i].callback == k1)
            v->log_events[i].callback = move;
    }
}

uint32_t fx_z63_video_native_tone_parent(void) { return fxi_vn_rate_parent(fxi_vn_stock_parent()); }
