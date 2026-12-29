"""Replay C2.01 video consumers in host RAM. No codec device or card access."""
import os
from pathlib import Path
import struct
import unittest
import zlib

if __package__:
    from . import test_ms_recording_state as rec, test_ms_video_rates as rates
else:
    import test_ms_recording_state as rec, test_ms_video_rates as rates

MS, PIE, STACK = rec.MS, rec.PIE, rec.STACK
if rec.Uc:
    X0 = rec.X0
HOOKS = ['rwhq_copy_row', 'rwhq_display_rate_gate', 'rwpr_start_stub', 'rwpr_on_describe']
GRADES = [(b'apch', b'Apple ProRes 422 HQ'), (b'apcn', b'Apple ProRes 422'),
          (b'apcs', b'Apple ProRes 422 LT'), (b'apco', b'Apple ProRes 422 Proxy')]

# Simulated binding owner, APP_READY and unmodified geometry. The stock function
# itself runs in the emulator. Positive cases use the shipping capability checks.
SHIM = r'''
#include "services.h"
#include "rewrite_port.h"
#include "h265_quality_port.h"
#include "prores_grades_firmware.h"
#include "port_video_rates.h"
#include "fenestra_resources.h"
#include "fenestra_memory.h"
#include "z63_ext_abi.h"
#include "native_menus/menu3_registry.h"
FxResult check_grades(uint32_t count);
#include "native_menus/video_native_pages_addrs.h"
int fx_z63_app_ready(void) { return 1; }
static int master_off;
int fx_z63_port_master_on(void) { return !master_off; }
FxResult detach_grades(void) {
    if (check_grades(3u) != FX_OK) return FX_STATE;
    fx_z63_menu3_detach_token(2u); /* MENU in run_plugin */
    return check_grades(0u);
}
FxResult lose_capability(void) {
    master_off = 1;
    for (unsigned i = 0; i < 3; ++i) fx_z63_rewrite_tick();
    master_off = 0;
    return FX_OK;
}
uint64_t fx_z63_opengate_prores_container(uint64_t object) {
    return ((uint32_t (*)(uint64_t))RWPR_DESCRIBE_FUNCTION)(object);
}
FxResult select_percent(uint32_t percent) {
    RwhqStatus st;
    FxResult r = rwhq_call(1, RWHQ_OP_STATUS, 0, 0, &st);
    if (r != FX_OK) return r;
    RwhqRequest q = {sizeof q, RWHQ_VERSION, st.revision, percent, RWHQ_FORMATS_ALL, 0};
    return percent == 100 ? rwhq_call(1, RWHQ_OP_CLEAR, 0, 0, &st) :
                            rwhq_call(1, RWHQ_OP_SET, &q, sizeof q, &st);
}

/* Drive the packaged module through its copied SDK requests. Only the scheduler,
 * menu input and empty read-only card are simulated here. */
typedef struct {
    uint32_t visible, opens, closes, changes, files, enabled;
    uint16_t status[FX_Z63_MENU2_OPTION_UTF16];
    uint32_t next_grade, native_rows, next_rate, active, cfg;
    uint32_t list_bound, list_ready, list_visible, sync_owner;
} Observed;
FxResult run_plugin(FxModuleEntry entry, uint32_t presses, Observed *seen) {
    static FxServiceExchange exchange;
    static uint32_t now;
    FxServiceModule api = {.base = {.abi = FX_ABI, .bytes = sizeof api}, .service_abi = FX_SERVICE_ABI,
                           .owner = 1, .generation = 1, .exchange = &exchange};
    FxServiceRequest *q = &exchange.request;
    FxServiceReply *a = &exchange.reply;
    enum { CARD = 1, MENU, QUALITY, GRADE };
    enum { GATE = 5, LIST = 7 };
    if (presses & 8u) { seen->cfg = 1u; presses &= ~8u; }
    if (presses & 64u) { seen->sync_owner = 1u; presses &= ~64u; }
    FxPlatformOwner bound = {.owner = 1u, .generation = 1u};
    FxPlatformOwner *service_owner = seen->sync_owner ? &bound : 0;
    int fail_list = presses & 32u;
    presses &= ~32u;
    if (presses & 16u) {
        if (!fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, 1u, 0u, 1)) return FX_EMPTY;
        seen->next_grade = 0u;
        presses &= ~16u;
    }
    if (presses & 2u) {
        uint32_t grade = (seen->next_grade + 1u) % 4u;
        if (!fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, 1u,
                grade ? Z63_VN_FILE_EXTRA_BASE + grade - 1u : 0u, !grade)) return FX_EMPTY;
        seen->next_grade = grade;
        presses &= ~2u;
    }
    for (unsigned tick = 0; tick < 75; ++tick) {
        api.time_ms = (now += 100);
        if (entry(&api.base)) return FX_STATE;
        if (q->sequence == a->sequence) continue;
        *a = (FxServiceReply){.sequence = q->sequence};
        if (q->operation != FX_S_PLATFORM) return FX_ARGUMENT;
        if (q->arg[0] == FX_BIND_OPEN) {
            if (!memcmp(q->data, "card.files", sizeof "card.files")) a->value[0] = CARD;
            else if (!memcmp(q->data, "z63.menu", sizeof "z63.menu")) a->value[0] = MENU;
            else if (!memcmp(q->data, H265_RATE_NAME, sizeof H265_RATE_NAME) && q->arg[1] == H265_RATE_VERSION) {
                a->value[0] = QUALITY;
                a->result = fx_z63_h265_rate_service.shared(FX_RESOURCE_ATTACH, 0, QUALITY, 0, 0);
            } else if (!memcmp(q->data, PRORES_GRADE_NAME, sizeof PRORES_GRADE_NAME) && q->arg[1] == PRORES_GRADE_VERSION)
                a->value[0] = GRADE;
            else return FX_CAPABILITY;
            if (a->value[0] >= QUALITY) ++seen->opens;
            continue;
        }
        if (q->arg[0] == FX_BIND_CLOSE) {
            if (q->arg[1] == QUALITY)
                a->result = fx_z63_h265_rate_service.shared(FX_RESOURCE_DETACH, 0, QUALITY, 0, 0);
            else if (q->arg[1] == GRADE) fx_z63_prores_grade_service.stop();
            else return FX_ARGUMENT;
            ++seen->closes;
            continue;
        }
        if (q->arg[0] != FX_BIND_CALL) return FX_ARGUMENT;
        uint32_t op = (uint32_t)q->arg[2];
        if ((q->arg[1] == QUALITY && op != RWHQ_OP_STATUS && op != RWHQ_OP_COPIES) || (q->arg[1] == GRADE && op != PRORES_GRADE_STATUS))
            ++seen->changes;
        if (q->arg[1] == QUALITY) a->result = fx_z63_h265_rate_service.shared(FX_RESOURCE_CALL, service_owner, QUALITY, q, a);
        else if (q->arg[1] == GRADE) a->result = fx_z63_prores_grade_service.call(service_owner, op, q, a);
        else if (q->arg[1] == CARD) {
            if (op == FX_FILE_OPEN) {
                FxFileRequest file;
                if (q->bytes != sizeof file) return FX_ARGUMENT;
                memcpy(&file, q->data, sizeof file);
                if (file.mode != FX_FILE_READ_ONLY || memcmp(file.name, "VIDRATE.CFG", sizeof "VIDRATE.CFG"))
                    return FX_ARGUMENT;
                ++seen->files;
                if (seen->cfg) a->value[0] = 17u;
                else a->result = FX_EMPTY;
            } else if (op == FX_FILE_READ && seen->cfg == 1u) {
                memcpy(a->data, "32", 2u);  /* saved 30% and LT */
                a->bytes = 2u;
                seen->cfg = 2u;
            } else if (op != FX_FILE_QUERY && op != FX_FILE_READ && op != FX_FILE_CLOSE) return FX_IO;
        } else if (q->arg[1] == MENU && op >> 8 == FX_Z63_MENU3_VERSION) {
            FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
            uint32_t sub = op & 255u;
            a->result = fx_z63_menu3_call(&owner, MENU, sub, q, a);
            if (a->result == FX_OK) {
                if (sub == FX_Z63_MENU3_UNREGISTER) --seen->native_rows;
                if (sub == FX_Z63_MENU3_INSERT_ROW || sub == FX_Z63_MENU3_MUTEX_OPTION) ++seen->native_rows;
            }
        } else if (q->arg[1] == MENU && op >> 8 == FX_Z63_MENU2_VERSION) {
            op &= 255u;
            if (op == FX_Z63_MENU2_PLACE_INFO)
                a->value[0] = (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE) | (1u << FX_Z63_MENU_PLACE_OWN_PAGE) |
                              (1u << FX_Z63_MENU_PLACE_CAT_VIDEO) | (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265);
            else if (op == FX_Z63_MENU2_REGISTER) {
                FxZ63Menu2Row row;
                if (q->bytes != sizeof row) return FX_ARGUMENT;
                memcpy(&row, q->data, sizeof row);
                if (row.place == FX_Z63_MENU_PLACE_CAT_VIDEO && row.control == FX_Z63_MENU2_CONTROL_STATUS &&
                    !row.visible && !row.enabled && row.option_count == 1 && !memcmp(row.id, "vidrate.status", 15))
                    a->value[0] = 3;
                else if (row.place == FX_Z63_MENU_PLACE_CAT_VIDEO && row.control == FX_Z63_MENU2_CONTROL_TOGGLE &&
                         !row.value && row.visible && row.enabled && !memcmp(row.id, "vidrate.gate", 13))
                    a->value[0] = GATE;
                else if (row.place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265 && row.control == FX_Z63_MENU2_CONTROL_LIST &&
                         !row.visible && !row.enabled && !seen->list_bound &&
                         !memcmp(row.id, "vidrate.h265", sizeof "vidrate.h265") &&
                         !memcmp(row.title_zh, u"视频品质（H265）", sizeof u"视频品质（H265）") &&
                         row.title_en[0] && row.help_zh[0] && row.help_en[0]) {
                    a->value[0] = LIST;
                    seen->list_bound = 1;
                    ++seen->native_rows;
                } else return FX_ARGUMENT;
            } else if (op == FX_Z63_MENU2_LIST_SET) {
                static const uint16_t labels[][5] = {u"100%", u"60%", u"45%", u"30%", u"20%"};
                FxZ63Menu2ListChunk chunk;
                if (!seen->list_bound || q->bytes != sizeof chunk) return FX_ARGUMENT;
                memcpy(&chunk, q->data, sizeof chunk);
                if (chunk.handle != LIST || chunk.offset || chunk.total != 5 || chunk.selected >= 5 ||
                    chunk.count != 5 || chunk.reserved) return FX_ARGUMENT;
                if (fail_list) { a->result = FX_BUDGET; continue; }
                for (unsigned i = 0; i < chunk.count; ++i)
                    if (memcmp(chunk.labels[i], labels[i], sizeof labels[i])) return FX_INTEGRITY;
                seen->list_ready = 1;
                seen->next_rate = chunk.selected;
            } else if (op == FX_Z63_MENU2_UNREGISTER) {
                uint32_t handle;
                memcpy(&handle, q->data, sizeof handle);
                if (q->bytes != 8 || handle != LIST || !seen->list_bound) return FX_ARGUMENT;
                seen->list_bound = seen->list_ready = seen->list_visible = seen->next_rate = 0;
                --seen->native_rows;
            } else if (op == FX_Z63_MENU2_EVENT) {
                uint32_t handle;
                memcpy(&handle, q->data, sizeof handle);
                if (q->bytes != 8 || (handle != GATE && (handle != LIST || !seen->list_bound))) return FX_ARGUMENT;
                uint32_t bit = handle == GATE ? 4u : 1u;
                if (!(presses & bit)) a->result = FX_EMPTY;
                else {
                    if (handle == GATE) seen->enabled ^= 1u;
                    else {
                        if (!seen->list_visible || (presses >> 8) >= 5) return FX_ARGUMENT;
                        seen->next_rate = presses >> 8;
                        presses &= 255u;
                    }
                    FxZ63Menu2Event event = {handle, 1u, handle == GATE ? seen->enabled : seen->next_rate, 0u};
                    memcpy(a->data, &event, sizeof event);
                    a->bytes = sizeof event;
                }
                presses &= ~bit;
            } else if (op == FX_Z63_MENU2_UPDATE) {
                FxZ63Menu2Update update;
                if (q->bytes != sizeof update) return FX_ARGUMENT;
                memcpy(&update, q->data, sizeof update);
                if (update.handle == 3) {
                    memcpy(seen->status, update.options[0], sizeof seen->status);
                    seen->visible = update.visible && update.enabled;
                } else if (update.handle == LIST && seen->list_ready) {
                    seen->list_visible = update.visible && update.enabled;
                } else return FX_ARGUMENT;
            } else return FX_ARGUMENT;
        } else return FX_ARGUMENT;
    }
    if (seen->list_bound != seen->list_visible) return FX_INTEGRITY;
    if (check_grades(seen->native_rows - seen->list_bound) != FX_OK) return FX_INTEGRITY;
    seen->active = fx_z63_menu3_active_mutex(2u, 0x116u, 1u);
    return presses ? FX_TIMEOUT : FX_OK;
}
'''


