/* PIE-safe native Photo menu page projection for Nikon Z6III C2.01.
 * Ported cleanly from 57fe7261 photo_menu.c & menu.c without item51 coupling.
 * All raw firmware hex addresses reside in photo_native_pages_addrs.h.
 * Zero .data.rel.ro: all state lives in zero-initialized .bss and runtime
 * callback/profile structs are constructed on the stack. */
#include "photo_native_pages_internal.h"
#include "photo_sdr_slot.h"
#include "../module_services/photo_tools_addrs.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef FxNativePage *(*FxZ63PageOverrideFn)(void *owner, uint32_t page_id);

/* Defined by Worker 1 (native_page_override.c); weak for standalone compile. */
__attribute__((weak)) extern int fx_z63_menu_register_page_override(
    uint32_t page_id, FxZ63PageOverrideFn fn);
__attribute__((weak)) extern FxNativePage *fx_z63_page_original(
    uint32_t group, uint32_t id);

/* Local menu-place constants matching z63_ext_abi.h (no cross-dir coupling). */
enum {
    PNP_PLACE_PHOTO_IMAGE = 14u,
    PNP_PLACE_PHOTO_AREA  = 15u,
    PNP_PLACE_PHOTO_TONE  = 16u,
};

typedef struct {
    FxZ63PhotoImageAreaMenu image_area_menu;
    FxZ63PhotoAreaMenu area_menu;
    FxZ63PhotoToneMenu tone_menu;
    FxNativeMenu sdr_menu;
    const FxNativePage *stock_image;
    const FxNativePage *stock_area;
    const FxNativePage *stock_tone;
    FxZ63PhotoNativeCallbacks cbs;
    uint64_t sdr_token;
    uint32_t sdr_epoch, sdr_open_pick;
    _Atomic uint32_t installed;
    _Atomic uint32_t active;
} FxZ63PhotoNativeState;

/* Pure zero-initialized .bss (no absolute pointer relocations). */
static FxZ63PhotoNativeState s_pnp;

static uint32_t pnp_noop(void *context) {
    (void)context;
    return 1u;
}

static uint32_t dispatch_action(uint32_t action) {
    if (!atomic_load_explicit(&s_pnp.active, memory_order_acquire))
        return 0u;
    int (*fn)(uint32_t) = s_pnp.cbs.menu_action;
    if (!fn)
        return 0u;
    return fn(action) ? 1u : 0u;
}

/* Photo only. Do not enable the dormant RAW and image-area overrides. */
static FxZ63Menu2Slot *sdr_slot_locked(FxZ63FeatureState *fs) {
    FxZ63Menu2Slot *choice = 0, *gate = 0;
    for (uint32_t i = 0; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (!sl->in_use || !sl->visible || !sl->enabled) continue;
        if (fx_z63_menu2_sdr_choice(sl)) choice = sl;
        if (fx_z63_photo_switch(sl)) gate = sl;
    }
    /* The toggle and native rows use separate leases of z63.menu. */
    return gate && gate->value && gate->token && choice && choice->token &&
           choice->owner == gate->owner && choice->generation == gate->generation ? choice : 0;
}

enum SdrOperation { SDR_PROBE, SDR_OPEN, SDR_CHILD, SDR_JPEG, SDR_HEIF, SDR_ULTRA };
enum { SDR_ROWS = 3 };
_Static_assert(FX_Z63_PHOTO_SDR_HEIF_ROW_ID == FX_Z63_PHOTO_SDR_JPEG_ROW_ID + 1u &&
               FX_Z63_PHOTO_SDR_ULTRA_ROW_ID == FX_Z63_PHOTO_SDR_JPEG_ROW_ID + 2u, "SDR row order");

