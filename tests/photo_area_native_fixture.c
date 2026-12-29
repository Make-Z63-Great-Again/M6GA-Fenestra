/* Reuse the projection fixture's GUI, service doubles and event helpers. */
#define main projection_fixture_main
#define fx_port_stock_page projection_stock_page
#define fx_port_make_menu_profile projection_profile
#include "z63_menu3_proj_fixture.c"
#undef fx_port_make_menu_profile
#undef fx_port_stock_page
#undef main
#include "photo_native_pages.h"
#include "src/platform/z63_c201/module_services/port_abi/port_photo_tools.h"

static FxNativePage image, area;
static FxNativeEvent nav[] = {
    {.event = Z63_PNP_EV_BACK}, {.event = Z63_PNP_EV_SELECT_0}, {.event = Z63_PNP_EV_SELECT_1},
    {.event = Z63_PNP_EV_SELECT_3}, {.event = Z63_PNP_EV_TERMINAL}
};

FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    if (group != 2u) return 0;
    if (id == FX_Z63_PHOTO_IMAGE_PAGE) return &image;
    if (id == FX_Z63_PHOTO_AREA_PAGE) return &area;
    return projection_stock_page(group, id);
}

FxNativeMenuProfile fx_port_make_menu_profile(const FxPortState *s, const FxNativePage *page,
                                              const FxNativeRow *row, uint64_t back) {
    (void)s;
    return (FxNativeMenuProfile){page, row, nav, Z63_PNP_EV_TERMINAL, Z63_PNP_EV_BACK,
        {Z63_PNP_EV_SELECT_0, Z63_PNP_EV_SELECT_1, Z63_PNP_EV_SELECT_2, Z63_PNP_EV_SELECT_3},
        Z63_PNP_NEXT_STAY, back};
}

int fx_z63_photo_tools_menu_preimage_ok(void) { return 0; }
uint32_t fx_z63_photo_tools_sdr_epoch(void) { return 0; }
int fx_z63_photo_tools_sdr_shown(void) { return 0; }

static int gate_on;
static uint32_t stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
static int photo_gate(uint32_t id) { return id == Z63_FEATURE_PHOTO_TOOLS && gate_on; }
static int photo_facts(FxZ63Menu3Facts *out, uint32_t requested) {
    out->valid_mask = requested & M3_COND_BIT(FX_Z63_M3_COND_PHOTO_AREA_EQ);
    out->photo_area = stock_area;
    return 1;
}

