"""Build the Fenestra boot package: all .wlm files concatenated into one read.

The package is only a cache. Each entry is the byte-exact source .wlm, so the
camera-side loader verifies the same embedded body SHA-256 it checks when it
loads a single file, and falls back to per-file loading whenever the package
does not match what is on the card.

Usage: python -B tools/make-boot-package.py --dir <FENESTRA dir> [--first a,b]
"""
import argparse
import hashlib
import struct
from pathlib import Path

MAGIC = b"FXBPKG01"
HEADER = 128
ENTRY = 128
NAME = 32
FLAG_MTIME = 1
MTIME_NONE = 0
MTIME_UNIX_S = 1
MTIME_FAT_DOS = 2
NAME_OK = set("abcdefghijklmnopqrstuvwxyz0123456789_-.")


def identity_of(wlm):
    """Target identity of a .wlm: bytes 24..56 of its header."""
    if len(wlm) < 56:
        raise ValueError("module smaller than header")
    return wlm[24:56]


def build(files, mtimes=None, mtime_kind=MTIME_NONE):
    """Return (bytes, identity). files: ordered [(name, data)].

    mtimes: optional dict {name: int} used only when mtime_kind != MTIME_NONE.
    """
    if not files:
        raise ValueError("no modules")
    if len(files) > 64:
        raise ValueError("too many modules (limit 64)")
    if mtime_kind not in (MTIME_NONE, MTIME_UNIX_S, MTIME_FAT_DOS):
        raise ValueError(f"unsupported mtime_kind: {mtime_kind}")
    identities = {identity_of(data) for _, data in files}
    if len(identities) != 1:
        raise ValueError("modules target different firmware identities")
    identity = identities.pop()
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
    body = table + payload
    header = MAGIC
    header += struct.pack("<IIIIIIII", 1, HEADER, len(files), ENTRY, len(table),
                          HEADER + len(body), 0, 0)
    header += identity + hashlib.sha256(body).digest()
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
    parser.add_argument("--first", default="rawprec,cfgmenu,dbgbrdg",
                        help="comma-separated module names loaded first")
    parser.add_argument("--mtime-kind", choices=("none", "unix"), default="none",
                        help="optional mtime encoding (default none until target dirent encoding is confirmed)")
    parser.add_argument("--out", type=Path, help="output file (default <dir>/BOOTPKG.BIN)")
    args = parser.parse_args()
    directory = args.dir.resolve()
    paths = sorted(directory.glob("*.wlm"))
    if not paths:
        raise SystemExit(f"no .wlm files under {directory}")
    by_name = {p.stem.lower(): p for p in paths}
    ordered = order(list(by_name), args.first.split(","))
    files = [(n, by_name[n].read_bytes()) for n in ordered]
    mtimes = None
    kind = MTIME_NONE
    if args.mtime_kind == "unix":
        kind = MTIME_UNIX_S
        mtimes = {n: int(by_name[n].stat().st_mtime) for n in ordered}
    image, _ = build(files, mtimes=mtimes, mtime_kind=kind)
    out = args.out or directory / "BOOTPKG.BIN"
    tmp = out.with_suffix(".TMP")
    tmp.write_bytes(image)
    tmp.replace(out)
    print(f"boot package: {len(files)} modules, {len(image)} bytes -> {out.name}")


if __name__ == "__main__":
    main()
