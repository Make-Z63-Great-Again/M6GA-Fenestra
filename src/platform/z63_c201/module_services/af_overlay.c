/* camera.af.subject_overlay v1 on Z6III C2.01 (PIE-safe FxZ63ModuleService).
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_af_overlay.c
 * and z63_af_overlay_menu_hook.c with self-contained text & menu storage.
 * Raw firmware hex addresses live solely in af_overlay_addrs.h (R-ARCH-11). */
#include "services.h"
#include "af_overlay_addrs.h"
#include "display_scene.h"
#include "core/display_scene.h"
#include "photo_ready.h"
#include "recording_state.h"
#include "video_color_ready.h"
#include "port_af_overlay.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

extern const FxZ63ModuleService fx_z63_af_overlay_service;

typedef FxNativePage *(*FxAfPageOverrideFn)(void *owner, uint32_t page_id);

/* Optional weak hooks supplied by the Port shell or host fixtures. */
__attribute__((weak)) extern int fx_z63_menu_register_page_override(uint32_t page_id,
                                                                    FxAfPageOverrideFn fn);
__attribute__((weak)) extern FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);

#define AF_SPINS 200000u
#define AF_EVENT_ON ((FX_Z63_AF_EVENT_SELECT << 8u) | 1u)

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
    _Atomic uint64_t observed_at, observed_area, scene_token, submitted_at;
    _Atomic uint32_t observed_generation;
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

static void af_disarm(void)
{
    s_af.selected = 0u;
    s_af.observed_at = 0u;
    s_af.observed_area = 0u;
    s_af.event = 0u;
    const uint64_t token = atomic_exchange(&s_af.scene_token, 0u);
    if (token) fx_z63_display_scene_off(&token);
}

static void af_clear_all(void)
{
    af_disarm();
    const uint32_t stock_id = s_af.config.stock_page_id;
    const uint32_t option_id = s_af.config.option_page_id;
    if (fx_z63_menu_register_page_override) {
        if (stock_id) (void)fx_z63_menu_register_page_override(stock_id, 0);
        if (option_id) (void)fx_z63_menu_register_page_override(option_id, 0);
    }
    memset(&s_af.config, 0, sizeof(s_af.config));
    memset(&s_af.menu, 0, sizeof(s_af.menu));
    s_af.focus_mode = s_af.af_area = s_af.subject = 0u;
    af_text_clear();
    atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
}

void fx_z63_af_overlay_set_enabled(int enabled)
{
    atomic_store_explicit(&s_af.feature_on, enabled ? 1u : 0u, memory_order_release);
    if (!enabled) af_disarm();
}

int fx_z63_af_overlay_allowed(void)
{
    return s_af.feature_on && photo_feature_on(Z63_FEATURE_AF_SUBJECT_OVERLAY);
}

uint32_t fx_z63_af_overlay_selected(void)
{
    return fx_z63_af_overlay_allowed() &&
           atomic_load_explicit(&s_af.selected, memory_order_acquire) != 0u
           ? 1u : 0u;
}

/* The tick or an explicit OFF may already have disarmed this selection.
 * A delayed rollback for it must not erase a subsequent ON queued by the user.
 * Disable, reset, reconfigure and owner exit always discard pending events. */
static void af_rollback_selection(void)
{
    if (!s_af.selected && !s_af.scene_token && !s_af.observed_at && !s_af.observed_area &&
        s_af.event == AF_EVENT_ON && fx_z63_af_overlay_allowed()) return;
    af_disarm();
}

int fx_z63_af_overlay_request(uint32_t on)
{
    if (!fx_z63_af_overlay_allowed() || on > 1u)
        return 0;
    if (!on) af_disarm();
    atomic_store_explicit(&s_af.event, (FX_Z63_AF_EVENT_SELECT << 8u) | on, memory_order_release);
    return 1;
}

