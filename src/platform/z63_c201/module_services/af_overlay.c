/* camera.af.subject_overlay v1 on Z6III C2.01 (PIE-safe FxZ63ModuleService).
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_af_overlay.c
 * and z63_af_overlay_menu_hook.c with self-contained text & menu storage.
 * Raw firmware hex addresses live solely in af_overlay_addrs.h (R-ARCH-11). */
#include "services.h"
#include "af_overlay_addrs.h"
#include "port_af_overlay.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

extern const FxZ63ModuleService fx_z63_af_overlay_service;
extern int fx_z63_app_ready(void);

typedef FxNativePage *(*FxAfPageOverrideFn)(void *owner, uint32_t page_id);

/* Optional weak hooks supplied by the Port shell or host fixtures. */
__attribute__((weak)) extern int fx_z63_menu_register_page_override(uint32_t page_id,
                                                                    FxAfPageOverrideFn fn);
__attribute__((weak)) extern FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);

#define AF_SPINS 200000u

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[Z63_AF_OVL_ALL_ROWS];
    uintptr_t events[Z63_AF_OVL_ALL_ROWS];
    FxNativeEvent handlers[FX_NATIVE_EVENTS];
    FxNativeEvent navigation[FX_NATIVE_EVENTS];
    FxNativeMenu option_menu;
    uint32_t built;
} AfOverlayMenuState;

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t feature_on;
    _Atomic uint32_t selected;
    _Atomic uint32_t owner;
    _Atomic uint32_t owner_generation;
    _Atomic uint32_t event;
    _Atomic uint32_t observation_generation;
    _Atomic uint32_t focus_mode;
    _Atomic uint32_t af_area;
    _Atomic uint32_t subject;
    FxZ63AfConfig config;
    uint16_t text_pool[2][FX_Z63_TEXT_WORDS];
    uint16_t text_offset[FX_Z63_AF_TEXT_COUNT][2];
    uint8_t text_length[FX_Z63_AF_TEXT_COUNT][2];
    AfOverlayMenuState menu;
} AfOverlayState;

static AfOverlayState s_af = {
    .feature_on = 1u,
};

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t af_stock_context(uint32_t mode, void *out)
{
    return ((uint32_t (*)(uint32_t, void *))(uintptr_t)Z63_AF_OVL_STOCK_CONTEXT)(mode, out);
}

static uint32_t af_stock_setting_get(uint32_t key)
{
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_AF_OVL_STOCK_SETTING_GET)(key);
}
#else
extern uint32_t fx_test_z63_af_overlay_stock_context(uint32_t mode, void *out);
extern uint32_t fx_test_z63_af_overlay_stock_setting_get(uint32_t key);

__attribute__((weak)) uint32_t fx_test_z63_af_overlay_stock_context(uint32_t mode, void *out)
{
    (void)mode;
    (void)out;
    return 0u;
}
__attribute__((weak)) uint32_t fx_test_z63_af_overlay_stock_setting_get(uint32_t key)
{
    (void)key;
    return 0u;
}

#define af_stock_context(m, o)  fx_test_z63_af_overlay_stock_context((m), (o))
#define af_stock_setting_get(k) fx_test_z63_af_overlay_stock_setting_get(k)
#endif

