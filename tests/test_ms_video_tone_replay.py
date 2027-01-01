"""Replay C2.01 0x117 with real stock descriptors, native projection and menu v3."""
import struct

if __package__:
    from . import test_ms_recording_state as rec
    from .test_z63_milestone2_host import STUB_PROFILE
else:
    import test_ms_recording_state as rec
    from test_z63_milestone2_host import STUB_PROFILE


# Reuse the video navigation fixture. Model the WLM registrations and a delayed UI view.
COLOR = r'''
#include "port_video_color.h"
#include "native_menus/video_native_pages.h"

int fx_z63_app_ready(void) { return 1; }
int fx_z63_port_master_on(void) { return 1; }
int fx_test_video_gate(uint32_t id) { (void)id; return 1; }
FxResult fx_z63_tone_state(uint32_t key, uint32_t *value, uint32_t *generation) {
    (void)generation;
    *value = ((uint32_t (*)(uint32_t))Z63_VN_STOCK_VIDEO_GET)(key);
    return FX_OK;
}
uint32_t view_log, commands, last_log;
int fx_z63_video_color_ui_view(FxZ63VideoColorView *v) {
    v->log_type = view_log;
    return 1;
}
int fx_z63_video_color_ui_command(uint32_t op, uint32_t log) {
    if (op == FX_Z63_VIDEO_COLOR_UI_SELECT_LOG) { ++commands; last_log = log; }
    return 1;
}
'''

