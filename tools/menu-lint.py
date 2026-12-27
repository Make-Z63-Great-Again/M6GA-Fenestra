#!/usr/bin/env python3
from __future__ import annotations
import argparse, hashlib, json, re, struct, sys
from pathlib import Path

def package_font(package: Path) -> bytes:
    path = package / "BOOTPKG.BIN"
    if path.is_file():
        data = path.read_bytes()
        if len(data) >= 128 and data[:8] == b"FXBPKG01" and data[32] & 8:
            size = struct.unpack_from("<I", data, 124)[0]
            font = data[-32-size:-32]
            if (not 52 <= size <= len(data) - 160 or struct.unpack_from("<I", data, 28)[0] != len(data)
                    or hashlib.sha256(font).digest() != data[-32:]):
                raise ValueError(f"{path}: invalid font trailer")
            return font
    return (package / "FONTS" / "ZH_CN.HIF").read_bytes()

def hif_cmap(path: Path) -> set[int]:
    data = package_font(path) if path.is_dir() else path.read_bytes()
    if data[:4] != b"hif\x01": raise ValueError(f"{path}: invalid HIF")
    flags = data[7]
    cmap = struct.unpack_from("<I", data, 0x28)[0]
    cmap += 0x10 if flags & 6 else 0
    count = struct.unpack_from("<H", data, cmap)[0]
    result = set()
    for index in range(count):
        cp, _gid, span = struct.unpack_from("<HHH", data, cmap + 2 + index * 6)
        result.update(range(cp, cp + span))
    return result

def literals(path: Path):
    text = path.read_text(encoding="utf-8")
    for match in re.finditer(r'u"((?:[^"\\]|\\.)*)"', text):
        value = re.sub(r'\\u([0-9a-fA-F]{4})', lambda item: chr(int(item.group(1), 16)), match.group(1))
        value = value.replace(r'\"', '"').replace(r'\\', '\\')
        yield value, text[:match.start()].count("\n") + 1

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--hif", type=Path)
    parser.add_argument("--max-px", type=int, default=936)
    args = parser.parse_args()
    hif = args.hif or args.package
    cmap = hif_cmap(hif)
    errors = []
    menus = [
        args.source / "src/platform/z63_c201/z63_menu_text.c",
        args.source / "src/platform/z63_c201/z63_menu_ui.c",
    ]
    missing_files = [str(m) for m in menus if not m.is_file()]
    if missing_files:
        errors.append("missing menu source files: " + ", ".join(missing_files))
        menus = [m for m in menus if m.is_file()]
    source_text = "\n".join(menu.read_text(encoding="utf8") for menu in menus)
    if "Z63_PAGE_CAT_OTHER" not in source_text or "Z63_PAGE_CAT_DEBUG" not in source_text:
        errors.append("Z63 6-category menu pages are incomplete")
    string_count = 0
    for menu in menus:
        for value, line in literals(menu):
            string_count += 1
            if not value: continue
            missing = sorted({char for char in value if ord(char) > 127 and ord(char) not in cmap})
            if missing: errors.append(f"{menu}:{line}: missing glyphs {''.join(missing)!r}")
            if len(value) <= 16:
                units = sum(1024 if ord(char) < 128 else 2048 for char in value)
                if units * 58 / 2048 > args.max_px: errors.append(f"{menu}:{line}: width {units * 58 / 2048:.1f}px > {args.max_px}px: {value}")
            elif len(value) > 48:
                errors.append(f"{menu}:{line}: help text length {len(value)} > 32: {value}")
    catalog = []
    catalog_path = args.source / "src/platform/z63_c201/z63_ext_gate.c"
    if catalog_path.is_file():
        for match in re.finditer(r'\{\s*Z63_FEATURE_[A-Z0-9_]+\s*,\s*\d+u\s*,\s*"([^"]+)"\s*\}', catalog_path.read_text(encoding="utf8")):
            catalog.append(match.group(1))
    else:
        errors.append(f"missing catalog source: {catalog_path}")
    manifests = []
    self_declared = set()
    for path in sorted(args.package.glob("*.manifest.json")):
        item = json.loads(path.read_text(encoding="utf8")); switch = item.get("switch", {})
        ident = switch.get("id") or item.get("package_id")
        if ident: manifests.append(ident)
        # z63.menu v2 plugins declare their own rows and are not in the Port catalog.
        if any(r.get("service") == "z63.menu" for r in item.get("requires", []) if isinstance(r, dict)):
            self_declared.add(ident)
        for key in ("name_zh", "description"):
            missing = sorted({char for char in switch.get(key, "") if ord(char) > 127 and ord(char) not in cmap})
            if missing: errors.append(f"{path}:{key}: missing glyphs {''.join(missing)!r}")
    extra = set(manifests) - set(catalog) - self_declared
    if extra: errors.append("manifest IDs absent from catalog: " + ", ".join(sorted(extra)))
    print(f"menu-lint: {string_count} source strings, {len(manifests)} manifests, {len(cmap)} HIF codepoints")
    for error in errors: print("ERROR", error, file=sys.stderr)
    if errors: return 1
    print("menu-lint: PASS")
    return 0

if __name__ == "__main__": raise SystemExit(main())
