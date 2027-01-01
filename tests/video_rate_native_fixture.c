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

static uint32_t test_vn_log_tid(void *owner, uint32_t idx) {
    (void)owner;
    return idx == 1u ? Z63_TEXT_VN_BASE : (idx == 2u ? Z63_TEXT_VN_BASE + 1u : 0u);
}
static uint32_t test_vn_log_hid(void *owner) {
    (void)owner;
    return Z63_TEXT_VN_BASE + 2u;
}
static int test_vn_logs_mask(void *owner) { (void)owner; return 0x6; }
static int eq_u16_ascii(const uint16_t *s, uint32_t bytes, const char *asc) {
    uint32_t i = 0u;
    while (asc[i] && s && s[i] == (uint8_t)asc[i]) ++i;
    return !asc[i] && s && s[i] == 0u && bytes == 2u * i;
}
static FxResult call_m3_title(uint32_t op, const void *data, uint32_t bytes) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q = {.bytes = bytes};
    FxServiceReply a = {0};
    if (data && bytes) memcpy(q.data, data, bytes);
    return fx_z63_menu3_call(&own, 0x99u, op, &q, &a);
}

FxResult check_video_titles(void) {
    port.feature_state = &features;
    atomic_store(&features.gate.master_on, 1u);
    if (!fx_z63_video_native_init()) return FX_STATE;

    /* 1. Callback path on 0x117 with menu3 row forcing menu2_projection memcpy */
    const FxZ63VideoNativeCallbacks cb = {
        .logs_mask = test_vn_logs_mask,
        .logs_option_text_id = test_vn_log_tid,
        .logs_help_text_id = test_vn_log_hid,
    };
    fx_z63_video_native_set_callbacks(&cb);
    FxZ63Menu3Insert ins = {
        .size = sizeof(ins), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x117u,
        .anchor_row_id = 0x30ffu, .position = FX_Z63_M3_POS_AFTER, .control = 4u, .id = "t.ins",
    };
    if (call_m3_title(FX_Z63_MENU3_INSERT_ROW, &ins, sizeof(ins)) != FX_OK) return FX_STATE;
    FxNativePage *p117 = fx_z63_project_menu_page(&port, 2u, 0x117u);
    if (!p117 || p117 == fx_port_stock_page(2u, 0x117u)) return FX_CAPABILITY;
    const FxNativeDescriptor *d117 = (const FxNativeDescriptor *)p117->descriptor;
    FxNativeRow *r117 = (FxNativeRow *)d117->rows;
    if (d117->count < 13u) return FX_BOUNDS;
    uint32_t nlog = r117[8].word[0];
    if (r117[11].word[0] != Z63_TEXT_VN_BASE || r117[12].word[0] != Z63_TEXT_VN_BASE + 1u ||
        r117[9].word[0] != r117[11].word[0] || r117[10].word[0] != r117[12].word[0] ||
        r117[11].word[0] == nlog || r117[12].word[0] == nlog ||
        r117[9].word[1] != Z63_TEXT_VN_BASE + 2u || r117[11].word[1] != Z63_TEXT_VN_BASE + 2u ||
        r117[10].word[1] != Z63_TEXT_VN_BASE + 2u || r117[12].word[1] != Z63_TEXT_VN_BASE + 2u)
        return FX_INTEGRITY;

    /* 2. Pure menu3 MUTEX_OPTION fallback on 0x117 + mirror writeback via vn_tone_entry */
    const FxZ63VideoNativeCallbacks empty_cb = {0};
    fx_z63_video_native_set_callbacks(&empty_cb);
    FxZ63Menu3Mutex mx = {
        .size = sizeof(mx), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x117u,
        .group_key = 1u, .option_id = Z63_VN_TONE_EXTRA_B, .flags = FX_Z63_M3_FLAG_KEEP_GATE,
        .id = "vcl.sl3", .title_zh = {'S','-','L','o','g','3',0},
        .help_zh = {'L','o','g',' ','h','e','l','p',0},
    };
    if (call_m3_title(FX_Z63_MENU3_MUTEX_OPTION, &mx, sizeof(mx)) != FX_OK) return FX_STATE;
    mx.option_id = Z63_VN_TONE_EXTRA_B2;
    memcpy(mx.id, "vcl.l3g", 8u);
    const uint16_t l3g[] = {'L','o','g','3','G','1','0',0};
    memcpy(mx.title_zh, l3g, sizeof(l3g));
    if (call_m3_title(FX_Z63_MENU3_MUTEX_OPTION, &mx, sizeof(mx)) != FX_OK) return FX_STATE;
    p117 = fx_z63_project_menu_page(&port, 2u, 0x117u);
    if (!p117) return FX_CAPABILITY;
    r117 = (FxNativeRow *)((const FxNativeDescriptor *)p117->descriptor)->rows;
    const uint16_t *t = 0; uint32_t nb = 0u;
    if (r117[11].word[0] == nlog || r117[12].word[0] == nlog ||
        r117[11].word[0] == r117[12].word[0] ||
        r117[9].word[0] != r117[11].word[0] || r117[10].word[0] != r117[12].word[0])
        return FX_INTEGRITY;
    if (!fx_z63_m3_proj_resolve_text(r117[11].word[0] - Z63_TEXT_BASE, 0u, &t, &nb) ||
        !eq_u16_ascii(t, nb, "S-Log3")) return FX_INTEGRITY;
    if (!fx_z63_m3_proj_resolve_text(r117[12].word[0] - Z63_TEXT_BASE, 0u, &t, &nb) ||
        !eq_u16_ascii(t, nb, "Log3G10")) return FX_INTEGRITY;
    if (!fx_z63_m3_proj_resolve_text(r117[11].word[1] - Z63_TEXT_BASE, 0u, &t, &nb) ||
        !eq_u16_ascii(t, nb, "Log help")) return FX_INTEGRITY;
    /* Clobber projected copy and confirm vn_tone_entry mirrors fixed word[0..1] back */
    uint32_t saved11 = r117[11].word[0];
    r117[11].word[0] = nlog;
    current = p117;
    ((uint64_t (*)(FxNativePage *))(*(const uintptr_t *)p117->callbacks))(p117);
    if (r117[11].word[0] != saved11) return FX_INTEGRITY;

    /* 3. 0x116 single R3D NE row binds menu3 title + help instead of donor ProRes 422 HQ */
    FxZ63Menu3Mutex r3d = {
        .size = sizeof(r3d), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .group_key = 2u, .option_id = Z63_VN_FILE_SINGLE_ID, .flags = FX_Z63_M3_FLAG_KEEP_GATE,
        .id = "r3d.ne", .title_zh = {'R','3','D',' ','N','E',0},
        .help_zh = {'R','3','D',' ','h','e','l','p',0},
    };
    if (call_m3_title(FX_Z63_MENU3_MUTEX_OPTION, &r3d, sizeof(r3d)) != FX_OK) return FX_STATE;
    FxNativePage *p116 = fx_z63_project_menu_page(&port, 2u, 0x116u);
    if (!p116 || p116 == fx_port_stock_page(2u, 0x116u)) return FX_CAPABILITY;
    FxNativeRow *r116 = (FxNativeRow *)((const FxNativeDescriptor *)p116->descriptor)->rows;
    if (r116[Z63_VN_FILE_PROJ_COUNT - 1u].word[0] == r116[3].word[0]) return FX_INTEGRITY;
    if (!fx_z63_m3_proj_resolve_text(r116[Z63_VN_FILE_PROJ_COUNT - 1u].word[0] - Z63_TEXT_BASE, 0u, &t, &nb) ||
        !eq_u16_ascii(t, nb, "R3D NE")) return FX_INTEGRITY;
    if (!fx_z63_m3_proj_resolve_text(r116[Z63_VN_FILE_PROJ_COUNT - 1u].word[1] - Z63_TEXT_BASE, 0u, &t, &nb) ||
        !eq_u16_ascii(t, nb, "R3D help")) return FX_INTEGRITY;
    return FX_OK;
}
