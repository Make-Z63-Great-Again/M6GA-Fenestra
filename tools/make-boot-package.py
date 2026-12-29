"""Build the Fenestra boot package from byte-exact .wlm files.

The default FXBPKG01 cache keeps its optional trailing menu. --static-gates
requires matching <stem>.manifest.json files and an application identity.
It writes FXBPKG02 with a front FXMC02 directory for selective loading.

Usage: python -B tools/make-boot-package.py --dir <FENESTRA dir> [--first a,b]
       [--identity <64-hex> | --port <P_*.BIN> [--port-report <build.json>]]
       [--static-gates [--font <ZH_CN.HIF>] [--on-demand [--tiered]]]
"""
import argparse
import hashlib
import json
import re
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))

MAGIC = b"FXBPKG01"
MENU_MAGIC = b"FXMC01\x00\x00"
MENU_VERSION = 1
MENU_HEADER = 24
MENU_ENTRY = 384
HEADER = 128
ENTRY = 128
NAME = 32
FLAG_MTIME = 1
FLAG_MENU_CACHE = 4
FLAG_FONT = 8
MENU_FLAG_HAS_MENU = 1
MENU_FLAG_ALWAYS_KEEP = 2
MTIME_NONE = 0
MTIME_UNIX_S = 1
MTIME_FAT_DOS = 2
NAME_OK = set("abcdefghijklmnopqrstuvwxyz0123456789_-.")

# Trigger name, original on-demand code, tiered code. The Port decides when
# each reviewed scene can safely defer loading and otherwise starts it early.
LIFECYCLE = {
    "pixel_shift": ("native_menu", 1, 3),
    "debug_bridge": ("dev_usb", 2, 4),
    **dict.fromkeys((
        "photo_look", "photo_tools", "photo_enhance", "raw_precapture",
        "video_color_lut", "vidrate", "recfx", "gyro_sidecar", "opengate", "desqueeze",
        "nraw_tier", "r3d_ne", "nlog_nr", "vorient", "compose", "af_overlay",
        "guide", "shutter", "facereg", "ai_model_switch",
    ), ("scene", 0, 5)),
}

PLACE_MAP = {
    "cat_photo": 1, "photo": 1,
    "cat_video": 2, "video": 2,
    "cat_focus": 3, "focus": 3,
    "cat_system": 4, "system": 4,
    "own_page": 5,
    "native_setup": 6, "setup": 6,
    "native_video_nraw": 7,
    "native_video_extra": 8,
    "native_video_file": 9,
    "native_video_tone": 10,
    "native_monitor_assist": 11,
    "native_sound_row": 13,
    "native_photo_image": 14, "native_photo_area": 15, "native_photo_tone": 16, "native_af_row": 17,
    "cat_assist": 18, "assist": 18,
    "cat_debug": 19, "debug": 19,
    "cat_other": 20, "other": 20,
}


def _enc_ascii(text, size):
    raw = (text or "").encode("ascii", errors="strict")
    if len(raw) >= size:
        raise ValueError(f"ascii field too long ({len(raw)} >= {size}): {text!r}")
    return raw.ljust(size, b"\x00")


def _enc_u16(text, units):
    raw = (text or "").encode("utf-16-le")
    max_bytes = (units - 1) * 2
    if len(raw) > max_bytes:
        raw = raw[:max_bytes]
    return raw.ljust(units * 2, b"\x00")