static int sdr_access(FxPortState *s, enum SdrOperation action, uint32_t *choice) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load(&s_pnp.active) || !atomic_load(&fs->gate.master_on)) return 0;
    /* Reconfirming the same live choice must not disarm the next shot.
     * Keep stock reads outside the menu lock, and validate the lease below. */
    int settled = action >= SDR_HEIF && fx_z63_photo_tools_sdr_shown() != 0;
    uint32_t epoch = fx_z63_photo_tools_sdr_epoch();
    if (!epoch) return 0;
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        /* Do not leave an old HEIF shot armed behind a rejected reversal. */
        if (action >= SDR_JPEG && epoch == s_pnp.sdr_epoch &&
            (action == SDR_JPEG || (uint32_t)action - SDR_JPEG != s_pnp.sdr_open_pick))
            fx_z63_photo_tools_sdr_revoke();
        atomic_store(&fs->menu2.dirty, 1u);
        return 0;
    }
    FxZ63Menu2Slot *sl = sdr_slot_locked(fs);
    int ok = sl != 0;
    if (sl && action == SDR_OPEN) {
        /* The WLM declares two or three options. Do not expose an action an
         * older module cannot consume. Freeze the row count for this lease. */
        s_pnp.sdr_menu.descriptor.count = (uint16_t)sl->option_count;
        s_pnp.sdr_open_pick = sl->value;
        s_pnp.sdr_token = sl->token;
        s_pnp.sdr_epoch = epoch;
    } else if (sl && action != SDR_PROBE) {
        ok = sl->token == s_pnp.sdr_token && epoch == s_pnp.sdr_epoch &&
             sl->option_count == s_pnp.sdr_menu.descriptor.count;
        if (ok && choice) *choice = sl->value;
        uint32_t target = action == SDR_CHILD ? sl->value : (uint32_t)action - SDR_JPEG;
        if (action != SDR_CHILD && target >= sl->option_count) ok = 0;
        if (ok && action != SDR_CHILD && !(settled && sl->value == target)) {
            sl->value = target;
            fx_z63_menu2_push_event_locked(sl, 1u, sl->value);
            atomic_store(&fs->menu2.dirty, 1u);
        }
    }
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    return ok;
}

static int sdr_allowed(void *owner) {
    return sdr_access(owner, SDR_PROBE, 0);
}

static int sdr_select(uint32_t action) {
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    uint32_t index = action == FX_Z63_PNP_ACT_SDR_JPEG ? 0u : action == FX_Z63_PNP_ACT_SDR_HEIF ? 1u :
                     action == FX_Z63_PNP_ACT_SDR_ULTRA ? 2u : SDR_ROWS;
    if (cur != &s_pnp.sdr_menu.page || index >= SDR_ROWS || index >= s_pnp.sdr_menu.descriptor.count ||
        fx_native_page_row_index(cur) != index || cur->descriptor != (uintptr_t)&s_pnp.sdr_menu.descriptor ||
        s_pnp.sdr_menu.rows[index].word[6] != FX_Z63_PHOTO_SDR_JPEG_ROW_ID + index)
        return 0;
    return sdr_access(fx_port_state(), (enum SdrOperation)(SDR_JPEG + index), 0);
}

static int sdr_mark(FxNativePage *page, int enter) {
    /* The checkmark follows the current lease's absolute choice, including
     * pending and paused picks. It never grants permission to encode. */
    uint32_t selected = 0u;
    int enabled = sdr_access(fx_port_state(), SDR_CHILD, &selected);
    if (!fx_z63_photo_tools_menu_preimage_ok()) return 0;
    for (uint32_t i = 0; i < s_pnp.sdr_menu.descriptor.count; ++i) {
        uint32_t id = s_pnp.sdr_menu.rows[i].word[6];
        uint32_t on = enabled && selected == i;
        if (on && enter && FX_PORT_FN(Z63_PT_UI_STATE_SITE, uint32_t (*)(void))() != 1u)
            FX_PORT_FN(Z63_PT_UI_ITEM_SITE, void (*)(FxNativePage *, uint32_t))(page, id);
        (void)FX_PORT_FN(Z63_PT_UI_FOCUS_SITE, uint64_t (*)(FxNativePage *, uint32_t, uint32_t))(page, id, on);
    }
    return enabled;
}

/* Under the existing GUI lock. Release the SDR label cache without resetting
 * Nikon's row enablement, selected tone or the HLG widget. */