static int af_take(uint32_t spin)
{
    uint32_t n = 0u;
    while (atomic_exchange_explicit(&s_af.lock, 1u, memory_order_acquire)) {
        if (!spin || ++n >= AF_SPINS)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void af_give(void)
{
    atomic_store_explicit(&s_af.lock, 0u, memory_order_release);
}

static int af_config_ok(const FxZ63AfConfig *c)
{
    return c && c->setting_af_area_key == Z63_AF_OVL_AREA_KEY &&
           c->setting_subject_key == Z63_AF_OVL_SUBJECT_KEY &&
           c->stock_page_id && c->option_page_id &&
           c->row_text_base && c->menu_row_id;
}

static void af_text_clear(void)
{
    memset(s_af.text_pool, 0, sizeof(s_af.text_pool));
    memset(s_af.text_offset, 0, sizeof(s_af.text_offset));
    memset(s_af.text_length, 0, sizeof(s_af.text_length));
}

static FxResult af_text_store(const FxServiceRequest *q)
{
    if (!q || q->bytes != (uint32_t)sizeof(FxZ63FeatureTextBatch))
        return FX_ARGUMENT;
    FxZ63FeatureTextBatch b;
    memcpy(&b, q->data, sizeof(b));
    if (b.reserved || b.language > 1u || !b.slot_count ||
        b.first_slot >= FX_Z63_AF_TEXT_COUNT ||
        b.slot_count > FX_Z63_AF_TEXT_COUNT - b.first_slot ||
        !b.units || b.units > FX_Z63_TEXT_WORDS)
        return FX_ARGUMENT;
    uint32_t pos = 0u;
    for (uint32_t i = 0u; i < b.slot_count; ++i) {
        uint32_t n = 0u;
        while (pos + n < b.units && n + 1u < FX_Z63_TEXT_WORDS && b.text[pos + n])
            ++n;
        if (!n || pos + n >= b.units || b.text[pos + n])
            return FX_ARGUMENT;
        s_af.text_offset[b.first_slot + i][b.language] = (uint16_t)pos;
        s_af.text_length[b.first_slot + i][b.language] = (uint8_t)n;
        pos += n + 1u;
    }
    if (pos != b.units)
        return FX_ARGUMENT;
    memcpy(s_af.text_pool[b.language], b.text, b.units * sizeof(uint16_t));
    return FX_OK;
}

const uint16_t *fx_z63_af_overlay_text(uint32_t slot, uint32_t lang, uint32_t *bytes)
{
    static const uint16_t empty[1] = {0u};
    if (bytes)
        *bytes = 0u;
    if (slot >= FX_Z63_AF_TEXT_COUNT || lang > 1u)
        return empty;
    const uint32_t n = s_af.text_length[slot][lang];
    if (!n)
        return empty;
    if (bytes)
        *bytes = n * (uint32_t)sizeof(uint16_t);
    return s_af.text_pool[lang] + s_af.text_offset[slot][lang];
}

static void af_clear_all(void)
{
    const uint32_t stock_id = s_af.config.stock_page_id;
    const uint32_t option_id = s_af.config.option_page_id;
    if (fx_z63_menu_register_page_override) {
        if (stock_id) (void)fx_z63_menu_register_page_override(stock_id, 0);
        if (option_id) (void)fx_z63_menu_register_page_override(option_id, 0);
    }
    memset(&s_af.config, 0, sizeof(s_af.config));
    memset(&s_af.menu, 0, sizeof(s_af.menu));
    atomic_store_explicit(&s_af.event, 0u, memory_order_release);
    s_af.focus_mode = s_af.af_area = s_af.subject = 0u;
    af_text_clear();
    atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
}

void fx_z63_af_overlay_set_enabled(int enabled)
{
    atomic_store_explicit(&s_af.feature_on, enabled ? 1u : 0u, memory_order_release);
}

int fx_z63_af_overlay_allowed(void)
{
    return fx_z63_service_master_allowed() &&
           atomic_load_explicit(&s_af.feature_on, memory_order_acquire) != 0u;
}

uint32_t fx_z63_af_overlay_selected(void)
{
    return fx_z63_af_overlay_allowed() &&
           atomic_load_explicit(&s_af.selected, memory_order_acquire) != 0u
           ? 1u : 0u;
}

int fx_z63_af_overlay_request(uint32_t on)
{
    if (!fx_z63_af_overlay_allowed() || on > 1u)
        return 0;
    atomic_store_explicit(&s_af.event, (FX_Z63_AF_EVENT_SELECT << 8u) | on, memory_order_release);
    return 1;
}

void fx_z63_af_overlay_reset(void)
{
    atomic_store_explicit(&s_af.selected, 0u, memory_order_release);
    atomic_store_explicit(&s_af.event, FX_Z63_AF_EVENT_RESET << 8u, memory_order_release);
    atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
}

/* --- Native menu page projection --- */

static uint32_t af_menu_handled(void *c) { (void)c; return 1u; }
static uint32_t af_menu_choice_off(void *c) { (void)c; (void)fx_z63_af_overlay_request(0u); return 1u; }
static uint32_t af_menu_choice_on(void *c) { (void)c; (void)fx_z63_af_overlay_request(1u); return 1u; }

static int af_stock_page_valid(const FxNativePage *page, const FxZ63AfConfig *c)
{
    static const uint32_t k_ids[Z63_AF_OVL_STOCK_ROWS] = {
        Z63_AF_OVL_ROW0_ID, Z63_AF_OVL_ROW1_ID, Z63_AF_OVL_ROW2_ID,
        Z63_AF_OVL_ROW3_ID, Z63_AF_OVL_ROW4_ID, Z63_AF_OVL_ROW5_ID,
        Z63_AF_OVL_ROW6_ID,
    };
    if (!page || (page->identity >> 16) != c->stock_page_id)
        return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)(uintptr_t)page->descriptor;
    if (!d || d->count != Z63_AF_OVL_STOCK_ROWS || !d->header || !d->rows ||
        !d->events || !page->callbacks)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if ((uintptr_t)page != Z63_AF_OVL_PAGE_ADDR ||
        page->descriptor != Z63_AF_OVL_DESC_ADDR ||
        page->callbacks != Z63_AF_OVL_CALLBACKS_ADDR ||
        d->flags != Z63_AF_OVL_DESC_FLAGS ||
        d->header != Z63_AF_OVL_HEADER_ADDR ||
        d->rows != Z63_AF_OVL_ROWS_ADDR ||
        d->events != Z63_AF_OVL_EVENTS_ADDR)
        return 0;
#endif
    const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)d->rows;
    for (uint32_t i = 0u; i < Z63_AF_OVL_STOCK_ROWS; ++i) {
        if (rows[i].word[6] != k_ids[i])
            return 0;
    }
    return ((const uintptr_t *)(uintptr_t)d->events)[0] != 0u;
}

