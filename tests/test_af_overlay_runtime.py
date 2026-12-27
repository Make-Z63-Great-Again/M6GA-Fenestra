"""Link the portable AF module to the C2.01 adapters. No camera or card access."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tests.test_ms_photo_af_overlay import MS, MS_INCLUDES, PLUGINS_ROOT, ROOT
from tests.test_z63_milestone2_host import STUB_PROFILE


class AfOverlayRuntimeTests(unittest.TestCase):
    def test_production_services_and_module(self):
        plugin = PLUGINS_ROOT / 'af_overlay'
        if not (plugin / 'src/module.c').is_file():
            self.skipTest('set M6GA_PLUGINS_DIR to the matching plugins directory')
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang is required')
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            flags = [cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DFX_CARD_PORT_INPUTS=1',
                     f'-I{tmp}', *(f'-I{p}' for p in MS_INCLUDES)]
            sources = ['services.c', 'af_overlay.c', 'af_subjects.c', 'core/af_subjects.c',
                       'display_scene.c', 'core/display_scene.c', 'recording_state.c',
                       '../native_menus/native_page_override.c', '../native_menus/menu3_registry.c',
                       '../native_menus/menu3_ops.c', '../native_menus/menu3_query.c']
            for name in ('services.c', 'af_overlay.c', 'af_subjects.c'):
                subprocess.run([*flags, '--target=aarch64-none-elf', '-DFX_FREESTANDING=1',
                                '-ffreestanding', '-fPIE', '-mgeneral-regs-only', '-fno-builtin',
                                '-Wconversion', '-Wshadow', '-c', MS / name,
                                '-o', Path(tmp) / (name + '.o')], check=True)
            exe = Path(tmp) / ('af.exe' if os.name == 'nt' else 'af')
            subprocess.run([*flags, '-I', plugin / 'include', Path(__file__).with_name('af_overlay_runtime.c'),
                            Path(__file__).with_name('af_overlay_stubs.c'),
                            '-I', ROOT / 'src/platform/common', MS.parent / 'z63_menu_svc.c',
                            MS.parent / 'z63_ext_gate.c', MS.parent / 'z63_menu_text.c',
                            ROOT / 'src/memory.c', ROOT / 'src/native_menu.c', *(MS / s for s in sources),
                            *(plugin / 'src' / s for s in ('module.c', 'af_codec_gate_core.c', 'af_overlay_menu.c',
                                                          'af_overlay_policy.c', 'af_overlay_scene.c', 'af_text.c')),
                            '-o', exe], check=True)
            for cadence in ('33', '41', '5', 'jitter', 'jitter-pause', 'worker'):
                for start in ((), ('cold',)):
                    with self.subTest(cadence=cadence, cold=bool(start)):
                        subprocess.run([exe, cadence, *start], check=True, timeout=10)
