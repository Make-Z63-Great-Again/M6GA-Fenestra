"""Replay C2.01 R3D dispatch and sample-description writes in host RAM."""
import struct

if __package__:
    from . import test_ms_recording_state as rec
    from .test_z63_milestone2_host import STUB_PROFILE
else:
    import test_ms_recording_state as rec
    from test_z63_milestone2_host import STUB_PROFILE

if rec.Uc:
    from unicorn import UC_HOOK_CODE

MS, PIE, STACK = rec.MS, rec.PIE, rec.STACK
PREPARE = 0x40757a20
DESCRIBE = 0x40d1b81c
SPLIT = 0x40761e70
CREATE = 0x408aa824
RESUME = PIE + 0xf000
SLOT = 0xa048c5828
MAIN = 0xa048c27d8
OBJECT = STACK + 0x1000
ENTRY = STACK + 0x3000
PATH = b'A:\\DCIM\\100NZ_6\\DSC_0001.NEV\0'
R3D_PATH = PATH.replace(b'.NEV', b'.R3D')

# Use the ordinary firmware-memory test backend for the producer. All target
# instructions around it, including the stock stsd writer, still run in Unicorn.
SHIM = r"""
#undef FX_FREESTANDING
#include "firmware.h"
#define FX_FREESTANDING 1
volatile uint32_t replay_selected, replay_collision;
int fxi_r3d_destination_available(const char *name)
{
    unsigned n = 0;
    while (name[n]) ++n;
    return !replay_collision && n >= 4 && name[n-3] == 'R' && name[n-2] == '3' && name[n-1] == 'D';
}
volatile uint64_t replay_deny;
int fx_z63_r3d_ne_selected(void) { return replay_selected != 0; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    const uint64_t end = at + bytes;
    if (!bytes || end < at) return 0;
    if ((at >= UINT64_C(0x50000000) && end <= UINT64_C(0x50010000)) ||
        (at >= UINT64_C(0xa048c2000) && end <= UINT64_C(0xa048c4000)) ||
        (at >= UINT64_C(0xa048c5000) && end <= UINT64_C(0xa048c6000)))
        return (const volatile uint8_t *)(uintptr_t)at;
    return 0;
}
static int replay_writable(uint64_t at, uint64_t bytes)
{
    return fw_writable(at, bytes) && !(replay_deny >= at && replay_deny - at < bytes);
}
#define fw_writable replay_writable
#include "r3d_ne_writer.c"
"""