void fx_z63_photo_sdr_refresh(FxNativePage *page) {
    const FxPortHal *hal = fx_port_hal();
    if (page == &s_pnp.sdr_menu.page) {
        int enabled = sdr_mark(page, 0);
        for (uint32_t i = 0; i < s_pnp.sdr_menu.descriptor.count; ++i) {
            const FxNativeRow *r = &s_pnp.sdr_menu.rows[i];
            (void)fx_native_text_prepare(hal->ui.text, page, r->word[6], r->word[0], 0u, enabled, 0);
        }
        return;
    }
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    if (page->identity != Z63_PNP_IDENTITY_TONE || !d || !d->events || !d->count ||
        ((const uintptr_t *)d->events)[0] != s_pnp.tone_menu.events[0]) return;
    (void)fx_native_row_arrow(hal->ui.visibility, page, Z63_PNP_TONE_ROW0_ID, sdr_allowed(fx_port_state()));
    const FxNativeTextProfile *text = hal->ui.text;
    if (!text || !text->row_lookup || !text->release_text || !fx_native_page_rows(page)) return;
    void *row = FX_PORT_FN(text->row_lookup, void *(*)(uint32_t, void *))(
        Z63_PNP_TONE_ROW0_ID, fx_native_page_rows(page));
    if (!row || *(const uintptr_t *)((const uint8_t *)row + 0x48u) != text->row_draw) return;
    (void)FX_PORT_FN(text->release_text, uint32_t (*)(void *))(row);
    FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(row, 1u);
}

void fx_z63_photo_sdr_bind(FxZ63PhotoNativeConfig *cfg, FxZ63PhotoNativeCallbacks *cbs) {
    cfg->nav_events = fx_port_nav_table(fx_port_state());
    cbs->sdr_menu_allowed = sdr_allowed;
    cbs->menu_action = sdr_select;
}

uint32_t fx_z63_photo_sdr_open(void *context) {
    (void)context;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur || cur->identity != Z63_PNP_IDENTITY_TONE || fx_native_page_row_index(cur) != 0u) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || !d->count || !d->events || !d->rows ||
        ((const uintptr_t *)d->events)[0] != s_pnp.tone_menu.events[0] ||
        ((const FxNativeRow *)d->rows)[0].word[6] != Z63_PNP_TONE_ROW0_ID) return 0;
    return (uint32_t)sdr_access(fx_port_state(), SDR_OPEN, 0);
}

uint32_t fxi_pnp_sdr_alt_right(void *context) {
    return (((uint32_t (*)(void *))(uintptr_t)Z63_PNP_RIGHT_CONDITION)(context) & 1u) &&
           fx_z63_photo_sdr_open(context);
}

uint32_t fx_z63_photo_select_jpeg(void *context) {
    (void)context;
    return dispatch_action(FX_Z63_PNP_ACT_SDR_JPEG);
}

uint32_t fx_z63_photo_select_heif(void *context) {
    (void)context;
    return dispatch_action(FX_Z63_PNP_ACT_SDR_HEIF);
}

FXI_PNP_HIDDEN uint32_t fxi_pnp_toggle_raw(void *context) {
    (void)context;
    return dispatch_action(FX_Z63_PNP_ACT_RAW_TOGGLE);
}

FXI_PNP_HIDDEN uint32_t fxi_pnp_select_239(void *context) {
    (void)context;
    return dispatch_action(FX_Z63_PNP_ACT_WIDE_239);
}

FXI_PNP_HIDDEN uint32_t fxi_pnp_select_6524(void *context) {
    (void)context;
    return dispatch_action(FX_Z63_PNP_ACT_WIDE_6524);
}

uint64_t fx_z63_photo_area_item(uint32_t setting) {
    switch (setting) {
    case FX_Z63_PNP_AREA_DX:   return Z63_PNP_AREA_ROW1_ID;
    case FX_Z63_PNP_AREA_169:  return Z63_PNP_AREA_ROW4_ID;
    case FX_Z63_PNP_AREA_11:   return Z63_PNP_AREA_ROW3_ID;
    case FX_Z63_PNP_AREA_FX:
    default:                   return Z63_PNP_AREA_ROW0_ID;
    }
}

