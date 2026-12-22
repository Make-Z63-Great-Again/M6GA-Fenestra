#!/usr/bin/env python3
from __future__ import annotations
import argparse, json, re, struct, sys
from pathlib import Path

def hif_cmap(path: Path) -> set[int]:
    data = path.read_bytes()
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
    hif = args.hif or args.package / "FONTS" / "ZH_CN.HIF"
    cmap = hif_cmap(hif)
    errors = []
    menus = [
        args.source / "src/platform/z63_c201/menu.c",
        args.source / "src/platform/z63_c201/sdk_services/z63_menu_text.c",
    ]
    source_text = "\n".join(menu.read_text(encoding="utf8") for menu in menus)
    main_rows = re.search(r"main_entries\[\] = \{(.*?)\n    \};", source_text, re.S)
    main_help = re.search(r"static const uint16_t main_help\[\d+u\] = \{(.*?)\n    \};",
                          source_text, re.S)
    if not main_rows or not main_help:
        errors.append("main menu row/help tables are missing")
    elif main_rows.group(1).count("{") != main_help.group(1).count("MAIN_HELP_TEXT_BASE"):
        errors.append("main menu rows and help entries are out of sync")
    if "id == (int32_t)THERMAL_SWITCH_TEXT" not in source_text:
        errors.append("thermal menu row has no text resolver")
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
    catalog_path = args.source / "core/extension_gate/z63_feature_catalog.c"
    for match in re.finditer(r'Z63_FEATURE_[A-Z0-9_]+,\s*"([^"]+)".*?Z63_EXT_KIND_[A-Z0-9_]+,\s*([^,]+)', catalog_path.read_text(encoding="utf8"), re.S):
        if "Z63_EXT_FLAG_HIDDEN" not in match.group(2): catalog.append(match.group(1))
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
