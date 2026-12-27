"""Pinned C2.01 preimages for the in-camera Safe Format (card protection) hook.

Static chain, all addresses are EG VAs:
  0x403288d8 builds the slot table 0xA0305DB70 from two templates, 0x90 bytes a
  slot, records from +8. Slot 0 = 0x42b6b7a8 ("A:", XQD/CFexpress), slot 1 =
  0x42b6b8c8 (SD); the drive name of slot 1 is then changed to "B:".
  A: format 0x40328418, dispatch BL 0x403284f4 -> 0x402e3d28 (opcode 0x18).
  B: format 0x403282f0, dispatch BL 0x40328388 -> 0x402e428c (opcode 0x1e).
At both dispatches x0 is the drive name of the slot (getter 0x40328998).
"""
from hashlib import sha256

BASE = 0x40160000
RET = 0xD65F03C0
# 0x40328998: x8 = [0xA0305DD28]; x8 += w0 * 0x90; x0 = [x8 + 8]; ret
SLOT_CONTEXT_GETTER = (0x40328998, 0x28,
                       "9e190e8d5c907faae04c89fd1dd715d6f96c58fb1c667ce5bb0f64f324953aef")

# (name, site, BL target, first instruction word, function, window sha256)
FORMAT_SITES = (
    ("format.slot0", 0x403284F4, 0x402E3D28, 0x97FEEE0D, 0x40328418,
     "7f9a4a28759cbd33c4e2eb5470369f736b854ca08b956a23b68fd979fee0fd71"),
    ("format.slot1", 0x40328388, 0x402E428C, 0x97FEEFC1, 0x403282F0,
     "ef2cd70da3b21ef7b8494e8d37d85a1a4ee5cd70090710b84fe22443ec64f288"),
)

# CardService: slot table set-up, its mount step (arguments and second try) and
# its format step. The two tables below hold one pointer a slot.
CARD_SERVICE = (
    (0x403288D8, 0x8C, "3573fa07b4e8e594ba4a8cfdc821213b134de3d328c34931c9833d89c8f6b1eb"),
    (0x40327B14, 0x58, "ce6f6bfb9ce903eec4e7cc17c9bd94f45980415a91b697b17932dc34da53a003"),
    (0x40327DFC, 0xA0, "ab8c4c7a90057d354d1afa630ab667d2a0aa1730056484d89bab46b4ea444099"),
)
# "Full format" erases the whole card here, before the format step: (site, BL
# target, word). Inside the last window above; both slots pass through it.
ERASE_SITE = (0x40327E78, 0x40328AA4, 0x9400030B)
VOLUME_TABLE = 0xA0305DB30
MEDIA_TABLE = 0xA0305DB60

# PrFILE2 wrappers: lock 0xA02FB6080, call the core, unlock. The delete cores
# differ only in the attribute mask they pass: 0x10000000 (no DIR bit) unlinks a
# file, 0x10000010 (DIR bit) removes a directory.
FS_CALLS = (
    ("unlink", 0x402E673C, 72, "26cd8246cea1c8210cf8cf032804c52086f088f946a0f5f7e75492cbd3753beb"),
    ("rmdir", 0x402E6914, 72, "26897f5dbb15ebfc1860781c418f2fd24dd8780a0b822ac9eee167d2acc69d2d"),
    ("mkdir", 0x402E68CC, 72, "b448e77f4f4da4a5b3b5ef58d40d87897a81c13fd61fe439fa3538a585778828"),
    ("setattr", 0x402E687C, 80, "b282a7f7625fab32039054dabf115b6ae2b487aeb6389685b99746aae9127193"),
    # File service requests, as CardService sends them.
    ("mount", 0x402E35C8, 96, "60e7e08e17d1932633379331176aca9ce3ed03a9133dccf47bc879e807d4a963"),
    ("unmount", 0x402E3628, 76, "0542ed601adcfda242a24ebfe94d24e3d1d2c55c338a429eb4bb9e289a98f428"),
)

# 8-byte core prologues proving the unlink/rmdir split and the setattr shape.
CORE_WORDS = (
    (0x40907FA4, "0100a25238ffff17"),  # mov w1,#0x10000000 ; b 0x40907c88
    (0x40907C7C, "010280520100a272"),  # mov w1,#0x10000010 ; b 0x40907c88
)

# (template, media class, drive name, media name, format function)
SLOT_TEMPLATES = (
    (0x42B6B7A8, 1, b"A:", b"XQD", 0x40328418),
    (0x42B6B8C8, 0, b"A:", b"SD", 0x403282F0),
)


