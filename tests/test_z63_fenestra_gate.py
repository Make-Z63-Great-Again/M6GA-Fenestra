"""Host regressions for core/extension_gate, adapters/fenestra, and C2.01 Port wiring."""
from pathlib import Path
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_native_extensions import COMMON

C201_PORT_GATE_SOURCES = [
    "core/extension_gate/z63_feature_catalog.c",
    "core/extension_gate/z63_extension_gate.c",
    "adapters/fenestra/z63_fenestra_adapter.c",
    "src/platform/z63_c201/fenestra_gate.c",
    "src/platform/z63_c201/dehaze.c",
    "src/platform/z63_c201/gyro_sidecar.c",
    "src/platform/z63_c201/catalog.c",
    "src/platform/z63_c201/item51.c",
    "src/platform/z63_c201/item51_runtime.c",
    "src/platform/z63_c201/lut3d.c",
    "src/platform/z63_c201/nlog_nr_runtime.c",
    "src/platform/z63_c201/view_assist_runtime.c",
    "src/platform/z63_c201/menu_layout.c",
    "src/platform/z63_c201/wav_shutter_core.c",
    "src/platform/z63_c201/wav_shutter.c",
    "src/platform/z63_c201/photo_waveform_core.c",
    "src/platform/z63_c201/photo_waveform.c",
    "src/platform/z63_c201/sound_layout.c",
    "src/platform/z63_c201/ai_models.c",
    "src/platform/z63_c201/ai_menu.c",
    "src/platform/z63_c201/nefx_merge_core.c",
    "src/platform/z63_c201/pixel_shift.c",
    "src/platform/z63_c201/pixel_shift_file.c",
    "src/platform/z63_c201/pixel_shift_menu.c",
    "src/platform/z63_c201/photo_tools.c",
    "src/platform/z63_c201/photo_roi.c",
    "src/platform/z63_c201/photo_menu.c",
    "src/platform/z63_c201/photo_enhance.c",
    "src/platform/z63_c201/photo_enhance_menu.c",
    "src/platform/z63_c201/menu.c",
    "src/platform/z63_c201/af_codec_gate_core.c",
    "src/platform/z63_c201/af_overlay.c",
    "src/platform/z63_c201/af_overlay_menu.c",
    "src/platform/z63_c201/port.c",
    "src/platform/z63_c201/r3d_ne.c",
    "src/platform/z63_c201/debug_bridge.c",
    "src/z63_debug_card_fs.c",
    "src/platform/z63_c201/resources.c",
    "src/platform/z63_c201/sdk.c",
    "src/platform/z63_c201/assets/font_loader.c",
    "src/platform/z63_c201/assets/log_preload.c",
    "src/platform/z63_c201/assets/ipu_models.c",
    "src/ptp.c",
    "src/z63_debug_protocol.c",
    "src/native_menu.c",
    "src/native_font.c",
    "src/text_regions.c",
    "src/native_resources.c",
    "src/native_mmu_engine.c",
    "src/native_nor_cpu.c",
    "src/extensions_native.c",
    "src/capacity.c",
    "src/worker_wait.c",
    "src/slot_pool.c",
    "src/hooks.c",
    "src/module_bus.c",
    "src/machine.c",
    *COMMON,
    "tests/z63_fenestra_port_fixture.c",
]


