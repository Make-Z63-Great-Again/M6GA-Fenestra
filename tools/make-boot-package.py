"""Build the Fenestra boot package from .wlm files and an optional Chinese font.

The package is only a cache. Each entry is the byte-exact source .wlm, so the
camera-side loader verifies the same embedded body SHA-256 it checks when it
loads a single file, and falls back to per-file loading whenever the package
does not match what is on the card.

Usage: python -B tools/make-boot-package.py --dir <FENESTRA dir> [--first a,b]
       [--identity <64-hex> | --port <P_*.BIN>] [--font <ZH_CN.HIF>]
"""
import argparse
import hashlib
import json
import struct
import zlib
from pathlib import Path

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


def build_menu_cache(entries):
    """Encode list of manifest dicts into an FXMC01 blob.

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
        body += rec
    crc = zlib.crc32(body) & 0xFFFFFFFF
    hdr = MENU_MAGIC + struct.pack("<IIII", MENU_VERSION, len(entries), 0, crc)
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


def build(files, identity=None, mtimes=None, mtime_kind=MTIME_NONE, menu_blob=None, font=None):
    """Return (bytes, identity). files: ordered [(name, data)].

    identity: 32-byte target firmware identity expected by the runtime platform
    (for portable modules this differs from wlm[24:56]). When omitted, requires
    all modules to share the same wlm[24:56].
    mtimes: optional dict {name: int} used only when mtime_kind != MTIME_NONE.
    menu_blob: optional FXMC01 bytes appended after payloads and covered by digest.
    """
    if not files:
        raise ValueError("no modules")
    if len(files) > 64:
        raise ValueError("too many modules (limit 64)")
    if mtime_kind not in (MTIME_NONE, MTIME_UNIX_S, MTIME_FAT_DOS):
        raise ValueError(f"unsupported mtime_kind: {mtime_kind}")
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
    flags_hdr = 0
    menu_offset = 0
    menu_bytes = 0
    if menu_blob:
        if len(menu_blob) < MENU_HEADER:
            raise ValueError("menu_blob too short")
        flags_hdr |= FLAG_MENU_CACHE
        menu_offset = HEADER + len(table) + len(payload)
        menu_bytes = len(menu_blob)
        body = table + payload + menu_blob
    else:
        body = table + payload
    if font is not None:
        if len(font) < 52 or font[:4] != b'hif\x01':
            raise ValueError('invalid ZH_CN.HIF')
        flags_hdr |= FLAG_FONT
        body += font + hashlib.sha256(font).digest()
    if HEADER + len(body) > 4 * 1024 * 1024:
        raise ValueError('boot package exceeds the 4 MiB loader limit')
    header = MAGIC
    header += struct.pack("<IIIIIIII", 1, HEADER, len(files), ENTRY, len(table),
                          HEADER + len(body), flags_hdr, 0)
    header += identity + hashlib.sha256(body).digest()
    header += struct.pack("<QIIII", 0, 0, menu_offset, menu_bytes, len(font) if font else 0)
    header = header.ljust(HEADER, b"\0")
    return header + body, identity


def order(names, first):
    """Deterministic order: `first` names lead, the rest sort by name."""
    lead = []
    for n in first:
        n = n.strip().lower()
        if n and n in names and n not in lead:
            lead.append(n)
    return lead + sorted(n for n in names if n not in lead)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dir", required=True, type=Path, help="FENESTRA directory holding .wlm files")
    parser.add_argument("--font", type=Path, help="Embed ZH_CN.HIF after the module data and menu cache")
    parser.add_argument("--first", default="cfgmenu,dbgbrdg",
                        help="comma-separated module names loaded first")
    parser.add_argument("--identity", help="32-byte target firmware identity as 64 hex chars")
    parser.add_argument("--port", type=Path, help="card port binary (PORTS/P_*.BIN) supplying target identity")
    parser.add_argument("--mtime-kind", choices=("none", "unix"), default="none",
                        help="optional mtime encoding (default none until target dirent encoding is confirmed)")
    parser.add_argument("--out", type=Path, help="output file (default <dir>/BOOTPKG.BIN)")
    parser.add_argument("--exclude", default="",
                        help="comma-separated module names omitted from payload (kept in menu cache)")
    parser.add_argument("--no-menu-cache", action="store_true",
                        help="omit FXMC01 menu declaration cache section")
    args = parser.parse_args()
    directory = args.dir.resolve()
    paths = sorted(directory.glob("*.wlm"))
    if not paths:
        raise SystemExit(f"no .wlm files under {directory}")
    identity = None
    if args.identity:
        identity = bytes.fromhex(args.identity)
    elif args.port:
        identity = port_identity(args.port)
    else:
        ports_dir = directory / "PORTS"
        if ports_dir.is_dir():
            candidates = sorted(ports_dir.glob("P_*.BIN"))
            if len(candidates) == 1:
                identity = port_identity(candidates[0])
    by_name = {p.stem.lower(): p for p in paths}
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
    if not args.no_menu_cache:
        mentries = collect_menu_entries(directory, list(by_name))
        if mentries:
            menu_blob = build_menu_cache(mentries)
            menu_count = len(mentries)
    image, used_id = build(files, identity=identity, mtimes=mtimes, mtime_kind=kind,
                           menu_blob=menu_blob, font=args.font.read_bytes() if args.font else None)
    out = args.out or directory / "BOOTPKG.BIN"
    tmp = out.with_suffix(".TMP")
    tmp.write_bytes(image)
    tmp.replace(out)
    print(f"boot package: {len(files)} modules, {menu_count} menu-cache, {len(image)} bytes, id={used_id.hex()[:16]} -> {out.name}")


if __name__ == "__main__":
    main()
