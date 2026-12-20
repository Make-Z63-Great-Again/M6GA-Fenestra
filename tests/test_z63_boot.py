"""Host regressions for the Z6III card boot adapter and PIE Port build."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))


class Z63BootTests(unittest.TestCase):
    def test_media_guard_routes_and_defsyms_are_unique(self):
        from build_z63_card_port import (
            MEDIA_GUARD_FLAGS, MEDIA_GUARD_ROUTES, MOVIE_TRACE_FLAGS,
            MOVIE_TRACE_ROUTES, validate_route_and_defsym_uniqueness,
        )
        routes = (*MOVIE_TRACE_ROUTES, *MEDIA_GUARD_ROUTES)
        flags = (*MOVIE_TRACE_FLAGS, *MEDIA_GUARD_FLAGS)
        validate_route_and_defsym_uniqueness(
            [(site, before, link, gate, False) for site, before, link, gate in routes], flags)
        self.assertEqual(len({row[0] for row in routes}), len(routes))
        names = [flag.split('=', 1)[1].split('=', 1)[0] for flag in flags if flag.startswith('--defsym=')]
        self.assertEqual(len(names), len(set(names)))
        self.assertIn('--defsym=fx_z63_media_stock_xlate=0x402e4b84', MEDIA_GUARD_FLAGS)

    def test_boot_catalog_filters_closed_modules_before_card_open(self):
        source = (ROOT / "src/platform/z63_c201/catalog.c").read_text(encoding="utf-8")
        self.assertIn("static int module_boot_enabled", source)
        self.assertIn("if (!module_boot_enabled(name)) return FX_EMPTY;", source)
        self.assertIn("fx_z63_fenestra_gate_module_eligible", source)
        gate = (ROOT / "src/platform/z63_c201/fenestra_gate.c").read_text(encoding="utf-8")
        self.assertIn("fenestra_config_loaded", gate)

    def test_abs_stub_and_defsym_stubs_emit_pie_safe_trampolines(self):
        from build_z63_card_port import abs_stub, defsym_stubs
        stub = abs_stub("fx_z63_test_resume", 0x403edb1c)
        self.assertEqual(stub, (
            ".p2align 3", ".global fx_z63_test_resume", "fx_z63_test_resume:",
            "ldr x16,1f", "br x16", "1: .quad 0x403edb1c",
        ))
        code, rest = defsym_stubs([
            "--defsym=fx_z63_test_resume=0x403edb1c",
            "--undefined=fx_core_iat",
        ])
        self.assertEqual(tuple(code), stub)
        self.assertEqual(rest, ["--undefined=fx_core_iat"])

    def test_boot_read_adapter_native_chunk_short_and_errors(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-boot-read-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/z63_boot_read.c", "tests/z63_boot_read_fixture.c",
                "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    @unittest.skipUnless(os.environ.get("Z63_STOCK_EG_201"),
                         "set Z63_STOCK_EG_201 to a local C2.01 EG")
    def test_stock_pie_core_loader_and_port_build(self):
        from build_card_fenestra import build_core
        from build_card_loader import build as build_loader
        from build_z63_card_port import build as build_port
        from z63_loader_profile import TARGET
        firmware = Path(os.environ["Z63_STOCK_EG_201"])
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-pie-", dir=build) as temporary:
            folder = Path(temporary)
            core = build_core(folder / "core")
            loader = build_loader(TARGET, firmware, folder / "loader", boot_log=True)
            port = build_port(firmware, folder / "core", folder / "port")
            self.assertEqual(core["abi"], 2)
            self.assertTrue(core["pie"])
            self.assertEqual(loader["loader_abi"], 3)
            self.assertEqual(loader["boot_log"], "FENESTRA/BOOT.LOG")
            self.assertEqual(port["port_abi"], 2)
            self.assertTrue(port["pie"])
            self.assertEqual(port["core_sha256"], core["core_sha256"])
            self.assertEqual(port["core_abi_sha256"], core["core_abi_sha256"])
            self.assertEqual(port["boot_file"], "FENESTRA/BOOT.BIN")
            self.assertGreater(port["port_core_imports"], 0)
            self.assertEqual(port["ptp_hook_version"], 1)
            self.assertEqual(port["ptp_capabilities"], 515)
            self.assertTrue(port["ptp_preimages"]["fail_closed"])

            # Verify 4-byte single-instruction trampoline continuations (site + 4,
            # not 16-byte displaced site + 0x10) and PIE-safe abs_stub targets.
            from build_card_loader import LOADER
            from build_z63_card_port import MENU_ROUTES
            from inspect_nvm_guard import inspect_nvm_guard
            from z63_loader_profile import DISPATCH, TARGET as Z63_TARGET
            from z63_ptp_profile import HOOKS as PTP_HOOKS

            nm = shutil.which("llvm-nm")
            self.assertIsNotNone(nm, "llvm-nm is required")
            loader_syms = {
                parts[2]: int(parts[0], 16)
                for line in subprocess.check_output(
                    [nm, str(folder / "loader" / "bootstrap.elf")],
                    text=True, timeout=30,
                ).splitlines()
                if len(parts := line.split()) == 3
            }
            self.assertEqual(loader_syms["fx_card_boot_continue"], DISPATCH + 4)

            port_syms = {
                parts[2]: int(parts[0], 16)
                for line in subprocess.check_output(
                    [nm, "--defined-only", str(folder / "port" / "port.elf")],
                    text=True, timeout=30,
                ).splitlines()
                if len(parts := line.split()) == 3
            }
            port_image = (folder / "port" / port["port_file"]).read_bytes()
            nvm_spec = inspect_nvm_guard(Z63_TARGET, firmware.read_bytes())
            expected_stubs = {
                "fx_z63_bootstrap_dispatch": LOADER,
                **{f"fx_z63_{name}_resume": addr + 4 for name, addr, _ln, _dg in MENU_ROUTES},
                "FX_Z63_PTP_LOOKUP_RESUME": PTP_HOOKS[0][1] + 4,
                "FX_Z63_PTP_SESSION_RESUME": PTP_HOOKS[1][1] + 4,
                "FX_Z63_PTP_OPERATIONS_RESUME": PTP_HOOKS[2][1] + 4,
                "fx_z63_h265_stock_copy": 0x4163b5c0,
                "fx_z63_h265_stock_rate": 0x402ffa48,
                "fx_z63_desq_stock_window": 0x411894d8,
                "fx_z63_desq_stock_af": 0x40394e88,
                "fx_z63_desq_stock_touch": 0x4045c1fc,
                "fx_z63_desq_stock_lit": 0x403ff1b0,
                "fx_z63_desq_stock_memcmp": 0x4163b3c0,
                "fx_z63_af_overlay_stock_context": 0x40509bdc,
                "fx_z63_af_overlay_stock_setting_get": 0x403ffcd0,
                **{f"z63_nvm_{name}_tail": nvm_spec[f"{name}_site"] + 4
                   for name in ("write_schema", "write_block", "erase_block")},
            }
            for sym, target_addr in expected_stubs.items():
                off = port_syms[sym]
                self.assertEqual(off % 8, 0, sym)
                ldr_word, br_word, quad_target = struct.unpack_from("<IIQ", port_image, off)
                self.assertEqual(ldr_word, 0x58000050, sym)
                self.assertEqual(br_word, 0xd61f0200, sym)
                self.assertEqual(quad_target, target_addr, sym)

            readelf = shutil.which("llvm-readelf")
            if readelf:
                relocs = subprocess.check_output(
                    [readelf, "-r", str(folder / "port" / "port.elf")],
                    text=True, timeout=30,
                )
                for line in relocs.splitlines():
                    if "R_AARCH64_" in line:
                        self.assertIn("R_AARCH64_RELATIVE", line)


if __name__ == "__main__":
    unittest.main()
