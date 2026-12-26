"""Build the discovered pixel-shift service against a memory-only directory."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from tests.test_z63_milestone2_host import STUB_PROFILE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))
import z63_port_services


class PixelShiftTests(unittest.TestCase):
    def test_discovered_service(self):
        # Only this manifest has to be discoverable without a firmware image.
        manifest = z63_port_services.SERVICES / 'pixel_shift/service.json'
        with patch.object(z63_port_services, 'SERVICES') as root:
            root.glob.return_value = [manifest]
            service, = z63_port_services.discover(b'')
        self.assertEqual(service.name, 'pixel_shift')
        self.assertEqual((service.binding, service.version, service.routes),
                         ('camera.photo.pixel_shift', 2, []))
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('no host C compiler available')
        profile = STUB_PROFILE
        for op in ('OPEN', 'NEXT', 'CLOSE'):
            profile = profile.replace(f'FX_PORT_CARD_DIR_{op} ((uintptr_t)0)',
                                      f'FX_PORT_CARD_DIR_{op} ((uintptr_t)dir_{op.lower()})')
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'platform_port_profile.h').write_text(profile, encoding='utf-8')
            exe = Path(tmp) / 'pixel_shift.exe'
            ms = ROOT / 'src/platform/z63_c201/module_services'
            subprocess.run([
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wshadow', '-Wconversion',
                '-DFX_CARD_PORT_INPUTS=1', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                f'-DFX_Z63_SERVICE_BINDING="{service.binding}"', f'-DFX_Z63_SERVICE_VERSION={service.version}u',
                f'-I{tmp}', f'-I{ROOT / "include"}', f'-I{ROOT / "src"}', f'-I{ms}',
                f'-I{service.sources[0].parent}', str(ROOT / 'tests/z63_pixel_shift_fixture.c'),
                str(ROOT / 'src/memory.c'), '-o', str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True)
