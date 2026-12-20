"""Host regressions for the Item 51 photo enhancement slice."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PHOTO_ROW_TEXTS = (
    "延时曝光平滑: 关闭",
    "延时曝光平滑: 柔和",
    "延时曝光平滑: 强",
    "长曝暗电流门限: 标准",
    "长曝暗电流门限: 扩展",
)
PHOTO_ROW_SLOTS = 24
PHOTO_ROW_MAX_CELLS = 24


class PhotoEnhanceTests(unittest.TestCase):
    def test_catalog_slot_order_and_flags(self):
        header = (ROOT / "core/extension_gate/z63_feature_catalog.h").read_text(
            encoding="utf-8")
        source = (ROOT / "core/extension_gate/z63_feature_catalog.c").read_text(
            encoding="utf-8")
        self.assertIn("#define Z63_FEATURE_CATALOG_COUNT 32u", header)
        self.assertIn("Z63_FEATURE_PHOTO_ENHANCE = 26", header)
        self.assertIn("Z63_FEATURE_3D_LUT = 27", header)
        self.assertLess(source.index('"item51.custom_lut"'),
                        source.index('"photo_enhance"'))
        photo = source[source.index('"photo_enhance"'):]
        self.assertIn("Z63_EXT_FLAG_DEFAULT_OFF", photo.split("}")[0])
        self.assertNotIn("Z63_EXT_FLAG_HIDDEN", photo.split("}")[0])
        lut = source[source.index('"item51.custom_lut"'):]
        self.assertNotIn("Z63_EXT_FLAG_HIDDEN", lut.split("}")[0])
        self.assertNotIn("Z63_EXT_FLAG_DEFAULT_OFF", lut.split("}")[0])

    def test_photo_page_row_texts_and_widths(self):
        menu = (ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8")
        self.assertIn("flicker_row[3][24]", menu)
        self.assertIn("dark_row[2][24]", menu)
        for text in PHOTO_ROW_TEXTS:
            self.assertIn(f'u"{text}"', menu)
            self.assertLess(len(text), PHOTO_ROW_SLOTS)
            cells = sum(2 if ord(ch) > 0x7F else 1 for ch in text)
            self.assertLessEqual(cells, PHOTO_ROW_MAX_CELLS)

    def test_rows_avoid_c4_and_text_ids_avoid_wav_lut(self):
        menu = (ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8")
        photo_menu = (ROOT / "src/platform/z63_c201/photo_enhance_menu.c").read_text(
            encoding="utf-8")
        photo_runtime = (ROOT / "src/platform/z63_c201/photo_enhance.c").read_text(
            encoding="utf-8")
        self.assertIn("PHOTO_SHOOT_PAGE = 0x1bu", menu)
        self.assertIn("FLICKER_ROW_TEXT, 0x7f48u", menu)
        self.assertIn("DARK_CURRENT_ROW_TEXT, 0x7f49u", menu)
        self.assertIn("FLICKER_ROW_TEXT = 3508u", menu)
        self.assertIn("ENHANCE_TEXT_END = DARK_CURRENT_ROW_TEXT + 1u", menu)
        self.assertNotIn("FLICKER_ROW_TEXT, 0x7f60u", menu)
        self.assertNotIn("DARK_CURRENT_ROW_TEXT, 0x7f61u", menu)
        self.assertIn("WAV_OPT_TEXT, 0x7f60u", menu)
        self.assertIn("WAV_OPT_TEXT + 1u, 0x7f61u", menu)
        self.assertIn("fx_z63_cfg_store(PHOTO_ENHANCE_CFG_PATH, data, bytes,",
                      photo_runtime)
        self.assertNotIn("0x101u", photo_runtime)
        fixed = "row->word[4] = (donor->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);"
        self.assertIn(fixed, photo_menu)
        self.assertIn("row->word[5] = 0xffffu;", photo_menu)
        self.assertIn("menu_page_is", menu)
        self.assertRegex(
            menu,
            r"_Static_assert\(FLICKER_ROW_TEXT == 3508u && ENHANCE_TEXT_END <= "
            r"TEXT_BANK_END",
        )

    def test_ramp_threshold_gate_and_rollback(self):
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
                "src/platform/z63_c201/photo_enhance.c",
                "tests/z63_photo_enhance_fixture.c",
                "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, encoding="utf-8", errors="replace", timeout=30)
            self.assertEqual(ran.returncode, 0, (ran.stdout or "") + (ran.stderr or ""))
            self.assertIn("PASS photo enhance", ran.stdout or "")


if __name__ == "__main__":
    unittest.main()