def _word(image, address):
    return int.from_bytes(image[address - BASE:address - BASE + 4], "little")


def _quad(image, address):
    return int.from_bytes(image[address - BASE:address - BASE + 8], "little")


def _opens_frame(word):
    pre_index = word & 0xFFE00C00 == 0xF8000C00 or word & 0xFFC00000 == 0xA9800000
    return (pre_index and word >> 5 & 31 == 31) or word & 0xFFC003FF == 0xD10003FF


def _bl_target(address, word):
    if (word >> 26) != 0x25:
        raise ValueError(f"C2.01 {address:#x} is not a BL")
    imm = word & 0x3FFFFFF
    if imm & (1 << 25):
        imm -= 1 << 26
    return address + imm * 4


def validate(original):
    """Raise ValueError on any preimage drift; return the site list."""
    address, size, digest = SLOT_CONTEXT_GETTER
    if sha256(original[address - BASE:address - BASE + size]).hexdigest() != digest:
        raise ValueError("C2.01 slot-context getter 0x40328998 differs")
    for name, site, target, word, function, digest in FORMAT_SITES:
        if _word(original, site) != word or _bl_target(site, word) != target:
            raise ValueError(f"C2.01 safe-format BL preimage differs at {site:#x} ({name})")
        window = original[function - BASE:function - BASE + 0x48]
        if sha256(window).hexdigest() != digest:
            raise ValueError(f"C2.01 safe-format function window differs at {function:#x} ({name})")
    for name, address, size, digest in FS_CALLS:
        if sha256(original[address - BASE:address - BASE + size]).hexdigest() != digest:
            raise ValueError(f"C2.01 safe-format {name} preimage differs at {address:#x}")
        # A call must land on the first instruction: the word before is a RET
        # and this one opens the stack frame.
        first = _word(original, address)
        if _word(original, address - 4) != RET or not _opens_frame(first):
            raise ValueError(f"C2.01 {address:#x} ({name}) is not a function entry")
    for address, hex_bytes in CORE_WORDS:
        if original[address - BASE:address - BASE + 8].hex() != hex_bytes:
            raise ValueError(f"C2.01 safe-format delete core differs at {address:#x}")
    for address, size, digest in CARD_SERVICE:
        if sha256(original[address - BASE:address - BASE + size]).hexdigest() != digest:
            raise ValueError(f"C2.01 CardService code differs at {address:#x}")
    site, target, word = ERASE_SITE
    if _word(original, site) != word or _bl_target(site, word) != target:
        raise ValueError(f"C2.01 full-format BL preimage differs at {site:#x}")
    for table, media, drive, kind, format_fn in SLOT_TEMPLATES:
        if _quad(original, table + 8) & 0xFFFFFFFF != media:
            raise ValueError(f"C2.01 slot template {table:#x} media class differs")
        if _quad(original, table + 0x28) != format_fn:
            raise ValueError(f"C2.01 slot template {table:#x}+0x28 is not the format function")
        for offset, name in ((0, drive), (0x10, kind)):
            address = _quad(original, table + offset) - BASE
            if original[address:address + len(name) + 1] != name + b"\0":
                raise ValueError(f"C2.01 slot template {table:#x} name differs")
    return FORMAT_SITES


def routes(original, spec, port):
    sites = validate(original)
    calls = {row[0]: row[1] for row in FS_CALLS}
    if port['CARD_UNLINK'] != calls['unlink'] or any(spec[k] != calls[k] for k in ('rmdir', 'mkdir', 'setattr')):
        raise ValueError('C2.01 safe-format file entry mismatch')
    out = [dict(site=site, symbol=symbol, link=True, before=word.to_bytes(4, 'little').hex())
           for (_, site, _, word, _, _), symbol in zip(sites, ('fx_z63_safe_format_gate', 'fx_z63_safe_format_sd_gate'), strict=True)]
    site, _, word = ERASE_SITE
    out.append(dict(site=site, symbol='fx_z63_safe_format_erase_gate', link=True, before=word.to_bytes(4, 'little').hex()))
    return out


def definitions():
    calls = {row[0]: row[1] for row in FS_CALLS}
    args = dict(VOLUME=VOLUME_TABLE, MEDIA=MEDIA_TABLE, MOUNT=calls['mount'], UNMOUNT=calls['unmount'],
                STOCK_A=FORMAT_SITES[0][2], STOCK_B=FORMAT_SITES[1][2], ERASE=ERASE_SITE[1])
    return [f'#define FX_PORT_SF_{name} UINT64_C({value:#x})' for name, value in args.items()]
