#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/platform/z63_c201/z63_features.h"
#include "src/platform/z63_c201/native_menus/native_page_override.h"
#include "src/platform/z63_c201/native_menus/menu2_projection.h"
#include "src/platform/z63_c201/native_menus/menu3_projection.h"
#include "src/platform/z63_c201/native_menus/menu3_registry.h"
#include "video_native_pages_addrs.h"
#include "src/platform/z63_c201/module_services/ms_addrs.h"

static int video_fault;
int fx_z63_video_native_faulted(void) { return video_fault; }
static FxNativePage *fallback_page(void *owner, uint32_t id) {
    (void)owner;
    return fx_port_stock_page(2u, id);
}
static uint32_t nraw_choice, nraw_busy;
int fx_z63_video_menu_nraw(uint32_t owner, uint32_t generation, uint32_t pick) {
    assert(owner == 0x5555u && generation == 1u);
    if (nraw_busy) return 0;
    nraw_choice = pick;
    return 2;
}
int fx_z63_video_menu_rate(uint32_t owner, uint32_t generation, uint32_t item) {
    (void)owner; (void)generation; (void)item;
    assert(0 && "Unrelated list reached H.265");
    return 0;
}
static FxPortState g_port;
static FxZ63FeatureState g_fs;
static FxNativeMenu g_core;
static FxPtp g_ptp;
static FxStartupService g_startup;
static FxNativePage *g_current;
static FxNativeVisibilityProfile g_vis;
static FxNativeLayoutProfile g_layout;
static FxPortHal g_hal;
static FxPortFeatureHooks g_hooks;
static FxNativeRow g_donor_row;
static FxNativePage g_stock_quality;
static FxNativeEvent g_nav[4];
static uint32_t g_stock_cb_calls, g_10a_refreshes;
static uint32_t g_check_on[8], g_check_rid[8], g_check_n;
static uint32_t g_fn3_slot[2];
static FxNativePage g_stock_119, g_stock_10a, g_stock_116, g_stock_117, g_stock_2d;
static FxNativeDescriptor g_desc_119, g_desc_10a, g_desc_116, g_desc_117, g_desc_2d;
static FxNativeRow g_rows_119[2], g_rows_10a[1], g_rows_116[4], g_rows_117[3], g_rows_2d[2];
static uintptr_t g_evs_119[2], g_evs_10a[1], g_evs_116[4], g_evs_117[3], g_evs_2d[2];
static uintptr_t g_cb_119[5], g_cb_10a[5];
static FxNativeEvent g_ev_stock[4];
static uint8_t g_hdr[340];

static void *test_current_page(void) { return g_current; }
static uint32_t stock_cb(void *p) { (void)p; ++g_stock_cb_calls; return 1u; }
static uint64_t stock_open_noop(FxNativePage *p) { (void)p; return 1u; }
static FxNativePage *last_refresh_page;
static uint64_t stock_refresh_10a(FxNativePage *p) { last_refresh_page = p; ++g_10a_refreshes; return 0x10302du; }
static void test_reset_check(FxNativePage *p, uint32_t rid, uint32_t on) {
    (void)p;
    if (g_check_n < 8u) { g_check_rid[g_check_n] = rid; g_check_on[g_check_n] = on; ++g_check_n; }
}
uint32_t *fx_z63_fn3_report_slot(void) { return g_fn3_slot; }
static uint8_t shooting, movie;
static uint32_t pipeline;
int fx_z63_app_ready(void) { return 1; }
const volatile uint8_t *fx_test_view(uint64_t addr, uint64_t bytes) {
    if (addr == Z63_DS_SHOOTING_SCREEN && bytes == 1u) return &shooting;
    if (addr == Z63_DS_PIPE_STATE && bytes == 4u) return (const uint8_t *)&pipeline;
    if (addr == Z63_GRID_MODE_ADDR && bytes == 1u) return &movie;
    return 0;
}
void test_gui_lock(void *p) { (void)p; }
void test_gui_unlock(void *p) { (void)p; }
void *test_gui_find_row(uint32_t row, void *content) { (void)row; (void)content; return 0; }
void test_gui_mark_dirty(void *p, uint32_t d) { (void)p; (void)d; }
void test_gui_submit(void *p, uint32_t m, uint32_t a) { (void)p; (void)m; (void)a; }
uint64_t test_navigate_group(uint32_t g, uint32_t id) { (void)g; (void)id; return 1u; }

FxResult fx_native_text_prepare(const FxNativeTextProfile *pr, FxNativePage *pg, uint32_t row,
                                uint32_t label, uint32_t val, int en, FxNativeUi *ui) {
    (void)pr; (void)pg; (void)row; (void)label; (void)val; (void)en; (void)ui;
    return FX_OK;
}
FxResult fx_native_row_visibility(const FxNativeVisibilityProfile *pr, FxNativePage *pg,
                                  uint32_t row, int vis) {
    (void)pr; (void)pg; (void)row; (void)vis; return FX_OK;
}
FxResult fx_native_row_reflow(const FxNativeLayoutProfile *pr, FxNativePage *pg) {
    (void)pr; (void)pg; abort();
}
FxResult fx_native_row_arrow(const FxNativeVisibilityProfile *pr, FxNativePage *pg,
                             uint32_t row, int sub) {
    (void)pr; (void)pg; (void)row; (void)sub;
    return FX_OK;
}
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0u; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { (void)w; return 0u; }
const FxPortHal *fx_port_hal(void) { return &g_hal; }
const FxNativeEvent *fx_port_nav_table(const FxPortState *s) { (void)s; return g_nav; }
FxPortState *fx_port_state(void) { return &g_port; }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
FxNativeMenu *fx_port_core_menu(FxPortState *s) { (void)s; return &g_core; }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return &g_ptp; }
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
int fx_port_menu_ptp_active(void) { return 0; }
uint32_t fx_port_noop(void *p) { (void)p; return 1u; }
uint32_t fx_port_page_opened(void *p) { (void)p; return 1u; }
uint32_t fx_native_ui_page_close(void *p) { (void)p; return 1u; }
uint32_t fx_port_manage_modules_from(FxPortState *s, const FxNativePage *p) { (void)s; (void)p; return 1u; }
uint32_t fx_port_enable_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_reset_settings(void *p) { (void)p; return 1u; }
uint32_t fx_port_usb_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_clear_nvm_action(void *p) { (void)p; return 1u; }
void fx_z63_font_detach(FxPortState *s) { (void)s; }
void fx_linux_revoke(void) {}
void fx_ptp_enable(FxPtp *p, int on) { (void)p; (void)on; }
void fx_z63_module_services_stop_all(void) {}
void fx_z63_rewrite_resume(void) {}
int fx_z63_opengate_can_toggle(void) { return 0; }
int32_t test_card_open(const char *p, uint32_t f, uint32_t a) { (void)p; (void)f; (void)a; abort(); }
uint32_t test_card_read(int32_t fd, void *p, uint32_t n, uint32_t *d) { (void)fd; (void)p; (void)n; (void)d; abort(); }
uint32_t test_card_write(int32_t fd, const void *p, uint32_t n, uint32_t *d, void *x) { (void)fd; (void)p; (void)n; (void)d; (void)x; abort(); }
uint32_t test_card_close(int32_t fd) { (void)fd; abort(); }
int power_status_refuses(uint32_t kind) { (void)kind; return 0; }
uint32_t test_card_unlink(const char *p) { (void)p; abort(); }
uint32_t test_card_rename(const char *a, const char *b) { (void)a; (void)b; abort(); }

