/* Reuse the existing host page/HAL fixture. The Fn3 stack supplies its own
 * fault-injectable card and power backends and the three stock-page shells. */
#define main paging_fixture_main
#define test_card_open paging_open
#define test_card_close paging_close
#define test_card_read paging_read
#define test_card_write paging_write
#define test_card_unlink paging_unlink
#define test_card_rename paging_rename
#define power_status_refuses paging_power_refuses
#define fx_z63_app_ready paging_app_ready
#define fx_test_view paging_test_view
#define fx_port_stock_page paging_stock_page
/* The paging fixture deliberately aborts on unused card calls. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "z63_menu_paging_fixture.c"
#pragma GCC diagnostic pop
#undef fx_port_stock_page
#undef fx_z63_app_ready
#undef fx_test_view

/* The Fn3 menu must never schedule a demand worker. */
void fx_port_worker_park(FxPortModuleWorker *worker, int paused) {
    (void)worker; (void)paused; abort();
}
FxResult fx_port_start_deferred(FxPortState *s, uint32_t i, uint32_t ticket, FxDemandCheck valid) {
    (void)s; (void)i; (void)ticket; (void)valid; abort();
}

static const uint32_t pages[] = {0x1e5, 0x1ee, 0x211};
static const uint16_t counts[] = {22, 15, 23};

FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    for (unsigned i = 0; i < 3; ++i)
        if (group == 2 && id == pages[i]) return paging_stock_page(2, CUSTOM_ID + i);
    return paging_stock_page(group, id);
}

FxZ63FeatureState *fn3_test_init_menu(int mixed) {
    setup_common();
    g_fs.gate.booted = 0;
    if (mixed) {
        /* Reproduce Fn3 being the next registration at the reserved index. */
        for (unsigned i = 0; i < Z63_GATE_NRAW_OPENGATE_INDEX; ++i) {
            char id[32];
            snprintf(id, sizeof(id), "dynamic.%u", i);
            register_row(id, FX_Z63_MENU_PLACE_CAT_PHOTO, 0);
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        init_mock_native_page(CUSTOM_ID + i, counts[i]);
        fx_port_stock_page(2, pages[i])->identity = (pages[i] << 16) | 2u;
    }
    return &g_fs;
}

void fn3_test_click_gate(const FxZ63Menu2Slot *slot) {
    int handled = 0;
    FxNativePage *page = fx_z63_lookup_page(&g_port, 2, Z63_PAGE_CAT_ASSIST, &handled);
    assert(page && handled);
    prepare_page(page, 1);
    int pos = find_text_row(page, slot_text((uint32_t)(slot - g_fs.menu2.slots)));
    assert(pos >= 0 && g_row_visible[pos]);
    assert(invoke_select(page, (uint32_t)pos));
    g_current = 0;
    g_check_content = 0;
}

void fn3_test_pick(unsigned i, const FxZ63Menu2Slot *slot, int pick) {
    int handled = 0, enabled = 1;
    uint32_t idx = (uint32_t)(slot - g_fs.menu2.slots);
    FxNativePage *page = fx_z63_lookup_page(&g_port, 2, pages[i], &handled);
    assert(page && handled);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    int stock = find_mock_native(CUSTOM_ID + i);
    assert(d->count == counts[i] + 1 && find_text_row(page, slot_text(idx)) == counts[i]);
    assert(!memcmp((const void *)d->rows, g_stock_native_rows[stock], counts[i] * sizeof(FxNativeRow)));
    assert(!memcmp((const void *)d->events, g_stock_native_events[stock], counts[i] * sizeof(uintptr_t)));
    assert(fx_z63_projection_enabled(&g_fs, page, Z63_ROW_M2_BASE + idx, &enabled));
    if (slot->control == FX_Z63_MENU2_CONTROL_STATUS) {
        assert(pick < 0 && !enabled && !invoke_select(page, counts[i]) && !slot->event_count);
    } else {
        assert(enabled && slot->list_total && invoke_select(page, counts[i]));
        FxNativePage *list = fx_z63_lookup_page(&g_port, 2, Z63_PAGE_LIST, &handled);
        assert(list && handled && list == &g_fs.list_menu.page);
        assert(((const FxNativeDescriptor *)list->descriptor)->count == slot->list_total);
        check_back(list, page);
        if (pick >= 0) {
            assert((unsigned)pick < slot->list_total && invoke_select(list, (unsigned)pick));
            assert(slot->event_count && slot->value == (unsigned)pick);
        } else assert(!slot->event_count);
    }
    g_current = 0;
}
