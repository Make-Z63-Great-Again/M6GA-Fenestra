"""The ZR, Z9 and Z6III C2.02 native sources must keep compiling.

No firmware is needed or used: a filler image stands in for MAIN and the
checks that read real contents are replaced. This proves that the sources, the
profiles and the shared headers still fit together. It does not prove that any
address is right, and its output is not a usable Port.
"""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
BYTES = 0x5820000

CHILD = r'''
import hashlib, json, struct, sys
from pathlib import Path
root, target, folder = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
sys.path[:0] = [str(root / 'host'), str(root / 'emulation')]
import platform_profiles as profiles
import inspect_nor_access, inspect_nor_cpu, inspect_nor_layout, inspect_nor_resource
import native_font_sites, native_ui_dispatch_sites
BASE = profiles.BASE
image = bytearray(b'\x1f\x20\x03\xd5' * (int(sys.argv[4]) // 4))        # NOPs
image[0x40000:0xa0000] = bytes(0x60000)
solid = dict(name='SOLID', mapped_start=BASE, mapped_end=0x45980000)
inspect_nor_layout.decode_layout = lambda *a: [solid]
inspect_nor_access.verify_nor_access = lambda *a: dict(request_mutex=0xa00001000, try_lock=BASE, unlock=BASE)
inspect_nor_resource.verify_nor_resource = lambda *a: dict(
    latched_slots=[dict(resource=1, slot=0xa00002000)], describe=BASE, limit=99)
inspect_nor_cpu.verify_nor_cpu = lambda *a: dict(code_begin=0x40200000)
nothing = lambda *a: {}
for name in ('verify_page_namespace', 'verify_ui_condition_abi', 'verify_card_capacity'):
    setattr(profiles, name, nothing)
native_font_sites.verify_original = native_ui_dispatch_sites.verify_original = nothing
tables = {'z63-c202': (0x4408ac68, (1, 6, 8, 18, 19, 20, 25)), 'z9-c532': (0x433ad2f0, (0, 5, 7, 17, 18, 19, 24))}
names = ('Create2nd', 'Initialize2nd', 'BSShutdown', 'AllAppReadySyncHook',
         'AppFirstStartCompleteSyncHook', 'AppFirstStartComplete', 'CardMountComplete')
if target in tables:
    table, events = tables[target]
    text = table - 0x1000
    for event, name in zip(events, names):
        label = b'eSyscCommandId_' + name.encode() + b'\0'
        image[text - BASE:text - BASE + len(label)] = label
        struct.pack_into('<I4xQ', image, table - BASE + event * 88, event, text)
        text += 64
stock = folder / 'filler.main'
stock.write_bytes(image)
profiles.PROFILES[target].update(bytes=len(image), sha256=hashlib.sha256(image).hexdigest())
if target == 'zr-c110':
    import build_c110_menu as builder
    window = lambda at: hashlib.sha256(image[at - BASE:at - BASE + 16]).hexdigest()
    hooks, preimages = builder.ZR_TARGET_HOOKS[target]
    builder.ZR_TARGET_HOOKS[target] = hooks, {at: (row[0], window(at)) for at, row in preimages.items()}
    builder.inspect = builder.inspect_files = nothing
    sys.argv = ['build', '--firmware', str(stock), '--output-dir', str(folder / 'out'), '--card-port-inputs']
    builder.main()
else:
    builder = __import__('build_z9_core' if target == 'z9-c532' else 'build_z63_core')
    builder.build(stock, folder / 'out', card_port_inputs=True)
plan = json.loads((folder / 'out/port-inputs.json').read_text())
print('objects', len(plan['objects']), 'routes', len(plan['routes']))
'''


@unittest.skipUnless(all(map(shutil.which, ('clang', 'ld.lld', 'llvm-objcopy', 'llvm-nm'))), 'LLVM is not on PATH')
class SmallerTargets(unittest.TestCase):
    def compile(self, target):
        with tempfile.TemporaryDirectory() as folder:
            done = subprocess.run([sys.executable, '-B', '-c', CHILD, str(ROOT), target, folder, str(BYTES)],
                                  cwd=ROOT, capture_output=True, text=True, timeout=300)
            self.assertEqual(done.returncode, 0, (done.stdout + done.stderr)[-3000:])
            self.assertIn('objects', done.stdout)

    # Historical tree, kept as it was: it still uses the start-up fields from
    # before the shared shutdown epoch. Drop the marker once it is updated.
    @unittest.expectedFailure
    def test_z6iii_c202(self):
        self.compile('z63-c202')

    def test_z9_c532(self):
        self.compile('z9-c532')

    def test_zr_c110(self):
        self.compile('zr-c110')


if __name__ == '__main__':
    unittest.main()
