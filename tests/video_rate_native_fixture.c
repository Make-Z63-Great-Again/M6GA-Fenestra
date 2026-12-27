/* Only the scheduler, unrelated menu slots and GUI widgets are doubles.
 * Descriptors, dispatch, page copies and the rate WLM run in guest memory. */
#include "native_menus/menu2_projection.h"
#include "native_menus/menu3_projection.h"
#include "native_menus/video_native_pages.h"

static FxPortState port;
static FxZ63FeatureState features;
static FxNativePage *current;
static FxNativePage stock[] = {
    {.identity = Z63_VN_IDENT_FILE, .descriptor = Z63_VN_FILE_DESC_VA, .callbacks = Z63_VN_FILE_CALLBACKS_VA},
    {.identity = Z63_VN_IDENT_TONE, .descriptor = Z63_VN_TONE_DESC_VA, .callbacks = Z63_VN_TONE_CALLBACKS_VA},
};
static void *current_page(void) { return current; }
const FxPortHal *fx_port_hal(void) {
    static const FxPortHal hal = {.ui.current_page = current_page};
    return &hal;
}
FxPortState *fx_port_state(void) { return &port; }
void *fx_port_allocate(uint32_t n) { (void)n; return 0; }
uint32_t fx_port_noop(void *p) { (void)p; return 1u; }
FxNativePage *fx_port_stock_page(uint32_t g, uint32_t id) {
    if (g != 2u) return 0;
    return id == Z63_VN_PAGE_FILE ? stock : id == Z63_VN_PAGE_TONE ? stock + 1 : 0;
}
FxNativeMenuProfile fx_port_make_menu_profile(const FxPortState *s, const FxNativePage *page,
                                              const FxNativeRow *row, uint64_t back) {
    (void)s; (void)page; (void)row; (void)back;
    static const FxNativeEvent nav[] = {{.event = Z63_VN_EV_OK_0}, {.event = 0x3f2u}};
    return (FxNativeMenuProfile){.navigation = nav, .terminal = 0x3f2u, .stay = 0x712u,
                                 .select_events = {Z63_VN_EV_OK_0}};
}
uint32_t fx_z63_menu2_collect_locked(FxZ63Menu2State *m, uint32_t place, FxZ63Menu2Slot **rows,
                                     uint32_t n, uint32_t cap) {
    (void)m; (void)place; (void)rows; (void)cap; return n;
}
uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *p, uint32_t i) {
    (void)fs; (void)p; (void)i; return 0;
}
FxResult fx_native_text_prepare(const FxNativeTextProfile *p, FxNativePage *page, uint32_t row,
                                uint32_t label, uint32_t value, int enabled, FxNativeUi *ui) {
    (void)p; (void)page; (void)row; (void)label; (void)value; (void)enabled; (void)ui;
    return FX_STATE;
}
static int shown, arrow;
FxResult fx_native_row_visibility(const FxNativeVisibilityProfile *p, FxNativePage *page, uint32_t id, int v) {
    (void)p; (void)page;
    if (fx_z63_m3_proj_is_row(id)) shown = v;
    return FX_OK;
}
FxResult fx_native_row_arrow(const FxNativeVisibilityProfile *p, FxNativePage *page, uint32_t id, int v) {
    (void)p; (void)page;
    if (fx_z63_m3_proj_is_row(id)) arrow = v;
    return FX_OK;
}
static int queue_stock(void *owner, uint32_t tone) { (void)owner; (void)tone; return 1; }

FxResult video_page(uint32_t id, uint32_t selection, uint32_t event, uint32_t next, uintptr_t *parent) {
    if (!port.feature_state) {
        const FxZ63VideoNativeCallbacks cb = {.logs_stock_tone = queue_stock};
        fx_z63_video_native_set_callbacks(&cb);
        if (!fx_z63_video_native_init()) return FX_STATE;
        port.feature_state = &features;
        atomic_store(&features.gate.master_on, 1u);
    }
    shown = arrow = 0;
    current = fx_z63_project_menu_page(&port, 2u, id);
    if (!current || current == fx_port_stock_page(2u, id)) return FX_CAPABILITY;
    if (id == Z63_VN_PAGE_FILE) *parent = (uintptr_t)current;
    ((uint64_t (*)(FxNativePage *))(*(const uintptr_t *)current->callbacks))(current);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)current->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    if (selection == 0u) return shown || arrow ? FX_STATE : FX_OK;
    for (unsigned i = 0; i < d->count; ++i) {
        uint32_t rid = rows[i].word[6];
        if (selection == Z63_PAGE_OWN) {
            if (!fx_z63_m3_proj_is_row(rid) || !shown || !arrow) continue;
        } else if (rid != selection) continue;
        current->selected = (uint16_t)i;
        const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[i];
        for (unsigned j = 0; j < Z63_VN_EVENT_COUNT; ++j) {
            if ((ev[j].event & 65535u) != event) continue;
            FxNativePage *nav = current;
            if (ev[j].condition && !((int (*)(void *))ev[j].condition)(&nav)) return FX_BUSY;
            if (ev[j].callback) ((void (*)(void *))ev[j].callback)(&nav);
            if (selection == Z63_PAGE_OWN && (features.menu2.own_page_owner != 1u ||
                features.menu2.own_origin != Z63_VN_IDENT_TONE)) return FX_INTEGRITY;
            return ev[j].next == next ? FX_OK : FX_ARGUMENT;
        }
    }
    return FX_EMPTY;
}