static void init_page(FxNativePage *pg, FxNativeDescriptor *d, FxNativeRow *rows,
                      uintptr_t *evs, uint32_t id, uint32_t count) {
    memset(pg, 0, sizeof(*pg));
    memset(d, 0, sizeof(*d));
    pg->identity = (id << 16) | 2u;
    pg->descriptor = (uintptr_t)d;
    d->header = (uintptr_t)g_hdr;
    d->rows = (uintptr_t)rows;
    d->events = (uintptr_t)evs;
    d->count = (uint16_t)count;
    for (uint32_t i = 0u; i < count; ++i) evs[i] = (uintptr_t)g_ev_stock;
}

FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    if (group != 2u) return 0;
    if (id == 0x119u) return &g_stock_119;
    if (id == 0x10au) return &g_stock_10a;
    if (id == 0x116u) return &g_stock_116;
    if (id == 0x117u) return &g_stock_117;
    if (id == 0x02eu) return &g_stock_quality;
    if (id == 0x02du) return &g_stock_2d;
    return 0;
}

FxNativeMenuProfile fx_port_make_menu_profile(const FxPortState *s, const FxNativePage *parent,
                                              const FxNativeRow *tmpl, uint64_t back) {
    (void)s; (void)tmpl;
    FxNativeMenuProfile pr = {0};
    pr.page = parent ? parent : &g_core.page;
    pr.row = &g_donor_row;
    pr.navigation = g_nav;
    pr.terminal = 2u;
    pr.back_event = 3u;
    pr.select_events[0] = 1u;
    pr.select_events[1] = 0xffffu;
    pr.select_events[2] = 0xffffu;
    pr.select_events[3] = 0xffffu;
    pr.stay = FX_PORT_MENU_STAY_SELECTOR;
    pr.back = back;
    return pr;
}

static FxResult call_m3(uint64_t tok, uint32_t op, const void *data, uint32_t bytes, FxServiceReply *rep) {
    FxPlatformOwner own = {.owner = (uint32_t)(tok & 0xffffffffu), .generation = 1u};
    FxServiceRequest req = {0};
    req.bytes = bytes;
    if (data && bytes) memcpy(req.data, data, bytes);
    memset(rep, 0, sizeof(*rep));
    return fx_z63_menu3_call(&own, tok, op, &req, rep);
}

extern int fxi_m3_lock(void);
extern void fxi_m3_unlock(void);
static unsigned g_busy_on_refresh;
static unsigned g_refreshes;
static uint32_t g_update_during_refresh;
void fx_port_refresh_page(FxPortState *s, FxNativePage *p) {
    assert(s == &g_port && p == g_current);
    ++g_refreshes;
    if (g_busy_on_refresh) assert(fxi_m3_lock());
    (void)fx_z63_prepare_menu_page(s, p);
    if (g_busy_on_refresh) { fxi_m3_unlock(); g_busy_on_refresh = 0u; }
    if (g_update_during_refresh) {
        FxServiceReply rep;
        FxZ63Menu3SetValue update = {g_update_during_refresh, 1};
        g_update_during_refresh = 0u;
        assert(call_m3(0x5555u, FX_Z63_MENU3_SET_VALUE, &update, sizeof(update), &rep) == FX_OK);
    }
}

static uint32_t projected_ops(uint64_t token, uint32_t page, uint32_t row) {
    FxZ63Menu3TargetQuery query = {sizeof(query), FX_Z63_MENU3_VERSION,
        row ? FX_Z63_M3_NATIVE_ROW : FX_Z63_M3_NATIVE_PAGE, 2u, page, row};
    FxZ63Menu3TargetInfo info;
    FxServiceReply rep;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &query, sizeof(query), &rep) == FX_OK);
    assert(rep.bytes == sizeof(info));
    memcpy(&info, rep.data, sizeof(info));
    assert(info.evidence == (info.ops_mask ? FX_Z63_M3_EVIDENCE_PROJECTED : 0u));
    return info.ops_mask;
}

static uint32_t fire_row_sel(FxNativePage *pg, uint32_t idx) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)pg->descriptor;
    pg->selected = (uint16_t)idx; pg->tail = 0u;
    g_current = pg;
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[idx];
    if (ev->condition && !((uint32_t (*)(void *))ev->condition)(0)) return 0u;
    return ev->callback ? ((uint32_t (*)(void *))ev->callback)(0) : 1u;
}

static void check_single_refresh(FxNativePage *page, uint32_t row) {
    (void)fx_z63_menu3_take_dirty();
    atomic_store(&g_fs.menu2.dirty, 0u);
    g_refreshes = 0u;
    assert(fire_row_sel(page, row));
    assert(g_refreshes == 1u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_refreshes == 1u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_refreshes == 1u);
}

static void check_busy_refresh(FxNativePage *page, uint32_t row) {
    (void)fx_z63_menu3_take_dirty();
    atomic_store(&g_fs.menu2.dirty, 0u);
    g_busy_on_refresh = 1u;
    g_refreshes = 0u;
    assert(fire_row_sel(page, row));
    assert(g_refreshes == 1u && !g_busy_on_refresh);
    if (page == &g_fs.own_menu.page) assert(g_fs.own_menu.rows[0].word[0] != Z63_TEXT_EMPTY);
    fx_z63_refresh_pending_menu(&g_port);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_refreshes == 2u && !g_fs.menu2.dirty);
}

/* A category toggle must not replace the native Image Quality entry. */
static void test_photo_quality_toggle(void) {
    static FxNativeDescriptor desc;
    static FxNativeRow rows[2];
    static uintptr_t events[2];
    rows[0].word[6] = 0x2a1cu;
    rows[1].word[6] = 0x2ed0u;
    init_page(&g_stock_quality, &desc, rows, events, 0x2eu, 2u);
    desc.flags = 0x80001000u;
    FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION,
        .place = FX_Z63_MENU_PLACE_CAT_PHOTO, .order = 5, .control = FX_Z63_MENU2_CONTROL_TOGGLE,
        .visible = 1u, .enabled = 1u, .value = 1u, .title_en = u"RAW Pre-Capture",
        .help_en = u"Buffer RAW pre-capture."};
    FxServiceRequest req = {.bytes = sizeof(row)};
    FxServiceReply rep = {0};
    uint64_t cookie = 1u;
    req.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    strcpy(row.id, "rawprec.gate");
    memcpy(req.data, &row, sizeof(row));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 99, &cookie, &req, &rep) == FX_OK);
    uint32_t cat = (uint32_t)rep.value[0];
    assert(cat && g_fs.menu2.slots[cat - 1].gate_code == 39u);
    assert(!fx_z63_project_menu_page(&g_port, 2u, 0x2eu));
    strcpy(row.id, "rawprec.photo");
    row.place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x02eu);
    memcpy(req.data, &row, sizeof(row));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 99, &cookie, &req, &rep) == FX_OK);
    uint32_t h = (uint32_t)rep.value[0];
    assert(h && h != cat);
    FxNativePage *page = fx_z63_project_menu_page(&g_port, 2u, 0x2eu);
    assert(page && page != &g_stock_quality);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *r = (const FxNativeRow *)d->rows;
    assert(d->count == 3 && r[0].word[6] == 0x2a1cu && r[1].word[6] == 0x2ed0u);
    assert(fire_row_sel(page, 2));
    req.bytes = 8u;
    req.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_EVENT;
    memset(req.data, 0, req.bytes);
    memcpy(req.data, &h, sizeof(h));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 99, &cookie, &req, &rep) == FX_OK);
    FxZ63Menu2Event event;
    assert(rep.bytes == sizeof(event));
    memcpy(&event, rep.data, sizeof(event));
    assert(event.handle == h && event.event == FX_Z63_MENU2_CONTROL_TOGGLE && event.value == 0);
    g_current = 0;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &owner, 99, &cookie, 0, 0) == FX_OK);
    assert(!fx_z63_project_menu_page(&g_port, 2u, 0x2eu));
}