class R3dReplay(rec.RecorderReplay):
    @classmethod
    def extra_hooks(cls, out):
        (out / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
        shim = out / 'r3d-replay.c'
        shim.write_text(SHIM, encoding='ascii')
        objects = rec.build.compile_pie_sources(
            out, 'r3d-replay', [shim, MS / 'r3d_ne_gates.S', rec.ROOT / 'src/memory.c'],
            includes=(MS, MS.parent, MS / 'port_abi'))
        return objects, ['fx_z63_r3d_prepare_gate', 'fx_z63_r3d_describe',
                         'fx_z63_r3d_split_path', 'fx_z63_r3d_create_path', 'replay_selected',
                         'replay_deny', 'replay_collision']

    def setUp(self):
        super().setUp()
        for page, size in ((0x403ff000, 0x1000), (0x4058f000, 0x1000),
                           (0x408a9000, 0x3000), (0x408b1000, 0x2000),
                           (0x408bb000, 0x3000), (0x408c3000, 0x1000),
                           (0x44275000, 0x1000), (0x402e3000, 0x1000),
                           (0x40ce5000, 0x2000), (0x40cf0000, 0x1000),
                           (0x40d1b000, 0x1000), (0x40e99000, 0x1000),
                           (0x4163b000, 0x1000), (0x42b6c000, 0x1000),
                           (0x42b71000, 0x1000)):
            self.cpu.mem_map(page, size)
            start = page - rec.build.BASE
            self.cpu.mem_write(page, self.image[start:start + size])
        self.cpu.mem_map(SLOT & ~0xfff, 0x1000)
        self.cpu.hook_add(UC_HOOK_CODE, self.copy_bytes, begin=0x40ce5b70, end=0x40ce5b70)
        routes = rec.build._load_z63_module_service_routes(self.image)
        routes = [row for row in routes if row['symbol'].startswith('fx_z63_r3d_')]
        self.assertEqual({row['site'] for row in routes}, {PREPARE, DESCRIBE, SPLIT, CREATE})
        for row in routes:
            site = row['site']
            target = PIE + self.symbols[row['symbol']][0]
            self.cpu.mem_write(site, rec.build.branch(site, target, row['link']))

    @staticmethod
    def copy_bytes(cpu, address, size, data):
        # The firmware uses a memory service for the leaf copy.
        dst, src, length = (cpu.reg_read(rec.X0 + i) for i in range(3))
        cpu.mem_write(dst, bytes(cpu.mem_read(src, length)))
        cpu.reg_write(rec.X0, 1)
        cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

    def put(self, address, fmt, *values):
        self.cpu.mem_write(address, struct.pack(fmt, *values))

    def word(self, address):
        return struct.unpack('<I', self.cpu.mem_read(address, 4))[0]

    def regs(self, *pairs):
        for register, value in pairs:
            self.cpu.reg_write(rec.X0 + register, value)

    def selected(self, enabled):
        self.put(PIE + self.symbols['replay_selected'][0], '<I', enabled)

    def prepare(self, enabled, *, mode=6, writers=3, file_id=0x03200026):
        self.selected(enabled)
        self.put(MAIN, '<I4xQ', file_id, SLOT + 0x38)
        self.put(SLOT, '<IIQ', 1, file_id, OBJECT)
        self.put(OBJECT + 0x28, '<I', file_id)
        self.cpu.mem_write(OBJECT + 0x74, PATH)
        self.cpu.mem_write(SLOT + 0x38, PATH)
        self.put(STACK + 0x500, '<I', writers)
        self.put(STACK + 0x620, '<I', mode)
        self.regs((1, 57), (21, STACK + 0x600), (26, STACK + 0x500))
        self.run_to(PREPARE, PREPARE + 4, 30000)
        return self.cpu.reg_read(rec.X0 + 8)

    def describe(self, width, height):
        self.put(OBJECT, '<I', 2)
        self.put(OBJECT + 0x248, '<Q', ENTRY)
        self.put(OBJECT + 0x518, '<II', width, height)
        self.put(OBJECT + 0x4f8, '<Q', 0x10000)
        self.put(OBJECT + 0x5b8, '<Q', 0x10000)
        self.put(STACK + 0x800 + 0x30, '<Q', OBJECT)
        self.regs((27, STACK + 0x800), (11, 0))
        self.regs((8, 2))
        self.run_to(0x40d1b750, DESCRIBE + 4, 30000)
        return bytes(self.cpu.mem_read(ENTRY, 0x56))

    def test_selected_main_path_and_stock_stsd(self):
        self.begin()
        self.assertEqual(self.prepare(1), 3)
        self.assertEqual(self.cpu.reg_read(rec.X0 + 1), 57)
        for address in (SLOT + 0x38, OBJECT + 0x74):
            self.assertEqual(self.cpu.mem_read(address, len(PATH)), R3D_PATH)
        entry = self.describe(6060, 3410)
        self.assertEqual(entry[4:8], b'NR3D')
        self.assertEqual(struct.unpack_from('>HH', entry, 0x20), (6060, 3410))
        self.assertEqual(self.cpu.mem_read(OBJECT + 0x23c, 4), b'stsd')

    def test_create_rebuilds_cached_path_before_open(self):
        self.begin()
        self.assertEqual(self.prepare(1, writers=2), 2)
        self.put(OBJECT, '<Q', OBJECT + 0x74)
        self.put(OBJECT + 0x70, '<I', 2)
        self.put(OBJECT + 0x98, '<I', 1)  # initial read-path cache only
        rebuilt = []

        def create_path(cpu, address, size, data):
            # The DCF directory manager yields a fresh NEV on create.
            rebuilt.append(cpu.reg_read(rec.X0))
            cpu.mem_write(cpu.reg_read(rec.X0 + 1), PATH)
            cpu.reg_write(rec.X0, 0x04350080)
            cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

        self.cpu.hook_add(UC_HOOK_CODE, create_path, begin=0x408b2e68, end=0x408b2e68)
        self.cpu.hook_add(UC_HOOK_CODE, lambda u, *_: u.reg_write(rec.PC, u.reg_read(rec.LR)),
                          begin=0x408abafc, end=0x408abafc)
        self.regs((0, OBJECT), (1, 0x301), (2, 0))
        self.run_to(0x408a9940, 0x402e3674, 30000)
        self.assertEqual(rebuilt, [0x03200026])
        self.assertEqual(self.word(OBJECT + 0x98), 2)
        self.assertEqual(self.cpu.mem_read(self.cpu.reg_read(rec.X0), len(PATH)), R3D_PATH)

    def test_lease_ends_with_take(self):
        self.assertEqual(self.prepare(1), 0)
        self.begin()
        self.assertEqual(self.prepare(1, writers=2), 2)
        self.selected(0)
        self.assertEqual(self.describe(3840, 2160)[4:8], b'NR3D')
        self.stop()
        self.assertEqual(self.snapshot(), (0, rec.IDLE))
        self.begin()
        self.assertEqual(self.prepare(0, writers=2), 2)
        self.assertEqual(self.describe(3840, 2160)[4:8], b'NRAW')

    def test_selected_never_dispatches_mov(self):
        self.begin()
        for writers, mode, file_id in ((1, 6, 6), (3, 7, 6), (2, 5, 5), (2, 6, 5)):
            self.assertEqual(self.prepare(1, mode=mode, writers=writers, file_id=file_id), 0)
            self.run_to(PREPARE + 4, 0x40756628)
            self.assertEqual(self.cpu.mem_read(SLOT + 0x38, len(PATH)), PATH)
        self.reply(False)
        self.assertEqual(self.snapshot(), (0, rec.IDLE))

    def test_unselected_keeps_original_name_and_stsd(self):
        self.begin()
        self.assertEqual(self.prepare(0), 3)
        self.assertEqual(self.cpu.mem_read(SLOT + 0x38, len(PATH)), PATH)
        self.assertEqual(self.describe(6060, 3410)[4:8], b'NRAW')

    def test_rejects_foreign_mode_and_invalid_stsd(self):
        self.begin()
        self.assertEqual(self.prepare(1, mode=5), 0)
        self.assertEqual(self.cpu.mem_read(SLOT + 0x38, len(PATH)), PATH)
        self.assertEqual(self.prepare(1), 3)
        self.describe(0, 3410)
        self.assertEqual(self.word(OBJECT + 0x18), 3)

    def test_prepare_rejects_unwritable_path_without_partial_rename(self):
        self.begin()
        self.put(PIE + self.symbols['replay_deny'][0], '<Q', SLOT + 0x38 + len(PATH) - 3)
        self.assertEqual(self.prepare(1), 0)
        for address in (SLOT + 0x38, OBJECT + 0x74):
            self.assertEqual(self.cpu.mem_read(address, len(PATH)), PATH)

    def test_collision_rejects_before_dispatch(self):
        self.begin()
        self.put(PIE + self.symbols['replay_collision'][0], '<I', 1)
        self.assertEqual(self.prepare(1), 0)
        self.assertEqual(self.cpu.mem_read(SLOT + 0x38, len(PATH)), PATH)
        self.assertEqual(self.describe(3840, 2160)[4:8], b'NRAW')

    def test_split_only_changes_nev_for_selected_session(self):
        self.begin()
        self.assertEqual(self.prepare(1), 3)
        split_object = STACK + 0x5000
        split_path = split_object + 0x74

        calls = []

        def rename(cpu, address, size, data):
            calls.append(tuple(cpu.reg_read(rec.X0+i) for i in range(3)))
            cpu.reg_write(rec.X0, 0x04350080)
            cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

        self.cpu.hook_add(UC_HOOK_CODE, rename, begin=0x408aaa40, end=0x408aaa40)
        args = (split_object, STACK + 0x300, 51)
        for kind, before, after in ((6, PATH, R3D_PATH), (7, b'PROXY.MP4\0', b'PROXY.MP4\0')):
            with self.subTest(before=before):
                self.cpu.mem_write(split_path, before)
                self.put(split_object + 0x28, '<I', 0x03200040 | kind)
                self.put(split_object + 0x98, '<I', 2)
                self.regs(*enumerate(args))
                self.run_to(SPLIT, SPLIT + 4, 30000)
                self.assertEqual(self.cpu.mem_read(split_path, len(before)), after)
                self.assertEqual(self.cpu.reg_read(rec.X0), 0x04350080)
        self.put(PIE + self.symbols['replay_collision'][0], '<I', 1)
        self.cpu.mem_write(split_path, PATH)
        self.put(split_object + 0x28, '<I', 0x03200046)
        self.regs(*enumerate(args))
        self.run_to(SPLIT, SPLIT + 4, 30000)
        self.assertEqual(self.cpu.mem_read(split_path, len(PATH)), PATH)
        self.assertEqual(self.cpu.reg_read(rec.X0), 0x04350089)
        self.assertEqual(calls, [args, args])

    def test_stock_menu_and_tenc_quality(self):
        node = STACK + 0x500
        self.put(node, '<Q', node + 0x100)
        self.put(node + 0x150, '<Q', node + 0x200)
        self.put(node + 0x210, '<Q', node + 0x300)
        for row, quality, factor in ((0x31b7, 0, 7), (0x31b6, 1, 2)):
            with self.subTest(quality=quality):
                self.put(node + 0x318, '<I', row)
                self.regs((0, node))
                self.run_to(0x4058fe2c, 0x403ffcd4)
                self.assertEqual(self.cpu.reg_read(rec.X0), 0x05000f55)
                self.assertEqual(self.cpu.reg_read(rec.X0 + 1), quality)
                self.put(node + 0x10, '<I', 10)
                self.put(node + 0xa58, '<Q', STACK + 0x4000)
                self.put(STACK + 0x43a0, '<II', quality, 6)
                self.regs((0, node))
                self.cpu.reg_write(rec.LR, RESUME)
                self.run_to(0x40e99350, RESUME)
                self.assertEqual(self.cpu.reg_read(rec.X0), factor)

    def test_stock_raw_request_requires_mode_six(self):
        for mode, result in ((6, (2, 3)), (7, (0, 0))):
            with self.subTest(mode=mode):
                self.put(STACK + 0x608, '<Q', STACK + 0x700)
                self.put(STACK + 0x708, '<I', 2)
                self.put(STACK + 0x720, '<I', mode)
                self.regs((0, STACK + 0x600))
                self.cpu.reg_write(rec.SP, STACK)
                self.run_to(0x4075f4d4, 0x4075f5d8)
                request = self.cpu.reg_read(rec.X0)
                self.assertEqual(struct.unpack('<II', self.cpu.mem_read(request + 0x1c, 8)), result)
