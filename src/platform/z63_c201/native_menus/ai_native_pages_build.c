/* PIE-safe stock page validation and projected page/handler builders for
 * AI native menu overrides on Nikon Z6III C2.01.
 *
 * Raw firmware hex addresses live solely in ai_native_pages_addrs.h (R-ARCH-11).
 * Compiled with -fpie: zero absolute pointers in .data.rel.ro. */
#include "ai_native_pages_internal.h"
#include "port_ai_model.h"
#include "fenestra_memory.h"

typedef struct {
    uint32_t page_id;
    uint32_t kind;
    uint32_t base_count;
    uint32_t direct_handlers;
    uint32_t desc_flags;
    uint64_t page_va;
    uint64_t desc_va;
    uint64_t header_va;
    uint64_t rows_va;
    uint64_t events_va;
    uint64_t stock_cb;
} FxAiPagePin;

/* Integer-only table: zero relocations in .rodata / .data.rel.ro. */
static const FxAiPagePin k_pins[AI_KIND_COUNT] = {
    {
        Z63_AI_NATIVE_PAGE_PHOTO_AF, AI_KIND_PHOTO, Z63_AI_NAT_SUBJECT_ROWS, 1u,
        Z63_AI_NAT_PHOTO_DESC_FLAGS,
        Z63_AI_NAT_PHOTO_PAGE_VA, Z63_AI_NAT_PHOTO_DESC_VA,
        Z63_AI_NAT_PHOTO_HEADER_VA, Z63_AI_NAT_PHOTO_ROWS_VA,
        Z63_AI_NAT_PHOTO_EVENTS_VA, Z63_AI_NAT_PHOTO_STOCK_CB,
    },
    {
        Z63_AI_NATIVE_PAGE_IMENU_AF, AI_KIND_IMENU, Z63_AI_NAT_SUBJECT_ROWS, 1u,
        Z63_AI_NAT_IMENU_DESC_FLAGS,
        Z63_AI_NAT_IMENU_PAGE_VA, Z63_AI_NAT_IMENU_DESC_VA,
        Z63_AI_NAT_IMENU_HEADER_VA, Z63_AI_NAT_IMENU_ROWS_VA,
        Z63_AI_NAT_IMENU_EVENTS_VA, Z63_AI_NAT_IMENU_STOCK_CB,
    },
    {
        Z63_AI_NATIVE_PAGE_VIDEO_169, AI_KIND_VIDEO169, Z63_AI_NAT_VIDEO169_ROWS, 0u,
        Z63_AI_NAT_V169_DESC_FLAGS,
        Z63_AI_NAT_V169_PAGE_VA, Z63_AI_NAT_V169_DESC_VA,
        Z63_AI_NAT_V169_HEADER_VA, Z63_AI_NAT_V169_ROWS_VA,
        Z63_AI_NAT_V169_EVENTS_VA, Z63_AI_NAT_VIDEO_STOCK_CB,
    },
    {
        Z63_AI_NATIVE_PAGE_VIDEO_16A, AI_KIND_VIDEO16A, Z63_AI_NAT_SUBJECT_ROWS, 1u,
        Z63_AI_NAT_V16A_DESC_FLAGS,
        Z63_AI_NAT_V16A_PAGE_VA, Z63_AI_NAT_V16A_DESC_VA,
        Z63_AI_NAT_V16A_HEADER_VA, Z63_AI_NAT_V16A_ROWS_VA,
        Z63_AI_NAT_V16A_EVENTS_VA, Z63_AI_NAT_VIDEO_STOCK_CB,
    },
};

static const uint32_t k_subject_text[Z63_AI_NAT_SUBJECT_ROWS] = {
    Z63_AI_NAT_SUBJ_TXT_0, Z63_AI_NAT_SUBJ_TXT_1, Z63_AI_NAT_SUBJ_TXT_2,
    Z63_AI_NAT_SUBJ_TXT_3, Z63_AI_NAT_SUBJ_TXT_4, Z63_AI_NAT_SUBJ_TXT_5,
    Z63_AI_NAT_SUBJ_TXT_6,
};

