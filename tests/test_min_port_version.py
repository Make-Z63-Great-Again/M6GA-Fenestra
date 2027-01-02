"""Unit tests for .wlm min_port_version header encoding, SemVer compare, and C preflight/UI."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))

from module_header import (
    HEADER_EXT_PORT,
    HEADER_FLAG_MIN_PORT,
    HEADER_FLAG_SCHEDULE,
    PORTABLE_IDENTITY,
    compare_port_version,
    format_port_version,
    parse_port_version,
    validate_package,
)
from pack_module import pack


def find_host_cc() -> str | None:
    # Prefer the compiler used by the rest of the host tests. A GCC installation
    # without its linker cannot turn this test's successful compile into a probe.
    for name in ('clang', 'cc', 'gcc'):
        p = shutil.which(name)
        if p:
            return p
    llvm_bin = os.environ.get('FENESTRA_LLVM_BIN')
    if llvm_bin:
        for name in ('clang.exe', 'gcc.exe', 'clang', 'gcc'):
            cand = Path(llvm_bin) / name
            if cand.is_file():
                return str(cand)
    return None


def make_min_elf() -> bytes:
    """Build the smallest valid AArch64 ELF accepted by pack_module.py."""
    llvm_bin = os.environ.get('FENESTRA_LLVM_BIN')
    clang = (str(Path(llvm_bin) / 'clang.exe') if llvm_bin and (Path(llvm_bin) / 'clang.exe').is_file()
             else shutil.which('clang'))
    lld = (str(Path(llvm_bin) / 'ld.lld.exe') if llvm_bin and (Path(llvm_bin) / 'ld.lld.exe').is_file()
           else shutil.which('ld.lld'))
    if not clang or not lld:
        return b''
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / 'm.c'
        obj = Path(td) / 'm.o'
        elf = Path(td) / 'm.elf'
        src.write_text('int fx_module_entry(void *a) { (void)a; return 0; }\n', encoding='utf-8')
        subprocess.run(
            [clang, '--target=aarch64-none-elf', '-O2', '-ffreestanding', '-fno-builtin',
             '-fpie', '-mgeneral-regs-only', '-c', str(src), '-o', str(obj)],
            check=True,
        )
        subprocess.run(
            [lld, '-m', 'aarch64elf', '-shared', '-Bsymbolic', '-z', 'max-page-size=4096',
             '-z', 'separate-loadable-segments', '--entry=fx_module_entry',
             str(obj), '-o', str(elf)],
            check=True,
        )
        return elf.read_bytes()


class MinPortVersionTests(unittest.TestCase):
    def test_semver_parse_format_and_compare(self) -> None:
        a1 = parse_port_version('0.4.0-alpha.1')
        a3 = parse_port_version('v0.4.0-alpha.3')
        b1 = parse_port_version('v0.4.0-beta.1')
        r1 = parse_port_version('v0.4.0-rc.1')
        fin = parse_port_version('v0.4.0')
        next_m = parse_port_version('0.5.0')

        self.assertEqual(format_port_version(a1), 'v0.4.0-alpha.1')
        self.assertEqual(format_port_version(a3), 'v0.4.0-alpha.3')
        self.assertEqual(format_port_version(b1), 'v0.4.0-beta.1')
        self.assertEqual(format_port_version(r1), 'v0.4.0-rc.1')
        self.assertEqual(format_port_version(fin), 'v0.4.0')

        ordered = [a1, a3, b1, r1, fin, next_m]
        for i in range(len(ordered) - 1):
            self.assertEqual(compare_port_version(ordered[i], ordered[i + 1]), -1)
            self.assertEqual(compare_port_version(ordered[i + 1], ordered[i]), 1)
            self.assertEqual(compare_port_version(ordered[i], ordered[i]), 0)

        for bad in ('', '0.0.0', 'v0.4', '0.4.0-alpha.0', '0.4.0-dev.1', '256.0.0'):
            with self.assertRaises(ValueError):
                parse_port_version(bad)

    def test_pack_and_validate_with_min_port_version(self) -> None:
        elf = make_min_elf()
        if not elf:
            self.skipTest('LLVM clang/ld.lld unavailable')
        mpv = parse_port_version('v0.4.0-alpha.3')
        pkg = pack(elf, PORTABLE_IDENTITY, 0x310000, entry_abi=1,
                   period_ms=100, min_port_version=mpv)
        info = validate_package(pkg, PORTABLE_IDENTITY)
        self.assertEqual(info['header_bytes'], HEADER_EXT_PORT)
        self.assertTrue(info['header_flags'] & HEADER_FLAG_MIN_PORT)
        self.assertTrue(info['header_flags'] & HEADER_FLAG_SCHEDULE)
        self.assertEqual(info['min_port_version'], mpv)
        self.assertEqual(info['min_port_version_str'], 'v0.4.0-alpha.3')

        # Without period_ms/budget_ms, header still uses fixed offset 160..167.
        pkg2 = pack(elf, PORTABLE_IDENTITY, 0x310000, entry_abi=1, min_port_version=mpv)
        info2 = validate_package(pkg2, PORTABLE_IDENTITY)
        self.assertEqual(info2['header_bytes'], HEADER_EXT_PORT)
        self.assertTrue(info2['header_flags'] & HEADER_FLAG_MIN_PORT)
        self.assertFalse(info2['header_flags'] & HEADER_FLAG_SCHEDULE)
        self.assertEqual(info2['min_port_version'], mpv)

    def test_c_helpers_and_preflight_match(self) -> None:
        cc = find_host_cc()
        if not cc:
            self.skipTest('no host C compiler')
        elf = make_min_elf()
        if not elf:
            self.skipTest('LLVM clang/ld.lld unavailable')
        mpv = parse_port_version('v0.4.0-alpha.3')
        pkg = pack(elf, PORTABLE_IDENTITY, 0x310000, entry_abi=1, min_port_version=mpv)
        with tempfile.TemporaryDirectory() as td:
            hdr_bin = Path(td) / 'hdr.bin'
            hdr_bin.write_bytes(pkg[:HEADER_EXT_PORT])
            c_src = Path(td) / 'test.c'
            exe = Path(td) / ('test.exe' if os.name == 'nt' else 'test')
            c_src.write_text(f'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fenestra_module.h"
int main(void) {{
    uint32_t a1 = 0, a3 = 0, b1 = 0, r1 = 0, fin = 0;
    assert(fx_port_version_parse("0.4.0-alpha.1", &a1));
    assert(fx_port_version_parse("v0.4.0-alpha.3", &a3));
    assert(fx_port_version_parse("v0.4.0-beta.1", &b1));
    assert(fx_port_version_parse("v0.4.0-rc.1", &r1));
    assert(fx_port_version_parse("v0.4.0", &fin));
    assert(fx_port_version_compare(a1, a3) < 0);
    assert(fx_port_version_compare(a3, b1) < 0);
    assert(fx_port_version_compare(b1, r1) < 0);
    assert(fx_port_version_compare(r1, fin) < 0);
    assert(fx_port_version_compare(a3, a3) == 0);
    char buf[32];
    fx_port_version_format(a3, buf, sizeof(buf));
    assert(strcmp(buf, "v0.4.0-alpha.3") == 0);
    fx_port_version_format(fin, buf, sizeof(buf));
    assert(strcmp(buf, "v0.4.0") == 0);
    FILE *f = fopen("{hdr_bin.as_posix()}", "rb");
    assert(f);
    uint8_t hdr[256];
    size_t got = fread(hdr, 1, sizeof(hdr), f);
    fclose(f);
    uint8_t fw[32] = FX_MODULE_PORTABLE_IDENTITY_INIT;
    FxModule mod;
    FxResult r = fx_module_preflight_metadata(hdr, (uint32_t)got, {len(pkg)}u, fw, 0x7f0000u, &mod, 0);
    assert(r == FX_OK);
    assert(mod.min_port_version == a3);
    puts("OK");
    return 0;
}}
''', encoding='utf-8')
            subprocess.run(
                [cc, '-std=c11', '-Wall', '-Wextra', '-Werror',
                 '-I', str(ROOT / 'include'),
                 str(c_src), str(ROOT / 'src/module.c'), str(ROOT / 'src/sha256.c'), str(ROOT / 'src/memory.c'),
                 '-o', str(exe)],
                check=True,
            )
            out = subprocess.check_output([str(exe)], text=True)
            self.assertEqual(out.strip(), 'OK')


if __name__ == '__main__':
    unittest.main()
