import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
P = 'src/platform/z63_c201/'


class PowerStatusTests(unittest.TestCase):
    def test_service(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-power-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'src', '-I', P, P+'module_services/services.c', P+'module_services/power_status.c',
                'src/services/power_status.c', 'src/memory.c', 'tests/z63_power_status_fixture.c', '-o', str(exe)],
                cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_common_part_knows_no_camera(self):
        for name in ('src/services/power_status.c', 'src/services/power_status.h', 'include/port_power_status.h'):
            text = (ROOT/name).read_text(encoding='utf-8')
            self.assertLessEqual(set(re.findall(r'0x[0-9a-fA-F]{7,}', text)), {'0xffffffff'}, name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/', name)

    def test_every_new_file_and_every_setting_asks(self):
        gate = (ROOT/P/'movie_trace_bridge.c').read_text(encoding='utf-8')
        body = gate.split('int32_t fx_z63_journal_native_open(')[1].split('\n}')[0]
        self.assertLess(body.index('fx_z63_power_refuses_file(path)'), body.index('fx_z63_stock_journal_native_open'))
        store = (ROOT/P/'save_diag.h').read_text(encoding='utf-8').split('static inline int fx_z63_cfg_store(')[1]
        self.assertLess(store.index('fx_z63_power_refuses_settings()'), store.index('cfg_store_locked('))


if __name__ == '__main__':
    unittest.main()