static const uint32_t k_photo_rids[Z63_AI_NAT_SUBJECT_ROWS] = {
    Z63_AI_NAT_PHOTO_RID_0, Z63_AI_NAT_PHOTO_RID_1, Z63_AI_NAT_PHOTO_RID_2,
    Z63_AI_NAT_PHOTO_RID_3, Z63_AI_NAT_PHOTO_RID_4, Z63_AI_NAT_PHOTO_RID_5,
    Z63_AI_NAT_PHOTO_RID_6,
};

static const uint32_t k_imenu_rids[Z63_AI_NAT_SUBJECT_ROWS] = {
    Z63_AI_NAT_IMENU_RID_0, Z63_AI_NAT_IMENU_RID_1, Z63_AI_NAT_IMENU_RID_2,
    Z63_AI_NAT_IMENU_RID_3, Z63_AI_NAT_IMENU_RID_4, Z63_AI_NAT_IMENU_RID_5,
    Z63_AI_NAT_IMENU_RID_6,
};

static const uint32_t k_video16a_rids[Z63_AI_NAT_SUBJECT_ROWS] = {
    Z63_AI_NAT_V16A_RID_0, Z63_AI_NAT_V16A_RID_1, Z63_AI_NAT_V16A_RID_2,
    Z63_AI_NAT_V16A_RID_3, Z63_AI_NAT_V16A_RID_4, Z63_AI_NAT_V16A_RID_5,
    Z63_AI_NAT_V16A_RID_6,
};

static const uint32_t k_video169_text[Z63_AI_NAT_VIDEO169_ROWS] = {
    Z63_AI_NAT_V169_TXT_0, Z63_AI_NAT_V169_TXT_1,
};

static const uint32_t k_video169_rids[Z63_AI_NAT_VIDEO169_ROWS] = {
    Z63_AI_NAT_V169_RID_0, Z63_AI_NAT_V169_RID_1,
};

static int find_terminal(const FxNativeEvent *events, uint32_t *out_count) {
    if (!events || !out_count) return 0;
    for (uint32_t i = 0u; i < Z63_AI_NAT_EVENT_MAX; ++i) {
        if (((uint32_t)events[i].event & 0xFFFFu) == Z63_AI_NATIVE_EVENT_TERMINAL) {
            *out_count = i + 1u;
            return 1;
        }
    }
    return 0;
}

static int is_select_event(uint32_t ev) {
    return ev == Z63_AI_NATIVE_EVENT_SELECT_OK ||
           ev == Z63_AI_NATIVE_EVENT_SELECT_ALT ||
           ev == Z63_AI_NATIVE_EVENT_SELECT_RGHT ||
           ev == Z63_AI_NATIVE_EVENT_SELECT_MENU;
}

static int stock_page_valid(uint32_t kind, const FxNativePage *stock,
                            const FxNativeDescriptor *desc) {
    if (!stock || !desc || kind >= AI_KIND_COUNT)
        return 0;
    const FxAiPagePin *pin = &k_pins[kind];
    if ((stock->identity & 0xFFFFu) != Z63_AI_NATIVE_MENU_GROUP ||
        (stock->identity >> 16) != pin->page_id)
        return 0;
    if (!desc->header || !desc->rows || !desc->events ||
        desc->count != pin->base_count)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if ((uint64_t)(uintptr_t)stock != pin->page_va ||
        (uint64_t)stock->descriptor != pin->desc_va ||
        desc->flags != pin->desc_flags ||
        (uint64_t)desc->header != pin->header_va ||
        (uint64_t)desc->rows != pin->rows_va ||
        (uint64_t)desc->events != pin->events_va)
        return 0;
#endif
    const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)desc->rows;
    if (kind == AI_KIND_VIDEO169) {
        for (uint32_t i = 0u; i < Z63_AI_NAT_VIDEO169_ROWS; ++i) {
            if (rows[i].word[0] != k_video169_text[i] ||
                rows[i].word[6] != k_video169_rids[i])
                return 0;
        }
    } else {
        const uint32_t *rids = (kind == AI_KIND_PHOTO) ? k_photo_rids :
                               (kind == AI_KIND_IMENU) ? k_imenu_rids :
                               k_video16a_rids;
        for (uint32_t i = 0u; i < Z63_AI_NAT_SUBJECT_ROWS; ++i) {
            if (rows[i].word[0] != k_subject_text[i] ||
                rows[i].word[6] != rids[i])
                return 0;
        }
    }
    return 1;
}

