"""Host regressions for the Item 51 video-menu and Desqueeze slice."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class Item51Tests(unittest.TestCase):
    def test_nraw_remaining_time_row_preimage_and_route(self):
        windows = {name: (address, size, digest)
                   for name, address, size, digest in preimages.WINDOWS}
        self.assertEqual(windows["nraw.row_copy"], (
            0x40D22220, 0x48,
            "4fce09ec91289d9f42482e6006c4514cc83206a8f965bc1bb4c6bbb9f505c495",
        ))
        self.assertEqual(windows["nraw.row_table"], (
            0x42B723B0, 0x450,
            "9c268a49ad67c335624fbe073f83e7ec69f3f7f00c97935cb182bde79417b34d",
        ))
        sys.path.insert(0, str(ROOT / "host"))
        from build_z63_card_port import NRAW_FLAGS, NRAW_ROUTES
        self.assertIn(
            (0x40D2225C, 0xF9000A68, 0, "fx_z63_nraw_row_store_gate"),
            NRAW_ROUTES,
        )
        self.assertIn("--defsym=fx_z63_r3d_row_epilog=0x40d22260", NRAW_FLAGS)

    def test_desqueeze_master_layout_and_preimage_flags(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-item51-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "-DFX_Z63_H265_QUALITY=1", "-DFX_Z63_DESQ_HOST=1",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/desqueeze_hook.c",
                "src/platform/z63_c201/sdk_services/z63_menu.c",
                "src/platform/z63_c201/menu_layout.c",
                "src/platform/z63_c201/preimage.c",
                "src/sha256.c",
                "tests/z63_item51_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_desqueeze_routes_are_unique_and_share_af_touch_wrappers(self):
        sys.path.insert(0, str(ROOT / "host"))
        from build_z63_card_port import DESQ_TARGETS, desqueeze_routes

        routes = desqueeze_routes()
        self.assertEqual(len(routes), len(DESQ_TARGETS))
        self.assertEqual(len({site for site, _before, _link, _target, _checked in routes}),
                         len(routes))
        for index in range(4):
            self.assertEqual(DESQ_TARGETS[f"desq.af.{index}"], "fx_z63_desq_af")
        for index in range(5):
            self.assertEqual(DESQ_TARGETS[f"desq.touch.{index}"], "fx_z63_desq_touch")
        self.assertEqual(DESQ_TARGETS["desq.lit"], "fx_z63_desq_lit")

    def test_item51_preimage_audit_and_deferred_boundary(self):
        audit = preimages.audit_ranges()
        deferred_names = {entry["name"] for entry in audit["windows_deferred"]}
        expected_deferred = {
            name for name, addr, size, _digest in preimages.WINDOWS
            if not preimages.in_stage6_mapped(addr, size) or
               preimages.is_runtime_mutated_ddr(addr, size)
        }
        self.assertEqual(deferred_names, expected_deferred)
        self.assertIn("nraw.factor", deferred_names)
        self.assertIn("log.type.pc_id", deferred_names)
        self.assertIn("bl.registry", deferred_names)
        self.assertIn("geom.rec6", deferred_names)
        self.assertIn("video.template", deferred_names)
        self.assertIn("monitor.template", deferred_names)
        self.assertIn("menu.page", deferred_names)
        self.assertIn("photo.page43", deferred_names)
        self.assertIn("photo.page44", deferred_names)
        self.assertIn("photo.page45", deferred_names)
        for name, site, _exp, _tgt, _lnk in preimages.SITES:
            self.assertEqual(preimages.window_flags(site, 4), 3, name)
        rows = [(name, addr, size, bytes.fromhex(digest))
                for name, addr, size, digest in preimages.WINDOWS]
        asm = "\n".join(preimages.assembly_rows(rows))
        self.assertIn(".quad 0x452f5f10\n.word 0x60,0x3", asm)
        self.assertIn(".quad 0x452f9270\n.word 0x60,0x3", asm)
        self.assertIn(".quad 0x45501514\n.word 0x24,0x3", asm)
        self.assertIn(".quad 0x403edb18\n.word 0x34,0x3", asm)
        self.assertIn(".quad 0x44b189a8\n.word 0x20,0x0", asm)
        self.assertIn(".quad 0x452f0b70\n.word 0x60,0x3", asm)
        self.assertIn(".quad 0xa028d8560\n.word 0x40,0x0", asm)
        self.assertIn(".quad 0xa029988f4\n.word 0x8,0x3", asm)
        self.assertIn(".quad 0xa0284aade\n.word 0x47e,0x3", asm)
        self.assertIn(".quad 0xa0298eca0\n.word 0x230,0x3", asm)
        self.assertEqual(preimages.window_flags(0xA0298ECA0, 0x230), 3)
        self.assertEqual(preimages.window_flags(0xA0298EEBC, 0x230), 0)

    def test_runtime_switch_and_rollback_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-item51-runtime-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/item51_runtime.c",
                "src/platform/z63_c201/lut3d.c",
                "src/platform/z63_c201/sdk_services/z63_nlog_nr.c",
                "src/platform/z63_c201/view_assist_runtime.c",
                "src/platform/z63_c201/sdk_services/z63_log_curve.c",
                "src/platform/z63_c201/sdk_services/z63_view_assist.c",
                "src/platform/z63_c201/assets/log_preload.c",
                "src/sha256.c",
                "src/memory.c",
                "tests/z63_item51_runtime_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
                         "set FENESTRA_Z63_ORIGINAL to a C2.01 EG image")
    def test_slot10_trampoline_register_equivalence(self):
        """The slot-10 M1 probe trampoline must rejoin stock 0x4111D130 with
        X0..X30, SP, NZCV and the frame bit-identical to the unpatched path.
        The stock window is read from the local EG image, so the proof is
        against the real firmware bytes rather than a copy in the tree."""
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-slot10-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/item51_runtime.c",
                "src/platform/z63_c201/lut3d.c",
                "src/platform/z63_c201/sdk_services/z63_nlog_nr.c",
                "src/platform/z63_c201/view_assist_runtime.c",
                "src/platform/z63_c201/sdk_services/z63_log_curve.c",
                "src/platform/z63_c201/sdk_services/z63_view_assist.c",
                "src/platform/z63_c201/assets/log_preload.c",
                "src/sha256.c",
                "src/memory.c",
                "tests/z63_item51_runtime_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertEqual(run.stdout.count("slot10 equivalence: ok cave="), 2, run.stdout)
            self.assertIn("slot stock preimages: 13 match the local image", run.stdout)
            self.assertNotIn("slot10 equivalence: skipped", run.stdout)

    def test_opengate_geometry_and_header_fixture(self):
        # 0: the default build, ProRes 422 3:2 refused. 1: its geometry.
        for prores_422 in (0, 1):
            with self.subTest(prores_422=prores_422):
                self._run_opengate_fixture(prores_422)

    def _run_opengate_fixture(self, prores_422):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-opengate-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", f"-DFX_Z63_OPEN_GATE_PRORES_422={prores_422}",
                "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/menu_layout.c",
                "src/platform/z63_c201/opengate.c",
                "src/platform/z63_c201/opengate_af.c",
                "src/memory.c",
                "tests/z63_opengate_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
                         "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image")
    def test_original_image_preimages(self):
        original = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ["Z63_STOCK_EG_201"]
        report = ROOT / "build" / "item51-preimages.json"
        report.parent.mkdir(exist_ok=True)
        result = subprocess.run([sys.executable, "tests/verify_item51_preimages.py",
                                 "--original", original, "--json", str(report)],
                                cwd=ROOT, capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('"passed": true', report.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
