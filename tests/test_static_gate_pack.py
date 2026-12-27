"""Host-side wire checks for the opt-in static gate package."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
from module_header import PORTABLE_IDENTITY
from module_manifest import build_manifest
from pack_module import _emit_package


class StaticGatePackTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.out = self.folder / "BOOTPKG.BIN"
        self.identity = bytes(range(32))
        self.port = self.folder / "port.bin"
        self.port.write_bytes(b"FNP1" + bytes(12) + self.identity)

    def module(self, stem, pid, *, target=PORTABLE_IDENTITY):
        code = b"test" + stem.encode()
        data = _emit_package([(0, code, len(code), 5, 16)], [], 0, target, 0x10000,
                             entry_abi=1, explicit_stacks=False)
        (self.folder / f"{stem}.wlm").write_bytes(data)
        doc = build_manifest(package_id=pid, feature_id=f"org.test.{pid}", byte_size=len(data),
                             sha256=hashlib.sha256(data).hexdigest(), required_capabilities=0x10000)
        doc.update(card_stem=stem, always_keep=stem == "zed", name_en="Fallback",
                   switch={"id": f"gate_{stem}", "default": False},
                   menus={"extensions_switch": {"place": "cat_assist", "control": "toggle"}},
                   menu={"id": "native.row", "place": "native_setup", "order": -4,
                         "title_zh": "构图辅助", "help_zh": "打开辅助", "help_en": "Show guide"})
        path = self.folder / f"{stem}.manifest.json"
        path.write_text(json.dumps(doc), encoding="utf-8")
        return path, doc

    def pack(self, *args, fail=False):
        result = subprocess.run([sys.executable, "-B", str(ROOT / "tools/make-boot-package.py"),
                                 "--dir", str(self.folder), "--port", str(self.port), *args],
                                capture_output=True, text=True)
        if fail:
            self.assertNotEqual(result.returncode, 0)
            self.assertNotIn("Traceback", result.stderr)
            self.assertEqual(self.out.read_bytes(), b"previous")
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
            return self.out.read_bytes()

    def test_front_directory_follows_table_order_and_payload_alignment(self):
        self.module("a", "a")
        self.module("zed", "long_plugin")
        raw = self.pack("--static-gates", "--first", "zed")
        self.assertEqual(raw[:8], b"FXBPKG02")
        self.assertEqual(struct.unpack_from("<8I", raw, 8), (2, 128, 2, 128, 256, len(raw), 4, 0))
        self.assertEqual(raw[40:72], self.identity)
        self.assertEqual(raw[104:128], struct.pack("<12xII4x", 384, 792))
        self.assertEqual(raw[72:104], hashlib.sha256(raw[128:1176]).digest())
        self.assertEqual(raw[384:408], struct.pack("<8s4I", b"FXMC02", 2, 2, 0, zlib.crc32(raw[408:1176])))
        offset = 1176
        for i, (stem, pid, flags) in enumerate((("zed", "long_plugin", 3), ("a", "a", 1))):
            data = (self.folder / f"{stem}.wlm").read_bytes()
            entry = struct.pack("<32sII24x32s32x", stem.encode(), offset, len(data), hashlib.sha256(data).digest())
            self.assertEqual(raw[128+i*128:256+i*128], entry)
            row = struct.pack("<16s32s32sIiI48s48s96s96s4x", stem.encode(), f"org.test.{pid}".encode(),
                              f"gate_{stem}".encode(), 18, -4, flags,
                              *(t.encode("utf-16-le") for t in ("构图辅助", "Fallback", "打开辅助", "Show guide")))
            self.assertEqual(raw[408+i*384:792+i*384], row)
            padded = data + bytes(-len(data) % 4)
            self.assertEqual(raw[offset:offset+len(padded)], padded)
            offset += len(padded)
        self.assertEqual(len(raw), offset)

    def test_reject_mismatches_and_invalid_toggles_before_replacing_output(self):
        self.out.write_bytes(b"previous")
        path, doc = self.module("zed", "long_plugin")
        for bad in ({"file": "other.wlm"}, {"package_id": "other"}, {"card_stem": "wrong"},
                    {"feature_id": ""}, {"bytes": 999}, {"sha256": "0" * 64}, {"portable": False},
                    {"entry_abi": 2}, {"target": "z63-c201"}, {"always_keep": 1},
                    {"menu": {**doc["menu"], "help_zh": "字" * 31}},
                    {"switch": {**doc["switch"], "default": 0}}, {"switch": {**doc["switch"], "card_stem": "other"}},
                    {"switch": {"id": "bad\0id", "default": False}}, {"menus": {"extensions_switch": None}},
                    {"menus": {"extensions_switch": {"control": "status", "place": "cat_photo"}}},
                    {"menus": {"extensions_switch": {"control": "toggle", "place": "native_setup"}}}):
            with self.subTest(bad=bad):
                path.write_text(json.dumps({**doc, **bad}), encoding="utf-8")
                self.pack("--static-gates", fail=True)
        path.unlink()
        self.pack("--static-gates", fail=True)
        self.module("zed", "long_plugin", target=self.identity)
        self.pack("--static-gates", fail=True)

    def test_reject_duplicate_ids_and_incompatible_options(self):
        self.out.write_bytes(b"previous")
        path, first = self.module("a", "a")
        extra = self.folder / "stale.manifest.json"
        extra.write_bytes(path.read_bytes())
        self.pack("--static-gates", fail=True)
        extra.unlink()
        path, second = self.module("zed", "long_plugin")
        for args in (("--exclude", "a"), ("--no-menu-cache",), ("--mtime-kind", "unix"),
                     ("--identity", "aa" * 32)):
            self.pack("--static-gates", *args, fail=True)
        for keys in (("feature_id",), ("switch",), ("package_id", "file")):
            path.write_text(json.dumps({**second, **{k: first[k] for k in keys}}), encoding="utf-8")
            self.pack("--static-gates", fail=True)

    def test_static_deployment_includes_status_page_sound_and_initial_fn3_config(self):
        self.module("burstc40", "burst_c40")
        self.module("shutter", "shutter")
        self.module("fn3", "fn3")
        stage = self.folder / "PLUGINS"
        stage.mkdir()
        for path in self.folder.glob("*.*"):
            if path.name != "port.bin":
                path.rename(stage / path.name)
        self.out = self.folder / "FENESTRA" / "BOOTPKG.BIN"
        self.out.parent.mkdir()
        self.out.write_bytes(b"previous")
        args = ("--static-gates", "--dir", str(stage), "--out", str(self.out))
        self.pack(*args, fail=True)  # Don't publish a package missing the default sound.
        wav = Path("SHUTTER_SOUND/HAJIMI.WAV")
        (self.folder / wav).parent.mkdir()
        (self.folder / wav).write_bytes(b"sample")
        raw = self.pack(*args)
        self.assertEqual(struct.unpack_from("<I", raw, 16)[0], 3)
        sound = self.out.parent / wav
        config = self.out.parent / "FN3.CFG"
        self.assertEqual(sound.read_bytes(), b"sample")
        self.assertEqual(config.read_bytes(), b"0")
        sound.write_bytes(b"custom")
        config.write_bytes(b"assigned")
        self.pack(*args)
        self.assertEqual(sound.read_bytes(), b"custom")
        self.assertEqual(config.read_bytes(), b"assigned")

    def test_legacy_keeps_trailing_cache_and_optional_manifests(self):
        path, _ = self.module("zed", "long_plugin")
        raw = self.pack()
        self.assertEqual(raw[:8], b"FXBPKG01")
        self.assertEqual(raw[72:104], hashlib.sha256(raw[128:]).digest())
        self.assertEqual(raw[-408:-400], b"FXMC01\0\0")
        self.assertEqual(struct.unpack_from("<I", raw, 160), (256,))
        path.unlink()
        self.assertEqual(self.pack()[116:124], bytes(8))