static int copy_stock_handlers(FxNativeEvent out[Z63_AI_NAT_EVENT_MAX],
                               const FxNativeEvent *src,
                               uint64_t stock_cb, uintptr_t wrapper) {
    uint32_t count = 0u;
    if (!find_terminal(src, &count)) return 0;
    memcpy(out, src, (size_t)count * sizeof(FxNativeEvent));
    uint32_t wrapped = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t ev = (uint32_t)out[i].event & 0xFFFFu;
        if (ev == Z63_AI_NATIVE_EVENT_SELECT_OK ||
            ev == Z63_AI_NATIVE_EVENT_SELECT_ALT ||
            ev == Z63_AI_NATIVE_EVENT_SELECT_MENU) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
            if (out[i].callback != stock_cb) return 0;
#else
            (void)stock_cb;
#endif
            out[i].callback = (uint64_t)wrapper;
            out[i].condition = 0u;
            ++wrapped;
        }
    }
    return wrapped == 3u;
}

static int make_custom_handlers(FxNativeEvent out[Z63_AI_NAT_EVENT_MAX],
                                const FxNativeEvent *src, uint32_t src_count,
                                uintptr_t action, uint64_t next,
                                uint64_t back_next) {
    if (!src || !src_count || src_count > Z63_AI_NAT_EVENT_MAX)
        return 0;
    memcpy(out, src, (size_t)src_count * sizeof(FxNativeEvent));
    int terminal = 0;
    for (uint32_t i = 0u; i < src_count; ++i) {
        uint32_t ev = (uint32_t)out[i].event & 0xFFFFu;
        if (ev == Z63_AI_NATIVE_EVENT_TERMINAL) terminal = 1;
        if (is_select_event(ev)) {
            out[i].callback = (uint64_t)action;
            out[i].condition = 0u;
            out[i].next = next;
        } else if (back_next && ev == Z63_AI_NATIVE_EVENT_BACK) {
            out[i].callback = (uint64_t)fxi_ai_action_handled;
            out[i].condition = 0u;
            out[i].next = back_next;
        }
    }
    return terminal;
}