def build_menu_cache(entries, *, static_gates=False):
    """Encode manifest rows in caller order, with a shared FXMC01/02 layout.

    Each entry dict: {mod_id, feature_id, always_keep?, menu?: {id, place, order,
    title_zh, title_en, help_zh?, help_en?}}.
    """
    if len(entries) > 64:
        raise ValueError("too many menu cache entries (limit 64)")
    body = bytearray()
    for e in entries:
        mod_id = str(e["mod_id"]).lower()
        feature_id = str(e.get("feature_id") or "")
        menu = e.get("menu")
        flags = MENU_FLAG_ALWAYS_KEEP if e.get("always_keep") else 0
        row_id = ""
        place = 0
        order = 0
        title_zh = title_en = help_zh = help_en = ""
        if isinstance(menu, dict) and menu.get("id") and menu.get("place"):
            raw_place = menu["place"]
            if isinstance(raw_place, int):
                place = raw_place
            else:
                place = PLACE_MAP.get(str(raw_place).lower(), 0)
            if place:
                flags |= MENU_FLAG_HAS_MENU
                row_id = str(menu["id"])
                order = int(menu.get("order", 0))
                title_zh = str(menu.get("title_zh") or "")
                title_en = str(menu.get("title_en") or title_zh)
                help_zh = str(menu.get("help_zh") or "")
                help_en = str(menu.get("help_en") or "")
        rec = bytearray(MENU_ENTRY)
        rec[0:16] = _enc_ascii(mod_id, 16)
        rec[16:48] = _enc_ascii(feature_id, 32)
        rec[48:80] = _enc_ascii(row_id, 32)
        struct.pack_into("<IiI", rec, 80, place, order, flags)
        rec[92:140] = _enc_u16(title_zh, 24)
        rec[140:188] = _enc_u16(title_en, 24)
        rec[188:284] = _enc_u16(help_zh, 48)
        rec[284:380] = _enc_u16(help_en, 48)
        if static_gates:
            struct.pack_into("<I", rec, 380, e.get("trigger", 0))
        body += rec
    crc = zlib.crc32(body) & 0xFFFFFFFF
    magic, version = (b"FXMC02\0\0", 2) if static_gates else (MENU_MAGIC, MENU_VERSION)
    hdr = magic + struct.pack("<IIII", version, len(entries), 0, crc)
    return hdr + bytes(body)


def collect_menu_entries(directory, wlm_names):
    """Read *.manifest.json matching on-card .wlm files (even if excluded from payload)."""
    out = []
    for name in sorted(wlm_names):
        manifest_path = directory / f"{name}.manifest.json"
        if not manifest_path.is_file():
            continue
        try:
            doc = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
        except (OSError, json.JSONDecodeError):
            continue
        fid = doc.get("feature_id") or ""
        always_keep = bool(doc.get("always_keep", False))
        menu = doc.get("menu")
        if not fid and not menu and not always_keep:
            continue
        out.append({
            "mod_id": name,
            "feature_id": fid,
            "always_keep": always_keep,
            "menu": menu,
        })
    return out


