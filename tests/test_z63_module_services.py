import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERVICES = 'src/platform/z63_c201/module_services/'
COMMON = ('video_orientation.c', 'record_sound.c', 'record_sound_dsp.c', 'shutter_sound.c', 'photo_finish.c', 'language.c', 'grid.c')


class ModuleServicesTests(unittest.TestCase):
    def test_interface_theme(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-ui-theme-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', '-I', 'tests/z63_theme', SERVICES+'services.c',
                SERVICES+'ui_theme.c', 'src/services/ui_theme.c', 'src/memory.c', 'tests/z63_ui_theme_fixture.c', '-o', str(exe)],
                cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_highlight_metering(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-highlight-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', SERVICES+'services.c',
                SERVICES+'highlight_metering.c', 'src/services/highlight_metering.c', 'src/memory.c',
                'tests/z63_highlight_metering_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_subjects_and_preferred_subject(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-subjects-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', 
                SERVICES+'services.c', SERVICES+'af_subjects.c', SERVICES+'subject_prefer.c', 'src/services/af_subjects.c',
                'src/services/subject_prefer.c', 'src/memory.c', 'tests/z63_af_subjects_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_direction_sound_shutter_and_photo(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-module-services-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            sources = [SERVICES+n for n in ('services.c', 'orientation.c', 'record_sound.c', 'shutter_sound.c', 'photo_finish.c', 'language.c', 'grid.c')]
            sources += ['src/services/'+n for n in COMMON]
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', *sources, 'src/memory.c',
                'tests/z63_module_services_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_sound_processing(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-sound-') as tmp:
            exe = Path(tmp)/'check.exe'
            subprocess.run([cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', 'src', '-I', 'tests',
                'src/services/record_sound_dsp.c', 'tests/record_sound_dsp_check.c',
                *([] if os.name == 'nt' else ['-lm']), '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=60)

    def test_common_part_knows_no_camera(self):
        for name in (*COMMON, *(n[:-1]+'h' for n in COMMON)):
            text = (ROOT/'src/services'/name).read_text(encoding='utf-8')
            found = {n.lower() for n in re.findall(r'0x[0-9a-fA-F]{7,}', text)}
            self.assertLessEqual(found, {'0x80000000'}, name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/', name)
        for name in ('highlight_metering.c', 'highlight_metering.h', 'af_subjects.c', 'af_subjects.h', 'subject_prefer.c', 'subject_prefer.h'):
            text = (ROOT/'src/services'/name).read_text(encoding='utf-8')
            self.assertEqual(re.findall(r'0x[0-9a-fA-F]{7,}', text), [], name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/', name)
        for name in ('ui_theme.c', 'ui_theme.h', 'theme_png.h'):
            # marks and CRC-32 only
            text = (ROOT/'src/services'/name).read_text(encoding='utf-8')
            found = {n.lower() for n in re.findall(r'0x[0-9a-fA-F]{7,}', text)}
            self.assertLessEqual(found, {'0x4b474753', '0x100000000', '0xedb88320', '0xffffffff'}, name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/|z63_theme_profile', name)


if __name__ == '__main__':
    unittest.main()
