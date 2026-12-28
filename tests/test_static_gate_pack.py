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

    def module(self, stem, pid, *, target=PORTABLE_IDENTITY, trigger=None, caps=0x10000):
        code = b"test" + stem.encode()
        data = _emit_package([(0, code, len(code), 5, 16)], [], 0, target, caps,
                             entry_abi=1, explicit_stacks=False)
        (self.folder / f"{stem}.wlm").write_bytes(data)
        doc = build_manifest(package_id=pid, feature_id=f"org.test.{pid}", byte_size=len(data),
                             sha256=hashlib.sha256(data).hexdigest(), required_capabilities=caps)
        doc.update(card_stem=stem, always_keep=stem == "zed", name_en="Fallback",
                   switch={"id": f"gate_{stem}", "default": False},
                   menus={"extensions_switch": {"place": "cat_assist", "control": "toggle"}},
                   menu={"id": "native.row", "place": "native_setup", "order": -4,
                         "title_zh": "构图辅助", "help_zh": "打开辅助", "help_en": "Show guide"})
        if trigger is not None:
            doc["lifecycle"] = {"mode": "on_demand", "triggers": [trigger]}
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
            return result.stderr
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
            return self.out.read_bytes()

    def test_font_digest_is_in_directory_and_payload_follows_modules(self):
        self.module("a", "a")
        font = self.folder / "ZH_CN.HIF"
        font.write_bytes(b"hif\x01" + bytes(92))
        raw = self.pack("--static-gates", "--font", str(font))
        end = 128 + 128 + 408
        self.assertEqual(struct.unpack_from("<I", raw, 32)[0], 12)
        self.assertEqual(struct.unpack_from("<I", raw, 124)[0], 96)
        self.assertEqual(raw[-96:], font.read_bytes())
        self.assertEqual(raw[end:end+32], hashlib.sha256(raw[-96:]).digest())
        self.assertEqual(raw[72:104], hashlib.sha256(raw[128:end+32]).digest())
        self.assertEqual(struct.unpack_from("<I", raw, 160)[0], end+32)
        self.out.write_bytes(b"previous")
        self.pack("--font", str(font), fail=True)
        font.write_bytes(b"broken")
        self.pack("--static-gates", "--font", str(font), fail=True)

    def port_report(self):
        catalog = dict(switches={"vidrate": "vidrate", "afoverly": "af_subject_overlay"},
                       reserved=["card_write", "burst_c40"], portable_slots=10, portable_caps=0x710000,
                       portable_bindings=["camera.events", "z63.menu"], places=0x1ffffe,
                       bindings={"camera.events": 1, "camera.video.quality": 2, "z63.menu": 1},
                       binding_caps=dict.fromkeys(("camera.events", "camera.video.quality", "z63.menu"), 0x200000),
                       menu3={"ops_mask": 0x3fff, "key_mask": 0x22})
        report = self.folder / "build.json"
        report.write_text(json.dumps(dict(target="z63-c201", port_version="v0.4.0-alpha.5",
                                          port_sha256=hashlib.sha256(self.port.read_bytes()).hexdigest(),
                                          plugin_catalog=catalog)), encoding="utf-8")
        return ("--static-gates", "--port-report", str(report))

    def ordinary(self, stem, pid, caps=0x310000):
        path, doc = self.module(stem, pid, caps=caps)
        doc.update(feature_id="org.m6ga." + pid, switch=dict(id=pid, default=False), always_keep=False)
        path.write_text(json.dumps(doc), encoding="utf-8")
        return path, doc

    def test_automatic_catalog_and_legacy_report(self):
        self.port = self.folder / "FENESTRA/PORTS/P_TEST.BIN"
        self.port.parent.mkdir(parents=True)
        self.port.write_bytes((self.folder / "port.bin").read_bytes())
        args = self.port_report()
        report = Path(args[-1])
        data = json.loads(report.read_text(encoding="utf-8"))
        self.module("a", "a")  # Legacy identity is only packable without a linked policy.
        self.out.write_bytes(b"previous")
        self.assertIn("ordinary plugin identity", self.pack("--static-gates", fail=True))
        del data["plugin_catalog"]
        report.write_text(json.dumps(data), encoding="utf-8")
        self.assertIn("plugin_catalog", self.pack(*args, fail=True))
        self.assertEqual(self.pack("--static-gates")[:8], b"FXBPKG02")
        self.out.write_bytes(b"previous")
        self.port.write_bytes(self.port.read_bytes() + b"changed")
        self.assertIn("Port SHA-256", self.pack("--static-gates", fail=True))

    def test_service_open_needs_binding_capability(self):
        args = self.port_report()
        report = Path(args[-1])
        data = json.loads(report.read_text(encoding="utf-8"))
        data["plugin_catalog"]["binding_caps"]["camera.events"] = 0x10000
        report.write_text(json.dumps(data), encoding="utf-8")
        path, doc = self.ordinary("observer", "observer", 0x10000)
        doc["requires"] = [dict(service="camera.events")]
        path.write_text(json.dumps(doc), encoding="utf-8")
        self.out.write_bytes(b"previous")
        self.assertIn("insufficient capabilities", self.pack(*args, fail=True))

    def test_report_matches_port_and_rejects_incompatible_wlm_before_publish(self):
        args = self.port_report()
        path, doc = self.ordinary("event", "event_watch")
        doc["requires"] = [dict(service="camera.events", version=1),
                           dict(service="z63.menu", version=1, menu3=dict(ops_mask=0x2000, key_mask=0x20)),
                           dict(service="missing", version=9, optional=True)]
        path.write_text(json.dumps(doc), encoding="utf-8")
        raw = self.pack(*args)
        self.assertEqual(struct.unpack_from("<I", raw, 280 + 88)[0], 1)
        self.out.write_bytes(b"previous")
        self.assertIn("--port-report", self.pack("--static-gates", fail=True))
        for bad in (dict(service="missing"), dict(service="camera.events", version=2),
                    dict(service="camera.events", version=True), dict(service="camera.video.quality", version=2),
                    dict(service="z63.menu", menu3={"key_mask": 4}), dict(service="z63.menu", menu3={"typo": 0})):
            with self.subTest(requirement=bad):
                path.write_text(json.dumps(dict(doc, requires=[bad])), encoding="utf-8")
                self.pack(*args, fail=True)
        for change in (dict(always_keep=True), dict(min_port_version="v0.4.0-alpha.6"),
                       dict(feature_id="org.m6ga.wrong"), dict(switch=dict(id="other", default=False)),
                       dict(menus=dict(doc["menus"], native_menus=[dict(place="native_page:0:0x0044")])),
                       dict(menus={"extensions_switch": dict(place="cat_debug", control="toggle")})):
            path.write_text(json.dumps(dict(doc, **change)), encoding="utf-8")
            self.pack(*args, fail=True)
        self.ordinary("event", "event_watch", 0x350000)
        self.assertIn("capabilities", self.pack(*args, fail=True))
        self.port.write_bytes(self.port.read_bytes() + b"changed")
        self.assertIn("Port SHA-256", self.pack(*args, fail=True))

    def test_catalog_limits_and_identity_collisions(self):
        args = self.port_report()
        self.ordinary("watch", "observer")
        self.out.write_bytes(b"previous")
        for pid in ("watch", "af_subject_overlay", "afoverly", "card_write", "dev_mode", "noise_filter",
                    "burstc40", "x" * 23):
            with self.subTest(pid=pid):
                self.ordinary("test", pid)
                self.pack(*args, fail=True)
        self.ordinary("test", "x" * 22)
        for i in range(8):
            self.ordinary(f"w{i}", f"w{i}")
        self.assertEqual(struct.unpack_from("<I", self.pack(*args), 16)[0], 10)
        self.ordinary("extra", "extra")
        self.out.write_bytes(b"previous")
        self.assertIn("too many ordinary", self.pack(*args, fail=True))

    def test_reviewed_service_requires_exact_nonzero_version(self):
        args = self.port_report()
        path, doc = self.ordinary("vidrate", "vidrate", 0x370000)
        for version in (0, 2, 1):
            doc["requires"] = [dict(service="camera.video.quality", version=version)]
            path.write_text(json.dumps(doc), encoding="utf-8")
            self.out.write_bytes(b"previous")
            self.pack(*args, fail=version == 1)
        self.ordinary("vidrate", "other")
        self.assertIn("identity", self.pack(*args, fail=True))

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

    def test_only_explicit_static_on_demand_encodes_triggers(self):
        base = self.folder
        self.folder = base / "PLUGINS"
        self.folder.mkdir()
        self.out = base / "BOOTPKG.BIN"
        wav = base / "SHUTTER_SOUND" / "HAJIMI.WAV"
        wav.parent.mkdir()
        wav.write_bytes(b"sample")
        self.module("a", "a")
        scenes = {
            "photlook": "photo_look", "phottool": "photo_tools", "photenh": "photo_enhance",
            "rawprec": "raw_precapture", "videocol": "video_color_lut", "vidrate": "vidrate",
            "recfx": "recfx", "gyroside": "gyro_sidecar", "opengate": "opengate", "desq": "desqueeze",
            "nrawtier": "nraw_tier", "r3d_ne": "r3d_ne", "nlog_nr": "nlog_nr", "vorient": "vorient",
            "compose": "compose", "afoverly": "af_overlay", "guide": "guide", "shutter": "shutter",
            "facereg": "facereg", "aimodels": "ai_model_switch",
        }
        for stem, pid in (("gridunlk", "grid_unlock"), ("langsw", "lang_switch"),
                          ("hlrange", "hlrange"), ("theme", "theme")):
            self.module(stem, pid)
        self.module("pixshift", "pixel_shift", trigger="native_menu")
        self.module("dbgbrdg", "debug_bridge", trigger="dev_usb")
        for stem, pid in scenes.items():
            self.module(stem, pid, trigger="scene")
        for args, pixel, debug, scene in (
            ((), 0, 0, 0),
            (("--static-gates",), 0, 0, 0),
            (("--static-gates", "--on-demand"), 1, 2, 0),
            (("--static-gates", "--on-demand", "--tiered"), 3, 4, 5),
        ):
            raw = self.pack(*args, "--out", str(self.out))
            start, size = struct.unpack_from("<II", raw, 116)
            rows = raw[start+24:start+size]
            self.assertEqual(struct.unpack_from("<I", raw, start+20)[0], zlib.crc32(rows))
            codes = {name.rstrip(bytes(1)).decode(): code for name, code in struct.iter_unpack("<16s364xI", rows)}
            expected = dict.fromkeys(("a", "gridunlk", "langsw", "hlrange", "theme"), 0)
            expected.update(dict.fromkeys(scenes, scene))
            expected.update(pixshift=pixel, dbgbrdg=debug)
            self.assertEqual(codes, expected, args)
            if args:
                self.assertEqual(raw[72:104], hashlib.sha256(raw[128:start+size]).digest())

    def test_tiered_font_keeps_trigger_directory_and_wlm_bytes(self):
        self.module("guide", "guide", trigger="scene")
        args = ("--static-gates", "--on-demand", "--tiered")
        base = self.pack(*args)
        font = self.folder / "ZH_CN.HIF"
        font.write_bytes(b"hif\x01" + bytes(92))
        packed = self.pack(*args, "--font", str(font))
        start, size, length = struct.unpack_from("<III", packed, 116)
        end = start + size
        self.assertEqual(packed[start:end], base[start:end])
        self.assertEqual(struct.unpack_from("<I", packed, end-4)[0], 5)
        self.assertEqual(packed[end:end+32], hashlib.sha256(font.read_bytes()).digest())
        self.assertEqual(packed[end+32:-length], base[end:])
        self.assertEqual(packed[-length:], font.read_bytes())

    def test_tiered_requires_both_flags_and_matching_declarations(self):
        args = ("--static-gates", "--on-demand", "--tiered")
        path, doc = self.module("guide", "guide")
        self.pack("--static-gates", "--on-demand")  # Pre-tiered manifest without lifecycle.
        self.out.write_bytes(b"previous")
        self.assertIn("missing lifecycle for guide", self.pack(*args, fail=True))
        scene = {"mode": "on_demand", "triggers": ["scene"]}
        path.write_text(json.dumps(dict(doc, lifecycle=scene)), encoding="utf-8")
        for flags in ((), ("--static-gates",), ("--on-demand",)):
            self.assertIn("--tiered requires", self.pack(*flags, "--tiered", fail=True))
        for value in (None, dict(scene, mode="boot_oneshot"), dict(scene, idle=0),
                      dict(scene, triggers=["native_menu"]), dict(scene, triggers=["scene", "dev_usb"])):
            with self.subTest(value=value):
                path.write_text(json.dumps(dict(doc, lifecycle=value)), encoding="utf-8")
                self.assertIn("invalid lifecycle for guide", self.pack(*args, fail=True))
        path.unlink()
        self.assertIn("guide.manifest.json", self.pack(*args, fail=True))
        for pid in ("other", "theme", "pixel_shift", "debug_bridge"):
            self.module("guide", pid, trigger="scene")
            self.assertIn(f"lifecycle for {pid}", self.pack(*args, fail=True))

    def test_reject_invalid_lifecycle_before_replacing_output(self):
        self.out.write_bytes(b"previous")
        self.pack("--on-demand", fail=True)
        valid = {"mode": "on_demand", "triggers": ["native_menu"]}
        path, doc = self.module("pixshift", "pixel_shift")
        self.pack("--static-gates", "--on-demand", fail=True)
        for value in (None, {}, dict(valid, mode="once"), dict(valid, idle=0),
                      dict(valid, triggers=["dev_usb"]), dict(valid, triggers="native_menu"),
                      dict(valid, triggers=["native_menu", "native_menu"])):
            with self.subTest(value=value):
                path.write_text(json.dumps(dict(doc, lifecycle=value)), encoding="utf-8")
                self.pack("--static-gates", "--on-demand", fail=True)
        path, doc = self.module("pixshift", "other")
        path.write_text(json.dumps(dict(doc, lifecycle=valid)), encoding="utf-8")
        self.pack("--static-gates", "--on-demand", fail=True)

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

    def test_static_deployment_includes_sound_and_initial_fn3_config(self):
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
        self.assertEqual(struct.unpack_from("<I", raw, 16)[0], 2)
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