int main(void) {
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    memset(&g_core, 0, sizeof(g_core));
    g_port.feature_state = &g_fs;
    atomic_store(&g_port.menu_attached, 1u);
    fx_z63_menu_svc_init(&g_fs);
    fx_z63_gate_init(&g_fs);
    fx_z63_menu3_reset();
    atomic_store(&g_fs.gate.booted, 1u);
    atomic_store(&g_fs.gate.master_on, 1u);

    g_nav[0] = (FxNativeEvent){1u, (uintptr_t)stock_cb, 0u, 0x713u};
    g_nav[1] = (FxNativeEvent){3u, (uintptr_t)fx_port_noop, 0u, FX_PORT_MENU_BACK_SELECTOR};
    g_nav[2] = (FxNativeEvent){0x2b3u, (uintptr_t)stock_cb, 0u, 0x712u};
    g_nav[3].event = 2u;
    memcpy(g_ev_stock, g_nav, sizeof(g_ev_stock));

    g_core.page.identity = 0x00010002u;
    g_core.descriptor.header = (uintptr_t)g_hdr;
    g_core.descriptor.rows = (uintptr_t)g_core.rows;
    g_core.descriptor.events = (uintptr_t)g_core.events;
    g_core.descriptor.count = 1u;
    g_core.page.descriptor = (uintptr_t)&g_core.descriptor;
    g_hal.ui.current_page = test_current_page;
    g_hal.ui.visibility = &g_vis;
    g_layout.reset_check = (uintptr_t)test_reset_check;
    g_hal.ui.layout = &g_layout;
    g_hal.menu.nav_terminal = 2u;
    g_hal.menu.nav_back_event = 3u;
    g_hal.menu.page_close_cb = (uintptr_t)fx_port_noop;
    g_hal.features = &g_hooks;

    g_donor_row.word[4] = 0x10104du;
    g_rows_119[0].word[4] = 0x101000u; g_rows_119[0].word[6] = 0x31b6u; /* High */
    g_rows_119[1].word[4] = 0x101000u; g_rows_119[1].word[6] = 0x31b7u; /* Normal */
    init_page(&g_stock_119, &g_desc_119, g_rows_119, g_evs_119, 0x119u, 2u);
    g_cb_119[0] = (uintptr_t)stock_open_noop;
    g_stock_119.callbacks = (uintptr_t)g_cb_119;

    g_rows_10a[0].word[6] = 0x31b5u; /* Video Quality (N-RAW) */
    init_page(&g_stock_10a, &g_desc_10a, g_rows_10a, g_evs_10a, 0x10au, 1u);
    g_cb_10a[0] = (uintptr_t)stock_open_noop;
    g_cb_10a[4] = (uintptr_t)stock_refresh_10a;
    g_stock_10a.callbacks = (uintptr_t)g_cb_10a;

    g_rows_116[0].word[6] = 0x31b9u; /* ProRes HQ */
    g_rows_116[1].word[6] = 0x31bau; /* H.265 10-bit */
    g_rows_116[2].word[6] = 0x3184u; /* N-RAW A */
    g_rows_116[3].word[6] = 0x31e1u; /* pre-built R3D NE */
    init_page(&g_stock_116, &g_desc_116, g_rows_116, g_evs_116, 0x116u, 4u);
    g_desc_116.flags = 0x80001008u;

    g_rows_117[0].word[6] = 0x30fcu;
    g_rows_117[1].word[6] = 0x30ffu;
    g_rows_117[2].word[6] = 11826u;
    init_page(&g_stock_117, &g_desc_117, g_rows_117, g_evs_117, 0x117u, 3u);
    g_desc_117.flags = 0x80001008u;

    g_rows_2d[0].word[6] = 0x1001u;
    g_rows_2d[1].word[6] = 0x1002u;
    init_page(&g_stock_2d, &g_desc_2d, g_rows_2d, g_evs_2d, 0x02du, 2u);

    FxServiceReply rep;
    const uint64_t TOK = 0x5555u;

    /* 1. 0x119 MUTEX_OPTION Fine/Basic anchored after High/Normal + yellow marks + 0x10a badge */
    FxZ63Menu3Mutex mxf = {
        .size = sizeof(mxf), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x119u,
        .group_key = 1u, .option_id = 0x31e2u,
        .flags = FX_Z63_M3_FLAG_KEEP_GATE | FX_Z63_M3_FLAG_POS_AFTER, .order = 15,
        .id = "nraw.fine", .badge = "Fine", .title_zh = {'F','i','n','e',0},
        .anchor_row_id = 0x31b6u,
    };
    FxZ63Menu3Mutex mxb = mxf;
    mxb.option_id = 0x31e3u; mxb.order = 25; strcpy(mxb.id, "nraw.bas");
    strcpy(mxb.badge, "Basic"); mxb.anchor_row_id = 0x31b7u;
    mxb.title_zh[0] = 'B'; mxb.title_zh[1] = 'a'; mxb.title_zh[2] = 's';
    mxb.title_zh[3] = 'i'; mxb.title_zh[4] = 'c'; mxb.title_zh[5] = 0;
    assert(call_m3(TOK, FX_Z63_MENU3_MUTEX_OPTION, &mxf, sizeof(mxf), &rep) == FX_OK);
    uint32_t h_fine = (uint32_t)rep.value[0];
    assert(call_m3(TOK, FX_Z63_MENU3_MUTEX_OPTION, &mxb, sizeof(mxb), &rep) == FX_OK);
    uint32_t h_basic = (uint32_t)rep.value[0];
    FxZ63Menu3Badge bg10a = {
        .size = sizeof(bg10a), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x10au,
        .row_id = 0x31b5u, .handle = h_fine,
    };
    assert(call_m3(TOK, FX_Z63_MENU3_BADGE_BIND, &bg10a, sizeof(bg10a), &rep) == FX_OK);
    FxZ63Menu3SetValue sv = {.handle = h_fine, .value = 1};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    assert(fx_z63_menu3_active_mutex(2u, 0x119u, 1u) == 0x31e2u);
    sv = (FxZ63Menu3SetValue){.handle = h_basic, .value = 1};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    assert(fx_z63_menu3_active_mutex(2u, 0x119u, 1u) == 0x31e3u);
    assert(fx_z63_menu3_take_dirty() == 1u);
    /* Idempotent SET_VALUE must NOT mark dirty */
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    assert(fx_z63_menu3_take_dirty() == 0u);

    /* Registering a binding alone does not prove that a page can be projected. */
    assert(!projected_ops(TOK, 0x119u, 0u));
    FxNativePage *p119 = fx_z63_project_menu_page(&g_port, 2u, 0x119u);
    assert(p119);
    const FxNativeDescriptor *d119 = (const FxNativeDescriptor *)p119->descriptor;
    const FxNativeRow *r119 = (const FxNativeRow *)d119->rows;
    assert(d119->count == 4u && r119[0].word[6] == 0x31b6u && r119[2].word[6] == 0x31b7u);
    assert(projected_ops(TOK, 0x119u, 0u) == (FX_Z63_M3_CAP_PAGE_HOOK | FX_Z63_M3_CAP_MUTEX_OPTION));
    assert(projected_ops(TOK, 0x119u, 0x31b6u) == FX_Z63_M3_CAP_ROW_STATE);
    assert(!projected_ops(TOK, 0x119u, 0x31b8u));
    assert(!projected_ops(TOK, 0x119u, r119[1].word[6]));
    assert(!projected_ops(TOK, 0x1234u, 0u));
    atomic_store(&g_fs.menu2.lock, 1u);
    assert(!projected_ops(TOK, 0x119u, 0x31b6u));
    assert(atomic_exchange(&g_fs.menu2.lock, 0u) == 1u);
    uintptr_t rows = d119->rows;
    ((FxNativeDescriptor *)p119->descriptor)->rows = UINTPTR_MAX;
    assert(!projected_ops(TOK, 0x119u, 0x31b6u));
    ((FxNativeDescriptor *)p119->descriptor)->rows = rows;
    assert(!fx_z63_menu3_take_dirty());
    assert(fx_z63_m3_proj_is_mutex_row(r119[1].word[6]) && fx_z63_m3_proj_is_mutex_row(r119[3].word[6]));
    assert(r119[1].word[4] == 0x101000u && r119[3].word[4] == 0x101000u);
    const FxNativeEvent *ev_fine = (const FxNativeEvent *)((const uintptr_t *)d119->events)[1];
    const FxNativeEvent *ev_basic = (const FxNativeEvent *)((const uintptr_t *)d119->events)[3];
    assert(ev_fine[0].next == 0x713u && ev_basic[0].next == 0x713u);

    /* Active Basic row text is pure "Basic" (NO "[已选]" suffix) */
    const uint16_t *txt = 0; uint32_t tbytes = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)r119[3].word[0], &txt, &tbytes) == 1);
    assert(tbytes == 10u && txt[0] == 'B' && txt[4] == 'c' && txt[5] == 0u);

    /* Open 0x119 applies yellow check mark to active Basic and clears stock/other rows */
    g_check_n = 0u;
    g_current = p119;
    ((uint64_t (*)(FxNativePage *))((const uintptr_t *)p119->callbacks)[0])(p119);
    assert(g_check_n == 4u && g_check_rid[3] == r119[3].word[6] && g_check_on[3] == 1u);
    assert(g_check_on[0] == 0u && g_check_on[1] == 0u && g_check_on[2] == 0u);

    /* Dynamic badge on 0x10a row 0x31b5 tracks Basic -> Fine -> stock "" immediately */
    uint16_t bbuf[FX_Z63_MENU3_LIST_LABEL_UTF16] = {0};
    assert(fx_z63_menu3_lookup_badge(2u, 0x10au, 0x31b5u, bbuf) == 1);
    assert(bbuf[0] == 'B' && bbuf[4] == 'c' && bbuf[5] == 0u);
    atomic_store(&g_fs.menu2.dirty, 0u);
    assert(fire_row_sel(p119, 1u) == 1u && nraw_choice == 2u);
    /* Late startup restore must not put the Basic mark back. */
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof sv, &rep) == FX_OK);
    assert(atomic_load(&g_fs.menu2.dirty) == 0u);
    assert(fx_z63_menu3_active_mutex(2u, 0x119u, 1u) == 0x31e2u);
    assert(fx_z63_menu3_lookup_badge(2u, 0x10au, 0x31b5u, bbuf) == 1);
    assert(bbuf[0] == 'F' && bbuf[3] == 'e' && bbuf[4] == 0u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    FxZ63Menu3Event ev; memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_MUTEX_SELECT && ev.row_or_option == 0x31e2u);

    /* 0x10a projection: no pending_open when current_page != p10a, wraps callbacks[4], clears stale m3 dirty */
    FxNativePage *p10a = fx_z63_project_menu_page(&g_port, 2u, 0x10au);
    assert(p10a);
    g_current = p119;
    ((uint64_t (*)(FxNativePage *))((const uintptr_t *)p10a->callbacks)[0])(p10a);
    assert(atomic_load(&g_fs.projection.pending_open) == 0u);
    g_10a_refreshes = 0u;
    ((uint64_t (*)(FxNativePage *))((const uintptr_t *)p10a->callbacks)[4])(p10a);
    assert(g_10a_refreshes == 1u);
    /* My Menu borrows the parent's refresh with its own receiver. */
    FxNativePage my_menu = {0};
    uint64_t (*refresh)(FxNativePage *) = (uint64_t (*)(FxNativePage *))((const uintptr_t *)p10a->callbacks)[4];
    atomic_store(&g_fs.projection.pending_open, (uintptr_t)p10a);
    assert(refresh(&my_menu) == 0x10302du && last_refresh_page == &my_menu);
    assert(refresh(p119) == 0x10302du && last_refresh_page == p119);
    assert(g_10a_refreshes == 3u);
    assert(atomic_load(&g_fs.projection.pending_open) == (uintptr_t)p10a);
    atomic_store(&g_fs.projection.pending_open, 0u);
    assert(fx_z63_menu3_take_dirty() == 0u);

    /* Clicking stock High (0x31b6) fires EV_STOCK_SELECT (KEEP_GATE=1), clears badge to "" */
    g_stock_cb_calls = 0u;
    nraw_busy = 1u;
    assert(!fire_row_sel(p119, 0u) && !g_stock_cb_calls && nraw_choice == 2u);
    assert(fx_z63_menu3_active_mutex(2u, 0x119u, 1u) == 0x31e2u);
    nraw_busy = 0u;
    assert(fire_row_sel(p119, 0u) == 1u && g_stock_cb_calls == 1u && nraw_choice == 1u);
    assert(fx_z63_menu3_active_mutex(2u, 0x119u, 1u) == 0u);
    assert(fx_z63_menu3_lookup_badge(2u, 0x10au, 0x31b5u, bbuf) == 1 && bbuf[0] == 0u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_STOCK_SELECT && ev.row_or_option == 0x31b6u && ev.value == 1u);

    /* 2. Duplicate MUTEX_OPTION on 0x116 (0x31e1 pre-exists) skipped & NOT wrapped as stock */
    FxZ63Menu3Mutex r3d = mxf;
    r3d.page_id = 0x116u; r3d.group_key = 2u; r3d.option_id = 0x31e1u; strcpy(r3d.id, "r3d.mode");
    assert(call_m3(TOK, FX_Z63_MENU3_MUTEX_OPTION, &r3d, sizeof(r3d), &rep) == FX_OK);
    uint32_t h_r3d = (uint32_t)rep.value[0];
    sv = (FxZ63Menu3SetValue){.handle = h_r3d, .value = 1};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    video_fault = 1;
    assert(!fx_z63_menu_register_page_override(0x116u, fallback_page));
    assert(fx_z63_project_menu_page(&g_port, 2u, 0x116u) == &g_stock_116);
    assert(!fx_z63_menu_register_page_override(0x116u, 0));
    video_fault = 0;
    FxNativePage *p116 = fx_z63_project_menu_page(&g_port, 2u, 0x116u);
    assert(p116 && ((const FxNativeDescriptor *)p116->descriptor)->count == 4u);
    assert(fire_row_sel(p116, 3u) == 1u);
    assert(fx_z63_menu3_active_mutex(2u, 0x116u, 2u) == 0x31e1u); /* NOT deactivated! */

    /* 3. INSERT_ROW BEFORE/AFTER splicing + OVERRIDE_TEXT + BADGE_BIND + ROW_STATE block */
    FxZ63Menu3Insert ins_b = {
        .size = sizeof(ins_b), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .anchor_row_id = 0x31bau, .position = FX_Z63_M3_POS_BEFORE, .control = 5u, .order = 5,
        .id = "ins.sub", .title_zh = {'S','u','b',0},
    };
    assert(call_m3(TOK, FX_Z63_MENU3_INSERT_ROW, &ins_b, sizeof(ins_b), &rep) == FX_OK);
    FxZ63Menu3TextOverride to = {
        .size = sizeof(to), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .stock_row_id = 0x31b9u, .title_zh = {'H','Q','X',0},
    };
    assert(call_m3(TOK, FX_Z63_MENU3_OVERRIDE_TEXT, &to, sizeof(to), &rep) == FX_OK);
    FxZ63Menu3Badge bg = {
        .size = sizeof(bg), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .row_id = 0x31b9u, .label = {'O','K',0},
    };
    assert(call_m3(TOK, FX_Z63_MENU3_BADGE_BIND, &bg, sizeof(bg), &rep) == FX_OK);
    FxZ63Menu3RowState rst = {
        .size = sizeof(rst), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .stock_row_id = 0x3184u, .visible = 1u, .enabled = 0u,
    };
    assert(call_m3(TOK, FX_Z63_MENU3_ROW_STATE, &rst, sizeof(rst), &rep) == FX_OK);
    g_current = &g_core.page;
    p116 = fx_z63_project_menu_page(&g_port, 2u, 0x116u);
    const FxNativeDescriptor *d116 = (const FxNativeDescriptor *)p116->descriptor;
    const FxNativeRow *r116 = (const FxNativeRow *)d116->rows;
    assert(d116->count == 5u && r116[0].word[6] == 0x31b9u);
    assert(fx_z63_m3_proj_is_row(r116[1].word[6]) && r116[2].word[6] == 0x31bau);
    assert(fx_z63_m3_proj_link(r116[1].word[6]) == 1u); /* SUBPAGE preserved */
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)r116[0].word[0], &txt, &tbytes) == 1);
    assert(txt[0] == 'H' && txt[2] == 'X' && txt[4] == '[' && txt[5] == 'O');
    /* Dedicated video pages allow titles, while vn_owns requires unchanged events. */
    {
        FxNativeRow base[4]; uintptr_t events[4], handlers[3] = {0}; uint32_t total = 4;
        memcpy(base, g_rows_116, sizeof base);
        memcpy(events, g_evs_116, sizeof events);
        fx_z63_m3_proj_splice_rows(2u, 0x116u, &base[0], base, events, &total, 4u, NULL, handlers, 1);
        assert(total == 4 && !memcmp(events, g_evs_116, sizeof events));
        assert(base[0].word[0] != g_rows_116[0].word[0]);
        assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)base[0].word[0], &txt, &tbytes) == 1);
        assert(txt[0] == 'H' && txt[2] == 'X');
    }
    assert(fire_row_sel(p116, 3u) == 0u); /* 0x3184 disabled by ROW_STATE -> blocked */

    /* 4. LIST_EXTEND on 0x02D -> open Z63_PAGE_LIST -> label -> pick */
    FxZ63Menu3ListExtend le = {0};
    le.size = sizeof(le); le.version = FX_Z63_MENU3_VERSION;
    le.target_kind = FX_Z63_M3_LIST_PICTURE_CTRL; le.group = 2u; le.page_id = 0x02du;
    le.total = 2u; le.count = 2u; le.values[0] = 7u; le.values[1] = 8u;
    le.labels[0][0] = 'P'; le.labels[0][1] = '1';
    le.labels[1][0] = 'P'; le.labels[1][1] = '2';
    assert(call_m3(TOK, FX_Z63_MENU3_LIST_EXTEND, &le, sizeof(le), &rep) == FX_OK);
    FxNativePage *p2d = fx_z63_project_menu_page(&g_port, 2u, 0x02du);
    assert(p2d);
    const FxNativeDescriptor *d2d = (const FxNativeDescriptor *)p2d->descriptor;
    const FxNativeRow *r2d = (const FxNativeRow *)d2d->rows;
    assert(d2d->count == 3u && fx_z63_m3_proj_link(r2d[2].word[6]) == 2u);
    g_current = &g_core.page;
    assert(fx_z63_m3_proj_action(r2d[2].word[6]) == 0 && g_fs.menu2.list_m3_handle == 0u);
    g_current = p2d;
    assert(fx_z63_m3_proj_action(r2d[2].word[6]) == 1 && g_fs.menu2.list_m3_handle != 0u);
    int handled = 0;
    g_nav[0].next = FX_PORT_MENU_STAY_SELECTOR; /* Use ordinary selection for the list. */
    (void)fx_z63_menu3_take_dirty();
    atomic_store(&g_fs.menu2.dirty, 0u);
    assert(fxi_m3_lock());
    FxNativePage *lp = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
    fxi_m3_unlock();
    assert(lp && ((const FxNativeDescriptor *)lp->descriptor)->count == 2u && g_fs.menu2.dirty);
    g_current = lp;
    lp->unknown[2] = (uintptr_t)&g_core;
    g_check_n = 0u;
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_check_n == 2u && g_check_on[0] && !g_check_on[1]);
    g_check_n = 0u;
    g_nav[0].next = FX_PORT_MENU_BACK_SELECTOR;
    assert(handled && lp && ((const FxNativeDescriptor *)lp->descriptor)->count == 2u);
    assert(fx_z63_lookup_text_lang(&g_port, 0, Z63_TEXT_LIST_BASE + 1, &txt, &tbytes) == 1);
    assert(txt[0] == 'P' && txt[1] == '2');
    check_busy_refresh(lp, 1u);
    assert(g_check_n == 2u && !g_check_on[0] && g_check_on[1]);
    check_single_refresh(lp, 1u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_LIST_PICK && ev.value == 8u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_LIST_PICK && ev.value == 8u);

    /* 5. parent_row visibility & click gating on retained 0x117 + modal flag check */
    {
        FxNativeDescriptor fd = {0};
        FxNativePage fp = {.descriptor = (uintptr_t)&fd, .surface = 0x1111u, .content = 0x2222u};
        fd.flags = 0x80000008u;
        assert(fx_native_page_modal(&fp) == 1 && fx_native_page_rows(&fp) == (void *)0x1111u);
        fd.flags = 0x80001108u;
        assert(fx_native_page_modal(&fp) == 1 && fx_native_page_rows(&fp) == (void *)0x1111u);
        fd.flags = 0x80001008u;
        assert(fx_native_page_modal(&fp) == 0 && fx_native_page_rows(&fp) == (void *)0x2222u);
        fd.flags = 0x80001003u;
        assert(fx_native_page_modal(&fp) == 0 && fx_native_page_rows(&fp) == (void *)0x2222u);
    }
    FxZ63Menu3Insert pcond = {
        .size = sizeof(pcond), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x117u,
        .anchor_row_id = 0x30ffu, .position = FX_Z63_M3_POS_AFTER, .control = 2u,
        .option_count = 2u, .id = "p.cond",
        .cond = {{FX_Z63_M3_COND_PARENT_ROW_EQ, 0u, 0u, 0x31bau}},
    };
    assert(call_m3(TOK, FX_Z63_MENU3_INSERT_ROW, &pcond, sizeof(pcond), &rep) == FX_OK);
    uint32_t h_cond = (uint32_t)rep.value[0];
    FxZ63Menu3Insert psub = {
        .size = sizeof(psub), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x117u,
        .anchor_row_id = 0x30ffu, .position = FX_Z63_M3_POS_AFTER, .control = 5u, .order = 30,
        .id = "p.sub", .cond = {{FX_Z63_M3_COND_PARENT_ROW_EQ, 0u, 0u, 0x31bau}},
    };
    assert(call_m3(TOK, FX_Z63_MENU3_INSERT_ROW, &psub, sizeof(psub), &rep) == FX_OK);
    g_current = p116; p116->selected = 0u; /* 0x31b9 */
    FxNativePage *p117a = fx_z63_project_menu_page(&g_port, 2u, 0x117u);
    assert(p117a && ((const FxNativeDescriptor *)p117a->descriptor)->count == 5u);
    p117a->surface = 0x3333u; p117a->content = 0x4444u;
    assert(fx_native_page_modal(p117a) == 0 && fx_native_page_rows(p117a) == (void *)0x4444u);
    p117a->surface = 0u; p117a->content = 0u;
    uint32_t ps_rid = ((const FxNativeRow *)((const FxNativeDescriptor *)p117a->descriptor)->rows)[2].word[6];
    uint32_t pc_rid = ((const FxNativeRow *)((const FxNativeDescriptor *)p117a->descriptor)->rows)[3].word[6];
    int pc_en = 1, ps_en = 1;
    assert(fx_z63_m3_proj_enabled(pc_rid, &pc_en) == 0 && pc_en == 0);
    assert(fx_z63_m3_proj_enabled(ps_rid, &ps_en) == 0 && ps_en == 0);
    g_current = p117a;
    assert(fx_z63_m3_proj_action(pc_rid) == 0);
    assert(fx_z63_m3_proj_action(ps_rid) == 0);
    g_current = p116; p116->selected = 2u; /* 0x31ba */
    FxNativePage *p117b = fx_z63_project_menu_page(&g_port, 2u, 0x117u);
    assert(p117b == p117a && ((const FxNativeDescriptor *)p117b->descriptor)->count == 5u);
    assert(fx_z63_m3_proj_enabled(pc_rid, &pc_en) == 1 && pc_en == 1);
    assert(fx_z63_m3_proj_enabled(ps_rid, &ps_en) == 1 && ps_en == 1);
    assert(fx_z63_m3_proj_link(ps_rid) == 1u);
    g_current = p117b;
    (void)fx_z63_menu3_take_dirty();
    assert(fx_z63_m3_proj_action(pc_rid) == 1);
    assert(fx_z63_menu3_take_dirty() == 1u); /* Native pages still refresh asynchronously. */
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_CHOICE);
    assert(fx_z63_m3_proj_action(ps_rid) == 1);
    assert(g_fs.menu2.own_page_owner == (uint32_t)(TOK & 0xffffffffu) &&
           g_fs.menu2.own_origin == 0x01170002u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);

    /* 5z. nlog_nr.level (PARENT_ROW_EQ 0x30fc OR 0x30ff, both on 0x117) must stay in OWN_PAGE only */
    FxZ63Menu3Insert nr_lvl = {
        .size = sizeof(nr_lvl), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x117u,
        .anchor_row_id = 0x30ffu, .position = FX_Z63_M3_POS_AFTER, .control = 2u,
        .option_count = 3u, .order = 50, .id = "nlog_nr.level",
        .cond = {
            {FX_Z63_M3_COND_PARENT_ROW_EQ, FX_Z63_M3_COND_OR, 0u, 0x30fcu},
            {FX_Z63_M3_COND_PARENT_ROW_EQ, FX_Z63_M3_COND_OR, 0u, 0x30ffu},
        },
    };
    assert(call_m3(TOK, FX_Z63_MENU3_INSERT_ROW, &nr_lvl, sizeof(nr_lvl), &rep) == FX_OK);
    fx_z63_menu3_set_parent_row(0x30ffu);
    g_rows_117[0].word[6] = 0x30fcu;
    g_rows_117[1].word[6] = 0x30ffu;
    g_rows_117[2].word[6] = 11826u;
    FxNativeRow nr_dst[8]; uintptr_t nr_ev[8]; uint32_t nr_total = 3u;
    uintptr_t nr_h[3] = {(uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop};
    memcpy(nr_dst, g_rows_117, 3u * sizeof(FxNativeRow));
    memcpy(nr_ev, g_evs_117, 3u * sizeof(uintptr_t));
    FxNativeMenuProfile nr_prof = fx_port_make_menu_profile(&g_port, &g_core.page, &g_donor_row, 0x116u);
    uint32_t nr_placed = fx_z63_m3_proj_splice_rows(2u, 0x117u, &g_donor_row, nr_dst, nr_ev,
                                                    &nr_total, 8u, &nr_prof, nr_h, 0);
    assert(nr_placed == 2u && nr_total == 5u); /* only p.cond & p.sub (0x31ba), NOT nlog_nr.level */
    FxZ63Menu3RenderRow own_rows[4];
    uint32_t own_n = fx_z63_menu3_collect_for_parent(2u, 0x117u, 0x30ffu, own_rows, 4u);
    assert(own_n == 1u && strcmp(own_rows[0].id, "nlog_nr.level") == 0);
    g_fs.menu2.own_origin = p117b->identity;
    g_fs.menu2.own_parent_row = 0x30ffu;
    g_current = p117b;
    g_nav[0].next = FX_PORT_MENU_STAY_SELECTOR;
    FxNativePage *own = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &handled);
    g_nav[0].next = FX_PORT_MENU_BACK_SELECTOR;
    assert(handled && own && fx_z63_prepare_menu_page(&g_port, own));
    check_single_refresh(own, 0u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_CHOICE && ev.value == 1u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    /* A different row changes before the click, then during the synchronous repaint. */
    FxZ63Menu3SetValue other = {h_cond, 0};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &other, sizeof(other), &rep) == FX_OK);
    for (unsigned phase = 0; phase < 2; ++phase) {
        if (phase) g_update_during_refresh = h_cond;
        g_refreshes = 0u;
        assert(fire_row_sel(own, 0u) && g_refreshes == 1u);
        fx_z63_refresh_pending_menu(&g_port);
        assert(g_refreshes == 2u && !g_update_during_refresh);
        fx_z63_refresh_pending_menu(&g_port);
        assert(g_refreshes == 2u);
        assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
        memcpy(&ev, rep.data, sizeof(ev));
        assert(ev.kind == FX_Z63_M3_EV_CHOICE && ev.value == (phase ? 0u : 2u));
        assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    }
    check_busy_refresh(own, 0u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_CHOICE && ev.value == 1u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    g_current = p117b;
    fx_z63_menu3_set_parent_row(0x31bau);

    /* 5y. CONTROL_LIST title echoes selected label (stripping leading '*') */
    {
        uint16_t labels[2][FX_Z63_MENU2_LIST_LABEL_UTF16] = {
            {'*','V','1','0',0},
            {'S','t','o','c','k',0},
        };
        FxZ63Menu2Slot *lsl = &g_fs.menu2.slots[5];
        memset(lsl, 0, sizeof(*lsl));
        lsl->in_use = 1u; lsl->visible = 1u; lsl->enabled = 1u;
        lsl->control = FX_Z63_MENU2_CONTROL_LIST;
        lsl->title[0][0] = 'A'; lsl->title[0][1] = 'I'; lsl->title[0][2] = 0;
        lsl->list_labels = labels; lsl->list_total = 2u; lsl->list_selected = 0u;
        const uint16_t *lt = 0; uint32_t lb = 0u;
        assert(fx_z63_lookup_text_lang(&g_port, 0, Z63_TEXT_M2_BASE + 5u * Z63_TEXT_M2_STRIDE, &lt, &lb) == 1);
        assert(lb == 14u && lt[0] == 'A' && lt[2] == ':' && lt[3] == ' ' && lt[4] == 'V' && lt[6] == '0');
        lsl->list_selected = 2u;
        assert(fx_z63_lookup_text_lang(&g_port, 0, Z63_TEXT_M2_BASE + 5u * Z63_TEXT_M2_STRIDE, &lt, &lb) == 1);
        assert(lb == 4u && lt[0] == 'A' && lt[1] == 'I' && lt[2] == 0);
        lsl->list_labels = 0; lsl->in_use = 0u;
    }

    /* 5a. 0x10a with badge-only binding on 0x31b8 stays flicker-free and wraps callbacks[4] */
    FxZ63Menu3Badge bg31b8 = {
        .size = sizeof(bg31b8), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x10au,
        .row_id = 0x31b8u, .handle = h_r3d,
    };
    assert(call_m3(TOK, FX_Z63_MENU3_BADGE_BIND, &bg31b8, sizeof(bg31b8), &rep) == FX_OK);
    assert(fx_z63_m3_proj_has_stock_decor(p10a, 2u, 0x10au) == 0);
    g_current = p119;
    ((uint64_t (*)(FxNativePage *))((const uintptr_t *)p10a->callbacks)[0])(p10a);
    assert(atomic_load(&g_fs.projection.pending_open) == 0u);
    g_10a_refreshes = 0u;
    fx_z63_m3_proj_restore_stock_badges(p10a, 2u, 0x10au);
    ((uint64_t (*)(FxNativePage *))((const uintptr_t *)p10a->callbacks)[4])(p10a);
    assert(g_10a_refreshes == 1u);

    /* 5b. Grade labels stay pure (no active suffix) and help buffer persists after return */
    FxZ63Menu3Mutex gr = {
        .size = sizeof(gr), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .group_key = 9u, .flags = FX_Z63_M3_FLAG_KEEP_GATE,
        .help_zh = {'H','e','l','p',0},
    };
    const uint16_t *gtitles[3] = {u"ProRes 422", u"ProRes 422 LT", u"ProRes 422 Proxy"};
    uint32_t gh0 = 0u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        gr.option_id = 11821u + i;
        snprintf(gr.id, sizeof(gr.id), "gr.%u", i);
        uint32_t n = 0u;
        while (gtitles[i][n]) { gr.title_zh[n] = gtitles[i][n]; ++n; }
        gr.title_zh[n] = 0u;
        assert(call_m3(TOK, FX_Z63_MENU3_MUTEX_OPTION, &gr, sizeof(gr), &rep) == FX_OK);
        if (!i) gh0 = (uint32_t)rep.value[0];
    }
    sv = (FxZ63Menu3SetValue){.handle = gh0, .value = 1};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    FxNativeRow grows[3] = {0};
    assert(fx_z63_m3_proj_grade_labels(grows, 9u) == 1);
    const uint16_t *gname = 0, *ghelp = 0; uint32_t gnb = 0u, ghb = 0u;
    assert(fx_z63_m3_proj_resolve_text(grows[0].word[0] - Z63_TEXT_BASE, 0u, &gname, &gnb) == 1);
    assert(gnb == 20u && gname[9] == '2' && gname[10] == 0u);
    assert(fx_z63_m3_proj_resolve_text(grows[0].word[1] - Z63_TEXT_BASE, 0u, &ghelp, &ghb) == 1);
    assert(ghb == 8u && ghelp[0] == 'H' && ghelp[3] == 'p');

    /* 5c. Single mutex label binds pure title + help (no donor word[0]) and VN labels resolve */
    FxZ63Menu3Mutex r3dl = {
        .size = sizeof(r3dl), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x116u,
        .group_key = 7u, .option_id = 0x31e1u, .flags = FX_Z63_M3_FLAG_KEEP_GATE,
        .id = "r3d.lbl", .badge = "R3D",
        .title_zh = {'R','3','D',' ','N','E',0},
        .help_zh = {0x5207, 0x6362, ' ', 'R','3','D',0},
    };
    assert(call_m3(TOK, FX_Z63_MENU3_MUTEX_OPTION, &r3dl, sizeof(r3dl), &rep) == FX_OK);
    FxNativeRow rrow = {0};
    rrow.word[0] = 0x1234u;
    assert(fx_z63_m3_proj_mutex_label(&rrow, 0x116u, 7u, 0x31e1u) == 1);
    assert(rrow.word[0] >= Z63_TEXT_M3_BASE && rrow.word[0] != 0x1234u);
    assert(rrow.word[1] == rrow.word[0] + 1u);
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)rrow.word[0], &txt, &tbytes) == 1);
    assert(tbytes == 12u && txt[0] == 'R' && txt[4] == 'N' && txt[5] == 'E' && txt[6] == 0u);
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)rrow.word[1], &txt, &tbytes) == 1);
    assert(tbytes == 12u && txt[0] == 0x5207 && txt[1] == 0x6362 && txt[3] == 'R');
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)(Z63_TEXT_VN_BASE + 0u), &txt, &tbytes) == 1);
    assert(tbytes == 12u && txt[0] == 'S' && txt[5] == '3');
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)(Z63_TEXT_VN_BASE + 1u), &txt, &tbytes) == 1);
    assert(tbytes == 14u && txt[0] == 'L' && txt[6] == '0');
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)(Z63_TEXT_VN_BASE + 2u), &txt, &tbytes) == 1);
    assert(tbytes > 0u);

    /* 6. PAGE_HOOK ENTER/EXIT + KEY_SHORTCUT edge */
    FxZ63Menu3PageHook ph = {
        .size = sizeof(ph), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x119u,
        .event_mask = FX_Z63_M3_HOOK_ENTER | FX_Z63_M3_HOOK_EXIT,
    };
    assert(call_m3(TOK, FX_Z63_MENU3_PAGE_HOOK, &ph, sizeof(ph), &rep) == FX_OK);
    fx_z63_m3_proj_notify_page(2u, 0x119u, 1);
    fx_z63_m3_proj_notify_page(2u, 0x116u, 1);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_PAGE_ENTER && ev.page_id == 0x119u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_PAGE_EXIT && ev.page_id == 0x119u);

    FxZ63Menu3Shortcut sc = {
        .size = sizeof(sc), .version = FX_Z63_MENU3_VERSION,
        .context = FX_Z63_M3_CTX_ANY, .key_role = FX_Z63_M3_KEY_FN3,
        .target_kind = FX_Z63_M3_TARGET_EVENT_ONLY,
    };
    assert(call_m3(TOK, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_OK);
    uint8_t prev = 0u;
    g_fn3_slot[0] = 1u;
    fx_z63_m3_proj_tick_shortcuts(&prev);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    g_fn3_slot[1] = 1u;
    fx_z63_m3_proj_tick_shortcuts(&prev);
    fx_z63_m3_proj_tick_shortcuts(&prev); /* held -> no duplicate */
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_KEY_SHORTCUT && ev.page_id == FX_Z63_M3_KEY_FN3);
    assert(ev.group == FX_Z63_M3_CTX_ANY);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);

    /* A later exact binding wins over ANY. Changing modes while held is silent. */
    sc.context = FX_Z63_M3_CTX_VIDEO;
    sc.target_handle = 77u;
    assert(call_m3(TOK, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_OK);
    shooting = 1u;
    pipeline = 2u;
    for (movie = 0u; movie <= 2u; ++movie) {
        fx_z63_m3_proj_tick_shortcuts(&prev);
        assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
        g_fn3_slot[1] = 3u;
        fx_z63_m3_proj_tick_shortcuts(&prev);
        assert(!prev && call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
        g_fn3_slot[1] = 0u;
        fx_z63_m3_proj_tick_shortcuts(&prev);
        g_fn3_slot[1] = 1u;
        fx_z63_m3_proj_tick_shortcuts(&prev);
        assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
        memcpy(&ev, rep.data, sizeof(ev));
        assert(ev.group == (movie == 0 ? FX_Z63_M3_CTX_PHOTO : movie == 1 ? FX_Z63_M3_CTX_VIDEO : FX_Z63_M3_CTX_ANY));
        assert(ev.value == (movie == 1 ? 77u : 0u));
    }
    g_fn3_slot[0] = 0u;
    fx_z63_m3_proj_tick_shortcuts(&prev);
    assert(!prev && call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);

    /* Observe a real attached RIGHT action, never a condition check or a stock click. */
    sc.key_role = FX_Z63_M3_KEY_RIGHT;
    assert(call_m3(TOK, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_OK);
    FxZ63Menu3Subpage sub = {.size = sizeof(sub), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x10au, .stock_row_id = 0x31b5u, .target_kind = FX_Z63_M3_TARGET_OWN_PAGE};
    assert(call_m3(TOK, FX_Z63_MENU3_ATTACH_SUBPAGE, &sub, sizeof(sub), &rep) == FX_OK);
    FxNativeRow row = g_rows_10a[0];
    uintptr_t events = (uintptr_t)g_ev_stock, handlers[3] = {0};
    uint32_t count = 1u;
    FxNativeMenuProfile profile = {.terminal = 2u};
    fx_z63_m3_proj_splice_rows(2u, 0x10au, &row, &row, &events, &count, 1u, &profile, handlers, 0);
    const FxNativeEvent *right = (const FxNativeEvent *)events + 2;
    g_current = &g_stock_10a;
    assert(right->next == Z63_PAGE_OWN && right->condition && right->callback);
    assert(((uint32_t (*)(void *))right->condition)(0));
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    assert(((uint32_t (*)(void *))right->callback)(0));
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_KEY_SHORTCUT && ev.group == FX_Z63_M3_CTX_VIDEO && ev.page_id == FX_Z63_M3_KEY_RIGHT);
    assert(g_ev_stock[2].callback == (uintptr_t)stock_cb);

    /* 7. VALUE_SLIDER idempotent SET_VALUE must not mark dirty or enqueue duplicate event */
    FxZ63Menu3Slider sl = {
        .size = sizeof(sl), .version = FX_Z63_MENU3_VERSION, .group = 2u, .page_id = 0x07du,
        .min_val = -12, .max_val = 12, .step = 2, .value = 4, .id = "hl.ev",
    };
    assert(call_m3(TOK, FX_Z63_MENU3_VALUE_SLIDER, &sl, sizeof(sl), &rep) == FX_OK);
    uint32_t sl_h = (uint32_t)rep.value[0];
    assert(fx_z63_menu3_take_dirty() == 1u);
    sv = (FxZ63Menu3SetValue){.handle = sl_h, .value = 4};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    assert(fx_z63_menu3_take_dirty() == 0u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    sv = (FxZ63Menu3SetValue){.handle = sl_h, .value = 6};
    assert(call_m3(TOK, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    assert(fx_z63_menu3_take_dirty() == 1u);
    assert(call_m3(TOK, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_SLIDER_CHANGE && ev.value == 6u);

    test_photo_quality_toggle();

    /* Retry both resources. An unrelated batch rollback must not resurrect the grade. */
    fx_z63_menu3_reset();
    gr.group_key = Z63_VN_M3_GROUP_GRADES;
    assert(call_m3(TOK, FX_Z63_MENU3_MUTEX_OPTION, &gr, sizeof(gr), &rep) == FX_OK);
    const uint32_t ops[] = {FX_RESOURCE_DETACH, FX_RESOURCE_PANIC};
    for (unsigned i = 0; i < 2u; ++i) {
        uint64_t cookie = 1u, token = TOK + i;
        assert(fx_z63_menu3_prepare_grade(0u, 0) == 1);
        assert(call_m3(TOK, FX_Z63_MENU3_BATCH_BEGIN, 0, 0, &rep) == FX_OK);
        atomic_store(&g_fs.menu2.lock, 1u);
        assert(fx_z63_menu_resource(0, ops[i], 0, 0, token, &cookie, 0, 0) == FX_BUSY && cookie);
        atomic_store(&g_fs.menu2.lock, 0u);
        assert(fxi_m3_lock());
        assert(fx_z63_menu_resource(0, ops[i], 0, 0, token, &cookie, 0, 0) == FX_BUSY && cookie);
        fxi_m3_unlock();
        assert(fx_z63_menu_resource(0, ops[i], 0, 0, token, &cookie, 0, 0) == FX_OK && !cookie);
        if (token != TOK)
            assert(call_m3(TOK, FX_Z63_MENU3_BATCH_ABORT, 0, 0, &rep) == FX_OK);
        assert(fx_z63_menu3_prepare_grade(0u, 0) == 0);
        assert(call_m3(token + 1u, FX_Z63_MENU3_MUTEX_OPTION, &gr, sizeof(gr), &rep) == FX_OK);
    }
    puts("PASS z63.menu v3 end-to-end projection");
    return 0;
}