uint32_t fx_z63_photo_area_enter(void *handle) {
    FxNativePage *page = (FxNativePage *)handle;
    if (!page)
        return 0u;
    (void)dispatch_action(FX_Z63_PNP_ACT_AREA_ENTER);
    uint32_t (*enter)(FxNativePage *) = s_pnp.cbs.stock_enter;
    return enter ? enter(page) : 0u;
}

uint32_t fx_z63_photo_native_place_to_page(uint32_t place) {
    switch (place) {
    case PNP_PLACE_PHOTO_IMAGE: return FX_Z63_PHOTO_IMAGE_PAGE;
    case PNP_PLACE_PHOTO_AREA:  return FX_Z63_PHOTO_AREA_PAGE;
    case PNP_PLACE_PHOTO_TONE:  return FX_Z63_PHOTO_TONE_PAGE;
    default:                    return 0u;
    }
}

static int register_all(FxZ63PageOverrideFn fn) {
    if (!fx_z63_menu_register_page_override) return 0;
    int rc = fx_z63_menu_register_page_override(FX_Z63_PHOTO_IMAGE_PAGE, fn);
    rc |= fx_z63_menu_register_page_override(FX_Z63_PHOTO_AREA_PAGE, fn);
    rc |= fx_z63_menu_register_page_override(FX_Z63_PHOTO_TONE_PAGE, fn);
    rc |= fx_z63_menu_register_page_override(FX_Z63_PHOTO_SDR_PAGE, fn);
    return rc == 0;
}

static int stock_page_ptr_ok(const FxNativePage *p, uint32_t identity,
                             uintptr_t desc_addr, uintptr_t cb_addr) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return p && p->identity == identity &&
           p->descriptor == desc_addr && p->callbacks == cb_addr;
#else
    (void)desc_addr;
    (void)cb_addr;
    return p && p->identity == identity && p->descriptor != 0u && p->callbacks != 0u;
#endif
}

typedef struct {
    const FxNativePage *page_image;
    const FxNativePage *page_area;
    const FxNativePage *page_tone;
    const FxNativeDescriptor *desc_image;
    const FxNativeDescriptor *desc_area;
    const FxNativeDescriptor *desc_tone;
    const FxNativeRow *rows_image;
    const FxNativeRow *rows_area;
    const FxNativeRow *rows_tone;
    const uintptr_t *events_image;
    const uintptr_t *events_area;
    const uintptr_t *events_tone;
    const uintptr_t *cb_area;
    const FxNativeEvent *handlers_image;
    const FxNativeEvent *handlers_area;
    const FxNativeEvent *handlers_tone;
} FxPnpStockRefs;

