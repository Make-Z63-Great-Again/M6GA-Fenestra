"""Exercise the Z63 manual update path with real v2 readers and a fake worker."""
import hashlib
import json
import shutil
import subprocess
import unittest

if __package__:
    from . import test_static_gate_pack as pack
    from .test_z63_milestone2_host import ROOT, STUB_PROFILE
else:
    import test_static_gate_pack as pack
    from test_z63_milestone2_host import ROOT, STUB_PROFILE


class UpdateTests(unittest.TestCase):
    def test_update(self):
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang required')
        case = pack.StaticGatePackTests()
        case.setUp()
        self.addCleanup(case.doCleanups)
        tmp = case.folder
        manifest, doc = case.module('pixshift', 'pixel_shift', trigger='native_menu')
        other_path, other = case.module('zed', 'other')
        flags = ('--static-gates', '--on-demand', '--tiered', '--first', 'pixshift')
        original = case.pack(*flags)
        for name, caps in [('caps', 0x30000), ('next', 0x10000)]:
            data = pack._emit_package([(0, b'changed-code-123', 16, 5, 16)], [], 0,
                                      pack.PORTABLE_IDENTITY, caps, entry_abi=1, explicit_stacks=False)
            (tmp / 'pixshift.wlm').write_bytes(data)
            doc.update(sha256=hashlib.sha256(data).hexdigest(), bytes=len(data), required_capabilities=caps)
            manifest.write_text(json.dumps(doc), encoding='utf8')
            (tmp / (name + '.bin')).write_bytes(case.pack(*flags))
        (tmp / 'trigger.bin').write_bytes(case.pack('--static-gates', '--first', 'pixshift'))
        (tmp / 'zed.wlm').write_bytes(data)
        other.update(sha256=doc['sha256'], bytes=len(data))
        other_path.write_text(json.dumps(other), encoding='utf8')
        (tmp / 'both.bin').write_bytes(case.pack(*flags))
        case.out.write_bytes(original)
        profile = STUB_PROFILE.replace('#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)0)',
            'uint32_t test_dir_next(int32_t, void *);\n#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)test_dir_next)')
        (tmp / 'platform_port_profile.h').write_text(profile, encoding='utf8')
        common = ROOT / 'src/platform/common'
        port = ROOT / 'src/platform/z63_c201'
        exe = tmp / 'check.exe'
        subprocess.run([cc, '-std=c11', '-O1', '-DFX_CARD_PORT_INPUTS=1', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                        f'-I{tmp}', f'-I{ROOT / "include"}', f'-I{port}', f'-I{common}',
                        ROOT / 'tests/z63_plugin_update_fixture.c', common / 'port_bootpkg.c',
                        port / 'z63_plugin_update.c', ROOT / 'src/memory.c', ROOT / 'src/sha256.c',
                        ROOT / 'src/card_payload.c', ROOT / 'src/module.c', '-o', exe], check=True)
        subprocess.run([exe], cwd=tmp, check=True, timeout=10)
