"""C2.01 manifest rejection and opt-in execution of a real linked, relocated card Port."""
from dataclasses import replace
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))
import build_card_fenestra as build
import z63_port_services as registry


class PortServices(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        override = patch.object(registry, 'SERVICES', self.root / 'services')
        override.start()
        self.addCleanup(override.stop)

    def write(self, name, **fields):
        folder = registry.SERVICES / name
        folder.mkdir(parents=True, exist_ok=True)
        manifest = dict(schema='m6ga.z63.service/v1', binding='test.' + name, version=1)
        manifest.update(fields)
        (folder / 'service.json').write_text(json.dumps(manifest), encoding='utf-8')
        (folder / 'service.c').touch()
        if manifest.get('routes'):
            (folder / 'gates.S').touch()
            (folder / 'addrs.h').touch()
        return folder

    def test_invalid_manifest(self):
        for fields in (dict(version=0), dict(version=True), dict(version=1 << 32), dict(binding='x.' + 'a' * 62),
                       dict(binding='test.bad"'), dict(sources=['../other.c']), dict(default_on=True), dict(routes={})):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                self.write('first', **fields)
                registry.discover(b'')
        folder = self.write('first')
        (folder / 'service.c').unlink()
        with self.assertRaisesRegex(ValueError, 'service.c'):
            registry.discover(b'')
        (folder / 'service.json').write_text('{"version":1,"version":2}', encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'duplicate'):
            registry.discover(b'')

    def test_duplicate_binding_even_across_versions(self):
        self.write('first')
        self.write('second', binding='test.first', version=2)
        with self.assertRaisesRegex(ValueError, 'test.first.*first'):
            registry.discover(b'')

    def test_route_conflicts(self):
        base = registry.BASE
        row = dict(site=hex(base), symbol='first_gate', before='0x12345678', link=False)
        original = bytes.fromhex('78563412') * 8

        def check(existing=(), displaced=()):
            return list(registry.checked_routes(registry.discover(original), existing, displaced))

        for change in (dict(link=1), dict(site=hex(base + 1)), dict(site=hex(base - 4)), dict(before='0x12'),
                       dict(symbol='x;bad'), dict(call_gate='true')):
            self.write('first', routes=[dict(row, **change)])
            with self.subTest(change=change), self.assertRaises(ValueError):
                check()
        folder = self.write('first', routes=[row, dict(row, site=hex(base + 8))])
        for file in ('addrs.h', 'gates.S'):
            (folder / file).unlink()
            with self.assertRaisesRegex(ValueError, file):
                check()
            (folder / file).touch()
        self.assertEqual(len(check()), 2)  # A single feature can reuse its own gate.
        with self.assertRaisesRegex(ValueError, 'stock_gate'):
            check([dict(site=base, symbol='stock_gate')])
        with self.assertRaisesRegex(ValueError, 'displaced'):
            check(displaced=[base + 4])
        with self.assertRaisesRegex(ValueError, 'built-in'):
            check([dict(site=base + 16, symbol='first_gate')])
        self.write('second', routes=[dict(row, symbol='second_gate')])
        with self.assertRaisesRegex(ValueError, 'second.*conflicts with first'):
            check()
        self.write('second', routes=[dict(row, site=hex(base + 16))])
        with self.assertRaisesRegex(ValueError, 'belongs to first'):
            check()

    @unittest.skipUnless(os.getenv('FENESTRA_Z63_ORIGINAL') and os.getenv('FENESTRA_CORE_DIR'),
                         'requires local original and prebuilt Core')
    def test_card_port(self):
        firmware = Path(os.environ['FENESTRA_Z63_ORIGINAL'])
        services = self.make_example(build.load('z63-c201', firmware)[1])
        out = self.root / 'port'
        report = build.build_port('z63-c201', firmware, Path(os.environ['FENESTRA_CORE_DIR']), out)
        self.assertEqual([s['name'] for s in report['port_services']], ['alpha', 'beta'])
        catalog = report['plugin_catalog']
        self.assertEqual(catalog['switches']['afoverly'], 'af_subject_overlay')
        self.assertEqual(catalog['bindings']['camera.video.quality'], 2)
        self.assertEqual(catalog['bindings']['test.beta'], 2)
        self.assertNotIn('camera.events', catalog['bindings'])
        self.assertIn('card_write', catalog['reserved'])
        self.assertNotIn('camera.debug.control', catalog['portable_bindings'])
        self.assertEqual(catalog['portable_slots'], 10)
        self.assertEqual(catalog['menu3']['key_mask'], 0x22)
        table = build.symbols(out / 'port.elf')
        pie = build.extract_pie_image(out / 'port.elf', table)
        self.assertIn('alpha_gate', table)
        row = services[0].routes[0]
        site = row['site']
        start = table['fx_card_port_routes'][0]
        installed = [struct.unpack_from('<QIII', pie['image'], start + 24 * i) for i in range(report['routes'])]
        self.assertEqual([r[2:] for r in installed if r[1] == site],
                         [(int.from_bytes(bytes.fromhex(row['before']), 'little'), 1)])
        self.check_link_errors(services, pie, table)
        self.run_example(pie, table)

    def make_example(self, original):
        # In this temporary Port only, forward one neighboring BL to its unchanged destination.
        routes = build._load_z63_module_service_routes(original)
        site = next(r['site'] for r in routes if r['symbol'] == 'fx_z63_lang_menu_gate') + 12
        word, = struct.unpack_from('<I', original, site - registry.BASE)
        self.assertEqual(word >> 26, 0b100101)
        target = site + ((word & 0x1ffffff) - (word & 0x2000000)) * 4
        beta = self.write('beta', version=2)
        alpha = self.write('alpha', routes=[dict(site=hex(site), before=hex(word), symbol='alpha_gate', link=True)])
        (alpha / 'addrs.h').write_text(f'#define ORIGINAL_CALL {target:#x}\n', encoding='ascii')
        (alpha / 'gates.S').write_text('#include "addrs.h"\n.text\n.global alpha_gate\nalpha_gate:\n'
                                       'ldr x16, 1f\nbr x16\n.balign 8\n1: .quad ORIGINAL_CALL\n', encoding='ascii')
        (alpha / 'service.c').write_text(r'''
#include "services.h"
static unsigned ticks, stops;
static void tick(void) { ++ticks; }
static void stop(void) { ++stops; }
static FxResult call(FxPlatformOwner *o, uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    (void)o; (void)q;
    a->value[0] = op; a->value[1] = ticks; a->value[2] = stops;
    return FX_OK;
}
static const FxZ63ModuleService impl = {.call = call, .stop = stop};
FX_Z63_REGISTER_SERVICE(impl, tick);
''', encoding='ascii')
        (beta / 'service.c').write_text(r'''
#include "services.h"
static void stop(void) {}
static FxResult shared(uint32_t op, FxPlatformOwner *o, uint64_t token, const FxServiceRequest *q, FxServiceReply *a) {
    (void)o; (void)q;
    if (op == FX_RESOURCE_CALL) a->value[0] = token;
    return FX_OK;
}
static const FxZ63ModuleService impl = {.shared = shared, .stop = stop};
FX_Z63_REGISTER_SERVICE(impl, 0);
''', encoding='ascii')
        return registry.discover(original)

    def check_link_errors(self, services, pie, table):
        with self.assertRaisesRegex(ValueError, 'one linked'):
            registry.verify_registry(services[:1], pie, table)
        start = table['fx_z63_service_registry'][0]
        for name in ('core.time', 'z63.gate', 'camera.video.photo_log'):
            image = bytearray(pie['image'])
            struct.pack_into('<Q', image, start, image.index(name.encode() + b'\0'))
            clash = [replace(services[0], binding=name), services[1]]
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, 'already exists'):
                registry.verify_registry(clash, dict(pie, image=image), table)
        image = bytearray(pie['image'])
        impl, = struct.unpack_from('<Q', image, start + 16)
        struct.pack_into('<Q', image, impl + 8, 0)
        with self.assertRaisesRegex(ValueError, 'callbacks'):
            registry.verify_registry(services, dict(pie, image=image), table)
        relocs = [offset for offset in pie['relocs'] if offset != impl + 8]
        with self.assertRaisesRegex(ValueError, 'callbacks'):
            registry.verify_registry(services, dict(pie, relocs=relocs), table)

    def run_example(self, pie, table):
        import unicorn as uc
        from unicorn import arm64_const as reg
        base, heap, state, stack = 0x50000000, 0x50200000, 0x50800000, 0x50f00000
        cpu = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        cpu.mem_map(base, 0x1000000)
        image = bytearray(pie['image'])
        for pos in pie['relocs']:
            struct.pack_into('<Q', image, pos, base + struct.unpack_from('<Q', image, pos)[0])
        cpu.mem_write(base, bytes(image))
        symbols = {name: base + row[0] for name, row in table.items()}

        def call(address, *args):
            for i, arg in enumerate(args):
                cpu.reg_write(reg.UC_ARM64_REG_X0 + i, arg)
            cpu.reg_write(reg.UC_ARM64_REG_SP, stack)
            cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
            cpu.emu_start(address, stack, count=2000000)
            self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)
            return cpu.reg_read(reg.UC_ARM64_REG_X0)

        # Supply Core memory primitives and isolate legacy hardware callbacks. Keep the actual
        # feature init, binding merge, dispatcher, tick/stop loops and example callbacks linked.
        def stub(name, result=lambda: 0):
            def hook(u, *_):
                x, y, n = (u.reg_read(reg.UC_ARM64_REG_X0 + i) for i in range(3))
                if name in ('memcpy', 'fx_memcpy', 'fx_memset'):
                    u.mem_write(x, bytes([y]) * n if name == 'fx_memset' else bytes(u.mem_read(y, n)))
                else:
                    u.reg_write(reg.UC_ARM64_REG_X0, result())
                u.reg_write(reg.UC_ARM64_REG_PC, u.reg_read(reg.UC_ARM64_REG_X30))
            pc = symbols[name]
            cpu.hook_add(uc.UC_HOOK_CODE, hook, begin=pc, end=pc)

        ready = master = 0
        stub('fx_port_allocate', lambda: heap)
        # The standalone PIE has no Core subsystem table for its startup journal.
        stub('fx_port_core_startup', lambda: state + 0x200000)
        stub('fx_z63_app_ready', lambda: ready)
        stub('fx_z63_port_master_on', lambda: master)
        for name in ('memcpy', 'fx_memcpy', 'fx_memset', 'fx_z63_debug_ctrl_init', 'fx_z63_stabilizer_tick',
                     'fx_z63_grid_tick', 'fx_z63_shutter_tick', 'fx_z63_gyro_tick', 'fx_z63_rewrite_tick',
                     'fx_z63_burst_c40_shutdown', 'fx_z63_rewrite_shutdown', 'fx_z63_display_scene_stop_all',
                     'fx_z63_ai_native_stop', 'fx_z63_monitor_native_stop', 'fx_z63_photo_native_stop',
                     'fx_z63_imenu_stop', 'fx_z63_video_native_stop', 'fx_z63_menu_clear_page_overrides'):
            stub(name)
        self.assertEqual(call(symbols['z63_on_state_init'], state), 1)
        view = call(symbols['z63_platform_view'], state, 0)
        count, rows = struct.unpack('<I48xQ', cpu.mem_read(view + 4, 60))
        bindings = {}
        for i in range(count):
            row = rows + i * 56
            pointer, = struct.unpack('<Q', cpu.mem_read(row, 8))
            name = bytes(cpu.mem_read(pointer, 64)).split(b'\0')[0].decode()
            self.assertNotIn(name, bindings)
            bindings[name] = row
        self.assertIn('camera.display.scene', bindings)
        for version, key in enumerate(('test.alpha', 'test.beta'), 1):
            v, flags, _, _, fn = struct.unpack('<IIIIQ', cpu.mem_read(bindings[key] + 16, 24))
            self.assertEqual((v, flags, fn), (version, 8, symbols['fx_z63_module_service_resource']))

        cookie, request, reply = state + 0x100000, state + 0x101000, state + 0x102000
        cpu.mem_write(request + 32, struct.pack('<Q', 42))

        def dispatch(op, token=7, key='test.alpha'):
            return call(fn, 0, op, bindings[key], state, token, cookie, request, reply)

        attach, detach, invoke, panic = 1, 2, 3, 4
        ok, busy, stale, interrupted = 0, 5, 6, 13
        self.assertEqual(dispatch(attach), interrupted)
        master = 1
        self.assertEqual(dispatch(attach), interrupted)
        ready = 1
        tick = symbols['fx_z63_module_services_tick']
        call(tick)
        self.assertEqual(dispatch(attach), ok)
        self.assertEqual(dispatch(attach, 8), busy)
        self.assertEqual(dispatch(invoke, 8), stale)
        call(tick)
        self.assertEqual(dispatch(invoke), ok)
        self.assertEqual(struct.unpack('<3Q', cpu.mem_read(reply + 16, 24)), (42, 1, 0))
        for token in (11, 12):
            self.assertEqual(dispatch(attach, token, 'test.beta'), ok)
            self.assertEqual(dispatch(invoke, token, 'test.beta'), ok)
            self.assertEqual(struct.unpack('<Q', cpu.mem_read(reply + 16, 8))[0], token)
        for op in (detach, panic):
            master = 0
            self.assertEqual(dispatch(op), ok)
            master = 1
            self.assertEqual(dispatch(invoke), stale)
            self.assertEqual(dispatch(attach), ok)
        call(symbols['fx_z63_module_services_stop_all'])
        self.assertEqual(dispatch(invoke), stale)
        self.assertEqual(dispatch(attach), ok)
        self.assertEqual(dispatch(invoke), ok)
        self.assertEqual(struct.unpack('<3Q', cpu.mem_read(reply + 16, 24)), (42, 1, 3))
