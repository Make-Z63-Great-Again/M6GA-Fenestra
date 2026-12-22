#!/usr/bin/env python3
"""Cut FONTS/ZH_CN.HIF of a card folder down to the characters in use.

The card keeps the complete font as FONTS/ZH_FULL.HIF; the camera loads the
small FONTS/ZH_CN.HIF, which costs less memory and a shorter read. ZH_CN.HIF
takes the place of the camera's own Chinese font on every screen, so every
character of that font is always kept (hence --eg). Added to them are the
characters found in the card folder: the .wlm modules, BOOT.BIN and the Port,
manifests, settings and text files, names of files and folders, and with
--source the string literals of the C sources.

Usage: python -B tools/subset_hif.py --dir <FENESTRA dir> [--source <repo>]
       [--eg <C2.01 application image>] [--chars <UTF-8 file>] [--strict] [--dry-run]

Run it again after adding a module or a file with a Chinese name: characters
that are not in ZH_CN.HIF are not shown. Uses the standard library only.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ttf2hif as hif

FULL, SMALL = "ZH_FULL.HIF", "ZH_CN.HIF"
MAX_BYTES = 4 * 1024 * 1024          # Z63_FONT_HIF_MAX_BYTES of the loader
TEXT_SUFFIXES = {".json", ".cfg", ".txt", ".lng", ".ini", ".csv", ".cube"}
TEXT_LIMIT = 64 * 1024               # a .cube has its title at the start
UTF8_RUN = re.compile(rb"(?:[\x20-\x7e]|\xc2[\xa0-\xbf]|\xc3[\x80-\xbf]|\xe2[\x80-\x9e][\x80-\xbf]"
                      rb"|[\xe3-\xe9][\x80-\xbf]{2}|\xef[\xa4-\xbf][\x80-\xbf])+")
LITERAL = re.compile(r'(?:u8|u|U|L)?"((?:[^"\\\n]|\\.)*)"')


def parse_hif(data: bytes) -> tuple[dict[int, int], dict[int, bytes]]:
    """Return (codepoint -> gid, gid -> glyph bytes) of a font made by ttf2hif.py."""
    if len(data) < hif.HIF_HEADER_SIZE or data[:4] != b"hif\x01":
        raise ValueError("not a HIF font")
    if struct.unpack_from("<H", data, 6)[0]:
        raise ValueError("unsupported HIF flags; expected a font made by ttf2hif.py")
    cmap, loca, glyf = struct.unpack_from("<III", data, 0x28)
    if not hif.HIF_HEADER_SIZE <= cmap < loca < glyf < len(data):
        raise ValueError("invalid HIF offsets")
    count = struct.unpack_from("<H", data, cmap)[0]
    if cmap + 2 + 6 * count > loca:
        raise ValueError("HIF cmap overlaps loca")
    mapping: dict[int, int] = {}
    for cp, gid, span in struct.iter_unpack("<HHH", data[cmap + 2:cmap + 2 + 6 * count]):
        for k in range(span if cp else 0):
            mapping[cp + k] = gid + k
    offsets: dict[int, int] = {}
    at = loca + 2
    for _ in range(struct.unpack_from("<H", data, loca)[0]):
        if at + 8 > glyf:
            raise ValueError("invalid HIF loca")
        first, base, n = struct.unpack_from("<HIH", data, at)
        at += 8
        if at + 2 * n > glyf:
            raise ValueError("invalid HIF loca")
        for k, rel in enumerate(struct.unpack_from(f"<{n}H", data, at)):
            offsets[first + k] = glyf + base + rel
        at += 2 * n
    glyphs: dict[int, bytes] = {}
    for gid in {0, *mapping.values()}:
        start = offsets.get(gid)
        try:
            if start is None or start >= len(data):
                raise ValueError("no outline")
            size = hif.parse_glyf_byte_len(data, start)
        except (struct.error, IndexError, ValueError) as error:
            raise ValueError(f"glyph {gid}: {error}") from None
        if start + size > len(data):
            raise ValueError(f"glyph {gid}: truncated")
        glyphs[gid] = data[start:start + size]
    return mapping, glyphs


def wanted(text: str) -> set[int]:
    return {ord(c) for c in text if 0xA0 <= ord(c) <= 0xFFFF and not 0xD800 <= ord(c) <= 0xF8FF}


def unescape(text: str) -> str:
    return re.sub(r"\\u([0-9a-fA-F]{4})", lambda m: chr(int(m.group(1), 16)), text)


def is_hanzi(char: str) -> bool:
    return "\u4e00" <= char <= "\u9fff"


def is_text(text: str) -> bool:
    """Not bytes that only happen to decode: a common Chinese character, or a longer run."""
    hanzi = [c for c in text if is_hanzi(c)]
    for c in hanzi:
        try:
            c.encode("gb2312")
        except UnicodeEncodeError:
            try:
                if c.encode("big5") >= b"\xc9":      # the second, rare half of Big5
                    return False
            except UnicodeEncodeError:
                return False
    return bool(hanzi) or len(text) >= 4


def is_ascii_pairs(run: list[int]) -> bool:
    """ASCII text read two bytes at a time, at an even or an odd address."""
    data = b"".join(struct.pack("<H", word) for word in run if word >= 0x4E00)
    return bool(data) and all(b == 0 or b in b"\t\n\r" or 0x20 <= b < 0x7F for b in data)


def scan_binary(data: bytes, utf16: bool = True) -> set[int]:
    """Characters of the zero-terminated strings in a binary: UTF-8, and UTF-16 of two characters or more.

    A single UTF-16 character looks like any small number, so it is left to --source.
    """
    found: set[int] = set()
    for match in UTF8_RUN.finditer(data):
        if data[match.end():match.end() + 1] not in (b"\0", b"\n", b"\t", b"\r"):
            continue
        text = match.group().decode("utf-8", "ignore")
        # one character alone counts only as a whole string, between two zeros
        if (len(text) >= 2 or data[match.start() - 1:match.start()] == b"\0") and is_text(text):
            found |= wanted(text)
    if utf16:
        run: list[int] = []
        clean = False
        for (word,) in struct.iter_unpack("<H", data[:len(data) & ~1]):
            if word == 0:
                text = "".join(map(chr, run))
                if clean and len(run) >= 2 and is_text(text) and not is_ascii_pairs(run):
                    found |= wanted(text)
                run, clean = [], True
            elif (0x20 <= word < 0x7F or 0x4E00 <= word <= 0x9FFF or 0x3000 <= word < 0x3020
                  or 0xFF00 < word < 0xFF5F or 0x2010 <= word < 0x2027 or word in (0xB0, 0xB1, 0xB7, 0xD7)):
                run.append(word)
            else:
                run, clean = [], False
    return found


def scan_source(root: Path) -> set[int]:
    """Characters of the string literals in the C sources and of the manifests of a repository."""
    found: set[int] = set()
    for path in sorted(root.rglob("*")):
        parts = path.relative_to(root).parts
        if (path.suffix.lower() not in (".c", ".h", ".json")
                or any(p in ("out", "build", "tests", ".git") for p in parts) or not path.is_file()):
            continue
        text = path.read_text(encoding="utf-8", errors="ignore")
        if path.suffix.lower() == ".json":
            found |= wanted(unescape(text))
        else:
            for match in LITERAL.finditer(text):
                found |= wanted(unescape(match.group(1)))
    return found


def scan_card(root: Path) -> dict[str, set[int]]:
    """Characters in use, by file of the FENESTRA folder."""
    result: dict[str, set[int]] = {}
    for path in sorted(root.rglob("*")):
        found = wanted(path.name)
        suffix = path.suffix.lower()
        if path.name.upper() == "BOOTPKG.BIN":      # a copy of the .wlm files
            continue
        if path.is_file() and suffix in (".wlm", ".bin"):
            found |= scan_binary(path.read_bytes(), utf16=suffix == ".bin")
        elif path.is_file() and suffix in TEXT_SUFFIXES:
            with path.open("rb") as file:
                head = file.read(TEXT_LIMIT)
            if b"\0" in head:
                found |= scan_binary(head)
            else:
                text = head.decode("utf-8", "ignore")
                found |= wanted(unescape(text) if suffix == ".json" else text)
        if found:
            result[path.relative_to(root).as_posix()] = found
    return result


def subset(full: bytes, stock: dict[int, bytes], used: set[int]) -> tuple[bytes, list[int], list[int]]:
    """Return (small font, characters taken from the camera's font, characters no font has)."""
    mapping, glyphs = parse_hif(full)
    box = glyphs[0]
    keep = set(range(0x20, 0x7F)) | set(stock) | {ord(c) for c in hif.EXTRA_UI_CHARS} | used
    pairs: list[tuple[int, int]] = []
    blobs = [box]
    borrowed: list[int] = []
    missing: list[int] = []
    for cp in sorted(keep):
        blob = glyphs.get(mapping.get(cp, -1))
        # a character ttf2hif.py had no outline for shows the box of glyph 0
        if blob is None or blob == box:
            blob = stock.get(cp)
            if blob is None:
                if cp in used:
                    missing.append(cp)
                continue
            borrowed.append(cp)
        pairs.append((cp, len(blobs)))
        blobs.append(blob)
    cmap = hif.build_cmap_bytes(pairs)
    loca, glyf = hif.build_loca_and_glyf(blobs)
    start = hif.HIF_HEADER_SIZE
    header = full[:0x28] + struct.pack("<III", start, start + len(cmap), start + len(cmap) + len(loca))
    image = header + cmap + loca + glyf
    if len(image) > MAX_BYTES:
        raise ValueError(f"font of {len(image)} bytes is over the loader's {MAX_BYTES}")
    again, check = parse_hif(image)
    if {cp: check[gid] for cp, gid in again.items()} != {cp: blobs[gid] for cp, gid in pairs}:
        raise ValueError("the written font does not read back the same")
    return image, borrowed, missing


def replace(path: Path, data: bytes) -> None:
    tmp = path.with_suffix(".TMP")
    tmp.write_bytes(data)
    tmp.replace(path)


def names(cps) -> str:
    return "".join(chr(cp) for cp in sorted(cps))


def main() -> int:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dir", type=Path, required=True, help="FENESTRA folder of a package or card copy")
    parser.add_argument("--eg", type=Path, default=os.environ.get("FENESTRA_Z63_ORIGINAL"),
                        help="C2.01 application image (default: FENESTRA_Z63_ORIGINAL)")
    parser.add_argument("--source", type=Path, action="append", default=[], help="repository to scan as well")
    parser.add_argument("--chars", type=Path, action="append", default=[], help="UTF-8 file with more characters")
    parser.add_argument("--strict", action="store_true", help="fail when a character in use has no outline")
    parser.add_argument("--dry-run", action="store_true", help="report only, write nothing")
    args = parser.parse_args()
    if not args.eg:
        parser.error("--eg or FENESTRA_Z63_ORIGINAL is needed: it has the characters of the camera's own screens")
    small, complete = args.dir / "FONTS" / SMALL, args.dir / "FONTS" / FULL
    source = complete if complete.is_file() else small
    if not source.is_file():
        parser.error(f"no {FULL} or {SMALL} in FONTS")
    try:
        full = source.read_bytes()
        mapping, _ = parse_hif(full)
        stock_cps, stock = hif.extract_stock_fid2(Path(args.eg))
        if set(stock_cps) - set(stock):
            raise ValueError("the camera's font has composite glyphs")
        if source is complete and small.is_file():
            extra = set(parse_hif(small.read_bytes())[0]) - set(mapping) - set(stock)
            if extra:
                raise ValueError(f"{SMALL} has characters {FULL} lacks ({names(extra)[:40]}): a newer font? "
                                 f"Move {FULL} away to start from {SMALL}")
        files = scan_card(args.dir)
        used = set().union(*files.values())
        for root in args.source:
            used |= scan_source(root)
        for path in args.chars:
            used |= wanted(path.read_text(encoding="utf-8-sig"))
        image, borrowed, missing = subset(full, stock, used)
    except (OSError, ValueError) as error:
        print(f"subset-hif: {error}", file=sys.stderr)
        return 1
    print(f"subset-hif: {len(mapping)} -> {len(parse_hif(image)[0])} characters, {len(full)} -> {len(image)} bytes; "
          f"{len(stock)} of the camera's own, {len(used - set(stock) - set(missing))} more in use")
    if borrowed:
        print(f"subset-hif: from the camera's font: {names(borrowed)}")
    if missing:
        print(f"subset-hif: WARNING no outline for: {names(missing)}", file=sys.stderr)
        for name, found in files.items():
            if found & set(missing):
                print(f"  {name}: {names(found & set(missing))}", file=sys.stderr)
        if args.strict:
            return 1
    if not args.dry_run:
        if source is small:
            replace(complete, full)
        replace(small, image)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
