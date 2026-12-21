"""Host regressions for the slim photo-enhance Port primitives."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PhotoEnhanceTests(unittest.TestCase):
    def test_catalog_slot_order_and_flags(self):
        header = (ROOT / "core/extension_gate/z63_feature_catalog.h").read_text(
            encoding="utf-8")
        source = (ROOT / "core/extension_gate/z63_feature_catalog.c").read_text(
            encoding="utf-8")
        self.assertIn("#define Z63_FEATURE_CATALOG_COUNT 33u", header)
        self.assertIn("Z63_FEATURE_PHOTO_ENHANCE = 26", header)
        self.assertIn("Z63_FEATURE_3D_LUT = 27", header)
        self.assertLess(source.index('"item51.custom_lut"'),
                        source.index('"photo_enhance"'))
        photo = source[source.index('"photo_enhance"'):]
        self.assertIn("Z63_EXT_FLAG_DEFAULT_OFF", photo.split("}")[0])
        self.assertNotIn("Z63_EXT_FLAG_HIDDEN", photo.split("}")[0])

    def test_port_keeps_only_primitives_and_hooks(self):
        port = ROOT / "src/platform/z63_c201"
        self.assertFalse((port / "photo_enhance.c").exists())
        self.assertFalse((port / "photo_enhance_menu.c").exists())
        service = (port / "sdk_services/z63_photo_enhance.c").read_text(
            encoding="utf-8")
        for needle in (
            "z63_svc_photo_enhance_status",
            "z63_svc_photo_enhance_write_smoothing",
            "z63_svc_photo_enhance_report",
            "z63_svc_photo_enhance_config_read",
            "fx_z63_photo_exposure_filter",
            "fx_z63_photo_lenr_should_run",
            "z63_svc_gate_publish_setting",
        ):
            self.assertIn(needle, service)
        self.assertNotIn("fn3", service)
        routes = (port / "photo_enhance_routes.S").read_text(encoding="utf-8")
        self.assertIn("bl fx_z63_photo_exposure_filter", routes)
        self.assertIn("bl fx_z63_photo_lenr_should_run", routes)
        build = (ROOT / "host/build_z63_card_port.py").read_text(
            encoding="utf-8")
        self.assertIn("sdk_services/z63_photo_enhance.c", build)
        self.assertNotIn("'src/platform/z63_c201/photo_enhance.c'", build)
        self.assertNotIn("'src/platform/z63_c201/photo_enhance_menu.c'", build)

    def test_service_primitives_and_hooks(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-photo-enhance-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                "-I", "core/extension_gate", "-I", "adapters/fenestra",
                "src/memory.c",
                "src/platform/z63_c201/sdk_services/z63_photo_enhance.c",
                "tests/z63_photo_enhance_service_fixture.c",
                "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, encoding="utf-8", errors="replace", timeout=30)
            self.assertEqual(ran.returncode, 0, (ran.stdout or "") + (ran.stderr or ""))
            self.assertIn("PASS photo enhance service", ran.stdout or "")


if __name__ == "__main__":
    unittest.main()