static void install_photo(void) {
    static FxNativeDescriptor parent, child;
    static FxNativeRow image_rows[2], rows[5];
    static uintptr_t image_ev[2], events[5];
    static uintptr_t callbacks[5] = {(uintptr_t)stock_open_noop, 0, (uintptr_t)fx_port_noop};
    static FxNativeEvent tone[2][Z63_PNP_TONE_EVENT_COUNT];
    init_page(&image, &parent, image_rows, image_ev, FX_Z63_PHOTO_IMAGE_PAGE, 2u);
    parent.flags = Z63_PNP_IMAGE_DESC_FLAGS;
    image_rows[0].word[6] = Z63_PNP_IMAGE_ROW0_ID;
    image_rows[1].word[6] = Z63_PNP_IMAGE_ROW1_ID;
    image_rows[1].word[0] = Z63_PNP_IMAGE_ROW1_TEXT;
    image_ev[1] = (uintptr_t)nav;
    init_page(&area, &child, rows, events, FX_Z63_PHOTO_AREA_PAGE, 5u);
    child.flags = Z63_PNP_AREA_DESC_FLAGS;
    const uint32_t ids[] = {Z63_PNP_AREA_ROW0_ID, Z63_PNP_AREA_ROW1_ID, Z63_PNP_AREA_ROW2_ID,
                            Z63_PNP_AREA_ROW3_ID, Z63_PNP_AREA_ROW4_ID};
    for (unsigned i = 0; i < 5; ++i) rows[i].word[6] = ids[i];
    rows[0].word[4] = Z63_PNP_AREA_ROW2_WORD4 | 1u;
    rows[2].word[4] = Z63_PNP_AREA_ROW2_WORD4;
    rows[2].word[0] = Z63_PNP_AREA_ROW2_TEXT;
    for (unsigned i = 0; i < 3; ++i)
        g_ev_stock[i] = (FxNativeEvent){nav[i + 1].event, (uintptr_t)stock_cb, 0, 0x714u};
    g_ev_stock[3].event = Z63_PNP_EV_TERMINAL;
    init_page(&g_stock_2d, &g_desc_2d, g_rows_2d, g_evs_2d, FX_Z63_PHOTO_TONE_PAGE, 2u);
    g_desc_2d.flags = Z63_PNP_TONE_DESC_FLAGS;
    for (unsigned i = 0; i < 2; ++i) {
        g_rows_2d[i].word[6] = i ? Z63_PNP_TONE_ROW1_ID : Z63_PNP_TONE_ROW0_ID;
        g_evs_2d[i] = (uintptr_t)tone[i];
        for (unsigned j = 0; j < 3; ++j)
            tone[i][j] = (FxNativeEvent){nav[j + 1].event, i ? Z63_PNP_TONE_HLG_SET : Z63_PNP_TONE_SDR_SET,
                                         0, Z63_PNP_NEXT_HISTORY};
        tone[i][3] = (FxNativeEvent){Z63_PNP_EV_SELECT_2, Z63_PNP_RIGHT_NOOP,
                                    Z63_PNP_RIGHT_CONDITION, Z63_PNP_NEXT_STAY};
        tone[i][Z63_PNP_TONE_EVENT_COUNT - 1].event = Z63_PNP_EV_TERMINAL;
    }
    image.callbacks = area.callbacks = g_stock_2d.callbacks = (uintptr_t)callbacks;
    FxZ63PhotoNativeConfig cfg = {1, 2, 3, 4, 5, 6, 7, 8, 0, 0, 0, nav};
    FxZ63PhotoNativeCallbacks ops = {0};
    fx_z63_photo_sdr_bind(&cfg, &ops);
    cfg.nav_events = nav;
    assert(fx_z63_photo_native_init(&cfg, &ops));
}

/* Replay each stock confirmation key through the projected row's event table. */
static void confirm(FxNativePage *page, uint16_t row, unsigned key) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeEvent *events = (const FxNativeEvent *)((const uintptr_t *)d->events)[row];
    const FxNativeEvent *ev = &events[key];
    assert(ev->event == g_ev_stock[key].event && ev->next == g_ev_stock[key].next);
    g_current = page;
    page->selected = row;
    page->tail = 0u;
    assert(ev->condition && ((uint32_t (*)(void *))ev->condition)(0));
    assert(ev->callback && ((uint32_t (*)(void *))ev->callback)(0));
}

static void expect_badge(const FxZ63Menu3Badge *badge, const char *expected) {
    uint16_t label[FX_Z63_MENU3_LIST_LABEL_UTF16];
    assert(fx_z63_menu3_lookup_badge(2u, badge->page_id, badge->row_id, label));
    for (unsigned i = 0; i <= strlen(expected); ++i) assert(label[i] == (uint16_t)expected[i]);
}