GRADE_LABELS = r'''
#include "native_menus/menu3_projection.h"
#include "native_menus/video_native_pages_addrs.h"
#include "fenestra_memory.h"
FxResult check_grades(uint32_t count) {
    FxNativeRow rows[3] = {0};
    if ((count && count != 3u) || fx_z63_m3_proj_grade_labels(rows, 1u) != (count == 3u)) return FX_INTEGRITY;
    if (count) {
        FxZ63Menu3RenderRow target;
        if (fx_z63_m3_proj_collect(2u, 0x117u, 0x31b9u, &target, 1u) ||
            fx_z63_m3_proj_collect(2u, 0x117u, 0x31bau, &target, 1u)) return FX_INTEGRITY;
        for (unsigned i = 0; i < Z63_VN_RATE_COUNT; ++i) {
            FxNativeRow row = {0};
            if (fx_z63_m3_proj_mutex_label(&row, Z63_VN_PAGE_FILE, Z63_VN_M3_GROUP_RATES,
                                           Z63_VN_RATE_BASE + i)) return FX_INTEGRITY;
        }
        static const char *const names[] = {"ProRes 422", "ProRes 422 LT", "ProRes 422 Proxy"};
        for (unsigned i = 0; i < 3; ++i) {
            const uint16_t *name, *help;
            uint32_t size, n;
            if (!fx_z63_m3_proj_resolve_text(rows[i].word[0] - Z63_TEXT_BASE, 0, &name, &size) ||
                !fx_z63_m3_proj_resolve_text(rows[i].word[1] - Z63_TEXT_BASE, 0, &help, &n) ||
                !n || !help[0] || n > 60u) return FX_INTEGRITY;
            unsigned j = 0;
            while (names[i][j] && name[j] == (uint8_t)names[i][j]) ++j;
            if (names[i][j] || name[j] || size != 2u * j) return FX_INTEGRITY;
        }
    }
    return FX_OK;
}
'''