def static_menu_entry(stem, doc, data, catalog, ordinary):
    from module_header import PORTABLE_IDENTITY, validate_package
    from module_manifest import validate_manifest

    meta = validate_manifest(doc)
    pid = meta["package_id"]
    if (meta["target"] != "portable" or doc.get("portable") is not True or doc.get("entry_abi") != 1
            or doc.get("kind", "portable") != "portable"):
        raise ValueError("expected a portable EL0 module")
    if meta["bytes"] != len(data) or meta["sha256"] != hashlib.sha256(data).hexdigest():
        raise ValueError("WLM size or SHA-256 mismatch")
    header = validate_package(data, PORTABLE_IDENTITY)
    if (header["required"], header["optional"]) != (meta["required_capabilities"], meta["optional_capabilities"]):
        raise ValueError("WLM capability mismatch")

    switch = doc.get("switch")
    menus = doc.get("menus")
    ext = menus.get("extensions_switch") if isinstance(menus, dict) else None
    if (pid == "burst_c40" or not isinstance(switch, dict) or switch.get("default") is not False
            or not isinstance(ext, dict) or ext.get("control") != "toggle"):
        raise ValueError("expected a default-off extensions toggle")
    if (doc.get("id", pid) != pid or doc.get("file") != f"{pid}.wlm"
            or doc.get("card_stem", switch.get("card_stem", pid)) != stem or switch.get("card_stem", stem) != stem):
        raise ValueError("package_id, file or card_stem mismatch")
    gate = switch.get("id")
    if not isinstance(gate, str) or not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,30}", gate):
        raise ValueError("invalid switch.id")
    place = ext.get("place")
    if isinstance(place, str):
        place = PLACE_MAP.get(place)
    if type(place) is not int or place not in (1, 2, 3, 4, 18, 19, 20):
        raise ValueError("invalid extensions_switch.place")
    menu = doc.get("menu")
    if not isinstance(menu, dict) or not isinstance(doc.get("always_keep", False), bool):
        raise ValueError("invalid menu or always_keep")
    order = menu.get("order", 0)
    if type(order) is not int or not -(1 << 31) <= order < (1 << 31):
        raise ValueError("invalid menu.order")
    row = dict(id=gate, place=place, order=order)
    for lang in ("zh", "en"):
        row[f"title_{lang}"] = menu.get(f"title_{lang}") or doc.get(f"name_{lang}")
        row[f"help_{lang}"] = menu.get(f"help_{lang}")
        for key, units in ((f"title_{lang}", 23), (f"help_{lang}", 30)):
            text = row[key]
            if (not isinstance(text, str) or not text.strip() or re.search(r"[\x00-\x1f]", text)
                    or len(text.encode("utf-16-le")) > 2 * units):
                raise ValueError(f"invalid menu.{key}")
    entry = dict(mod_id=stem, feature_id=meta["feature_id"], menu=row, always_keep=doc.get("always_keep", False))
    if catalog is not None:
        from z63_plugin_catalog import check_entry
        check_entry(catalog, doc, header, entry, ordinary, PLACE_MAP)
    elif any("version" in r or "menu3" in r for r in meta["requires"] if "service" in r):
        raise ValueError("service version or menu3 requirement needs --port and --port-report")
    return entry


def build_static_directory(directory, files, *, on_demand=False, tiered=False, catalog=None):
    if tiered and not on_demand:
        raise ValueError("--tiered requires --static-gates and --on-demand")
    expected = {f"{stem}.manifest.json" for stem, _ in files}
    for path in directory.iterdir():
        if path.name.lower().endswith(".manifest.json") and path.name not in expected:
            raise ValueError(f"unmatched or duplicate manifest: {path.name}")
    entries = []
    ordinary = []
    seen = set()
    for stem, data in files:
        if not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,7}", stem):
            raise ValueError(f"invalid FAT32 stem: {stem!r}")
        path = directory / f"{stem}.manifest.json"
        try:
            doc = json.loads(path.read_text(encoding="utf-8-sig"))
            entry = static_menu_entry(stem, doc, data, catalog, ordinary)
            pid = doc["package_id"]
            trigger, original_code, tiered_code = LIFECYCLE.get(pid, (None, 0, 0))
            code = tiered_code if tiered else original_code
            if "lifecycle" in doc:
                if trigger is None:
                    raise ValueError(f"unsupported lifecycle for {pid}")
                if doc["lifecycle"] != {"mode": "on_demand", "triggers": [trigger]}:
                    raise ValueError(f"invalid lifecycle for {pid}")
            elif on_demand and code:
                raise ValueError(f"missing lifecycle for {pid}")
            if on_demand:
                entry["trigger"] = code
                if catalog and ((code in (1, 3) and entry["menu"]["place"] != 1) or
                                (code in (2, 4) and entry["menu"]["place"] != 19)):
                    raise ValueError(f"wrong trigger category for {pid}")
        except (OSError, KeyError, TypeError, ValueError) as exc:
            raise ValueError(f"{path.name}: {exc}") from exc
        for field, value in (("package_id", doc["package_id"]), ("feature_id", entry["feature_id"]),
                             ("switch.id", entry["menu"]["id"])):
            if (field, value) in seen:
                raise ValueError(f"{path.name}: duplicate {field} {value}")
            seen.add((field, value))
        entries.append(entry)
    return build_menu_cache(entries, static_gates=True)


