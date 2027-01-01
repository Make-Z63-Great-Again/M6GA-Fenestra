/* Drive the native child with the real menu2 registry and text resolver.
 * Only the three Nikon focus calls and the photo service are modelled. */
#include "src/platform/z63_c201/module_services/photo_tools_addrs.h"
#include "src/platform/z63_c201/native_menus/photo_sdr_slot.h"
#include "src/platform/common/port_worker.h"
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0u; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { (void)w; return 0u; }
static unsigned sdr_checked, sdr_epoch, sdr_ready, sdr_enqueued;
int fx_z63_photo_tools_sdr_shown(void) { return (int)sdr_ready; }
int fx_z63_photo_tools_menu_preimage_ok(void) { return 1; }
uint32_t fx_z63_photo_tools_sdr_epoch(void) { return sdr_epoch; }
void fx_z63_photo_tools_sdr_input(int queued) { sdr_ready = 0; sdr_enqueued = !!queued; }
void fx_z63_photo_tools_sdr_revoke(void) { sdr_ready = 0; ++sdr_epoch; }
void fx_z63_photo_tools_sdr_detach(void) { fx_z63_photo_tools_sdr_revoke(); sdr_enqueued = 0; }
static uint32_t sdr_ui_state(void) { return 0; }
static void sdr_ui_item(FxNativePage *page, uint32_t id) {
    page->selected = (uint16_t)(id - Z63_PNP_ROW_SDR_JPEG_ID);
}
static uint64_t sdr_ui_focus(FxNativePage *page, uint32_t id, uint32_t on) {
    assert(page == g_current);
    uint32_t bit = 1u << (id - Z63_PNP_ROW_SDR_JPEG_ID);
    sdr_checked = on ? sdr_checked | bit : sdr_checked & ~bit;
    return 0u;
}
#undef Z63_PT_UI_STATE_SITE
#undef Z63_PT_UI_ITEM_SITE
#undef Z63_PT_UI_FOCUS_SITE
#define Z63_PT_UI_STATE_SITE ((uintptr_t)sdr_ui_state)
#define Z63_PT_UI_ITEM_SITE ((uintptr_t)sdr_ui_item)
#define Z63_PT_UI_FOCUS_SITE ((uintptr_t)sdr_ui_focus)
#include "src/platform/z63_c201/native_menus/photo_native_pages.c"

static void check_photo_text(uint32_t id, const uint16_t *expected) {
    const uint16_t *actual; uint32_t bytes = 0, n = 0;
    while (expected[n]) ++n;
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)id, &actual, &bytes));
    assert(bytes == 2u * n && !memcmp(actual, expected, bytes));
}

static void test_photo_sdr_menu(void) {
    setup_common();
    FxNativeEvent nav[] = {{.event=Z63_PNP_EV_BACK}, {.event=Z63_PNP_EV_SELECT_1},
                           {.event=Z63_PNP_EV_SELECT_2}, {.event=Z63_PNP_EV_TERMINAL}};
    FxZ63PhotoNativeConfig cfg = {.nav_events = nav,
        .sdr_title_text = Z63_TEXT_PHOTO_NATIVE_BASE + 5u,
        .sdr_jpeg_text = Z63_TEXT_PHOTO_NATIVE_BASE + 6u, .sdr_heif_text = Z63_TEXT_PHOTO_NATIVE_BASE + 7u};
    FxPnpStockRefs refs = {.page_tone = &g_core.page, .rows_tone = &g_donor_row};
    s_pnp.cbs.menu_action = sdr_select;
    s_pnp.active = 1;
    assert(pnp_build_sdr_menu(&cfg, &s_pnp.cbs, &refs));
    FxNativeMenu *m = &s_pnp.sdr_menu;
    g_current = &m->page;
    for (uint32_t count = 2; count <= 3; ++count) {
        const uint32_t tone = FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE;
        FxZ63Menu2Slot *gate = &g_fs.menu2.slots[register_row("phototls.gate", FX_Z63_MENU_PLACE_CAT_PHOTO, 0) - 1];
        gate->value = 1u;
        uint32_t h = register_row("phototls.sdr", tone, count);
        FxZ63Menu2Slot *sl = &g_fs.menu2.slots[h - 1], *extra;
        memcpy(sl->title[0], u"SDR", sizeof(u"SDR"));
        memcpy(sl->options[0], u"JPEG", sizeof(u"JPEG"));
        memcpy(sl->options[1], u"HEIF", sizeof(u"HEIF"));
        if (count == 3u) memcpy(sl->options[2], u"HEIF 超精细", sizeof(u"HEIF 超精细"));
        sdr_epoch = 1u; sdr_ready = sdr_checked = sdr_enqueued = 0u;
        assert(!fx_z63_menu2_place_slots(&g_fs, tone, &extra, 1)); /* never append to Tone */
        assert(sdr_access(&g_port, SDR_OPEN, 0) && m->descriptor.count == count);
        fx_z63_menu2_push_event(sl, 1, count);
        assert(!sl->event_count && !sdr_enqueued);
        m->page.selected = 2;
        if (count == 2u) assert(!sdr_select_ultra(0) && !sl->event_count);
        else check_photo_text(m->rows[2].word[0], u"HEIF 超精细");
        for (uint32_t i = 0; i < count; ++i) {
            const FxNativeEvent *e = &m->handlers[i][1];
            m->page.selected = (uint16_t)i;
            assert(e->next == FX_Z63_PHOTO_TONE_PAGE && e->condition);
            assert(m->handlers[i][2].next == Z63_PNP_NEXT_STAY);
            assert(((uint32_t (*)(void *))e->condition)(0));
            assert(sl->value == i && sl->event_count == 1 && sl->events[sl->event_head].value == i);
            assert(sdr_enqueued && !sdr_ready);
            if (i == 2u) check_photo_text(Z63_TEXT_PHOTO_NATIVE_BASE + 4u, u"SDR: HEIF 超精细 (应用中)");
            assert(sdr_access(&g_port, SDR_OPEN, 0) && sdr_enter(g_current));
            assert(m->page.selected == i && sdr_checked == (1u << i));
        }
        sl->event_head = sl->event_count = 0;
        fx_z63_photo_tools_sdr_input(0);
        sdr_ready = 1;
        assert(((uint32_t (*)(void *))m->handlers[count - 1][1].condition)(0));
        assert(!sl->event_count && sdr_ready); /* reconfirmation */
        check_photo_text(Z63_TEXT_PHOTO_NATIVE_BASE + 4u, count == 2 ? u"SDR: HEIF" : u"SDR: HEIF 超精细");
        if (count == 3u) {
            sdr_ready = FX_Z63_PT_SDR_PAUSED;
            check_photo_text(Z63_TEXT_PHOTO_NATIVE_BASE + 4u, u"SDR: HEIF 超精细 (暂停)");
            m->page.selected = 1;
            assert(fx_z63_photo_select_heif(0) && sl->value == 1 && !sdr_ready);
            m->page.selected = 2;
            assert(sdr_select_ultra(0) && sl->value == 2 && sl->event_count == 1);
            m->page.selected = 0;
            assert(fx_z63_photo_select_jpeg(0) && !sl->value && sl->event_count == 1);
        }
        ++sdr_epoch;
        m->page.selected = 1;
        assert(!fx_z63_photo_select_heif(0));
        uint64_t cookie = 1u;
        assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42, &cookie, 0, 0) == FX_OK);
    }
    fx_z63_photo_native_stop();
    g_current = 0;
}