class RateReplay(rec.RecorderReplay):
    facts = ()
    pie_extent = 0x90000

    @classmethod
    def extra_hooks(cls, out):
        if __package__:
            from .test_z63_milestone2_host import STUB_PROFILE
        else:
            from test_z63_milestone2_host import STUB_PROFILE
        (out / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
        shim = out / 'rates.c'
        shim.write_text(SHIM, encoding='utf-8')
        labels = out / 'labels.c'
        labels.write_text(GRADE_LABELS, encoding='ascii')
        objects = rec.build.compile_pie_sources(out, 'rates', [
            shim, labels, rec.ROOT / 'tests/video_rate_native_fixture.c', rec.ROOT / 'src/native_menu.c',
            *(MS.parent / 'native_menus' / (name + '.c') for name in (
                'native_page_override', 'video_native_pages', 'video_native_pages_build', 'menu2_projection')),
            rec.ROOT / 'src/memory.c', MS / 'video_rates.c', MS / 'rewrite_port.c',
            *(MS.parent / 'native_menus' / (name + '.c') for name in ('menu3_registry', 'menu3_ops', 'menu3_query', 'menu3_projection', 'menu3_stock_ui')),
            *rates.H265.glob('*.c'), *rates.PRORES.glob('*.c'), rates.PRORES / 'prores_grades_start_stub.S',
            rates.H265 / 'h265_quality_gates.S',
        ], defines=cls.facts,
            includes=(out, MS, MS.parent, MS / 'port_abi', rates.H265, rates.PRORES, MS / 'rewrite/common'))
        return objects, HOOKS + ['rwhq_attach', 'select_percent', 'rwpr_writer_enable', 'run_plugin', 'lose_capability', 'video_page', 'check_video_titles', 'detach_grades']

    def setUp(self):
        super().setUp()
        u = self.cpu
        for page, size in ((0x402fb000, 0x6000), (0x40c32000, 0x7000), (0x40c61000, 0x9000),
                           (0x40c4b000, 0x1000), (0x40ca3000, 0x1000), (0x40cb3000, 0x3000), (0x40ce5000, 0x1000),
                           (0x40cef000, 0x1000), (0x40d07000, 0x2000), (0x40d1b000, 0x1000), (0x40d22000, 0x2000),
                           (0x4163b000, 0x1000), (0x4184b000, 0x7000), (0x41864000, 0x1000),
                           (0x42ac0000, 0x2000), (0x42b65000, 0x1000), (0x42b6c000, 0x1000),
                           (0x42b71000, 0x1000)):
            u.mem_map(page, size)
            start = page - rec.build.BASE
            u.mem_write(page, self.image[start:start + size])
        for page in (0xa02e61000, 0xa02e62000, 0xa02e63000, 0xa02e76000, 0xa02fcd000,
                     0xa02fce000, 0xa03058000, 0xa03059000, 0xa03324000):
            u.mem_map(page, 4096)
        u.mem_map(0xa03415000, 0x3000)  # C2.01 shared per-row flags
        routes = rec.build._load_z63_module_service_routes(self.image)
        hooks = {r['symbol']: r for r in routes if r['symbol'] in HOOKS}
        for name in HOOKS:
            r = hooks[name]
            dest = PIE + self.symbols[name][0]
            u.mem_write(r['site'], rec.build.branch(r['site'], dest, r['link']))

    def call(self, name, *args, count=50000):
        u = self.cpu
        for i, arg in enumerate(args):
            u.reg_write(X0 + i, arg)
        # RecorderReplay reserves the last page outside the linked image.
        # A fixed 0xf000 sentinel can fall inside rwpr_writer_state.
        done = PIE + self.pie_extent - 4096
        u.reg_write(rec.LR, done)
        self.run_to(PIE + self.symbols[name][0], done, count)
        self.assertEqual(u.reg_read(X0), 0, name)

    def word(self, address):
        return struct.unpack('<I', self.cpu.mem_read(address, 4))[0]

    def select_row(self, codec, depth, size, fps, index):
        u = self.cpu
        selector = 0xa02fcd270
        u.mem_write(selector, struct.pack('<4I', codec, depth, size, fps))
        u.reg_write(X0 + 28, selector)
        self.run_to(0x402fd584, 0x402fd5b0, 10000)
        stock = 0x42ac02fc + 36 * index
        offset = stock - rec.build.BASE
        expected = bytearray(self.image[offset:offset + 36])
        self.assertEqual(u.mem_read(stock, 36), expected)
        return u.mem_read(STACK + 0x110, 36), expected

    def h265(self, depth, size, fps, percent):
        index = (13, 18, 21, 28)[size] + 24 * depth + fps - (4, 6, 2, 0)[size]
        row, expected = self.select_row(1, depth, size, fps, index)
        bps, = struct.unpack_from('<I', expected, 28)
        target = bps * percent // 100
        # Compare actual targets, not just whether each menu choice lowered the rate.
        if size == 1:  # unused 8K rows
            target = bps
        struct.pack_into('<I', expected, 28, target)
        self.assertEqual(row, expected)
        self.check_channel(expected)
        return target != bps

    def check_channel(self, expected):
        u = self.cpu
        encoder = 0xa02fce398
        codec, width_bits, height, num, den = struct.unpack_from('<5I', expected)
        target, = struct.unpack_from('<I', expected, 28)
        # Preflight and encoder setup consume the very same stack copy, in different units.
        self.run_to(0x402fd620, 0x402fd6c4, 5000)
        self.assertEqual(u.reg_read(X0), 0)
        self.assertEqual(self.word(STACK + 0xfc), target // 1000)
        self.assertEqual(self.word(STACK + 0xb0), 0x1000000)  # fixed recording allocation
        u.reg_write(X0 + 27, encoder)
        self.run_to(0x402fd818, 0x40c334e8, 5000)
        cfg = encoder + 0xf8
        aligned = height if codec == 1 and num >= 200000 else (height + 15) & ~15
        self.assertEqual(struct.unpack('<8I', u.mem_read(cfg, 32)),
                         (codec, width_bits >> 16, aligned, den, num, 1000, target // 1200, width_bits & 65535))
        # Supply the successful RTOS lock and a populated channel, stop before the device event.
        u.reg_write(X0, 1)
        u.mem_write(0xa02e61cc0, struct.pack('<60I', *([1] * 60)))
        u.mem_write(0xa02e61ea0, struct.pack('<Q', 1))
        self.run_to(0x40c334ec, 0x40c38194, 2000)
        self.assertEqual(u.mem_read(0xa02e61eb0, 0x220), u.mem_read(cfg, 0x220))
        u.reg_write(rec.SP, STACK)

    def load_plugin(self):
        import module_header

        data = Path(os.environ['FENESTRA_VIDRATE_WLM']).read_bytes()
        info = module_header.validate_package(data, module_header.PORTABLE_IDENTITY)
        base = 0x51000000
        self.cpu.mem_map(base, (info['image_bytes'] + 4095) & ~4095)
        cursor = info['header_bytes']
        for _ in range(info['segments']):
            start, offset, size = struct.unpack_from('<3I', data, cursor)
            if size:
                self.cpu.mem_write(base + start, data[offset:offset + size])
            cursor += 24
        for _ in range(info['relocations']):
            at, kind, addend = struct.unpack_from('<IIQ', data, cursor)
            self.assertEqual(kind, 1)
            self.cpu.mem_write(base + at, struct.pack('<Q', base + addend))
            cursor += 16

        self.entry = base + info['entry_offset']

    def tick(self, presses):
        observed = STACK + 0x6800
        self.call('run_plugin', self.entry, presses, observed, count=8000000)
        counters = struct.unpack('<6I', self.cpu.mem_read(observed, 24))
        text = self.cpu.mem_read(observed + 24, 32).decode('utf-16le').split('\0')[0]
        self.menu_counts = struct.unpack('<2I', self.cpu.mem_read(observed + 60, 8))
        self.active_grade = self.word(observed + 68)
        return counters, text


class StockRates(RateReplay):
    facts = rates.LOCKED_FACTS

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_stock_wlm_observation(self):
        self.load_plugin()
        self.assertEqual(self.tick(0)[0], (0, 0, 0, 0, 0, 0))
        self.assertEqual(self.tick(4), ((1, 2, 0, 0, 0, 1), '仅原厂码率'))
        self.assertEqual(self.menu_counts, (0, 0))  # no choice or config read when locked
        self.begin()
        self.h265(1, 2, 6, 100)
        self.writer(False)
        self.reply(True)
        bps = self.word(0x42ac02fc + 49 * 36 + 28)
        rate = f'{bps // 1000000}Mb/s'
        self.assertEqual(self.tick(0)[1], '原厂目标' + rate)
        self.stop()
        self.assertEqual(self.tick(0)[1], '上次目标' + rate)
        self.begin()
        self.select_row(0, 0, 3, 6, 7)
        self.writer(False)
        self.reply(True)
        self.assertEqual(self.tick(0)[1], '仅原厂码率')
        self.assertEqual(self.tick(4)[0], (0, 2, 2, 0, 0, 0))
        self.stop()
        self.assertEqual(self.tick(0)[0], (0, 2, 2, 0, 0, 0))


class RateConsumers(RateReplay):

    def test_native_video_titles_and_no_triple_nlog(self):
        """Real C2.01 0x116/0x117 descriptors + menu2_projection memcpy verify no triple N-Log and R3D NE title."""
        from unicorn import UC_HOOK_CODE

        u = self.cpu
        for start, size in ((0x403ad000, 0x54000), (0x40403000, 0x1000), (0x4058f000, 0x3000),
                            (0x42bd1000, 4096), (0x43cb5000, 8192), (0x43ceb000, 0x3000),
                            (0xa028cb000, 4096), (0xa028f5000, 4096)):
            u.mem_map(start, size)
            source = start if start < 1 << 32 else 0x455018ac + start - 0xa02b148ac
            off = source - rec.build.BASE
            u.mem_write(start, self.image[off:off + size])

        def stub_fw(cpu, pc, _size, _arg):
            cpu.reg_write(X0, 0)
            cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

        for pc in (0x40590708, 0x40590fc0, 0x403ee108, 0x403ffcd0, 0x403ffcd4, 0x403ffcec, 0x403c0ffc, 0x403ada94,
                   0x4058fe68, 0x405907dc, 0x40590c28, 0x403c2f78, 0x403bf168,
                   0x403e5e70, 0x40403ad0, 0x403fba54, 0x403e6ea8, 0x403c2d14):
            u.hook_add(UC_HOOK_CODE, stub_fw, begin=pc, end=pc)
        self.call('check_video_titles', count=2500000)

    def native_picker(self, restore=False, bind=True):
        from unicorn import UC_HOOK_CODE

        self.prepare_prores()
        self.load_plugin()
        self.tick(0)
        self.tick(4 | (8 if restore else 0) | (64 if bind else 0))
        self.assertEqual(self.menu_counts, (4, 3 if restore else 0))
        u = self.cpu
        for start, size in ((0x403ad000, 0x54000), (0x40403000, 0x1000), (0x4058f000, 0x3000),
                            (0x42bd1000, 4096), (0x43cb5000, 8192), (0x43ceb000, 0x3000),
                            (0xa028cb000, 4096), (0xa028f5000, 4096)):
            u.mem_map(start, size)
            source = start if start < 1 << 32 else 0x455018ac + start - 0xa02b148ac
            off = source - rec.build.BASE
            u.mem_write(start, self.image[off:off + size])
        parent = STACK + 0x6500
        file, prores, h265 = 0x06000f06, 0x06000f3d, 0x06000f3e
        settings = {file: 3, prores: 2, h265: 0}
        flags = [0xa03415a48 + rid - 0x298a for rid in (11821, 11822, 11823, 0x31e1)]
        self.picker_parent, self.picker_flags = parent, flags
        for at, value in zip(flags, (1, 1, 1, 0)):
            u.mem_write(at, bytes([value]))
        marked, disabled = set(), set()
        reject = []
        confirmation = []
        writes = []
        grade_commit = PIE + self.symbols.get('fx_z63_video_grade_reserved', self.symbols['fx_z63_video_menu_grade'])[0]
        u.hook_add(UC_HOOK_CODE, lambda cpu, *_: confirmation.append(cpu.reg_read(X0 + 2)),
                   begin=grade_commit, end=grade_commit)

        def boundary(cpu, pc, _size, _arg):
            a, b, c = (cpu.reg_read(X0 + i) for i in range(3))
            result = 1
            if pc == 0x403ee108:  # parent file row on the GUI stack
                self.assertEqual(b, 1)
                cpu.mem_write(a, bytes(cpu.mem_read(parent, 8)))
            elif pc == 0x403ffcd0:
                result = settings[a]
            elif pc == 0x403e6ea8:
                confirmation.append('sync')
            elif pc in (0x40590708, 0x40590fc0):
                writes.append(pc)  # direct stock fallback bypasses native grade admission
            elif pc == 0x403ffcd4:
                writes.append(pc)
                self.assertEqual(a, file)
                if reject:
                    self.assertEqual(reject.pop(), 'file')
                    result = 0
                else:
                    settings[a] = b
            elif pc == 0x403ffcec:
                writes.append(pc)
                self.assertEqual(c, 2)
                keys = struct.unpack('<2I', cpu.mem_read(a, 8))
                self.assertIn(keys, ((file, prores), (file, h265)))
                values = struct.unpack('<2I', cpu.mem_read(b, 8))
                if reject:
                    self.assertEqual(reject.pop(), 'partial')
                    settings[file] = values[0]
                    result = 0
                else:
                    settings.update(zip(keys, values))
            elif pc == 0x403c0ffc:
                (marked.add if c else marked.discard)(b)
            elif pc == 0x403c2f78:
                (disabled.add if c else disabled.discard)(b)
                return  # run the original C2.01 shared row-state setter
            elif pc == 0x403ada94:
                result = 0  # no label widget
            cpu.reg_write(X0, result)
            cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

        for pc in (0x403ee108, 0x403ffcd0, 0x403ffcd4, 0x403ffcec, 0x403c0ffc, 0x403ada94,
                   0x4058fe68, 0x405907dc, 0x40590c28, 0x403c2f78, 0x403bf168,
                   0x403e5e70, 0x40403ad0, 0x403fba54, 0x403e6ea8, 0x403c2d14):
            u.hook_add(UC_HOOK_CODE, boundary, begin=pc, end=pc)

        def pick(page, row, event, dest):
            disabled.clear()
            confirmation.clear()
            self.call('video_page', page, row, event, dest, parent, count=2500000)
            if page == 0x116:
                self.assertTrue({9, 10, 11, 12, 15, 16, 17, 18} <= disabled)
                self.assertTrue(marked.isdisjoint(range(0x7200, 0x7208)))

        return pick, settings, (file, prores, h265), marked, reject, confirmation, writes

    def grade_interrupt(self, stop, page, row, nested=False, detach=False):
        """Run the native GUI, then take Menu3 on a separate stack or reenter HQ."""
        u = self.cpu
        done = PIE + self.pie_extent - 4096
        callback = PIE + self.symbols['vn_file_pick' if page == 0x116 else 'vn_tone_pick'][0]
        start = PIE + self.symbols['video_page'][0]
        for i, arg in enumerate((page, row, 0x2db, 0x713 if page == 0x116 else 0x714, self.picker_parent)):
            u.reg_write(X0 + i, arg)
        u.reg_write(rec.LR, done)
        self.run_to(start, callback, 2500000)
        nav = u.reg_read(X0)
        pause = PIE + self.symbols[stop][0] if stop else callback
        if pause != callback:
            self.run_to(callback, pause, 2500000)
        gui = u.context_save()
        u.reg_write(rec.SP, STACK - 0x4000)
        u.reg_write(rec.LR, done)
        if detach:
            self.call("detach_grades", count=2500000)
        elif nested:
            u.reg_write(X0, nav)
            self.run_to(callback, done, 30000000)
        else:
            self.run_to(PIE + self.symbols['fxi_m3_lock'][0], done, 50000)
            self.assertEqual(u.reg_read(X0), 1)
        u.context_restore(gui)
        self.run_to(pause, done, 30000000)
        self.assertEqual(u.reg_read(X0), 0)
        if not nested and not detach:
            u.reg_write(rec.LR, done)
            self.run_to(PIE + self.symbols['fxi_m3_unlock'][0], done, 50000)

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_grade_detach_before_dispatch(self):
        _, settings, keys, _, _, confirmation, writes = self.native_picker(restore=True)
        self.grade_interrupt('fx_z63_menu3_dispatch_grade', 0x116, 11823, detach=True)
        self.assertEqual((writes, confirmation, settings[keys[0]]), ([0x403ffcd4, 0x403ffcec], [], 3))

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_grade_locked_hq_is_not_unregistered(self):
        pick, settings, keys, _, _, confirmation, writes = self.native_picker(restore=True)
        initial = settings.copy()
        self.grade_interrupt(None, 0x116, 0x31b9)
        self.assertEqual((writes, confirmation, settings), ([], [], initial))
        self.tick(0)
        self.assertEqual(self.active_grade, 11822)
        pick(0x116, 0x31b9, 0x2db, 0x713)
        self.assertEqual(confirmation, [0, 'sync'])
        self.tick(0)
        self.assertEqual(self.active_grade, 0)

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_grade_late_registry_contention(self):
        pick, settings, keys, _, _, confirmation, writes = self.native_picker(restore=True)
        for grade, row in enumerate((0x31b9, 11821, 11822, 11823)):
            for tone in (False, True):
                settings[keys[0]] = 3
                if tone:
                    pick(0x116, row, 0x2b3, 0x117)
                writes.clear()
                confirmation.clear()
                self.grade_interrupt('fx_z63_menu3_dispatch_grade', 0x117 if tone else 0x116,
                                     0x30fc if tone else row)
                self.assertEqual((writes, confirmation, settings[keys[0]]),
                                 ([0x403ffcec if tone else 0x403ffcd4], [grade, 'sync'], 4))
                self.tick(0)
                self.assertEqual(self.active_grade, row if grade else 0)

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_grade_hq_reentry_during_writer(self):
        pick, settings, keys, _, _, confirmation, writes = self.native_picker(restore=True)
        for tone in (False, True):
            settings[keys[0]] = 3
            if tone:
                pick(0x116, 0x31b9, 0x2b3, 0x117)
            writes.clear()
            confirmation.clear()
            self.grade_interrupt('fx_z63_video_grade_reserved', 0x117 if tone else 0x116,
                                 0x30fc if tone else 0x31b9, nested=True)
            self.assertEqual((writes, confirmation, settings[keys[0]]),
                             ([0x403ffcec if tone else 0x403ffcd4], [0, 'sync'], 4))

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_grade_busy_precedes_stock_setters(self):
        """Pause a real background tick after enter() and switch to the GUI stack."""
        pick, settings, keys, _, _, confirmation, writes = self.native_picker()
        u = self.cpu
        done = PIE + self.pie_extent - 4096
        tick = PIE + self.symbols['fx_z63_rewrite_tick'][0]
        check = PIE + self.symbols['rwhq_recheck'][0]
        initial = settings.copy()
        for row in (0x31b9, 11821, 11822, 11823):
            gui = u.context_save()
            u.reg_write(rec.SP, STACK - 0x4000)
            for dest in (done, done, check):
                u.reg_write(rec.LR, done)
                self.run_to(tick, dest, 100000)
            worker = u.context_save()
            u.context_restore(gui)
            pick(0x116, row, 0x2db, 0x713)
            self.assertEqual((writes, confirmation, settings), ([], [], initial))
            pick(0x116, row, 0x2b3, 0x117)
            pick(0x117, 0x30fb, 0x2b8, 0x714)
            self.assertEqual((writes, confirmation, settings), ([], [], initial))
            u.context_restore(worker)
            self.run_to(check, done, 100000)
            u.context_restore(gui)
        pick(0x117, 0x30fb, 0x2b8, 0x714)
        self.assertEqual((writes, confirmation, settings[keys[0]]), ([0x403ffcec], [3, 'sync'], 4))
        self.tick(0)
        self.assertEqual(self.active_grade, 11823)

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_grade_pick_excludes_tick_and_nested_pick(self):
        """Run a competing tick and a nested file pick while the setter is pending."""
        from unicorn import UC_HOOK_CODE
        pick, settings, keys, _, _, confirmation, writes = self.native_picker(restore=True)
        u = self.cpu
        done = PIE + self.pie_extent - 4096
        tick = PIE + self.symbols['fx_z63_rewrite_tick'][0]
        check = PIE + self.symbols['rwhq_recheck'][0]
        checks = []
        u.hook_add(UC_HOOK_CODE, lambda *_: checks.append(1), begin=check, end=check)
        # Stop at the native setter, before the fixture supplies its return.
        for i, arg in enumerate((0x116, 11823, 0x2b8, 0x713, STACK + 0x6500)):
            u.reg_write(X0 + i, arg)
        u.reg_write(rec.LR, done)
        self.run_to(PIE + self.symbols['video_page'][0], 0x403ffcd4, 2500000)
        gui = u.context_save()
        u.reg_write(rec.SP, STACK - 0x4000)
        for _ in range(3):
            u.reg_write(rec.LR, done)
            self.run_to(tick, done, 100000)
        self.assertEqual(checks, [])
        # The real worker can poll while the GUI holds admission. Keep saved LT and H.265 30%.
        self.tick(0)
        self.assertEqual((self.menu_counts, self.active_grade), ((4, 3), 11822))
        pick(0x116, 11823, 0x2db, 0x713)
        self.assertEqual((writes, confirmation), ([], []))
        u.context_restore(gui)
        self.run_to(0x403ffcd4, done, 2500000)
        self.assertEqual(u.reg_read(X0), 0)
        self.assertEqual((writes, confirmation, settings[keys[0]]), ([0x403ffcd4], [3, 'sync'], 4))
        for _ in range(3):
            u.reg_write(rec.LR, done)
            self.run_to(tick, done, 100000)
        self.assertEqual(checks, [1])
        self.begin()  # bound service must already own Proxy before the WLM sees its event
        self.encode_grade(3)
        self.writer(True)
        self.reply(True, 2)
        self.stop()
        self.tick(0)
        self.assertEqual((self.menu_counts, self.active_grade), ((4, 3), 11823))
        self.begin()
        self.assertTrue(self.h265(0, 2, 6, 30))

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_native_grade_and_percent(self):
        """Use stock row/event tables, the projected handlers and the real WLM."""
        pick, settings, (file, prores, h265), marked, reject, confirmation, _ = self.native_picker(bind=False)
        reject.append('file')
        pick(0x116, 11821, 0x2db, 0x713)
        self.assertEqual(confirmation, [])
        self.tick(0)
        self.assertEqual((self.active_grade, settings[file], reject), (0, 3, []))
        pick(0x116, 11821, 0x2b3, 0x117)
        reject.append('partial')
        pick(0x117, 0x30fb, 0x2b8, 0x714)
        self.tick(0)
        self.assertEqual((self.active_grade, settings[file], settings[prores], reject), (0, 3, 2, []))
        pick(0x116, 11822, 0x2b8, 0x713)  # direct OK selects LT, leaves the tone alone
        self.assertEqual(confirmation, [2, 'sync'])
        self.tick(0)
        self.assertEqual((self.active_grade, settings[file], settings[prores]), (11822, 4, 2))
        # Matching readback cannot turn a rejected setter into a successful grade change.
        reject.append('file')
        pick(0x116, 0x31b9, 0x2db, 0x713)
        self.assertEqual(confirmation, [])
        pick(0x116, 0x31b9, 0x2b3, 0x117)
        reject.append('partial')
        pick(0x117, 0x30fc, 0x2b8, 0x714)
        self.assertEqual(confirmation, [])
        self.tick(0)
        self.assertEqual((self.active_grade, reject), (11822, []))
        pick(0x116, 0x31b9, 0x2db, 0x713)  # touch HQ
        self.assertIn(11822, marked)
        self.tick(0)
        self.assertEqual(self.active_grade, 0)
        pick(0x116, 11823, 0x2cc, 0x117)  # right only enters the stock tone page
        self.tick(0)
        self.assertEqual(self.active_grade, 0)
        pick(0x117, 0x30fb, 0x2b8, 0x714)
        self.tick(0)
        self.assertEqual((self.active_grade, settings[file], settings[prores]), (11823, 4, 0))
        for i in (4, 3, 2, 0, 1):
            before = settings.copy()
            self.tick(1 | (i << 8))  # one quality list, independent of file type and tone
            self.assertEqual((self.menu_counts, settings), ((4, i), before))
            for row, depth, event in ((0x31ba, 3, 0x2b8), (0x31bb, 2, 0x2db)):
                pick(0x116, row, event, 0x713)
                self.tick(0)
                self.assertEqual((self.menu_counts, settings[file]), ((4, i), depth))
        pick(0x116, 0x31ba, 0x2b3, 0x117)  # right alone does not commit
        self.assertEqual(settings[file], 2)
        pick(0x117, 0, 0, 0)  # no rate child in the native tone list
        pick(0x117, 0x30ff, 0x2db, 0x714)
        self.tick(0)
        self.assertEqual((settings[file], settings[h265], self.menu_counts), (3, 2, (4, 1)))
        pick(0x116, 0x31b9, 0x2b3, 0x117)
        pick(0x117, 0, 0, 0)  # the same child must not leak to ProRes
        self.begin()
        self.assertTrue(self.h265(1, 2, 4, 60))  # 4K60 10-bit: 400 -> 240 Mbit/s
        self.writer(False)
        self.reply(True)
        self.assertEqual(self.tick(0)[1], '目标240Mb/s')
        self.stop()
        self.assertEqual(self.tick(0)[1], '上次目标240Mb/s')
        self.begin()
        self.h265(1, 2, 6, 60)
        pick(0x116, 11822, 0x2b8, 0x713)
        self.tick(0)
        self.assertEqual((settings[file], self.active_grade), (3, 11823))

        # Registry teardown while the projected page is still on the GUI stack.
        u, parent, flags = self.cpu, self.picker_parent, self.picker_flags
        self.assertEqual([u.mem_read(at, 1)[0] for at in flags], [0, 0, 0, 1])
        self.call('detach_grades', count=2500000)
        done = PIE + self.pie_extent - 4096
        u.reg_write(X0, struct.unpack('<Q', u.mem_read(parent, 8))[0])
        u.reg_write(rec.LR, done)
        self.run_to(0x403edc84, done, 2500000)
        self.assertEqual([u.mem_read(at, 1)[0] for at in flags], [1, 1, 1, 0])

    def test_h265_display_keeps_frame_rate_and_stack(self):
        from unicorn import UC_HOOK_CODE

        u = self.cpu
        site = 0x40d07664
        selector = 0x402fbe64
        lookups = []
        u.hook_add(UC_HOOK_CODE, lambda *_: lookups.append(1), begin=selector, end=selector)

        def display(fps):
            lookups.clear()
            for i, arg in enumerate((3, fps, 0, 2)):
                u.reg_write(X0 + i, arg)
            self.run_to(site, site + 4, 10000)
            self.assertEqual(u.reg_read(rec.SP), STACK)
            return u.reg_read(X0), len(lookups)

        # Two distinct 1080p H.265 10-bit rows, both below the class floors.
        for fps, index in ((3, 55), (7, 59)):
            (stock_bps,) = struct.unpack_from('<I', self.image, 0x42ac02fc + 36 * index + 28 - rec.build.BASE)
            self.assertEqual(display(fps), (stock_bps // 8, 1))

        self.call('rwhq_attach', 1)
        self.call('select_percent', 60)
        for fps, index in ((3, 55), (7, 59)):
            (stock_bps,) = struct.unpack_from('<I', self.image, 0x42ac02fc + 36 * index + 28 - rec.build.BASE)
            self.assertEqual(display(fps), (stock_bps * 60 // 800, 2))

    def test_h265_config(self):
        self.call('rwhq_attach', 1)
        for percent in (60, 45, 30, 20, 100):
            self.call('select_percent', percent)
            self.begin()
            changed = 0
            for depth in range(2):
                for size, first in enumerate((4, 6, 2, 0)):
                    for fps in range(first, 9):
                        with self.subTest(percent=percent, depth=depth, size=size, fps=fps):
                            changed += self.h265(depth, size, fps, percent)
            self.assertEqual(changed, 0 if percent == 100 else 42)
            self.writer(False)
            self.reply(True)
            self.stop()

    def test_4k60_distinct_encoder_targets(self):
        """Main and Main10 must deliver four different scaled channel configurations."""
        self.call('rwhq_attach', 1)
        matrix = ((100, 360, 400), (60, 216, 240), (45, 162, 180),
                  (30, 108, 120), (20, 72, 80))
        for percent, main, main10 in matrix:
            self.call('select_percent', percent)
            for depth, rate in enumerate((main, main10)):
                self.begin()
                row, stock = self.select_row(1, depth, 2, 4, (23, 47)[depth])
                self.assertEqual(struct.unpack_from('<I', stock, 28)[0], (360, 400)[depth] * 1000000)
                struct.pack_into('<I', stock, 28, rate * 1000000)
                with self.subTest(percent=percent, depth=depth):
                    self.assertEqual(row, stock)
                    self.check_channel(stock)
                self.writer(False)
                self.reply(True)
                self.stop()

    def test_h264_and_invalid_selectors_stay_stock(self):
        self.call('rwhq_attach', 1)
        self.call('select_percent', 20)
        self.begin()
        for fps in range(12):
            row, expected = self.select_row(0, 0, 3, fps, fps + 1)
            self.assertEqual(row, expected)
            self.check_channel(expected)
        for args in ((0, 0, 3, 12), (1, 2, 3, 6), (1, 1, 4, 6), (2, 0, 0, 0)):
            row, expected = self.select_row(*args, 0)
            self.assertEqual(row, expected)

    def test_h265_take_boundaries(self):
        self.call('rwhq_attach', 1)
        self.call('select_percent', 60)
        self.h265(1, 2, 6, 100)
        take = self.begin()
        self.assertTrue(self.h265(1, 2, 6, 60))
        self.writer(False)
        self.reply(True)
        self.assertEqual(self.snapshot(), (take, rec.ACTIVE))
        self.assertTrue(self.h265(1, 2, 6, 60))
        self.gate(0x407566d8)
        self.assertEqual(self.snapshot(), (take, rec.FINISHING))
        self.h265(1, 2, 6, 100)
        self.stop()
        self.assertEqual(self.snapshot(), (0, rec.IDLE))
        self.h265(1, 2, 6, 100)

    def test_changed_config_load_revokes_pending_rate(self):
        self.call('rwhq_attach', 1)
        self.call('select_percent', 60)
        self.begin()
        site = 0x402ffecc
        load = bytes(self.cpu.mem_read(site, 4))
        self.cpu.mem_write(site, bytes(4))
        row, stock = self.select_row(1, 1, 2, 6, 49)
        self.assertEqual(row, stock)
        self.cpu.mem_write(site, load)
        self.check_channel(stock)
        self.writer(False)
        self.reply(True)
        self.stop()
        self.begin()
        self.h265(1, 2, 6, 100)  # restoring the instruction cannot revive the old request

    def encode_grade(self, grade):
        u = self.cpu
        context = STACK + 0x1800
        u.mem_write(0xa03058568, struct.pack('<Q', context))
        u.mem_write(0xa03324d70, struct.pack('<II', 1, 1))
        self.run_to(0x40d22860, 0x40d2287c)
        self.run_to(0x40d229b0, 0x40d22ae8, 20000)
        self.assertEqual(self.word(0xa03324df4), grade)
        u.reg_write(X0 + 21, 0xa03324e10)
        self.run_to(0x40d22bd8, 0x40cb3d80)
        self.assertEqual(self.word(0xa030585a0), grade)
        u.reg_write(rec.SP, STACK)
        u.reg_write(X0, 1)
        self.run_to(0x40cb42a4, 0x40cb43fc)
        self.assertEqual(u.reg_read(X0 + 7), 0)  # not the RAW arm
        self.run_to(0x40cb4514, 0x40cb4520)
        self.assertEqual(u.reg_read(X0), 1)
        self.assertEqual(u.mem_read(context + 0x260, 1), bytes([grade]))
        self.assertEqual(u.mem_read(0xa03059cec, 1), bytes([grade]))
        # Follow both frame dispatchers as far as the register callback, without invoking it.
        for start in (0x40cb5000, 0x40cb521c):
            u.reg_write(rec.SP, STACK)
            u.reg_write(X0 + 19, 0xa03058568)
            self.run_to(start, 0x40c611f8)
            u.mem_write(0xa02e76640, struct.pack('<Q', PIE + self.pie_extent - 4096))
            self.run_to(0x40c614b8, 0x40c69a1c)
            self.assertEqual((u.reg_read(X0), u.reg_read(X0 + 1)), (0x400, grade))
        u.reg_write(rec.SP, STACK)

    def description(self, code, name):
        u = self.cpu
        obj, out = STACK + 0x3000, STACK + 0x5000
        self.cleaned.clear()
        u.mem_write(obj + 0x248, struct.pack('<Q', out))
        u.mem_write(obj + 0x4f8, struct.pack('<Q', 65536))
        u.mem_write(obj + 0x5b8, struct.pack('<Q', 65536))
        u.mem_write(obj + 0x518, struct.pack('<II', 3840, 2160))
        u.reg_write(X0, obj)
        self.run_to(0x40d1b770, 0x40d1b774, 20000)
        self.assertEqual(u.reg_read(X0), 0)
        self.assertEqual(u.mem_read(out + 4, 4), code)
        self.assertEqual(u.mem_read(out + 32, 4), struct.pack('>HH', 3840, 2160))
        self.assertEqual(u.mem_read(out + 50, 32), struct.pack('32p', name))
        expected = [] if code == b'apch' else [(out, code), (out + 64, code)]
        self.assertEqual(self.cleaned, expected)

    def prepare_prores(self):
        from unicorn import UC_HOOK_INSN
        from unicorn.arm64_const import UC_ARM64_INS_MRS, UC_ARM64_INS_SYS

        # Unicorn's identity mapping omits PAR memory attributes. Model normal RAM
        # only for these fixture pages, retaining translation faults and addresses.
        def normal_ram(cpu, reg, cp, _):
            if (cp.op0, cp.op1, cp.crn, cp.crm, cp.op2) != (3, 0, 7, 4, 0):
                return 0
            par = cpu.cpr_read(3, 0, 7, 4, 0)
            if par & 1 or (par & ~4095) not in (0xa03058000, 0xa03059000, 0xa03324000, STACK + 0x5000):
                return 0
            cpu.reg_write(reg, par | (0xff << 56))
            return 1

        self.cpu.hook_add(UC_HOOK_INSN, normal_ram, aux1=UC_ARM64_INS_MRS)
        self.cleaned = []

        def observe_clean(cpu, reg, cp, _):
            if (cp.op1, cp.crn, cp.crm, cp.op2) == (3, 7, 14, 1):  # DC CIVAC
                self.cleaned.append((cpu.reg_read(reg), bytes(cpu.mem_read(STACK + 0x5004, 4))))
            return 0

        self.cpu.hook_add(UC_HOOK_INSN, observe_clean, begin=PIE, end=PIE + self.pie_extent - 1, aux1=UC_ARM64_INS_SYS)
        # Follow the stock cache maintenance path without the RTOS CPU query.
        self.cpu.mem_write(0x40d3230c, rec.build.branch(0x40d3230c, 0x40d3232c, False))

    def test_prores_dispatch_and_sample(self):
        self.prepare_prores()
        policy = struct.pack('<IHHI', 0x33505250, 3, 192, 15)
        for grade, (code, name) in enumerate(GRADES):
            policy += struct.pack('<I4sI32p', grade, code, 4 - grade, name)
        self.cpu.mem_write(STACK + 0x1000, policy + struct.pack('<I', zlib.crc32(policy)))
        for grade in (1, 2, 3, 0):
            self.call('rwpr_writer_enable', STACK + 0x1000, grade)
            self.begin()
            self.encode_grade(grade)
            self.writer(True)
            self.reply(True, 2)
            self.description(*GRADES[grade])
            self.gate(0x407566d8)
            self.run_to(0x40d23b6c, 0x40d23b88)
            self.description(*GRADES[grade])
            self.stop()
            self.description(*GRADES[0])

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_wlm_restored_grade_and_stock_hq(self):
        self.prepare_prores()
        self.load_plugin()
        self.tick(0)
        self.assertEqual(self.tick(4 | 8)[0], (1, 2, 0, 2, 1, 1))
        self.assertEqual(self.menu_counts, (4, 3))
        self.assertEqual(self.active_grade, 11822)
        self.begin()
        self.encode_grade(2)
        self.writer(True)
        self.reply(True, 2)
        self.description(*GRADES[2])
        self.stop()
        self.tick(16)  # back to HQ without first clicking a non-stock option
        self.assertEqual(self.active_grade, 0)
        self.assertEqual(self.menu_counts, (4, 3))
        self.begin()
        self.assertTrue(self.h265(0, 2, 6, 30))
        self.writer(False)
        self.reply(True)
        self.stop()
        self.begin()
        self.encode_grade(0)
        self.writer(True)
        self.reply(True, 2)
        self.description(*GRADES[0])
        self.stop()

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_failed_quality_list_keeps_stock_rate(self):
        self.prepare_prores()
        self.load_plugin()
        self.tick(0)
        self.tick(4 | 8 | 32)  # reject LIST_SET before loading the saved 30% and LT
        self.assertEqual(self.menu_counts, (3, 0))
        self.assertEqual(self.active_grade, 11822)
        self.begin()
        self.assertFalse(self.h265(1, 2, 6, 100))
        self.writer(False)
        self.reply(True)
        self.stop()

    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_vidrate_wlm_to_encoder(self):
        self.prepare_prores()
        self.load_plugin()
        tick = self.tick
        self.assertEqual(tick(0)[0], (0, 0, 0, 0, 0, 0))
        self.assertEqual(tick(4)[0], (1, 2, 0, 0, 1, 1))
        self.assertEqual(self.menu_counts, (4, 0))
        tick(3 | (1 << 8))  # H.265 quality list and a native ProRes mutex selection
        # H.265 has one more setting. On the last change, leave ProRes at HQ.
        for percent, grade, next_press in ((60, 1, 3 | (2 << 8)), (45, 2, 3 | (3 << 8)),
                                          (30, 3, 3 | (4 << 8)), (20, 0, 1), (100, 0, 0)):
            self.begin()
            for depth in (0, 1):
                self.h265(depth, 2, 6, percent)
            self.writer(False)
            self.reply(True)
            self.stop()
            self.begin()
            self.encode_grade(grade)
            self.writer(True)
            self.reply(True, 2)
            # Both choices are deferred until the current recording ends.
            tick(next_press)
            self.description(*GRADES[grade])
            self.stop()
            tick(0)

        # A transient loss between polls must preserve the confirmed clip's label
        # through drain, yet revoke both policies before another take can start.
        tick(3 | (1 << 8))
        self.begin()
        self.encode_grade(1)
        self.writer(True)
        self.reply(True, 2)
        self.description(*GRADES[1])
        self.call('lose_capability')
        self.gate(0x407566d8)
        tick(0)
        self.description(*GRADES[1])
        self.stop()
        tick(0)
        self.begin()
        self.h265(1, 2, 6, 100)
        self.writer(False)
        self.reply(True)
        self.stop()
        self.begin()
        self.encode_grade(0)
        self.writer(True)
        self.reply(True, 2)
        self.description(*GRADES[0])
        self.stop()

        tick(3 | (1 << 8))
        self.begin()
        self.assertTrue(self.h265(1, 2, 6, 60))
        self.writer(False)
        self.reply(True)
        self.assertEqual(tick(4)[0][:3], (0, 2, 2))  # closing during a take
        self.assertEqual(self.menu_counts, (0, 0))
        self.assertTrue(self.h265(1, 2, 6, 60))
        self.stop()
        self.begin()
        self.assertFalse(self.h265(1, 2, 6, 100))
        self.writer(False)
        self.reply(True)
        self.stop()
        self.begin()
        self.encode_grade(0)
        self.writer(True)
        self.reply(True, 2)
        self.description(*GRADES[0])
        self.stop()