static int pnp_resolve_stock(FxPnpStockRefs *r) {
    r->page_image = fx_z63_page_original(2u, FX_Z63_PHOTO_IMAGE_PAGE);
    r->page_area  = fx_z63_page_original(2u, FX_Z63_PHOTO_AREA_PAGE);
    r->page_tone  = fx_z63_page_original(2u, FX_Z63_PHOTO_TONE_PAGE);
    if (!stock_page_ptr_ok(r->page_image, Z63_PNP_IDENTITY_IMAGE,
                           Z63_PNP_IMAGE_DESC_ADDR, Z63_PNP_IMAGE_CALLBACKS_ADDR) ||
        !stock_page_ptr_ok(r->page_area, Z63_PNP_IDENTITY_AREA,
                           Z63_PNP_AREA_DESC_ADDR, Z63_PNP_AREA_CALLBACKS_ADDR) ||
        !stock_page_ptr_ok(r->page_tone, Z63_PNP_IDENTITY_TONE,
                           Z63_PNP_TONE_DESC_ADDR, Z63_PNP_TONE_CALLBACKS_ADDR))
        return 0;

    r->desc_image   = (const FxNativeDescriptor *)r->page_image->descriptor;
    r->desc_area    = (const FxNativeDescriptor *)r->page_area->descriptor;
    r->desc_tone    = (const FxNativeDescriptor *)r->page_tone->descriptor;
    r->rows_image   = (const FxNativeRow *)r->desc_image->rows;
    r->rows_area    = (const FxNativeRow *)r->desc_area->rows;
    r->rows_tone    = (const FxNativeRow *)r->desc_tone->rows;
    r->events_image = (const uintptr_t *)r->desc_image->events;
    r->events_area  = (const uintptr_t *)r->desc_area->events;
    r->events_tone  = (const uintptr_t *)r->desc_tone->events;
    r->cb_area      = (const uintptr_t *)r->page_area->callbacks;

#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (r->desc_image->rows != Z63_PNP_IMAGE_ROWS_ADDR ||
        r->desc_image->events != Z63_PNP_IMAGE_EVENTS_ADDR ||
        r->desc_area->rows != Z63_PNP_AREA_ROWS_ADDR ||
        r->desc_area->events != Z63_PNP_AREA_EVENTS_ADDR ||
        r->desc_tone->rows != Z63_PNP_TONE_ROWS_ADDR ||
        r->desc_tone->events != Z63_PNP_TONE_EVENTS_ADDR ||
        r->events_image[1] != Z63_PNP_IMAGE_EV1_ADDR ||
        r->events_area[4] != Z63_PNP_AREA_EV4_ADDR ||
        r->events_tone[0] != Z63_PNP_TONE_EV0_ADDR || r->events_tone[1] != Z63_PNP_TONE_EV1_ADDR ||
        ((const uintptr_t *)r->page_tone->callbacks)[0] != Z63_PNP_TONE_ENTER ||
        ((const uintptr_t *)r->page_tone->callbacks)[2] != Z63_PNP_PAGE_CLOSE_CB)
        return 0;
#else
    if (!r->rows_image || !r->rows_area || !r->rows_tone ||
        !r->events_image || !r->events_area || !r->events_tone || !r->cb_area ||
        !r->events_image[1] || !r->events_area[4] || !r->events_tone[0])
        return 0;
#endif

    r->handlers_image = (const FxNativeEvent *)(uintptr_t)r->events_image[1];
    r->handlers_area  = (const FxNativeEvent *)(uintptr_t)r->events_area[0];
    r->handlers_tone  = (const FxNativeEvent *)(uintptr_t)r->events_tone[0];
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return (uintptr_t)r->handlers_area == Z63_PNP_AREA_HANDLERS_ADDR;
#else
    return r->handlers_area != 0;
#endif
}

static uint32_t sdr_select_ultra(void *context) {
    (void)context;
    return dispatch_action(FX_Z63_PNP_ACT_SDR_ULTRA);
}

static uint32_t sdr_enter(void *context) {
    FxNativePage *page = context;
    if (page != &s_pnp.sdr_menu.page) return 0u;
    (void)sdr_mark(page, 1);
    return 1u;
}