FXI_AI_HIDDEN int fxi_ai_build_stock_page(FxAiNativeState *st, uint32_t kind) {
    if (!st || kind >= AI_KIND_COUNT) return 0;
    FxAiStockPage *dst = &st->pages[kind];
    if (dst->built) return 1;

    const FxAiPagePin *pin = &k_pins[kind];
    const FxNativePage *stock = fxi_ai_stock_original(pin->page_id);
    if (!stock) return 0;
    const FxNativeDescriptor *desc = (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    if (!stock_page_valid(kind, stock, desc)) return 0;
    const FxNativeRow *stock_rows = (const FxNativeRow *)(uintptr_t)desc->rows;
    const uintptr_t *stock_events = (const uintptr_t *)(uintptr_t)desc->events;

    if (kind == AI_KIND_VIDEO169 && !fxi_ai_build_stock_page(st, AI_KIND_VIDEO16A))
        return 0;

    memset(dst, 0, sizeof(*dst));
    dst->page = *stock;
    dst->descriptor = *desc;
    dst->base_count = pin->base_count;
    memcpy(dst->rows, stock_rows, (size_t)desc->count * sizeof(FxNativeRow));
    memcpy(dst->events, stock_events, (size_t)desc->count * sizeof(uintptr_t));

    if (pin->direct_handlers) {
        if (!st->nav_count) {
            const FxNativeEvent *tpl = (const FxNativeEvent *)(uintptr_t)stock_events[1];
            uint32_t tpl_count = 0u;
            if (!tpl || !find_terminal(tpl, &tpl_count)) return 0;
            memcpy(st->nav_template, tpl, (size_t)tpl_count * sizeof(FxNativeEvent));
            st->nav_count = tpl_count;
        }
        for (uint32_t row = 0u; row < pin->base_count; ++row) {
            const FxNativeEvent *src = (const FxNativeEvent *)(uintptr_t)stock_events[row];
            uintptr_t wrapper = fxi_ai_subject_wrapper(kind, row);
            if (!src || !wrapper ||
                !copy_stock_handlers(dst->handlers[row], src, pin->stock_cb, wrapper))
                return 0;
            dst->events[row] = (uintptr_t)dst->handlers[row];
        }
        if (!st->donor_ready) {
            st->row_donor = dst->rows[1];
            st->donor_ready = 1u;
        }
        uint32_t add = pin->base_count;
        dst->rows[add] = dst->rows[1];
        dst->rows[add].word[0] = Z63_AI_NAT_TEXT_ROW;
        dst->rows[add].word[2] = Z63_AI_NATIVE_NO_ICON;
        dst->rows[add].word[4] = (dst->rows[add].word[4] & ~Z63_AI_NATIVE_ROW_CLR_MASK) |
                                 Z63_AI_NATIVE_ROW_SUBMENU_BIT;
        dst->rows[add].word[5] = Z63_AI_NATIVE_NO_ICON;
        dst->rows[add].word[6] = Z63_AI_NAT_ROW_ID;
        if (!make_custom_handlers(dst->handlers[add], st->nav_template,
                                  st->nav_count, (uintptr_t)fxi_ai_action_open_model,
                                  (uint64_t)Z63_AI_NATIVE_MODEL_PAGE, 0u))
            return 0;
        dst->events[add] = (uintptr_t)dst->handlers[add];
    } else {
        FxAiStockPage *video = &st->pages[AI_KIND_VIDEO16A];
        uint32_t tpl_count = 0u;
        if (!video->built || !find_terminal(video->handlers[1], &tpl_count))
            return 0;
        uint32_t add = pin->base_count;
        dst->rows[add] = dst->rows[0];
        dst->rows[add].word[0] = Z63_AI_NAT_TEXT_ROW;
        dst->rows[add].word[2] = Z63_AI_NATIVE_NO_ICON;
        dst->rows[add].word[4] = (dst->rows[add].word[4] & ~Z63_AI_NATIVE_ROW_CLR_MASK) |
                                 Z63_AI_NATIVE_ROW_SUBMENU_BIT;
        dst->rows[add].word[5] = Z63_AI_NATIVE_NO_ICON;
        dst->rows[add].word[6] = Z63_AI_NAT_ROW_ID;
        if (!make_custom_handlers(dst->handlers[add], video->handlers[1], tpl_count,
                                  (uintptr_t)fxi_ai_action_open_model,
                                  (uint64_t)Z63_AI_NATIVE_MODEL_PAGE, 0u))
            return 0;
        dst->events[add] = (uintptr_t)dst->handlers[add];
    }

    dst->descriptor.rows = (uintptr_t)dst->rows;
    dst->descriptor.events = (uintptr_t)dst->events;
    dst->descriptor.count = (uint16_t)(pin->base_count + 1u);
    dst->page.descriptor = (uintptr_t)&dst->descriptor;
    dst->built = 1u;
    return 1;
}

FXI_AI_HIDDEN int fxi_ai_build_model_page(FxAiNativeState *st) {
    if (!st || !fxi_ai_build_stock_page(st, AI_KIND_PHOTO) ||
        !st->donor_ready || !st->nav_count)
        return 0;
    FxAiStockPage *base = &st->pages[AI_KIND_PHOTO];
    FxAiModelPage *dst = &st->model;
    int slot = fxi_ai_subject_slot(fxi_ai_current_subject());

    uint32_t texts[Z63_AI_NAT_ROWS_MAX];
    uintptr_t actions[Z63_AI_NAT_ROWS_MAX];
    uint32_t count = 0u;
    texts[count] = Z63_AI_NAT_TEXT_STOCK;
    actions[count++] = (uintptr_t)fxi_ai_pick_stock;
    if (slot == (int)FX_Z63_AI_SLOT_BIRD) {
        texts[count] = Z63_AI_NAT_TEXT_BIRD_V2;
        actions[count++] = (uintptr_t)fxi_ai_pick_opt_or_v2;
        texts[count] = Z63_AI_NAT_TEXT_BIRD_V3;
        actions[count++] = (uintptr_t)fxi_ai_pick_bird_v3;
        texts[count] = Z63_AI_NAT_TEXT_BIRD_V3_CAL;
        actions[count++] = (uintptr_t)fxi_ai_pick_bird_v3_cal;
        texts[count] = Z63_AI_NAT_TEXT_BIRD_V4;
        actions[count++] = (uintptr_t)fxi_ai_pick_bird_v4;
    } else if (slot >= 0) {
        texts[count] = Z63_AI_NAT_TEXT_OPT;
        actions[count++] = (uintptr_t)fxi_ai_pick_opt_or_v2;
    }

    memset(dst->rows, 0, sizeof(dst->rows));
    memset(dst->events, 0, sizeof(dst->events));
    for (uint32_t i = 0u; i < count; ++i) {
        dst->rows[i] = st->row_donor;
        dst->rows[i].word[0] = texts[i];
        dst->rows[i].word[2] = Z63_AI_NATIVE_NO_ICON;
        dst->rows[i].word[4] &= ~Z63_AI_NATIVE_MODEL_CLR_MASK;
        dst->rows[i].word[5] = Z63_AI_NATIVE_NO_ICON;
        dst->rows[i].word[6] = Z63_AI_NAT_ROW_BASE + i;
        if (!make_custom_handlers(dst->handlers[i], st->nav_template,
                                  st->nav_count, actions[i],
                                  Z63_AI_NATIVE_NEXT_STAY,
                                  Z63_AI_NATIVE_NEXT_BACK_HIST))
            return 0;
        dst->events[i] = (uintptr_t)dst->handlers[i];
    }

    const uint8_t *hdr_src = (const uint8_t *)(uintptr_t)base->descriptor.header;
    if (!hdr_src) return 0;
    memcpy(dst->header, hdr_src, Z63_AI_NAT_HEADER_BYTES);
    uint32_t title = Z63_AI_NAT_TEXT_TITLE;
    memcpy(dst->header + Z63_AI_NAT_HEADER_TITLE_OFF, &title, sizeof(title));

    dst->descriptor = base->descriptor;
    dst->descriptor.header = (uintptr_t)dst->header;
    dst->descriptor.rows = (uintptr_t)dst->rows;
    dst->descriptor.events = (uintptr_t)dst->events;
    dst->descriptor.count = (uint16_t)count;

    for (uint32_t i = 0u; i < 5u; ++i)
        dst->callbacks[i] = (uintptr_t)fxi_ai_action_handled;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    dst->callbacks[2] = (uintptr_t)Z63_AI_NAT_BACK_CB;
#endif
    FxNativePage source = base->page;
    source.callbacks = 0u;
    memset(&dst->page, 0, sizeof(dst->page));
    uint32_t identity = (Z63_AI_NATIVE_MODEL_PAGE << 16) | (base->page.identity & 0xFFFFu);
    fx_native_page_initialize(&dst->page, &source, identity,
                              (uintptr_t)&dst->descriptor, dst->callbacks, 0);
    dst->built = 1u;
    return 1;
}