static int af_build_menu(const FxZ63AfConfig *c)
{
    AfOverlayMenuState *s = &s_af.menu;
    if (s->built)
        return 1;
    if (!fx_z63_page_original)
        return 0;
    const FxNativePage *stock = fx_z63_page_original(2u, c->stock_page_id);
    if (!af_stock_page_valid(stock, c))
        return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)d->rows;
    const uintptr_t *events = (const uintptr_t *)(uintptr_t)d->events;
    const FxNativeEvent *tpl = (const FxNativeEvent *)(uintptr_t)events[0];
    uint32_t nav = 0u;
    while (nav < FX_NATIVE_EVENTS && ((uint32_t)tpl[nav].event & 0xffffu) != 0x3f2u)
        ++nav;
    if (nav >= FX_NATIVE_EVENTS)
        return 0;
    ++nav;
    s->page = *stock;
    s->descriptor = *d;
    memcpy(s->rows, rows, Z63_AF_OVL_STOCK_ROWS * sizeof(s->rows[0]));
    memcpy(s->events, events, Z63_AF_OVL_STOCK_ROWS * sizeof(s->events[0]));
    memcpy(s->navigation, tpl, nav * sizeof(s->navigation[0]));
    FxNativeRow *r = &s->rows[Z63_AF_OVL_STOCK_ROWS];
    *r = s->rows[1];
    r->word[0] = c->row_text_base;
    r->word[2] = 0xffffu;
    r->word[4] = (r->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
    r->word[5] = 0xffffu;
    r->word[6] = c->menu_row_id;
    static const uint32_t sel[4] = {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu};
    if (fx_native_menu_link(s->handlers, s->navigation, 0x3f2u, sel,
                            (uintptr_t)af_menu_handled, (uint64_t)c->option_page_id) != FX_OK)
        return 0;
    s->events[Z63_AF_OVL_STOCK_ROWS] = (uintptr_t)s->handlers;
    s->descriptor.rows = (uintptr_t)s->rows;
    s->descriptor.events = (uintptr_t)s->events;
    s->descriptor.count = Z63_AF_OVL_ALL_ROWS;
    s->page.descriptor = (uintptr_t)&s->descriptor;
    const uintptr_t cbs[5] = {
        (uintptr_t)af_menu_handled, (uintptr_t)af_menu_handled,
        (uintptr_t)Z63_AF_OVL_STOCK_CB2,
        (uintptr_t)af_menu_handled, (uintptr_t)af_menu_handled,
    };
    const FxNativeMenuProfile p = {
        &s->page, &s->rows[1], s->navigation, 0x3f2u, 0x2abu,
        {sel[0], sel[1], sel[2], sel[3]}, 0x712u, 0x713u,
    };
    const FxNativeEntry entries[2] = {
        {c->row_text_base + 2u, 0x7f89u, 0u, 0u, (uintptr_t)af_menu_choice_off, 0x712u},
        {c->row_text_base + 3u, 0x7f8au, 0u, 0u, (uintptr_t)af_menu_choice_on, 0x712u},
    };
    if (fx_native_menu_build(&s->option_menu, &p, c->option_page_id,
                             c->row_text_base + 1u, entries, 2u, cbs) != FX_OK)
        return 0;
    s->built = 1u;
    return 1;
}