static int pnp_build_sdr_menu(const FxZ63PhotoNativeConfig *cfg,
                              const FxZ63PhotoNativeCallbacks *cbs,
                              const FxPnpStockRefs *r) {
    uintptr_t noop = (cbs && cbs->noop_cb) ? cbs->noop_cb : (uintptr_t)pnp_noop;
    uintptr_t close_cb = cfg->page_close_cb ? cfg->page_close_cb
                                            : (uintptr_t)Z63_PNP_PAGE_CLOSE_CB;
    uintptr_t sdr_callbacks[5] = {(uintptr_t)sdr_enter, noop, close_cb, noop, noop};
    /* Use Port navigation. Tone-specific scrolling callbacks expect SDR/HLG widgets. */
    const FxNativeEvent *nav_events = cfg->nav_events;
    if (!nav_events || nav_events[0].event != Z63_PNP_EV_BACK) return 0;

    const FxNativeEntry sdr_entries[SDR_ROWS] = {
        {cfg->sdr_jpeg_text, FX_Z63_PHOTO_SDR_JPEG_ROW_ID, 0u, 0u,
         (uintptr_t)fx_z63_photo_select_jpeg, FX_Z63_PHOTO_TONE_PAGE},
        {cfg->sdr_heif_text, FX_Z63_PHOTO_SDR_HEIF_ROW_ID, 0u, 0u,
         (uintptr_t)fx_z63_photo_select_heif, FX_Z63_PHOTO_TONE_PAGE},
        {Z63_TEXT_SDR_ULTRA, FX_Z63_PHOTO_SDR_ULTRA_ROW_ID, 0u, 0u,
         (uintptr_t)sdr_select_ultra, FX_Z63_PHOTO_TONE_PAGE},
    };
    const FxNativeMenuProfile sdr_profile = {
        r->page_tone, &r->rows_tone[0], nav_events, Z63_PNP_EV_TERMINAL, Z63_PNP_EV_BACK,
        {Z63_PNP_EV_SELECT_0, Z63_PNP_EV_SELECT_1, Z63_PNP_EV_SELECT_2, Z63_PNP_EV_SELECT_3},
        Z63_PNP_NEXT_STAY, FX_Z63_PHOTO_TONE_PAGE,
    };

    memset(&s_pnp.sdr_menu, 0, sizeof(s_pnp.sdr_menu));
    if (fx_native_menu_build(&s_pnp.sdr_menu, &sdr_profile, FX_Z63_PHOTO_SDR_PAGE,
                             cfg->sdr_title_text, sdr_entries, SDR_ROWS, sdr_callbacks) != FX_OK) return 0;
    for (uint32_t i = 0; i < SDR_ROWS; ++i) {
        for (uint32_t k = 0; k < FX_NATIVE_EVENTS; ++k) {
            FxNativeEvent *e = &s_pnp.sdr_menu.handlers[i][k];
            if (e->event == Z63_PNP_EV_TERMINAL) break;
            if (e->event == Z63_PNP_EV_SELECT_2) {
                e->condition = nav_events[k].condition;
                e->callback = noop;
                e->next = Z63_PNP_NEXT_STAY;
            } else if (e->callback == sdr_entries[i].action) {
                /* Nikon only vetoes the transition on a failed condition. */
                e->condition = e->callback;
                e->callback = noop;
            } else if (e->next == Z63_PNP_NEXT_HISTORY) {
                e->next = FX_Z63_PHOTO_TONE_PAGE;
            }
        }
    }
    return 1;
}

int fx_z63_photo_native_init(const FxZ63PhotoNativeConfig *cfg,
                             const FxZ63PhotoNativeCallbacks *cbs) {
    fx_z63_photo_native_stop();
    if (!cfg || !cfg->raw_text || !cfg->text_43 || !cfg->text_239 ||
        !cfg->text_6524 || !cfg->sdr_row_text || !cfg->sdr_title_text ||
        !cfg->sdr_jpeg_text || !cfg->sdr_heif_text || !fx_z63_page_original)
        return 0;

    FxPnpStockRefs r;
    if (!pnp_resolve_stock(&r))
        return 0;

    if (fx_z63_photo_image_area_layout(
            &s_pnp.image_area_menu, r.page_image, r.desc_image, r.rows_image,
            r.events_image, r.handlers_image, 0, cfg->raw_text,
            FX_Z63_PHOTO_RAW_ROW_ID) != FX_OK ||
        fx_z63_photo_area_layout(
            &s_pnp.area_menu, r.page_area, r.desc_area, r.rows_area,
            r.events_area, r.handlers_area, r.cb_area,
            cfg->text_43, cfg->text_239, cfg->text_6524,
            cfg->enable_wide_rows, cfg->remap_43_label) != FX_OK ||
        fx_z63_photo_tone_layout(
            &s_pnp.tone_menu, r.page_tone, r.desc_tone, r.rows_tone,
            r.events_tone, r.handlers_tone, cfg->sdr_row_text,
            FX_Z63_PHOTO_SDR_PAGE) != FX_OK ||
        !pnp_build_sdr_menu(cfg, cbs, &r)) {
        memset(&s_pnp, 0, sizeof(s_pnp));
        return 0;
    }

    s_pnp.stock_image = r.page_image;
    s_pnp.stock_area = r.page_area;
    s_pnp.stock_tone = r.page_tone;
    if (cbs)
        s_pnp.cbs = *cbs;
    atomic_store_explicit(&s_pnp.installed, 1u, memory_order_release);
    atomic_store_explicit(&s_pnp.active, 1u, memory_order_release);
    if (!register_all(fx_z63_photo_native_project)) {
        fx_z63_photo_native_stop();
        return 0;
    }
    return 1;
}

