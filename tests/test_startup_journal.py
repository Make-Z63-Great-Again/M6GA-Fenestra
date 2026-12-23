"""Unit tests for simplified boot.flag / Enable startup journal semantics."""
import shutil
import struct
import subprocess
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class StartupJournalTests(unittest.TestCase):
    def z63_port_startup_fixture(self, guard):
        compiler = shutil.which('clang') or shutil.which('gcc')
        self.assertIsNotNone(compiler, 'Clang or GCC is required for the startup journal fixture')
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='z63-startup-', dir=build) as temporary:
            folder = Path(temporary)
            (folder/'card_boot_profile.h').write_text(
                '#define FX_BOOT_FIRMWARE_TAG "236BBD"\n#define FX_BOOT_APP_READY 20u\n#define FX_BOOT_SHUTDOWN 8u\n',
                encoding='ascii',
            )
            configs = [folder/'slot0', folder/'slot1']
            for generation, slot in enumerate(configs, 1):
                record = struct.pack('<8sIII40x', b'FXCONF1\0', 630201, generation, int(generation == 2))
                slot.write_bytes(record + struct.pack('<I', zlib.crc32(record)))
            binary = folder/'fixture.exe'
            built = subprocess.run([
                compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'core/extension_gate', '-I', 'src/platform/z63_c201', '-I', str(folder),
                *(('-DFX_Z63_BOOT_GUARD=1',) if guard else ()),
                'src/platform/z63_c201/startup.c', 'src/platform/z63_c201/port.c', 'src/platform/z63_c201/activation.c',
                'src/platform/z63_c201/gyro_bridge.c', 'src/platform/z63_c201/task.c',
                'src/startup_files.c', 'src/startup.c', 'src/boot_package.c', 'src/sha256.c',
                'src/platform/z63_c201/boot_package_cache.c', 'src/memory.c', 'tests/z63_startup_fixture.c', '-o', str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary), *map(str, configs)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_z63_port_startup_settings_and_shutdown(self):
        """Shipped default: a left-over B_<TAG>.FLG never blocks plugin startup."""
        self.z63_port_startup_fixture(guard=False)

    def test_z63_port_startup_boot_guard(self):
        """FX_Z63_BOOT_GUARD=1 restores the crash guard for a later release."""
        self.z63_port_startup_fixture(guard=True)

    def test_startup_journal_and_service_semantics(self):
        compiler = shutil.which('clang') or shutil.which('gcc')
        self.assertIsNotNone(compiler, 'Clang or GCC is required for the startup journal fixture')
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='startup-journal-', dir=build) as temporary:
            binary = Path(temporary) / 'fixture.exe'
            command = [
                compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include',
                'src/startup.c', 'src/startup_files.c', 'src/startup_service.c', 'src/memory.c',
                'tests/startup_journal_fixture.c',
                '-o', str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == '__main__':
    unittest.main()
