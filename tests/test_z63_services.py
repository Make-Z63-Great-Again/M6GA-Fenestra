"""Host regressions for the Z6III C2.01 provider services."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_multi_camera_card import PORTABLE_IDENTITY, _make_wlm
from test_native_extensions import COMMON
from z63_loader_profile import PROFILE


class Z63ServiceTests(unittest.TestCase):
    def build_and_run(self, prefix, sources, defines=()):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=prefix, dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src/platform/z63_c201", *defines, *sources,
                "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_record_session_fixture(self):
        self.build_and_run("z63-record-", [
            "src/platform/z63_c201/record_session.c",
            "src/platform/z63_c201/movie_trace.c",
            "src/platform/z63_c201/gyro_sidecar.c",
            "src/platform/z63_c201/write_watermark.c",
            "src/platform/z63_c201/thermal_guard.c",
            "src/platform/z63_c201/item51.c",
            "tests/z63_record_session_fixture.c",
        ], ["-DFX_Z63_RECORD_HOST=1"])

    def test_nraw_budget_and_tier_fixture(self):
        self.build_and_run("z63-nraw-", [
            "src/platform/z63_c201/nraw.c",
            "src/platform/z63_c201/item51.c",
            "tests/z63_nraw_tier_fixture.c",
        ], ["-DFX_Z63_NRAW_HOST=1"])

    def test_sdk_services_prores_and_nraw(self):
        self.build_and_run("z63-sdk-prores-nraw-", [
            "src/platform/z63_c201/sdk_services/z63_prores.c",
            "src/platform/z63_c201/sdk_services/z63_nraw.c",
            "tests/z63_prores_nraw_services_fixture.c",
        ])

    def test_sdk_services_prores_nraw_headers_hide_addresses(self):
        for name in ("z63_prores.h", "z63_nraw.h"):
            header = (ROOT / "src/platform/z63_c201/sdk_services" / name).read_text(
                encoding="utf-8")
            self.assertNotIn("uintptr_t", header, name)

    def test_sdk_services_opengate(self):
        self.build_and_run("z63-sdk-opengate-", [
            "src/platform/z63_c201/sdk_services/z63_opengate.c",
            "src/platform/z63_c201/item51.c",
            "tests/z63_opengate_services_fixture.c",
        ])

    def test_sdk_services_extended_headers_hide_addresses(self):
        for name in ("z63_nlog_nr.h", "z63_raw_precapture.h",
                     "z63_pixel_shift.h", "z63_photo_tools.h",
                     "z63_photo_enhance.h", "z63_opengate.h"):
            header = (ROOT / "src/platform/z63_c201/sdk_services" / name).read_text(
                encoding="utf-8")
            self.assertNotIn("uintptr_t", header, name)
            self.assertNotIn("uint64_t address", header, name)

    def test_sdk_services_public_bindings_are_address_free(self):
        header = (ROOT / "include/fenestra_z63_sdk.h").read_text(encoding="utf-8")
        self.assertNotIn("uintptr_t", header)
        self.assertNotIn("uint64_t address", header)
        for name in (
            "z63.log_curve", "z63.view_assist", "z63.menu",
            "z63.gate", "z63.prores", "camera.video.codec_nraw",
            "camera.video.color", "camera.video.tone",
            "camera.video.photo_log", "camera.video.log_display",
            "camera.card.config",
            "z63.nlog_nr", "z63.raw.precapture", "camera.photo.pixel_shift",
            "z63.photo.tools", "camera.photo.enhance",
            "z63.opengate", "z63.dehaze", "camera.photo.wav_shutter",
        ):
            self.assertIn(f'"{name}"', header)

    def test_assets_log_font_and_model_transactions(self):
        self.build_and_run("z63-assets-", [
            "src/platform/z63_c201/resources.c",
            "src/platform/z63_c201/sdk_services/z63_log_curve.c",
            "src/platform/z63_c201/assets/log_preload.c",
            "src/platform/z63_c201/assets/font_loader.c",
            "src/platform/z63_c201/assets/ipu_models.c",
            "src/platform/z63_c201/ai_models.c",
            "src/platform/z63_c201/ai_menu.c",
            "src/native_menu.c",
            "tests/test_z63_assets.c",
        ])

    def test_sdk_services_log_curve_and_view_assist(self):
        self.build_and_run("z63-sdk-services-", [
            "src/platform/z63_c201/item51.c",
            "src/platform/z63_c201/lut3d.c",
            "src/platform/z63_c201/view_assist_runtime.c",
            "src/platform/z63_c201/assets/log_preload.c",
            "src/platform/z63_c201/sdk_services/z63_log_curve.c",
            "src/platform/z63_c201/sdk_services/z63_view_assist.c",
            "src/sha256.c",
            "src/memory.c",
            "tests/z63_sdk_services_fixture.c",
        ])

    def test_sdk_services_c1_color_transactions(self):
        self.build_and_run("z63-c1-services-", [
            "src/platform/z63_c201/item51.c",
            "src/platform/z63_c201/lut3d.c",
            "src/platform/z63_c201/view_assist_runtime.c",
            "src/platform/z63_c201/assets/log_preload.c",
            "src/platform/z63_c201/sdk_services/z63_log_curve.c",
            "src/platform/z63_c201/sdk_services/z63_view_assist.c",
            "src/platform/z63_c201/sdk_services/z63_tone.c",
            "src/platform/z63_c201/sdk_services/z63_video_color.c",
            "src/platform/z63_c201/sdk_services/z63_card_config.c",
            "src/sha256.c",
            "src/memory.c",
            "tests/z63_c1_services_fixture.c",
        ])

    def test_sdk_services_menu_and_gate(self):
        self.build_and_run("z63-sdk-menu-gate-", [
            "src/platform/z63_c201/sdk_services/z63_menu.c",
            "src/platform/z63_c201/sdk_services/z63_gate.c",
            "src/memory.c",
            "tests/z63_menu_gate_services_fixture.c",
        ])

    def test_sdk_services_tone_and_file(self):
        self.build_and_run("z63-sdk-tone-file-", [
            "src/platform/z63_c201/sdk_services/z63_tone.c",
            "src/platform/z63_c201/sdk_services/z63_file.c",
            "src/memory.c",
            "tests/z63_tone_file_services_fixture.c",
        ])

    def test_sdk_services_extended_services_fixture(self):
        self.build_and_run("z63-sdk-extended-", [
            "src/platform/z63_c201/sdk_services/z63_pixel_shift.c",
            "src/platform/z63_c201/sdk_services/z63_photo_tools.c",
            "src/platform/z63_c201/sdk_services/z63_photo_enhance.c",
            "src/memory.c",
            "tests/z63_extended_services_fixture.c",
        ])

    def test_catalog_sdk_video_raw_and_photo_color_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-catalog-", dir=build) as temporary:
            folder = Path(temporary)
            identity = ",".join(str(n) for n in bytes.fromhex(PROFILE["sha256"]))
            (folder / "card_boot_profile.h").write_text(
                f"#define FX_BOOT_APPLICATION_SHA {{{identity}}}\n", encoding="ascii")
            package = folder / "z63ultra.wlm"
            code = struct.pack("<2I", 0xD2800000, 0xD65F03C0) * 64
            package.write_bytes(_make_wlm(PORTABLE_IDENTITY, code, required=0x310000))
            binary = folder / "fixture.exe"
            sources = [
                "src/platform/z63_c201/catalog.c",
                "src/platform/z63_c201/sdk.c",
                "src/platform/z63_c201/gyro_sidecar.c",
                "src/platform/z63_c201/module_stage.c",
                "src/platform/z63_c201/video_controls.c",
                "src/platform/z63_c201/photo_color.c",
                "src/platform/z63_c201/prores.c",
                "src/platform/z63_c201/prores_writer.c",
                "src/platform/z63_c201/item51.c",
                "core/extension_gate/z63_feature_catalog.c",
                "src/platform/z63_c201/sdk_services/z63_menu_declare.c",
                "src/card.c",
                "src/exec.c",
                "src/file_card.c",
                "src/loader.c",
                "src/runtime.c",
                "src/native_resources.c",
                "src/native_mmu_engine.c",
                "src/native_nor_cpu.c",
                "src/capacity.c",
                "src/worker_wait.c",
                "src/slot_pool.c",
                "src/hooks.c",
                "src/module_bus.c",
                "src/machine.c",
                *COMMON,
                "tests/z63_catalog_fixture.c",
            ]
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", str(folder), "-I", "src/platform/z63_c201",
                *sources, "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary), str(package)], cwd=ROOT,
                                 capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    unittest.main()
