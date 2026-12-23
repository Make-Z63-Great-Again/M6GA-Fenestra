"""Host regressions for the generic plugin hook manifest (m6ga.hooks/v1)."""
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_hook_manifest as hooks  # noqa: E402

BASE = 0x40160000


def b(word):
    return struct.pack("<I", word)


class FakeImage:
    """A tiny image with two BL sites and one tail-B site."""

    def __init__(self):
        self.data = bytearray(0x2000)
        # 0x1000: bl +0x40 -> 0x1040 ; 0x1004: b +0x40 -> 0x1044 ; 0x1008: bl +0x40 -> 0x1048
        self.data[0x1000:0x1004] = b(0x94000010)
        self.data[0x1004:0x1008] = b(0x14000010)
        self.data[0x1008:0x100C] = b(0x94000010)


def manifest(owner, routes, stock=None):
    return {"schema": "m6ga.hooks/v1", "owner": owner, "routes": routes,
            "stock": stock or {}}


class HookManifestTests(unittest.TestCase):
    def setUp(self):
        self.image = FakeImage()
        self.folder = tempfile.TemporaryDirectory(prefix="z63-hooks-", dir=ROOT / "build"
                                                  if (ROOT / "build").exists() else None)
        self.tmp = Path(self.folder.name)

    def tearDown(self):
        self.folder.cleanup()

    def write(self, name, document):
        path = self.tmp / name
        path.write_text(json.dumps(document), encoding="utf-8")
        return str(path)

    def test_routes_and_owner_index(self):
        path = self.write("a.json", manifest("alpha", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "handler": "fx_alpha_one"},
            {"site": 0x40161004, "before": 0x14000010, "target": 0x40161044,
             "kind": "tail", "handler": "fx_alpha_two"},
        ], {"fx_stock_one": "0x40161040"}))
        sections, owners, names, flags = hooks.read_manifests([path], self.image.data, BASE)
        self.assertEqual(names, ["alpha"])
        self.assertEqual(sections, [(None, [
            (0x40161000, 0x94000010, 1, "fx_alpha_one", False),
            (0x40161004, 0x14000010, 0, "fx_alpha_two", False),
        ])])
        self.assertEqual(owners, {0x40161000: "alpha", 0x40161004: "alpha"})
        self.assertEqual(flags, ["--defsym=fx_stock_one=0x40161040"])

    def test_after_section_is_preserved(self):
        path = self.write("a.json", manifest("alpha", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "handler": "fx_alpha_one"}]))
        document = json.loads(Path(path).read_text(encoding="utf-8"))
        document["after"] = "photo_log"
        Path(path).write_text(json.dumps(document), encoding="utf-8")
        sections, _owners, _names, _flags = hooks.read_manifests(
            [path], self.image.data, BASE)
        self.assertEqual(sections[0][0], "photo_log")
        bad = dict(document, after=5)
        Path(path).write_text(json.dumps(bad), encoding="utf-8")
        with self.assertRaises(hooks.ManifestError):
            hooks.read_manifests([path], self.image.data, BASE)

    def test_unplaced_section_is_refused(self):
        path = self.write("a.json", dict(manifest("alpha", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "handler": "fx_alpha_one"}]), after="no_such_section"))
        sections, _owners, _names, _flags = hooks.read_manifests(
            [path], self.image.data, BASE)
        with self.assertRaises(hooks.ManifestError) as caught:
            hooks.check_sections_placed(sections, [])
        self.assertIn("no_such_section", str(caught.exception))
        hooks.check_sections_placed(sections, ["no_such_section"])

    def test_conflict_refuses_second_owner(self):
        first = self.write("a.json", manifest("alpha", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "handler": "fx_alpha_one"}]))
        second = self.write("b.json", manifest("beta", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "handler": "fx_beta_one"}]))
        with self.assertRaises(hooks.HookConflict) as caught:
            hooks.read_manifests([first, second], self.image.data, BASE)
        self.assertIn("already owned by alpha", str(caught.exception))
        self.assertIn("beta is refused", str(caught.exception))

    def test_stock_symbol_conflict(self):
        first = self.write("a.json", manifest("alpha", [], {"fx_stock": "0x40161040"}))
        second = self.write("b.json", manifest("beta", [], {"fx_stock": "0x40161044"}))
        with self.assertRaises(hooks.HookConflict):
            hooks.read_manifests([first, second], self.image.data, BASE)

    def test_firmware_drift_refused(self):
        path = self.write("a.json", manifest("alpha", [
            {"site": "0x40161000", "before": "0x94000099", "target": "0x40161040",
             "handler": "fx_alpha_one"}]))
        with self.assertRaises(hooks.ManifestError) as caught:
            hooks.read_manifests([path], self.image.data, BASE)
        self.assertIn("firmware differs", str(caught.exception))

    def test_target_and_kind_must_match(self):
        wrong_target = self.write("t.json", manifest("alpha", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161044",
             "handler": "fx_alpha_one"}]))
        with self.assertRaises(hooks.ManifestError):
            hooks.read_manifests([wrong_target], self.image.data, BASE)
        wrong_kind = self.write("k.json", manifest("alpha", [
            {"site": "0x40161004", "before": "0x14000010", "target": "0x40161044",
             "kind": "call", "handler": "fx_alpha_two"}]))
        with self.assertRaises(hooks.ManifestError) as caught:
            hooks.read_manifests([wrong_kind], self.image.data, BASE)
        self.assertIn("not a stock BL", str(caught.exception))

    def test_shape_errors(self):
        bad_schema = self.write("s.json", {"schema": "m6ga.hooks/v2", "owner": "a", "routes": []})
        with self.assertRaises(hooks.ManifestError):
            hooks.load_manifest(Path(bad_schema).read_text(encoding="utf-8"), "s")
        no_owner = self.write("o.json", {"schema": "m6ga.hooks/v1", "routes": []})
        with self.assertRaises(hooks.ManifestError):
            hooks.load_manifest(Path(no_owner).read_text(encoding="utf-8"), "o")
        empty = self.write("e.json", manifest("a", []))
        with self.assertRaises(hooks.ManifestError):
            hooks.load_manifest(Path(empty).read_text(encoding="utf-8"), "e")
        bad_symbol = self.write("y.json", manifest("a", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "handler": "fx alpha"}]))
        with self.assertRaises(hooks.ManifestError):
            hooks.load_manifest(Path(bad_symbol).read_text(encoding="utf-8"), "y")
        unknown_kind = self.write("u.json", manifest("a", [
            {"site": "0x40161000", "before": "0x94000010", "target": "0x40161040",
             "kind": "irq", "handler": "fx_alpha_one"}]))
        with self.assertRaises(hooks.ManifestError):
            hooks.load_manifest(Path(unknown_kind).read_text(encoding="utf-8"), "u")

    def test_owner_rows_and_paths(self):
        # names[0] is the Port's own manifest, so the table has exactly one
        # "port" entry and index n is the nth manifest owner.
        rows = hooks.owner_rows(["port", "alpha", "beta"])
        self.assertEqual(rows.count('.asciz "port"'), 1)
        self.assertEqual(rows.count(".balign 16"), 3)
        self.assertLess(rows.index('.asciz "alpha"'), rows.index('.asciz "beta"'))
        self.assertEqual(hooks.manifest_paths(" a.json ;; b.json "), ["a.json", "b.json"])
        self.assertEqual(hooks.manifest_paths(""), [])

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL"),
                         "set FENESTRA_Z63_ORIGINAL to an unmodified C2.01 EG image")
    def test_port_manifests_against_stock_image(self):
        original = Path(os.environ["FENESTRA_Z63_ORIGINAL"]).read_bytes()
        raw_out = os.environ.get("FENESTRA_HOOK_MANIFEST_DIR", "")
        out = Path(raw_out) if raw_out else None
        has_out = out is not None and out.is_dir()
        paths = [str(ROOT / "host" / "z63_port_hooks.json")]
        if has_out:
            paths += [str(out / "af_overlay.hooks.json"), str(out / "wav_shutter.hooks.json")]
        sections, owners, names, flags = hooks.read_manifests(paths, original, BASE)
        routes = [row for _after, rows in sections for row in rows]
        self.assertEqual(names[0], "port")
        self.assertEqual(len(routes), 3 if has_out else 0)
        if has_out:
            self.assertEqual(sum(1 for o in owners.values() if o == "af_overlay"), 2)
            self.assertEqual(sum(1 for o in owners.values() if o == "wav_shutter"), 1)
            self.assertEqual({after for after, _rows in sections},
                             {"item51_runtime", "raw_precapture"})


if __name__ == "__main__":
    unittest.main()