def identity_of(wlm):
    """Fallback target identity from a .wlm header (bytes 24..56)."""
    if len(wlm) < 56:
        raise ValueError("module smaller than header")
    return wlm[24:56]


def port_identity(port_path):
    """Read target application identity (bytes 16..48) from an FNP1 port binary."""
    data = Path(port_path).read_bytes()
    if len(data) < 48 or data[:4] != b"FNP1":
        raise ValueError(f"not a valid card port image: {port_path}")
    return data[16:48]


def build(files, identity=None, mtimes=None, mtime_kind=MTIME_NONE, menu_blob=None, *,
          static_dir=None, font=None, on_demand=False, tiered=False, catalog=None):
    """Return (bytes, identity). files: ordered [(name, data)].

    identity: 32-byte target firmware identity expected by the runtime platform
    (for portable modules this differs from wlm[24:56]). When omitted, requires
    all modules to share the same wlm[24:56].
    mtimes: optional dict {name: int} used only when mtime_kind != MTIME_NONE.
    menu_blob: optional FXMC01 bytes appended after payloads and covered by digest.
    static_dir: opt in to FXBPKG02, deriving FXMC02 from the staged manifests.
    """
    if not files:
        raise ValueError("no modules")
    if len(files) > 64:
        raise ValueError("too many modules (limit 64)")
    if mtime_kind not in (MTIME_NONE, MTIME_UNIX_S, MTIME_FAT_DOS):
        raise ValueError(f"unsupported mtime_kind: {mtime_kind}")
    static = static_dir is not None
    font_digest = b""
    if font is not None:
        if not static or not 52 <= len(font) <= 4 * 1024 * 1024 or font[:4] != b"hif\x01":
            raise ValueError("--font requires --static-gates and a valid HIF file")
        font_digest = hashlib.sha256(font).digest()
    if tiered and not (static and on_demand):
        raise ValueError("--tiered requires --static-gates and --on-demand")
    if on_demand and not static:
        raise ValueError("--on-demand requires --static-gates")
    if static:
        from module_header import PORTABLE_IDENTITY
        if identity is None or identity == PORTABLE_IDENTITY:
            raise ValueError("--static-gates needs an application identity via --port or --identity")
        if menu_blob is not None or mtimes is not None or mtime_kind != MTIME_NONE:
            raise ValueError("static gates cannot use a legacy menu or mtimes")
        menu_blob = build_static_directory(static_dir, files, on_demand=on_demand, tiered=tiered, catalog=catalog)
    if identity is None:
        identities = {identity_of(data) for _, data in files}
        if len(identities) != 1:
            raise ValueError("modules target different firmware identities")
        identity = identities.pop()
    else:
        identity = bytes(identity)
        if len(identity) != 32:
            raise ValueError("identity must be 32 bytes")
    table = b""
    payload = b""
    offset = HEADER + ENTRY * len(files)
    if static:
        offset += len(menu_blob) + len(font_digest)
    names = set()
    for name, data in files:
        if not name or len(name) >= NAME or not set(name) <= NAME_OK:
            raise ValueError(f"unsupported module name: {name!r}")
        if name in names:
            raise ValueError(f"duplicate module name: {name}")
        names.add(name)
        if not data:
            raise ValueError(f"empty module: {name}")
        flags = 0
        kind = MTIME_NONE
        mtime = 0
        if mtime_kind != MTIME_NONE and mtimes and name in mtimes and mtimes[name] > 0:
            flags = FLAG_MTIME
            kind = mtime_kind
            mtime = int(mtimes[name]) & 0xFFFFFFFFFFFFFFFF
        entry = name.encode("ascii").ljust(NAME, b"\0")
        entry += struct.pack("<IIIIQ", offset, len(data), flags, kind, mtime)
        entry += b"\0" * 8
        entry += hashlib.sha256(data).digest()
        entry = entry.ljust(ENTRY, b"\0")
        table += entry
        padded = data + b"\0" * (-len(data) % 4)
        payload += padded
        offset += len(padded)
    if menu_blob and len(menu_blob) < MENU_HEADER:
        raise ValueError("menu_blob too short")
    menu_bytes = len(menu_blob) if menu_blob else 0
    flags_hdr = FLAG_MENU_CACHE if menu_blob else 0
    if static:
        magic, version = b"FXBPKG02", 2
        menu_offset = HEADER + len(table)
        if font_digest:
            flags_hdr |= FLAG_FONT
        covered = table + menu_blob + font_digest
        body = covered + payload + (font or b"")
        if HEADER + len(body) > 4 * 1024 * 1024:
            raise ValueError("static package exceeds Port limit (4 MiB)")
    else:
        magic, version = MAGIC, 1
        menu_offset = HEADER + len(table) + len(payload) if menu_blob else 0
        covered = body = table + payload + (menu_blob or b"")
    header = magic
    header += struct.pack("<IIIIIIII", version, HEADER, len(files), ENTRY, len(table),
                          HEADER + len(body), flags_hdr, 0)
    header += identity + hashlib.sha256(covered).digest()
    header += struct.pack("<QIII", 0, 0, menu_offset, menu_bytes)
    header += struct.pack("<I", len(font) if font else 0)
    return header + body, identity


