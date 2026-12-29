"""Host & AArch64 freestanding tests for z63.menu v3 declarative abstraction."""

from __future__ import annotations

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src/platform/z63_c201/native_menus/menu3_registry.c"
OPS_SRC = ROOT / "src/platform/z63_c201/native_menus/menu3_ops.c"
QRY_SRC = ROOT / "src/platform/z63_c201/native_menus/menu3_query.c"
INC_DIR = ROOT / "src/platform/z63_c201/native_menus"
CORE_INC = ROOT / "include"


class Z63Menu3Tests(unittest.TestCase):
    def test_host_all_primitives(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "menu3_test.exe"
            subprocess.run(
                [
                    cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    f"-I{CORE_INC}", f"-I{INC_DIR}",
                    str(ROOT / "src/memory.c"),
                    str(SRC),
                    str(OPS_SRC),
                    str(QRY_SRC),
                    str(ROOT / "tests/z63_menu3_fixture.c"),
                    "-o", str(exe),
                ],
                check=True,
            )
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("PASS z63.menu v3 all primitives", out.stdout)

    def test_host_end_to_end_projection(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        from tests.test_z63_milestone2_host import STUB_PROFILE, host_weak_flags
        from tests.test_z63_menu_paging import GUI_STUBS
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "platform_port_profile.h").write_text(STUB_PROFILE + GUI_STUBS, encoding="utf-8")
            for name in ("menu2_projection", "menu3_projection"):
                subprocess.run([
                    cc, "-std=c11", "-O2", "-Wframe-larger-than=4096", "-Werror",
                    f"-I{tdir}", f"-I{ROOT}", f"-I{CORE_INC}",
                    f"-I{ROOT / 'src/platform/common'}", f"-I{INC_DIR}",
                    "-c", str(INC_DIR / (name + ".c")), "-o", str(tdir / (name + ".o")),
                ], check=True)
            exe = tdir / "menu3_proj_test.exe"
            subprocess.run(
                [
                    cc, "-std=c11", "-Wall", "-Wextra", "-Wno-unused-function",
                    *host_weak_flags(cc),
                    f"-I{tdir}", f"-I{ROOT}", f"-I{CORE_INC}",
                    f"-I{ROOT / 'src/platform/common'}", f"-I{INC_DIR}",
                    str(ROOT / "src/memory.c"),
                    str(ROOT / "src/native_menu.c"),
                    str(SRC), str(OPS_SRC), str(QRY_SRC),
                    str(ROOT / "src/platform/z63_c201/native_menus/menu3_projection.c"),
                    str(ROOT / "src/platform/z63_c201/native_menus/menu3_stock_ui.c"),
                    str(ROOT / "src/platform/z63_c201/native_menus/native_page_override.c"),
                    str(ROOT / "src/platform/z63_c201/native_menus/menu2_projection.c"),
                    str(ROOT / "src/platform/z63_c201/z63_menu_ui.c"),
                    str(ROOT / "src/platform/z63_c201/z63_plugin_catalog.c"),
                    str(ROOT / "src/platform/z63_c201/z63_menu_text.c"),
                    str(ROOT / "src/platform/z63_c201/z63_menu_svc.c"),
                    str(ROOT / "src/platform/z63_c201/z63_ext_gate.c"),
                    str(ROOT / "tests/z63_menu3_proj_fixture.c"),
                    "-o", str(exe),
                ],
                check=True,
            )
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("PASS z63.menu v3 end-to-end projection", out.stdout)

    def test_aarch64_freestanding_compile(self) -> None:
        cc = shutil.which("clang")
        if not cc:
            self.skipTest("clang required for aarch64 target")
        with tempfile.TemporaryDirectory() as tmp:
            for src in (SRC, OPS_SRC, QRY_SRC):
                obj = Path(tmp) / (src.stem + ".o")
                subprocess.run(
                    [
                        cc, "--target=aarch64-none-elf", "-std=c11",
                        "-ffreestanding", "-fpie", "-O2",
                        "-Wall", "-Wextra", "-Werror",
                        "-DFX_FREESTANDING=1",
                        f"-I{CORE_INC}", f"-I{INC_DIR}",
                        "-c", str(src), "-o", str(obj),
                    ],
                    check=True,
                )
                self.assertTrue(obj.is_file() and obj.stat().st_size > 0)


if __name__ == "__main__":
    unittest.main()