class Z63FenestraGateTests(unittest.TestCase):
    def test_cfg_overwrite_flags_and_journal_exclusive(self):
        expected = {
            "src/platform/z63_c201/fenestra_gate.c":
                "fx_z63_cfg_store(GATE_CFG_PATH, &rec, (uint32_t)sizeof(rec),",
            "src/platform/z63_c201/pixel_shift_file.c":
                "fx_z63_journal_native_open(path, FX_Z63_NEFX_TEMP_OPEN_FLAGS, 0u)",
            "src/platform/z63_c201/debug_bridge.c":
                "#define DEBUG_FS_OPEN_WRITE 0x301u",
        }
        for rel, needle in expected.items():
            self.assertIn(needle, (ROOT / rel).read_text(encoding="utf-8"), rel)
        # Stock never rewrites a config in place: delete, create (0x302), then
        # rename over the old name so the create-commit path flushes the card.
        store = (ROOT / "src/platform/z63_c201/save_diag.h").read_text(encoding="utf-8")
        self.assertIn("fx_z63_journal_native_open(temp, 0x302u, 0u)", store)
        self.assertIn("fx_z63_journal_native_remove(path)", store)
        self.assertIn("fx_z63_pixel_card_rename(temp, path)", store)
        self.assertNotIn("fx_z63_journal_native_open(path, 0x301u", store.split("#else")[0])
        self.assertIn(
            "#define FX_Z63_NEFX_TEMP_OPEN_FLAGS 0x301u",
            (ROOT / "src/platform/z63_c201/pixel_shift_file.h").read_text(encoding="utf-8"),
        )
        self.assertIn("flags==0x101u",
                      (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8"))

    def compile_and_run(self, prefix, sources, *, profile_header=False, defines=()):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=prefix, dir=build) as temporary:
            temp_dir = Path(temporary)
            if profile_header:
                (temp_dir / "card_boot_profile.h").write_text(
                    '#define FX_BOOT_APPLICATION_SHA {0}\n'
                    '#define FX_BOOT_FIRMWARE_TAG "236BBD"\n'
                    '#define FX_BOOT_APP_READY 20u\n'
                    '#define FX_BOOT_SHUTDOWN 8u\n',
                    encoding="ascii",
                )
            binary = temp_dir / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                "-I", "core/extension_gate", "-I", "adapters/fenestra",
                "-I", str(temp_dir),
                *(f"-D{d}" for d in defines),
                *sources, "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_extension_gate_and_adapter_unit_suite(self):
        self.compile_and_run("z63-ext-gate-", [
            "core/extension_gate/z63_feature_catalog.c",
            "core/extension_gate/z63_extension_gate.c",
            "adapters/fenestra/z63_fenestra_adapter.c",
            "src/platform/z63_c201/assets/font_loader.c",
            "tests/test_fenestra_gate.c",
        ])

    def test_c201_port_fenestra_gate_and_menu_integration(self):
        self.compile_and_run("z63-port-gate-", C201_PORT_GATE_SOURCES, profile_header=True)

    def test_modules_cfg_roundtrip_and_fallback(self):
        self.compile_and_run("z63-modules-cfg-", C201_PORT_GATE_SOURCES,
                             profile_header=True,
                             defines=("FX_TEST_MODULES_CFG_ONLY",))

    def test_modules_cfg_fits_cfg_store_limit(self):
        catalog = (ROOT / "core/extension_gate/z63_feature_catalog.c").read_text(encoding="utf-8")
        ids = re.findall(r'Z63_FEATURE_[A-Z0-9_]+,\s*"([^"]+)"', catalog)
        save_diag = (ROOT / "src/platform/z63_c201/save_diag.h").read_text(encoding="utf-8")
        limit = int(re.search(r"#define FX_Z63_CFG_MAX_BYTES (\d+)u", save_diag).group(1))
        self.assertEqual(len(ids), 33)
        serialized = 20 + len("master=1\n") + sum(len(i) + 3 for i in ids)
        self.assertLessEqual(serialized, limit)
        self.assertIn("if (bytes > FX_Z63_CFG_MAX_BYTES)", save_diag)

    def test_modules_cfg_keys_match_wlm_manifest_switches(self):
        catalog = (ROOT / "core/extension_gate/z63_feature_catalog.c").read_text(encoding="utf-8")
        catalog_ids = set(re.findall(r'Z63_FEATURE_[A-Z0-9_]+,\s*"([^"]+)"', catalog))
        build = (ROOT / "wlm-src" / "build_wlm.py").read_text(encoding="utf-8")
        bclass = re.search(r"BCLASS = \((.*?)\)", build, re.S).group(1)
        wlm_ids = set(re.findall(r'"([a-z0-9_]+)"', bclass))
        wlm_ids.update(re.findall(r'"id":\s*"([a-z0-9_]+)"', build))
        wlm_ids.add("debug_bridge")
        self.assertTrue((ROOT / "modules/debug_bridge/module.c").is_file())
        self.assertEqual(sorted(wlm_ids - catalog_ids), [])
        self.assertIn('"switch": {"id": pid', build)
        self.assertRegex(build, r'"switch": \{"id": pid, .*?"default": False')
        explicit_switches = set(re.findall(r'"switch": \{"id": "([a-z0-9_]+)"', build))
        self.assertEqual(sorted(explicit_switches), ["battery_guard", "cfgmenu", "compose"])
        for module_id in sorted(explicit_switches):
            self.assertRegex(build, rf'"switch": \{{"id": "{module_id}".*?"default": False')
    def test_off_mode_zh_strings_supported_by_stock_font(self):
        menu_src = (ROOT / "src" / "platform" / "z63_c201" / "menu.c").read_text(encoding="utf-8")
        # Extract Simplified Chinese OFF-mode literals from menu.c (index 0 rows).
        patterns = {
            "switch_off": r'u"(Fenestra 总开关: 关闭)"',
            "switch_on": r'u"(Fenestra 总开关: 开启)"',
            "status_off_ok": r'u"(状态: 已关闭 \([^"]+\))"',
            "status_off_err": r'u"(状态: 已关闭 \(回滚[^"]+\))"',
            "status_store_error": r'u"(状态: 保存失败)"',
            "restore": r'u"(恢复[^"]+设置)"',
            "stock_font": r'u"( / 默认字体)"',
        }
        literals = []
        for name, pat in patterns.items():
            m = re.search(pat, menu_src)
            self.assertIsNotNone(m, f"missing Simplified Chinese literal {name} in menu.c")
            lit = m.group(1)
            self.assertNotIn("厂", lit, f"stock font missing glyph '厂' in {name}: {lit}")
            literals.append((name, lit))
        self.assertIn(
            'static const uint16_t back[2][8] = {u"", u""};',
            menu_src,
        )

        fw_path = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201")
        if not fw_path:
            self.skipTest("set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to verify stock fid=2 glyphs")
        fw = Path(fw_path).read_bytes()
        base = 0x40160000
        ptrs = struct.unpack_from("<24Q", fw, 0x42E99C88 - base)
        sizes = struct.unpack_from("<24I", fw, 0x42E99D48 - base)
        fid2 = fw[ptrs[2] - base : ptrs[2] - base + sizes[2]]
        self.assertEqual(fid2[:4], b"hif\x01")
        n0 = struct.unpack_from("<I", fid2, 0x50)[0]
        sub0 = set()
        for i in range(n0 - 1):
            cp, _gid, cnt = struct.unpack_from("<HHH", fid2, 0x58 + i * 6)
            sub0.update(range(cp, cp + cnt))
        for name, lit in literals:
            missing = [ch for ch in lit if ord(ch) >= 0x80 and ord(ch) not in sub0]
            self.assertEqual(missing, [], f"stock fid=2 missing glyph(s) for {name}: {lit}")

    def test_fenestra_switch_labels_and_help_fit_misans_rows(self):
        menu = (ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8")

        def literals(start, end):
            block = menu[menu.index(start):menu.index(end, menu.index(start))]
            return re.findall(r'u"([^"]*)"', block)

        # The table extent follows the last feature code (FEATURE_HELP_TEXT_COUNT),
        # so anchor on the declaration and not on a dimension literal.
        labels = literals("static const uint16_t labels[",
                          "static const uint16_t *ext_feature_help")
        helps = literals("static const uint16_t help[",
                         "void fx_z63_menu_text")
        main_help = literals("static const uint16_t main_help[10u]",
                             "uint32_t hid =")
        self.assertTrue(labels and helps and main_help)
        self.assertTrue(all(len(text) < 16 for text in labels))
        self.assertTrue(all(len(text) < 32 for text in helps + main_help))

        rows = labels + [text + suffix for text in labels
                         for suffix in (": 关闭", ": 關閉")]
        checked = rows + helps + main_help

        hif = Path(os.environ.get("FENESTRA_W1_HIF") or
                   os.environ.get("FENESTRA_Z63_R5_HIF") or
                   ROOT.parent / "brant" / "out" / "brant-r5.hif")
        if hif.is_file():
            from check_zh_ui import hif_codepoints
            cmap = hif_codepoints(hif.read_bytes())
            missing = sorted({ch for text in checked for ch in text
                              if ord(ch) >= 0x80 and ord(ch) not in cmap})
            self.assertEqual(missing, [],
                             f"Round 5 HIF missing menu UX glyphs: {''.join(missing)}")

        from check_z63_wav_shutter_font import advances, find_ttf, MAX_LABEL_PX
        ttf = find_ttf()
        if ttf is None:
            self.skipTest("MiSans TTF not found; set FENESTRA_MISANS_TTF")
        missing, widths = advances(ttf, checked)
        self.assertEqual(missing, [])
        over = [(text, pixels) for text, _units, pixels in widths
                if pixels > MAX_LABEL_PX]
        self.assertEqual(over, [], f"menu UX text exceeds {MAX_LABEL_PX}px: {over}")


if __name__ == "__main__":
    unittest.main()
