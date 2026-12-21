"""Host regressions for the 0x116 ProRes labels/badges and remaining-time rows."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
sys.path.insert(0, str(ROOT / "tests"))
import build_z63_card_port as port_build  # noqa: E402
import z63_item51_preimages as preimages  # noqa: E402
from check_zh_ui import hif_advances, hif_codepoints  # noqa: E402

HIF_EM = 2048
ROW_STEP_PX = 58
MAX_LABEL_PX = 1024 - 2 * 24 - 64
PRO_RES_LABELS = (
    "ProRes 422 HQ 10位 (MOV)",
    "ProRes 422 10位 (MOV)",
    "ProRes 422 LT 10位 (MOV)",
    "ProRes 422 Proxy 10位 (MOV)",
)


def find_hif():
    candidates = []
    env = os.environ.get("FENESTRA_W1_HIF") or os.environ.get("FENESTRA_Z63_HIF")
    if env:
        candidates.append(Path(env))
    candidates.extend((
        ROOT / "build" / "z63-prores-ui-time" / "ZH_CN.HIF",
        ROOT / "out" / "zhfont-misans-ui" / "card" / "FENESTRA" / "FONTS" / "ZH_CN.HIF",
    ))
    return next((p for p in candidates if p.is_file()), None)


class ProResUiTimeTests(unittest.TestCase):
    def test_four_labels_match_stock_format_and_row_width(self):
        menu = "\n".join(
            (ROOT / rel).read_text(encoding="utf-8")
            for rel in (
                "src/platform/z63_c201/menu.c",
                "src/platform/z63_c201/sdk_services/z63_menu_text.c",
            )
        )
        match = re.search(
            r"static const uint16_t prores_choice\[(\d+)\]\[(\d+)\] = \{(.*?)\};",
            menu, re.S)
        self.assertIsNotNone(match)
        capacity = int(match.group(2))
        labels = tuple(re.findall(r'u"([^"]*)"', match.group(3)))
        self.assertEqual(labels, PRO_RES_LABELS)
        self.assertGreaterEqual(capacity, max(len(x) for x in labels) + 1)
        hif_path = find_hif()
        if hif_path is None:
            self.skipTest("set FENESTRA_Z63_HIF for row-width check")
        data = hif_path.read_bytes()
        codepoints = hif_codepoints(data)
        advances = hif_advances(data)
        self.assertIn(ord("烧"), codepoints, str(hif_path))
        for cp in range(32, 127):
            self.assertEqual(advances.get(cp), 1024, f"{hif_path} U+{cp:04X}")
        for label in labels:
            missing = sorted({ch for ch in label if ord(ch) not in codepoints})
            self.assertEqual(missing, [], f"{hif_path} missing {label!r}: {missing}")
            units = sum(advances.get(ord(ch), 0) for ch in label)
            pixels = units * ROW_STEP_PX / HIF_EM
            self.assertLessEqual(pixels, MAX_LABEL_PX, label)

    def test_tone_badge_covers_four_modes(self):
        source = r'''
#include <assert.h>
#include <string.h>
#include "video_native_menu.h"
int main(void) {
    assert(strcmp(video_tone_badge(0u, 0, 0u), "SDR") == 0);
    assert(strcmp(video_tone_badge(1u, 0, 0u), "SDR") == 0);
    assert(strcmp(video_tone_badge(2u, 0, 0u), "N-Log") == 0);
    assert(strcmp(video_tone_badge(2u, 1, 0u), "N-Log") == 0);
    assert(strcmp(video_tone_badge(2u, 1, 1u), "S-Log3") == 0);
    assert(strcmp(video_tone_badge(2u, 1, 2u), "Log3G10") == 0);
    assert(strcmp(video_tone_badge(2u, 0, 1u), "N-Log") == 0);
    return 0;
}
'''
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-prores-ui-", dir=build) as tmp:
            cfile = Path(tmp) / "fixture.c"
            binary = Path(tmp) / "fixture.exe"
            cfile.write_text(source, encoding="utf-8")
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                str(cfile), "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_right_value_slot_and_refresh_hook(self):
        header = (ROOT / "src/platform/z63_c201/video_native_menu.h").read_text(
            encoding="utf-8")
        menu = (ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8")
        self.assertIn("UINT32_C(0x0d)", header)
        self.assertIn("UINT32_C(0x221d)", header)
        self.assertIn("video_file_refresh", menu)
        self.assertIn("state->files.callbacks[4] = (uintptr_t)video_file_refresh;", menu)
        self.assertIn("0x40590218u", menu)
        self.assertIn("ids[] = {PR_HQ, PR_STD, PR_STD + 1u, PR_STD + 2u}", menu)

    def test_prores_remaining_time_route_and_preimages(self):
        self.assertEqual(port_build.PRORES_ROW_ROUTES, (
            (0x40D223F0, 0xF9000A68, 0, "fx_z63_prores_row_store_gate"),
        ))
        self.assertEqual(port_build.PRORES_ROW_FLAGS, (
            "--defsym=fx_z63_prores_row_epilog=0x40d223f4",
        ))
        windows = {name: (addr, size, digest)
                   for name, addr, size, digest in preimages.WINDOWS}
        self.assertEqual(windows["prores.row_copy"],
                         (0x40D223B4, 0x48,
                          "164837939186dafe24e378759bd14bdfb927929cb5732a9a8702cd9c4ccd6455"))
        self.assertEqual(windows["prores.rate_table"],
                         (0x42B72828, 0x120,
                          "c8d7af68d0eeb3196ecf3a453850442d0522940078923ebd8361189b24a11c61"))
        sources = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        self.assertIn("src/platform/z63_c201/prores_row_routes.S", sources)
        gate = (ROOT / "src/platform/z63_c201/prores_row_routes.S").read_text(
            encoding="utf-8")
        self.assertIn("fx_z63_prores_row_bps", gate)
        self.assertIn("fx_z63_prores_row_epilog", gate)
        original_path = (os.environ.get("FENESTRA_Z63_ORIGINAL")
                         or os.environ.get("Z63_STOCK_EG_201"))
        if not original_path or not Path(original_path).is_file():
            self.skipTest("set Z63_STOCK_EG_201 for stock preimage check")
        original = Path(original_path).read_bytes()
        preimages.validate(original)
        port_build.prores_row_routes(original)


if __name__ == "__main__":
    unittest.main()