SHIM = r'''
#include "video_rate_native_fixture.c"
#include "native_menus/menu3_registry.h"
#include "fenestra_memory.h"

void fx_z63_video_color_bind_native(uint32_t, uint32_t, uint32_t);
extern uint32_t view_log, commands, last_log;
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return 0; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { (void)w; return 0; }
static FxPlatformOwner own = {.owner = 1, .generation = 1};
FxResult tone_init(uint32_t register_v3) {
    port.feature_state = &features;
    atomic_store(&features.gate.master_on, 1u);
    fx_z63_menu3_reset();
    if (!fx_z63_video_native_init()) return FX_STATE;
    fx_z63_video_color_bind_native(Z63_TEXT_VN_BASE, Z63_TEXT_VN_BASE + 1, Z63_TEXT_VN_BASE + 2);
    features.menu2.slots[0] = (FxZ63Menu2Slot){.in_use = 1, .owner = 1, .token = 1,
        .control = FX_Z63_MENU2_CONTROL_SUBPAGE, .id = "videocol.lut"};
    if (register_v3) {
        features.menu2.slots[0].id[0] = 0; /* require the v3 owner token, no legacy ID fallback */
        const uint32_t rows[] = {0x30ff, Z63_VN_TONE_EXTRA_B, Z63_VN_TONE_EXTRA_B2, 0x30fc};
        for (unsigned i = 0; i < (register_v3 == 2 ? 4u : 3u); ++i) {
            FxZ63Menu3Subpage sub = {.size = sizeof(sub), .version = FX_Z63_MENU3_VERSION,
                .group = 2, .page_id = Z63_VN_PAGE_TONE, .stock_row_id = rows[i],
                .target_kind = FX_Z63_M3_TARGET_OWN_PAGE, .target_handle = 1};
            FxServiceRequest q = {.bytes = sizeof(sub)};
            FxServiceReply a = {0};
            memcpy(q.data, &sub, sizeof(sub));
            if (fx_z63_menu3_call(&own, 1, FX_Z63_MENU3_ATTACH_SUBPAGE, &q, &a) != FX_OK) return FX_STATE;
        }
    }
    for (unsigned i = 0; register_v3 && i < 2; ++i) {
        FxZ63Menu3Mutex mx = {.size = sizeof(mx), .version = FX_Z63_MENU3_VERSION,
            .group = 2, .page_id = Z63_VN_PAGE_TONE, .group_key = 1,
            .option_id = i ? Z63_VN_TONE_EXTRA_B2 : Z63_VN_TONE_EXTRA_B,
            .flags = FX_Z63_M3_FLAG_KEEP_GATE,
            .cond = {{FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ, 0, 0, 3}}};
        FxServiceRequest q = {.bytes = sizeof(mx)};
        FxServiceReply a = {0};
        memcpy(q.data, &mx, sizeof(mx));
        if (fx_z63_menu3_call(&own, 1, FX_Z63_MENU3_MUTEX_OPTION, &q, &a) != FX_OK) return FX_STATE;
    }
    return FX_OK;
}
uintptr_t tone_nlog(uint32_t original, uint32_t flags) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)(original ? stock + 1 : current)->descriptor;
    const FxNativeRow *row = &((const FxNativeRow *)d->rows)[Z63_VN_TONE_DONOR_INDEX];
    if (row->word[6] != 0x30fc) return 0;
    return flags ? row->word[4] : ((const uintptr_t *)d->events)[Z63_VN_TONE_DONOR_INDEX];
}

static int nr_on;
static int nr_gate(uint32_t code) { return code == 40 && nr_on; }
FxResult tone_nr(uint32_t on) {
    nr_on = on != 0;
    if (!features.menu2.slots[0].in_use) return FX_OK;
    features.menu2.slots[0].in_use = 0;
    fx_z63_menu3_set_providers(0, nr_gate);
    FxZ63Menu3Insert nr = {.size = sizeof(nr), .version = FX_Z63_MENU3_VERSION,
        .group = 2, .page_id = Z63_VN_PAGE_TONE, .anchor_row_id = 0x30ff,
        .position = FX_Z63_M3_POS_AFTER, .control = FX_Z63_MENU2_CONTROL_CHOICE,
        .id = "test.nr", .title_zh = {'N','R'}, .option_count = 2, .options = {{'A'}, {'B'}},
        .cond = {{FX_Z63_M3_COND_PARENT_ROW_EQ, 0, 0, 0x30fc},
                 {FX_Z63_M3_COND_PARENT_ROW_EQ, FX_Z63_M3_COND_OR, 0, 0x30ff},
                 {FX_Z63_M3_COND_FEATURE_GATE_ON, 0, 40, 0}}};
    FxServiceRequest q = {.bytes = sizeof(nr)};
    FxServiceReply a = {0};
    memcpy(q.data, &nr, sizeof(nr));
    return fx_z63_menu3_call(&own, 1, FX_Z63_MENU3_INSERT_ROW, &q, &a);
}
uint32_t tone_nr_child(void) {
    FxZ63Menu3RenderRow row;
    if (!fx_z63_bind_tone_lut_own_page(&features, current)) return 0;
    uint32_t parent = features.menu2.own_parent_row;
    if (features.menu2.own_page_owner || parent != 0x30fc ||
        fx_z63_m3_proj_collect(2, Z63_VN_PAGE_TONE, parent, &row, 1) != 1 ||
        !row.visible || !row.enabled || memcmp(row.id, "test.nr", 8)) return UINT32_MAX;
    return parent;
}
uintptr_t tone_parent(uint32_t row, uint32_t log) {
    view_log = log;
    FxNativePage *p = stock;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    for (uint16_t i = 0; i < d->count; ++i)
        if (((const FxNativeRow *)d->rows)[i].word[6] == row) { p->selected = i; return (uintptr_t)p; }
    return 0;
}
uintptr_t tone_title(unsigned i, int lang) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)current->descriptor;
    if (d->count != Z63_VN_TONE_PROJ_COUNT || i >= d->count) return 0;
    uint32_t id = ((const FxNativeRow *)d->rows)[i].word[0], bytes;
    const uint16_t *txt;
    if (fx_z63_lookup_text_lang(&port, lang, (int32_t)id, &txt, &bytes)) return (uintptr_t)txt;
    return id;
}
uint32_t tone_lut_row(void) {
    if (!fx_z63_bind_tone_lut_own_page(&features, current) || features.menu2.own_page_owner != 1)
        return 0;
    return features.menu2.own_parent_row;
}
uint32_t tone_events(void) {
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    uint32_t result = commands == 1 ? last_log + 1 : commands ? UINT32_MAX : 0;
    commands = last_log = 0;
    if (fx_z63_menu3_call(&own, 1, FX_Z63_MENU3_POLL_EVENT, &q, &a) == FX_OK) {
        FxZ63Menu3Event ev;
        memcpy(&ev, a.data, sizeof(ev));
        uint32_t kind = ev.row_or_option == 0x30ff ? FX_Z63_M3_EV_STOCK_SELECT : FX_Z63_M3_EV_MUTEX_SELECT;
        if (result || ev.group != 2 || ev.page_id != Z63_VN_PAGE_TONE || ev.kind != kind || !ev.value)
            return UINT32_MAX;
        return ev.row_or_option;
    }
    return result;
}
'''