def order(names, first):
    """Deterministic order: `first` names lead, the rest sort by name."""
    lead = []
    for n in first:
        n = n.strip().lower()
        if n and n in names and n not in lead:
            lead.append(n)
    return lead + sorted(n for n in names if n not in lead)


def install_defaults(directory, dest, stems):
    # These files are opened separately by the plugins. Never reset existing user choices.
    defaults = {}
    if "shutter" in stems:
        wav = Path("SHUTSND/HAJIMI.WAV")
        if not (directory.parent / wav).is_file():
            wav = Path("SHUTTER_SOUND/HAJIMI.WAV")  # Staging trees from shutter < 0.3.2.
        defaults[wav] = directory.parent / wav
    if "fn3" in stems:
        defaults[Path("FN3.CFG")] = None
    for rel, source in defaults.items():
        target = dest / rel
        if target.is_symlink() or target.parent.resolve() != dest.resolve() / rel.parent:
            raise ValueError(f"invalid destination for {rel}")
        if target.is_file():
            continue
        if source and source.resolve() != directory.parent.resolve() / rel:
            raise ValueError(f"invalid source for {rel}")
        data = source.read_bytes() if source else b"0"
        target.parent.mkdir(exist_ok=True)
        with target.open("xb") as f:
            f.write(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--dir", required=True, type=Path, help="directory holding .wlm files (e.g. FENESTRA/PLUGINS)")
    parser.add_argument("--first", default="cfgmenu,dbgbrdg",
                        help="comma-separated module names loaded first")
    parser.add_argument("--identity", help="32-byte target firmware identity as 64 hex chars")
    parser.add_argument("--port", type=Path, help="card port binary (PORTS/P_*.BIN) supplying target identity")
    parser.add_argument("--port-report", type=Path, help="matching C2.01 build.json (auto-detected in a Port build)")
    parser.add_argument("--mtime-kind", choices=("none", "unix"), default="none",
                        help="optional mtime encoding (default none until target dirent encoding is confirmed)")
    parser.add_argument("--out", type=Path, help="output file (default <dir>/BOOTPKG.BIN)")
    parser.add_argument("--exclude", default="",
                        help="comma-separated module names omitted from payload (kept in menu cache)")
    parser.add_argument("--no-menu-cache", action="store_true",
                        help="omit FXMC01 menu declaration cache section")
    parser.add_argument("--static-gates", action="store_true",
                        help="build FXBPKG02 from portable WLMs and matching <stem>.manifest.json files")
    parser.add_argument("--font", type=Path, help="embed a Chinese HIF in a static gate package")
    parser.add_argument("--on-demand", action="store_true",
                        help="encode validated lifecycle triggers in FXMC02 (requires --static-gates)")
    parser.add_argument("--tiered", action="store_true",
                        help="encode reclaimable pilots and reviewed scenes (requires --static-gates --on-demand)")
    args = parser.parse_args()
    if args.port_report and not (args.static_gates and args.port):
        parser.error("--port-report requires --static-gates and --port")
    if args.tiered and not (args.static_gates and args.on_demand):
        parser.error("--tiered requires --static-gates and --on-demand")
    if args.on_demand and not args.static_gates:
        parser.error("--on-demand requires --static-gates")
    if args.static_gates and (args.exclude or args.no_menu_cache or args.mtime_kind != "none"):
        parser.error("--static-gates forbids exclusions, --no-menu-cache and mtimes")
    directory = args.dir.resolve()
    paths = sorted(directory.glob("*.[wW][lL][mM]" if args.static_gates else "*.wlm"))
    if not paths:
        raise SystemExit(f"no .wlm files under {directory}")
    identity = None
    if args.identity:
        identity = bytes.fromhex(args.identity)
        if args.static_gates and args.port and identity != port_identity(args.port):
            parser.error("--identity does not match --port")
    elif args.port:
        identity = port_identity(args.port)
    else:
        ports_dir = directory / "PORTS"
        if ports_dir.is_dir():
            candidates = sorted(ports_dir.glob("P_*.BIN"))
            if len(candidates) == 1:
                args.port = candidates[0]
                identity = port_identity(candidates[0])
    by_name = {p.stem.lower(): p for p in paths}
    if args.static_gates and len(by_name) != len(paths):
        parser.error("duplicate WLM stem")
    excluded = {n.strip().lower() for n in args.exclude.split(",") if n.strip()}
    included = [n for n in by_name if n not in excluded]
    ordered = order(included, args.first.split(","))
    files = [(n, by_name[n].read_bytes()) for n in ordered]
    mtimes = None
    kind = MTIME_NONE
    if args.mtime_kind == "unix":
        kind = MTIME_UNIX_S
        mtimes = {n: int(by_name[n].stat().st_mtime) for n in ordered}
    menu_blob = None
    menu_count = 0
    catalog = None
    if args.static_gates:
        from z63_plugin_catalog import load_catalog
        catalog = load_catalog(args.port, args.port_report)
        menu_count = len(files)
    elif not args.no_menu_cache:
        mentries = collect_menu_entries(directory, list(by_name))
        if mentries:
            menu_blob = build_menu_cache(mentries)
            menu_count = len(mentries)
    font = args.font.read_bytes() if args.font else None
    image, used_id = build(files, identity=identity, mtimes=mtimes, mtime_kind=kind,
                           menu_blob=menu_blob, static_dir=directory if args.static_gates else None,
                           font=font,
                           on_demand=args.on_demand, tiered=args.tiered, catalog=catalog)
    out = args.out or directory / "BOOTPKG.BIN"
    if args.static_gates:
        install_defaults(directory, out.parent, by_name)
    tmp = out.with_suffix(".TMP")
    tmp.write_bytes(image)
    tmp.replace(out)
    if args.tiered:
        print(f"tiered font: embedded ({len(font)} bytes)" if font else
              "tiered font: external (use --font ZH_CN.HIF with a font-capable Port)")
    print(f"boot package: {len(files)} modules, {menu_count} menu-cache, {len(image)} bytes, id={used_id.hex()[:16]} -> {out.name}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as exc:
        raise SystemExit(f"boot package: {exc}") from exc