void fx_z63_photo_native_set_callbacks(const FxZ63PhotoNativeCallbacks *cbs) {
    if (cbs)
        s_pnp.cbs = *cbs;
    else
        memset(&s_pnp.cbs, 0, sizeof(s_pnp.cbs));
}

void fx_z63_photo_native_set_active(int active) {
    atomic_store_explicit(&s_pnp.active, active ? 1u : 0u, memory_order_release);
}

void fx_z63_photo_native_stop(void) {
    atomic_store_explicit(&s_pnp.active, 0u, memory_order_release);
    if (atomic_exchange_explicit(&s_pnp.installed, 0u, memory_order_acq_rel))
        register_all(0);
    memset(&s_pnp.cbs, 0, sizeof(s_pnp.cbs));
    s_pnp.sdr_token = 0u;
    s_pnp.sdr_epoch = 0u;
    s_pnp.stock_image = 0;
    s_pnp.stock_area = 0;
    s_pnp.stock_tone = 0;
}

int fx_z63_photo_native_installed(void) {
    return atomic_load_explicit(&s_pnp.installed, memory_order_acquire) != 0u;
}

FxNativePage *fx_z63_photo_native_project(void *owner, uint32_t page_id) {
    int is_custom = (page_id == FX_Z63_PHOTO_SDR_PAGE);
    if (!atomic_load_explicit(&s_pnp.installed, memory_order_acquire) ||
        !atomic_load_explicit(&s_pnp.active, memory_order_acquire))
        return is_custom ? 0 : (fx_z63_page_original ? fx_z63_page_original(2u, page_id) : 0);

    if (!is_custom && page_id != FX_Z63_PHOTO_TONE_PAGE &&
        (!s_pnp.cbs.menu_allowed || !s_pnp.cbs.menu_allowed(owner)))
        return fx_z63_page_original ? fx_z63_page_original(2u, page_id) : 0;

    if (page_id == FX_Z63_PHOTO_IMAGE_PAGE &&
        stock_page_ptr_ok(s_pnp.stock_image, Z63_PNP_IDENTITY_IMAGE,
                          Z63_PNP_IMAGE_DESC_ADDR, Z63_PNP_IMAGE_CALLBACKS_ADDR))
        return &s_pnp.image_area_menu.page;

    if (page_id == FX_Z63_PHOTO_AREA_PAGE &&
        stock_page_ptr_ok(s_pnp.stock_area, Z63_PNP_IDENTITY_AREA,
                          Z63_PNP_AREA_DESC_ADDR, Z63_PNP_AREA_CALLBACKS_ADDR))
        return &s_pnp.area_menu.page;

    if (page_id == FX_Z63_PHOTO_TONE_PAGE &&
        stock_page_ptr_ok(s_pnp.stock_tone, Z63_PNP_IDENTITY_TONE,
                          Z63_PNP_TONE_DESC_ADDR, Z63_PNP_TONE_CALLBACKS_ADDR)) {
        int sdr_ok = s_pnp.cbs.sdr_menu_allowed ? s_pnp.cbs.sdr_menu_allowed(owner) : 0;
        return sdr_ok ? &s_pnp.tone_menu.page : (FxNativePage *)s_pnp.stock_tone;
    }

    if (page_id == FX_Z63_PHOTO_SDR_PAGE) {
        if (s_pnp.sdr_menu.page.identity && sdr_access(owner, SDR_CHILD, 0))
            return &s_pnp.sdr_menu.page;
        return 0;
    }

    return fx_z63_page_original ? fx_z63_page_original(2u, page_id) : 0;
}