int main(void) {
    g_port.feature_state = &g_fs;
    g_hal.ui.current_page = test_current_page;
    g_hal.ui.layout = &g_layout;
    g_layout.reset_check = (uintptr_t)test_reset_check;
    fx_z63_menu_svc_init(&g_fs);
    fx_z63_gate_init(&g_fs);
    atomic_store(&g_fs.gate.master_on, 1u);
    fx_z63_menu3_reset();
    fx_z63_menu3_set_providers(photo_facts, photo_gate);
    install_photo();
    FxServiceReply rep;
    FxZ63Menu3Mutex mx = {.size = sizeof(mx), .version = FX_Z63_MENU3_VERSION, .group = 2u,
        .page_id = FX_Z63_PHOTO_AREA_PAGE, .group_key = 1u, .option_id = FX_Z63_PHOTO_AREA_239_ROW_ID,
        .anchor_row_id = Z63_PNP_AREA_ROW4_ID, .flags = FX_Z63_M3_FLAG_POS_AFTER | FX_Z63_M3_FLAG_KEEP_GATE,
        .cond = {{FX_Z63_M3_COND_FEATURE_GATE_ON, 0, Z63_FEATURE_PHOTO_TOOLS, 0},
                 {FX_Z63_M3_COND_PHOTO_AREA_EQ, 0, 0, FX_Z63_PHOTO_TOOLS_AREA_FX}},
        .order = 10, .badge = "2.39:1"};
    assert(call_m3(1u, FX_Z63_MENU3_MUTEX_OPTION, &mx, sizeof(mx), &rep) == FX_OK);
    const uint32_t first = (uint32_t)rep.value[0];
    FxZ63Menu3Badge badge = {.size = sizeof(badge), .version = FX_Z63_MENU3_VERSION, .group = 2u,
        .page_id = FX_Z63_PHOTO_IMAGE_PAGE, .row_id = Z63_PNP_IMAGE_ROW0_ID, .handle = first};
    memcpy(badge.cond, mx.cond, sizeof(badge.cond));
    mx.option_id = FX_Z63_PHOTO_AREA_6524_ROW_ID;
    mx.order = 20;
    strcpy(mx.badge, "65:24");
    assert(call_m3(1u, FX_Z63_MENU3_MUTEX_OPTION, &mx, sizeof(mx), &rep) == FX_OK);
    const uint32_t second = (uint32_t)rep.value[0];
    assert(call_m3(1u, FX_Z63_MENU3_BADGE_BIND, &badge, sizeof(badge), &rep) == FX_OK);
    assert(!fx_z63_menu3_dispatch_row_action(first));
    gate_on = 1;
    FxNativePage *page = fx_z63_project_menu_page(&g_port, 2u, FX_Z63_PHOTO_AREA_PAGE);
    assert(page && page != &area);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *r = (const FxNativeRow *)d->rows;
    assert(d->count == 7u && r[4].word[6] == Z63_PNP_AREA_ROW4_ID);
    for (unsigned key = 0; key < 3; ++key) {
        uint16_t stock_row = key % 2u, wide_row = 5u + stock_row;
        uint32_t handle = stock_row ? second : first;
        confirm(page, wide_row, key);
        assert(g_stock_cb_calls == key);
        assert(call_m3(1u, FX_Z63_MENU3_POLL_EVENT, 0, 0, &rep) == FX_OK);
        FxZ63Menu3Event click;
        memcpy(&click, rep.data, sizeof(click));
        assert(click.kind == FX_Z63_M3_EV_MUTEX_SELECT && click.handle == handle &&
               click.row_or_option == (stock_row ? FX_Z63_PHOTO_AREA_6524_ROW_ID : FX_Z63_PHOTO_AREA_239_ROW_ID));
        expect_badge(&badge, stock_row ? "65:24" : "2.39:1");
        g_check_n = 0u;
        ((uint64_t (*)(FxNativePage *))((uintptr_t *)page->callbacks)[0])(page);
        assert(g_check_n == 7u && g_check_rid[6] == r[wide_row].word[6] && g_check_on[6]);

        confirm(page, stock_row, key);
        assert(g_stock_cb_calls == key + 1u);
        assert(call_m3(1u, FX_Z63_MENU3_POLL_EVENT, 0, 0, &rep) == FX_OK);
        memcpy(&click, rep.data, sizeof(click));
        assert(click.kind == FX_Z63_M3_EV_STOCK_SELECT && click.handle == handle &&
               click.row_or_option == r[stock_row].word[6] && click.value == 1u);
        assert(!fx_z63_menu3_active_mutex(2u, mx.page_id, mx.group_key));
        expect_badge(&badge, "");
    }
    stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    assert(!fire_row_sel(page, 6u));
    stock_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
    gate_on = 0;
    assert(!fire_row_sel(page, 5u));
    assert(call_m3(1u, FX_Z63_MENU3_POLL_EVENT, 0, 0, &rep) == FX_EMPTY);
    return 0;
}