void fx_z63_af_overlay_reset(void)
{
    af_disarm();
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

static int af_word_is(uint64_t at, uint32_t word)
{
    const volatile uint8_t *p = fw_view(at, sizeof(word));
    return p && *(const volatile uint32_t *)(const volatile void *)p == word;
}

static int af_settings_ready(void)
{
    return af_word_is(Z63_AF_OVL_STOCK_SETTING_GET, Z63_AF_OVL_SETTING_WORD);
}

static void af_context_update(uint32_t focus, uint32_t area, uint32_t subject)
{
    if (focus == s_af.focus_mode && area == s_af.af_area && subject == s_af.subject) return;
    s_af.focus_mode = focus;
    s_af.af_area = area;
    s_af.subject = subject;
    atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
}

uint32_t fx_z63_af_overlay_gate_context(uint32_t mode, void *out)
{
    const uint32_t result = af_stock_context(mode, out);
    const FxZ63AfConfig *c = &s_af.config;
    if (fx_z63_af_overlay_allowed() && af_settings_ready() && af_config_ok(c)) {
        af_context_update(mode, af_stock_setting_get(c->setting_af_area_key),
                          af_stock_setting_get(c->setting_subject_key));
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
    s.allowed = fx_z63_af_overlay_allowed() && af_settings_ready() ? 1u : 0u;
    if (!s.allowed) af_disarm();
    s.selected = s.allowed && s_af.selected ? 1u : 0u;
    if (s.configured && s.allowed) {
        if (s.selected) {
            /* The stock context callback need not run between two status requests. */
            s.focus_mode = af_stock_setting_get(Z63_AF_OVL_FOCUS_KEY);
            s.af_area = af_stock_setting_get(Z63_AF_OVL_AREA_KEY);
            s.subject = af_stock_setting_get(Z63_AF_OVL_SUBJECT_KEY);
            af_context_update(s.focus_mode, s.af_area, s.subject);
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

/* Digital and ADC units differ. Use the camera's evaluated levels, never
 * interpret ADC counts as degrees or trust an uninitialised zero level. */
static int af_thermal_cursors(uint8_t cursor[4])
{
    if (!af_word_is(Z63_AF_TEMP_DIGITAL_STEP, Z63_AF_TEMP_DIGITAL_WORD) ||
        !af_word_is(Z63_AF_TEMP_ADC_STEP, Z63_AF_TEMP_ADC_WORD) ||
        !af_word_is(Z63_AF_TEMP_LEVEL_GET, Z63_AF_TEMP_LEVEL_WORD)) return 0;
    const volatile uint8_t *enabled = fw_view(Z63_AF_TEMP_ENABLED, 1u);
    const volatile uint8_t *levels = fw_view(Z63_AF_TEMP_LEVELS, 64u);
    const volatile uint8_t *digital = fw_view(Z63_AF_TEMP_DIGITAL, 24u);
    const volatile uint8_t *adc = fw_view(Z63_AF_TEMP_ADC, 36u);
    if (!enabled || !levels || !digital || !adc || *enabled != 1u ||
        *(const volatile uint64_t *)(const volatile void *)(levels + 56u) != Z63_AF_TEMP_PROFILE)
        return 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (levels[32u + i] != 1u) return 0;
        const volatile uint8_t *r = i ? adc + (i - 1u) * 12u : digital;
        const unsigned count = i ? 0u : 20u;
        const unsigned start = i ? 2u : 10u;
        cursor[i] = r[count + 1u];
        if (r[count] != 4u || cursor[i] >= 4u) return 0;
        for (unsigned j = 0; j < 4; ++j) {
            const volatile void *sample = r + start + 2u * j;
            const int value = *(const volatile int16_t *)sample;
            if (i ? (value <= 0 || value >= 1007) :
                    (value < -2048 || value > 2047 || value == -880)) return 0;
        }
    }
    /* Three pairs of severity levels, a separate hysteresis flag and an alarm. */
    for (unsigned i = 0; i < 8; ++i)
        if (i == 4u ? levels[16] : *(const volatile uint32_t *)(const volatile void *)(levels + 4u*i))
            return 0;
    return digital[21] == cursor[0] && adc[1] == cursor[1] && adc[13] == cursor[2] &&
           adc[25] == cursor[3] && *enabled == 1u;
}

static int af_idle_photo(void)
{
    if (!fx_z63_af_overlay_selected() || !video_recorder_ready() ||
        fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE) return 0;
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    return mode && !*mode;
}

static int af_observe(FxZ63AfObservation *o)
{
    o->observation_generation = s_af.observation_generation;
    return o->observation_generation && af_idle_photo() && af_settings_ready() &&
           (s_af.focus_mode == 1u || s_af.focus_mode == 2u) && s_af.af_area == 1u &&
           s_af.subject >= 1u && s_af.subject <= 6u &&
           af_stock_setting_get(Z63_PHOTO_KEY_DRIVE) == 1u &&
           af_stock_setting_get(Z63_PHOTO_KEY_RELEASE) == 0u &&
           af_stock_setting_get(Z63_AF_OVL_FOCUS_KEY) == s_af.focus_mode &&
           af_stock_setting_get(Z63_AF_OVL_AREA_KEY) == s_af.af_area &&
           af_stock_setting_get(Z63_AF_OVL_SUBJECT_KEY) == s_af.subject &&
           af_thermal_cursors(o->cursor) && o->observation_generation == s_af.observation_generation &&
           fx_z63_af_overlay_selected();
}

static uint64_t af_area_key(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    return (uint64_t)x << 48 | (uint64_t)y << 32 | (uint64_t)w << 16 | h;
}

static int af_same_view(void)
{
    DsArea area;
    return s_af.observed_area && ds_cam_live(&area) &&
           s_af.observed_area == af_area_key(area.x, area.y, area.w, area.h);
}

/* Only the AF owner's scene has a short lease. A stalled worker must not
 * leave a focus box on screen or hide another module's scene. */
static int af_scene_admit(uint64_t token)
{
    const uint64_t stamp = atomic_exchange(&s_af.observed_at, 0u);
    FxZ63AfObservation o;
    if (!stamp || (s_af.scene_token && s_af.scene_token != token) ||
        fw_ticks() - stamp >= fw_rate() / 4u || !af_observe(&o) || !af_same_view() ||
        o.observation_generation != s_af.observed_generation) {
        af_rollback_selection();
        return 0;
    }
    s_af.submitted_at = stamp;
    s_af.scene_token = token;
    return 1;
}

FxResult fx_z63_af_overlay_display(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                   uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !s_af.owner || owner->owner != s_af.owner || owner->generation != s_af.owner_generation)
        return fx_z63_display_scene_resource(op, owner, token, cookie, q, a);
    const int call = op == FX_RESOURCE_CALL && q && a && cookie && *cookie == token;
    const int submit = call && q->arg[2] == FX_SCENE_SUBMIT;
    if (submit && !af_scene_admit(token)) return FX_STATE;
    const FxResult rc = fx_z63_display_scene_resource(op, owner, token, cookie, q, a);
    if (call && q->arg[2] == FX_SCENE_VIEW) {
        /* The display can switch crops while EL0 is reading the subject table. */
        s_af.observed_area = 0u;
        if (rc == FX_OK && a->bytes == sizeof(FxSceneView) && s_af.observed_at) {
            FxSceneView v;
            memcpy(&v, a->data, sizeof v);
            if (v.flags == FX_SCENE_VIEW_LIVE && v.w && v.h)
                s_af.observed_area = af_area_key(v.x, v.y, v.w, v.h);
        }
    }
    if (submit && (rc != FX_OK || s_af.scene_token != token || !af_idle_photo() || !af_same_view() ||
                   s_af.observed_generation != s_af.observation_generation)) {
        /* A disable may have raced the submission, after its first hide. */
        fx_z63_display_scene_off(&token);
        (void)atomic_compare_exchange_strong(&s_af.scene_token, &token, 0u);
        return rc != FX_OK ? rc : FX_STATE;
    }
    if (rc == FX_OK && (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC ||
                        (call && q->arg[2] == FX_SCENE_HIDE)))
        (void)atomic_compare_exchange_strong(&s_af.scene_token, &token, 0u);
    return rc;
}

void fx_z63_af_overlay_tick(void)
{
    if (((s_af.selected || s_af.event) && !fx_z63_af_overlay_allowed()) || (s_af.scene_token &&
        (!af_idle_photo() || s_af.observed_generation != s_af.observation_generation ||
         fw_ticks() - s_af.submitted_at >= fw_rate() / 2u)))
        af_disarm();
}

static FxResult af_call(FxPlatformOwner *owner, uint32_t op,
                        const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !q || !a || op > FX_Z63_AF_OP_OBSERVE)
        return FX_ARGUMENT;
    a->bytes = 0u;
    if (atomic_load_explicit(&s_af.owner, memory_order_acquire) != owner->owner ||
        atomic_load_explicit(&s_af.owner_generation, memory_order_acquire) != owner->generation) {
        af_clear_all();
        atomic_store_explicit(&s_af.owner, owner->owner, memory_order_release);
        atomic_store_explicit(&s_af.owner_generation, owner->generation, memory_order_release);
    }
    switch (op) {
    case FX_Z63_AF_OP_STATUS:
        return q->bytes ? FX_ARGUMENT : af_op_status(a);
    case FX_Z63_AF_OP_OBSERVE: {
        s_af.observed_at = 0u;
        s_af.observed_area = 0u;
        if (q->bytes) return FX_ARGUMENT;
        FxZ63AfObservation observation;
        const uint64_t now = fw_ticks();
        if (!now || !af_observe(&observation)) return FX_EMPTY;
        s_af.observed_generation = observation.observation_generation;
        s_af.observed_at = now;
        memcpy(a->data, &observation, sizeof observation);
        a->bytes = sizeof observation;
        return FX_OK;
    }
    case FX_Z63_AF_OP_CONFIGURE: {
        if (q->bytes != (uint32_t)sizeof(FxZ63AfConfig))
            return FX_ARGUMENT;
        FxZ63AfConfig c;
        memcpy(&c, q->data, sizeof(c));
        if (!af_config_ok(&c))
            return FX_ARGUMENT;
        if (!af_take(1u))
            return FX_BUSY;
        af_disarm();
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
        if (!fx_z63_af_overlay_allowed()) af_disarm();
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
        if (r.on) {
            /* NEXT_EVENT and SELECT are separate calls. Respect a newer OFF or reset. */
            const uint32_t pending = s_af.event;
            if (pending && pending != AF_EVENT_ON) return FX_STATE;
            s_af.selected = 1u;
        } else af_rollback_selection();
        a->value[0] = 1u;
        return FX_OK;
    }
    case FX_Z63_AF_OP_ROLLBACK:
        if (q->bytes)
            return FX_ARGUMENT;
        af_rollback_selection();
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
    s_af.owner = s_af.owner_generation = 0u;
}

const FxZ63ModuleService fx_z63_af_overlay_service = {
    .call = af_call,
    .stop = af_stop,
};