FxNativePage *fx_z63_af_overlay_menu_project(void *owner, uint32_t page_id)
{
    (void)owner;
    const FxZ63AfConfig *c = &s_af.config;
    if (!fx_z63_af_overlay_allowed() || !c->stock_page_id)
        return 0;
    if (page_id != c->stock_page_id && page_id != c->option_page_id)
        return 0;
    if (!af_build_menu(c))
        return 0;
    return page_id == c->stock_page_id ? &s_af.menu.page : &s_af.menu.option_menu.page;
}

int fx_z63_af_overlay_menu_text_project(int32_t language, int32_t id,
                                        const uint16_t **text, uint32_t *bytes)
{
    const FxZ63AfConfig *c = &s_af.config;
    if (!text || !bytes || !c->row_text_base ||
        id < (int32_t)c->row_text_base ||
        id >= (int32_t)(c->row_text_base + 5u))
        return 0;
    const uint32_t li = language == 9 ? 1u : 0u;
    const uint32_t index = (uint32_t)id - c->row_text_base;
    const uint32_t on = fx_z63_af_overlay_selected();
    uint32_t slot;
    switch (index) {
    case 0u: slot = on ? FX_Z63_AF_TEXT_ROW_ON : FX_Z63_AF_TEXT_ROW_OFF; break;
    case 1u: slot = FX_Z63_AF_TEXT_TITLE; break;
    case 2u: slot = FX_Z63_AF_TEXT_CHOICE_BASE + (on ? 1u : 0u); break;
    case 3u: slot = FX_Z63_AF_TEXT_CHOICE_BASE + 2u + (on ? 0u : 1u); break;
    default: slot = FX_Z63_AF_TEXT_BACK; break;
    }
    uint32_t length = 0u;
    *text = fx_z63_af_overlay_text(slot, li, &length);
    *bytes = length;
    return 1;
}

/* --- Context hook --- */

uint32_t fx_z63_af_overlay_gate_context(uint32_t mode, void *out)
{
    const uint32_t result = af_stock_context(mode, out);
    const FxZ63AfConfig *c = &s_af.config;
    if (fx_z63_af_overlay_allowed() && fx_z63_app_ready() && af_config_ok(c)) {
        atomic_store_explicit(&s_af.focus_mode, mode, memory_order_release);
        atomic_store_explicit(&s_af.af_area,
                              af_stock_setting_get(c->setting_af_area_key), memory_order_release);
        atomic_store_explicit(&s_af.subject,
                              af_stock_setting_get(c->setting_subject_key), memory_order_release);
        atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
    }
    return result;
}

const FxZ63AfHookTable fx_z63_af_overlay_hooks = {
    .gate_context = fx_z63_af_overlay_gate_context,
};

/* --- Service entrypoints --- */

static FxResult af_op_status(FxServiceReply *a)
{
    FxZ63AfStatus s;
    memset(&s, 0, sizeof(s));
    s.configured = s_af.config.setting_af_area_key != 0u ? 1u : 0u;
    s.allowed = fx_z63_af_overlay_allowed() ? 1u : 0u;
    s.selected = fx_z63_af_overlay_selected();
    if (s.configured && s.allowed && fx_z63_app_ready()) {
        if (s.selected) {
            /* The stock context callback need not run between two status requests. */
            s.focus_mode = af_stock_setting_get(Z63_AF_OVL_FOCUS_KEY);
            s.af_area = af_stock_setting_get(Z63_AF_OVL_AREA_KEY);
            s.subject = af_stock_setting_get(Z63_AF_OVL_SUBJECT_KEY);
            if (s.focus_mode != s_af.focus_mode || s.af_area != s_af.af_area || s.subject != s_af.subject) {
                s_af.focus_mode = s.focus_mode;
                s_af.af_area = s.af_area;
                s_af.subject = s.subject;
                atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
            }
        } else {
            s.focus_mode = s_af.focus_mode;
            s.af_area = s_af.af_area;
            s.subject = s_af.subject;
        }
    }
    s.observation_generation = atomic_load_explicit(&s_af.observation_generation, memory_order_acquire);
    memcpy(a->data, &s, sizeof(s));
    a->bytes = (uint32_t)sizeof(s);
    return FX_OK;
}

