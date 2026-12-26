/* C2.01 hardware and native-menu adapters for the Open Gate lease. */
#include "opengate_glue.h"
#include "opengate_internal.h"
#include "../z63_features.h"
#include "../native_menus/imenu_strip.h"
#include "../native_menus/native_page_override.h"

extern int fx_z63_app_ready(void);
extern int fx_card_port_boot_aborted(void);
extern _Atomic uint32_t fx_card_port_phase;

static _Atomic(FxZ63OpenGatePageOverrideFn) s_frame;
static uint32_t s_strip_revision;

static int attached(void) {
    return atomic_load_explicit(&fx_card_port_phase, memory_order_acquire) == 1u &&
           fx_z63_app_ready();
}

static int enabled(void) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    return fs && atomic_load_explicit(&fs->gate.booted, memory_order_acquire) &&
           atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
           fx_z63_gate_get_feature(fs, Z63_FEATURE_NRAW_OPENGATE) &&
           attached() && !fx_card_port_boot_aborted();
}

static int movie_busy(void) {
    /* Shutdown may have latched ABORT. An idle, still mapped Port must be able to roll back. */
    return !attached() || og_i_ld32(Z63_OG_MOVIE_STATE) ||
           og_i_ld32(Z63_OG_MOVIE_WORK) || og_i_ld32(Z63_OG_MOVIE_OUT);
}

int fx_z63_opengate_can_toggle(void) {
    return attached() && !fx_card_port_boot_aborted() && !og_i_record_busy();
}

static uint32_t live_file(void) {
    return enabled() ? og_i_ld32(Z63_OG_SLOT_FILE_TYPE) : 0u;
}

static int file_ready(uint32_t file) {
    if (!enabled()) return 0;
    if (file == FX_Z63_OG_FILE_NRAW) return fxi_nraw_open_ready();
    /* Only RAW has a complete ProRes path. 422 lacks a qualified larger ring,
     * and H.265 has no recording-session owner. Neither may alter stock geometry. */
    return file == FX_Z63_OG_FILE_PRORES_RAW;
}

static FxNativePage *frame_page(void *owner, uint32_t id) {
    FxZ63OpenGatePageOverrideFn fn = atomic_load_explicit(&s_frame, memory_order_acquire);
    FxZ63OpenGatePolicy p;
    if (!fn || owner != fx_port_state() || !og_i_available(live_file()) ||
        og_i_record_busy() || !og_i_policy_load(&p)) return 0;
    /* Legacy WLM frame labels overlap current system strings. Never repurpose them. */
    for (uint32_t i = 0; i < p.frame_map_count; ++i) {
        uint32_t text = p.frame_maps[i].text_id;
        if (text >= Z63_TEXT_BASE && text < Z63_TEXT_M2_BASE) return 0;
    }
    return fn(id);
}

static int register_frame(uint32_t id, FxZ63OpenGatePageOverrideFn fn) {
    if (id != Z63_OG_FRAME_PAGE_ID || (fn && !enabled())) return -1;
    int rc = fx_z63_menu_register_page_override(id, fn ? frame_page : 0);
    if (!rc) atomic_store_explicit(&s_frame, fn, memory_order_release);
    return rc;
}

static int strip_available(uint32_t file) {
    return file == FX_Z63_OG_FILE_NRAW && file == live_file() && og_i_available(file);
}

static int strip_select(uint32_t file, uint32_t kind, uint32_t rate) {
    return strip_available(file) && og_i_select_for_file(file, kind, rate);
}

static void strip_clear(void) {
    if (strip_available(FX_Z63_OG_FILE_NRAW) && !og_i_record_busy()) og_i_clear_selection();
}

void fx_z63_opengate_init(FxZ63FeatureState *fs) {
    /* Reserve the historical bit before any dynamic menu registration. No firmware reads. */
    fs->menu2.gate_used[0] |= Z63_GATE_BIT_NRAW_OPENGATE;
    const FxZ63OpenGateCallbacks og = {
        .record_busy = movie_busy, .menu_file_type = live_file, .feature_allowed = file_ready,
        .register_page_override = register_frame, .page_original = fx_z63_page_original,
        .alloc = fx_port_allocate,
    };
    const FxZ63ImenuStripCallbacks im = {
        .is_master_on = enabled, .is_record_busy = og_i_record_busy, .menu_file_type = live_file,
        .opengate_available = strip_available, .opengate_current = og_i_chosen,
        .opengate_select = strip_select, .opengate_clear = strip_clear,
    };
    fx_z63_opengate_set_callbacks(&og);
    fx_z63_imenu_set_callbacks(&im);
}

void fx_z63_opengate_tick(void) {
    /* The one-shot native menu init can precede either WLM lease. */
    if (!s_strip_revision && !atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire))
        return;
    if (!attached() || fx_card_port_boot_aborted()) return;
    if (atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire))
        (void)og_i_policy_restore();
    FxPortState *s = fx_port_state();
    uint32_t revision = s && atomic_load(&s->menu_attached) && og_i_policy_ready() &&
        strip_available(FX_Z63_OG_FILE_NRAW) ? fx_z63_opengate_policy_revision() : 0u;
    if (revision == s_strip_revision || og_i_record_busy()) return;
    if (s_strip_revision) fx_z63_imenu_stop();
    if (revision) fx_z63_imenu_prepare();
    s_strip_revision = revision;
}
