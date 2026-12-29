/* Use the same routed page lookup as the camera, including the Sound panel. */
#define main projection_fixture_main
#define fx_port_stock_page projection_stock_page
#include "z63_menu3_proj_fixture.c"
#undef fx_port_stock_page
#undef main
#include "shutter_sound.h"
extern void fx_z63_shutter_tick(void);
extern uintptr_t stock_populate(void);
extern void check_label(FxNativePage *page, const char *name);

static FxNativePage parent, type;
FxNativeRow stock_rows[5];
FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    if (group == 2u && id == Z63_SHUTTER_MENU_PARENT) return &parent;
    if (group == 2u && id == Z63_SHUTTER_MENU_TYPE) return &type;
    return projection_stock_page(group, id);
}
void *lookup(uint32_t group, uint32_t id) {
    int handled = 0;
    FxNativePage *p = fx_z63_lookup_page(&g_port, group, id, &handled);
    return handled ? p : fx_port_stock_page(group, id);
}

uint64_t fx_test_ticks(void) { return 0; }
void module_memory_pool(uint32_t *left, uint32_t *largest) { *left = *largest = 0; }
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *p, uint32_t n, uint32_t w) {
    (void)o; (void)a; (void)p; (void)n; (void)w; abort();
}

int main(void) {
    g_port.feature_state = &g_fs;
    g_hal.ui.current_page = test_current_page;
    fx_z63_menu_svc_init(&g_fs);
    fx_z63_gate_init(&g_fs);
    atomic_store(&g_fs.gate.master_on, 1u);
    g_nav[0] = (FxNativeEvent){1u, (uintptr_t)stock_cb, 0u, 0x713u};
    g_nav[1].event = 2u;
    FxNativeDescriptor pd, td;
    FxNativeRow rows[6] = {0};
    uintptr_t pe[6], te[5];
    uintptr_t pc[5] = {(uintptr_t)stock_open_noop, 0, 0, 0, Z63_SHUTTER_PARENT_SUMMARY};
    uintptr_t tc[5] = {stock_populate()};
    FxNativeEvent actions[16] = {{.event = 0x2b3u}};
    init_page(&parent, &pd, rows, pe, Z63_SHUTTER_MENU_PARENT, 6u);
    init_page(&type, &td, stock_rows, te, Z63_SHUTTER_MENU_TYPE, 5u);
    for (unsigned i = 0; i < 5; ++i) te[i] = (uintptr_t)actions;
    parent.callbacks = (uintptr_t)pc;
    type.callbacks = (uintptr_t)tc;
    /* At startup the list normally arrives before the panel is registered. */
    WavsNativeList list = {.count = 1u, .names = {"HAJIMI.WAV"}};
    assert(fx_shutter_sound_native_set_list(&list) && td.count == 6u);
    g_fs.menu2.slots[0] = (FxZ63Menu2Slot){.in_use = 1, .visible = 1, .enabled = 1,
        .place = FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW, .control = FX_Z63_MENU2_CONTROL_SUBPAGE};
    g_fs.menu2.indexed = 0u;
    FxNativePage *panel = lookup(2u, Z63_SHUTTER_MENU_PARENT);
    assert(panel != &parent && ((uintptr_t *)panel->callbacks)[4] != pc[4]);
    uintptr_t wrapped = panel->callbacks;
    fx_shutter_sound_native_unhook();
    assert(panel->callbacks == wrapped && parent.callbacks == (uintptr_t)pc);

    /* Re-enable with the panel already visible and defer while Type is open. */
    WavsNativeEvent ev;
    g_current = &type;
    assert(fx_shutter_sound_native_set_list(&list));
    assert(td.count == 5u);
    g_current = panel;
    fx_z63_shutter_tick();
    fx_shutter_sound_native_poll(&ev);
    assert(ev.installed && td.count == 6u);
    check_label(&type, "HAJIMI.WAV");
    g_current = &type;
    strcpy(list.names[0], "CLICK.WAV");
    assert(fx_shutter_sound_native_set_list(&list));
    check_label(&type, "HAJIMI.WAV");
    g_current = panel;
    fx_z63_shutter_tick();
    check_label(&type, "CLICK.WAV");
    FxNativePage *receiver = &type;
    type.selected = 5u;
    FxNativeEvent *wav = ((FxNativeEvent **)td.events)[5];
    ((void (*)(void *))wav->callback)(&receiver);
    fx_shutter_sound_native_poll(&ev);
    assert(ev.seq == 1u && ev.selected == 1u);
    fx_shutter_sound_native_unhook();
    assert(parent.callbacks == (uintptr_t)pc && type.callbacks == (uintptr_t)tc);
    assert(td.count == 5u && td.rows == (uintptr_t)stock_rows && td.events == (uintptr_t)te);
    assert(fx_shutter_sound_native_set_list(&list) && td.count == 6u);
    return 0;
}