class ToneReplay(rec.RecorderReplay):
    pie_extent = 0x90000

    @classmethod
    def extra_hooks(cls, out):
        (out / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
        shim = out / 'tone.c'
        shim.write_text(SHIM, encoding='ascii')
        color = out / 'color.c'
        color.write_text(COLOR, encoding='ascii')
        ms = rec.MS
        objects = rec.build.compile_pie_sources(out, 'tone', [
            shim, color, rec.ROOT / 'src/native_menu.c', rec.ROOT / 'src/memory.c',
            ms / 'video_log_display_svc.c', ms.parent / 'z63_menu_text.c',
            *(ms.parent / 'native_menus' / (name + '.c') for name in (
                'native_page_override', 'video_native_pages', 'video_native_pages_build',
                'menu2_projection', 'menu3_registry', 'menu3_ops', 'menu3_query',
                'menu3_projection', 'menu3_stock_ui')),
        ], includes=(out, rec.ROOT / 'tests', ms, ms.parent, ms / 'port_abi'))
        return objects, ['tone_init', 'tone_parent', 'video_page', 'tone_title', 'tone_events', 'tone_lut_row',
                         'tone_nlog', 'tone_nr', 'tone_nr_child']

    def setUp(self):
        super().setUp()
        from unicorn import UC_HOOK_CODE
        u = self.cpu
        for start, size in ((0x403ad000, 0x54000), (0x40403000, 4096), (0x4058f000, 0x3000),
                            (0x42bd1000, 4096), (0x43cb5000, 8192), (0x43ceb000, 0x3000),
                            (0xa028cb000, 4096), (0xa028f5000, 4096)):
            u.mem_map(start, size)
            source = start if start < 1 << 32 else 0x455018ac + start - 0xa02b148ac
            off = source - rec.build.BASE
            u.mem_write(start, self.image[off:off + size])
        u.mem_map(0xa0305f000, 4096)
        u.mem_map(0xa03415000, 0x3000)  # C2.01 shared per-row flags
        self.settings = {0x06000f06: 3, 0x06000f3d: 2, 0x06000f3e: 2}
        self.marked, self.visible = set(), set()
        self.writes = []

        def boundary(cpu, pc, _size, _arg):
            a, b, c = (cpu.reg_read(rec.X0 + i) for i in range(3))
            result = 1
            if pc == 0x403ee108:
                cpu.mem_write(a, struct.pack('<Q', self.parent))
            elif pc == 0x403ffcd0:
                result = self.settings[a]
            elif pc == 0x403ffcec:
                keys = struct.unpack('<2I', cpu.mem_read(a, 8))
                values = struct.unpack('<2I', cpu.mem_read(b, 8))
                self.writes.append(values)
                self.settings.update(zip(keys, values))
            elif pc == 0x403c0ffc:
                (self.marked.add if c else self.marked.discard)(b)
            elif pc == 0x403c2f78:
                (self.visible.discard if c else self.visible.add)(b)
                if getattr(self, 'run_stock_flags', False):
                    self.tone_page = a
                    return  # execute the stock row-state setter and its real store
            elif pc == 0x403ada94:
                result = 0
            cpu.reg_write(rec.X0, result)
            cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

        for pc in (0x403ee108, 0x403ffcd0, 0x403ffcec, 0x403c0ffc, 0x403ada94, 0x405907dc,
                   0x40590c28, 0x403c2f78, 0x403bf168, 0x403e5e70, 0x40403ad0, 0x403fba54, 0x403e6ea8):
            u.hook_add(UC_HOOK_CODE, boundary, begin=pc, end=pc)

    def call(self, name, *args):
        for i, arg in enumerate(args):
            self.cpu.reg_write(rec.X0 + i, arg)
        self.cpu.reg_write(rec.LR, rec.PIE + 0xf000)
        self.run_to(rec.PIE + self.symbols[name][0], rec.PIE + 0xf000, 2500000)
        return self.cpu.reg_read(rec.X0)

    def open_tone(self, row=0, key=0, dest=0, parent=0x31ba, view=0):
        self.parent = self.call('tone_parent', parent, view)
        self.assertTrue(self.parent)
        self.assertEqual(self.call('video_page', 0x117, row, key, dest, 0), 0)

    def title(self, row, lang):
        ptr = self.call('tone_title', row, lang)
        if ptr < 65536:
            return 'N-Log' if ptr == 0x714 else ptr
        return self.cpu.mem_read(ptr, 16).decode('utf-16le').split('\0')[0]

    def test_tone_close_restores_shared_stock_flags(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.run_stock_flags = True
        u = self.cpu
        flags = [0xa03415a48 + rid - 0x298a for rid in (11824, 11825, 11826, 11828)]

        def values():
            return [u.mem_read(at, 1)[0] for at in flags]

        def close():
            callbacks = struct.unpack('<Q', u.mem_read(self.tone_page + 40, 8))[0]
            callback = struct.unpack('<Q', u.mem_read(callbacks + 8, 8))[0]
            u.reg_write(rec.X0, self.tone_page)
            done = rec.PIE + self.pie_extent - 4096
            u.reg_write(rec.LR, done)
            self.run_to(callback, done, 2500000)

        for initial in ([0, 1, 1, 0], [1, 0, 0, 1]):
            for at, value in zip(flags, initial):
                u.mem_write(at, bytes([value]))
            self.open_tone(parent=0x31b9)
            self.assertEqual(values(), [1, 1, 1, 1])
            self.open_tone(parent=0x31ba)
            self.assertEqual(values(), [1, 1, 0, 0])
            close()
            self.assertEqual(values(), initial)
            close()
            self.assertEqual(values(), initial)

        # An intervening owner wins on close. A repeated refresh must capture
        # that owner's value instead of restoring our first, now stale, copy.
        for refresh in (False, True):
            u.mem_write(flags[0], bytes([1]))
            self.open_tone(parent=0x31ba)
            u.mem_write(flags[0], bytes([0]))
            if refresh:
                self.open_tone(parent=0x31ba)
                self.assertEqual(values()[0], 1)
            close()
            self.assertEqual(values()[0], 0)

    def test_first_open_titles(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.open_tone()
        self.assertEqual(self.visible, {6, 7, 8, 11, 12})
        for lang in (0, 9):
            self.assertEqual([self.title(i, lang) for i in (8, 11, 12)], ['N-Log', 'S-Log3', 'Log3G10'])

    def test_prores_parent_with_h265_still_selected(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.open_tone(11824, 0x2b8, 0x714, parent=0x31b9, view=2)
        self.assertEqual(self.visible, {4, 5})
        self.assertEqual(self.marked, {0x30fc})
        self.assertEqual(self.call('tone_events'), 0)
        self.assertFalse(self.writes)

    def test_picks_and_reopen_with_delayed_view(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.open_tone(11826, 0x2b8, 0x714)
        self.assertEqual(self.marked, {0x30ff})
        self.assertEqual(self.call('tone_events'), 11826)
        self.open_tone(11828, 0x2db, 0x714)
        self.assertEqual(self.marked, {11826})
        self.assertEqual(self.call('tone_events'), 11828)
        self.open_tone(0x30ff, 0x2b8, 0x714, view=1)
        self.assertEqual(self.marked, {11828})
        self.assertEqual(self.writes, [(3, 2)])
        self.assertEqual(self.call('tone_events'), 0x30ff)
        self.open_tone(view=2)
        self.assertEqual(self.marked, {0x30ff})

    def prores_right(self, child):
        self.open_tone(parent=0x31b9)

        def events_for(original):
            ptr = self.call('tone_nlog', original, 0)
            self.assertTrue(ptr)
            return {op: (cb, cond, dest) for op, cb, cond, dest in
                    struct.iter_unpack('<4Q', self.cpu.mem_read(ptr, 16 * 32))}

        events, stock = events_for(0), events_for(1)
        self.assertEqual(events[0x2b3][0], events[0x2b8][0])
        for op in (0x2b3, 0x2cc, 0x2b8, 0x2db):
            cb, cond, dest = events[op]
            if child and op in (0x2b3, 0x2cc):
                self.assertEqual((cb, cond, dest), (events[0x2b8][0], 0, 0x7014))
            else:
                self.assertEqual((bool(cb), cond, dest), (bool(stock[op][0]), *stock[op][1:]))
        self.assertEqual(self.call('tone_nlog', 0, 1), self.call('tone_nlog', 1, 1) | (0x40 if child else 0))
        self.open_tone(0x30fc, 0x2b3, 0x7014 if child else 0x714, parent=0x31b9)
        self.assertEqual(self.writes, [(4, 2)])
        self.writes.clear()

    def test_prores_right_with_only_h265_lut(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.prores_right(False)

    def test_prores_right_with_explicit_attachment(self):
        self.assertEqual(self.call('tone_init', 2), 0)
        self.prores_right(True)
        self.assertEqual(self.call('tone_lut_row'), 0x30fc)

    def test_prores_right_tracks_nr_without_lut(self):
        self.assertEqual(self.call('tone_init', 0), 0)
        for enabled in (0, 1, 0):
            self.assertEqual(self.call('tone_nr', enabled), 0)
            self.prores_right(bool(enabled))
            self.assertEqual(self.call('tone_nr_child'), 0x30fc if enabled else 0)

    def test_legacy_and_lut_right(self):
        self.assertEqual(self.call('tone_init', 0), 0)
        for row, log, key in ((11826, 1, 0x2b3), (11828, 2, 0x2cc), (0x30ff, 0, 0x2b3)):
            self.open_tone(row, key, 0x7014)
            self.assertEqual(self.call('tone_lut_row'), row)
            self.assertEqual(self.call('tone_events'), log + 1)

    def test_v3_lut_right(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        for row, key in ((11826, 0x2cc), (11828, 0x2b3), (0x30ff, 0x2cc)):
            self.open_tone(row, key, 0x7014)
            self.assertEqual(self.call('tone_lut_row'), row)
            self.assertEqual(self.call('tone_events'), row)

    def test_invalid_carrier(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.settings[0x06000f3e] = 3
        self.open_tone(11826, 0x2b8, 0x714)
        self.assertEqual(self.call('tone_events'), 0)

    def test_busy_and_changed_codec_reject_stale_pick(self):
        self.assertEqual(self.call('tone_init', 1), 0)
        self.settings[0x06000f06] = 4
        self.open_tone(11826, 0x2b8, 0x714)
        self.assertEqual(self.visible, {6, 7, 8})
        self.assertEqual(self.call('tone_events'), 0)
        self.settings[0x06000f06] = 3
        self.begin()
        self.open_tone(11828, 0x2db, 0x714)
        self.assertEqual(self.call('tone_events'), 0)
        self.assertFalse(self.writes)