static FxResult af_call(FxPlatformOwner *owner, uint32_t op,
                        const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !q || !a || op > FX_Z63_AF_OP_TEXT)
        return FX_ARGUMENT;
    a->bytes = 0u;
    if (atomic_load_explicit(&s_af.owner, memory_order_acquire) != owner->owner ||
        atomic_load_explicit(&s_af.owner_generation, memory_order_acquire) != owner->generation) {
        af_clear_all();
        atomic_store_explicit(&s_af.selected, 0u, memory_order_release);
        atomic_store_explicit(&s_af.owner, owner->owner, memory_order_release);
        atomic_store_explicit(&s_af.owner_generation, owner->generation, memory_order_release);
    }
    switch (op) {
    case FX_Z63_AF_OP_STATUS:
        return q->bytes ? FX_ARGUMENT : af_op_status(a);
    case FX_Z63_AF_OP_CONFIGURE: {
        if (q->bytes != (uint32_t)sizeof(FxZ63AfConfig))
            return FX_ARGUMENT;
        FxZ63AfConfig c;
        memcpy(&c, q->data, sizeof(c));
        if (!af_config_ok(&c))
            return FX_ARGUMENT;
        if (!af_take(1u))
            return FX_BUSY;
        const uint32_t old_stock = s_af.config.stock_page_id;
        const uint32_t old_opt = s_af.config.option_page_id;
        s_af.config = c;
        memset(&s_af.menu, 0, sizeof(s_af.menu));
        af_give();
        if (fx_z63_menu_register_page_override) {
            if (old_stock && old_stock != c.stock_page_id)
                (void)fx_z63_menu_register_page_override(old_stock, 0);
            if (old_opt && old_opt != c.option_page_id)
                (void)fx_z63_menu_register_page_override(old_opt, 0);
            (void)fx_z63_menu_register_page_override(c.stock_page_id, fx_z63_af_overlay_menu_project);
            (void)fx_z63_menu_register_page_override(c.option_page_id, fx_z63_af_overlay_menu_project);
        }
        atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
        return FX_OK;
    }
    case FX_Z63_AF_OP_NEXT_EVENT: {
        if (q->bytes)
            return FX_ARGUMENT;
        const uint32_t w = atomic_exchange_explicit(&s_af.event, 0u, memory_order_acq_rel);
        if (!w)
            return FX_EMPTY;
        const FxZ63FeatureEvent e = {(w >> 8u) & 0xffu, w & 0xffu};
        memcpy(a->data, &e, sizeof(e));
        a->bytes = (uint32_t)sizeof(e);
        return FX_OK;
    }
    case FX_Z63_AF_OP_SELECT: {
        if (q->bytes != (uint32_t)sizeof(FxZ63AfRequest))
            return FX_ARGUMENT;
        if (!fx_z63_af_overlay_allowed())
            return FX_CAPABILITY;
        FxZ63AfRequest r;
        memcpy(&r, q->data, sizeof(r));
        if (r.reserved || r.on > 1u)
            return FX_ARGUMENT;
        if (!s_af.config.setting_af_area_key)
            return FX_STATE;
        atomic_store_explicit(&s_af.selected, r.on, memory_order_release);
        a->value[0] = 1u;
        return FX_OK;
    }
    case FX_Z63_AF_OP_ROLLBACK:
        if (q->bytes)
            return FX_ARGUMENT;
        atomic_store_explicit(&s_af.selected, 0u, memory_order_release);
        atomic_store_explicit(&s_af.event, 0u, memory_order_release);
        return FX_OK;
    case FX_Z63_AF_OP_TEXT:
        return af_text_store(q);
    default:
        return FX_ARGUMENT;
    }
}

static void af_stop(void)
{
    af_clear_all();
    atomic_store_explicit(&s_af.selected, 0u, memory_order_release);
}

const FxZ63ModuleService fx_z63_af_overlay_service = {
    .call = af_call,
    .stop = af_stop,
};
