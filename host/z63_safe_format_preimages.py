"""Pinned C2.01 preimages for the in-camera Safe Format (card protection) hook.

Static chain (<stock-image-sha256>), all addresses are EG VAs:
  A:/SD storage class vtable 0x42b6b860, slot +0x90 -> 0x403282f0, whose only
  format dispatch is the BL 0x40328388 -> 0x402e428c (file-service opcode 0x1e).
  B:/XQD storage class vtable 0x42b6b7d0, slot +0x00 -> 0x40328418, whose only
  format dispatch is the BL 0x403284f4 -> 0x402e3d28 (file-service opcode 0x18).
The slot-0 context object is [[0xA0305DD28][slot] + 8]; the gate identifies
slot 0 by that object instead of trusting a drive string.
"""
import os
from hashlib import sha256

BASE = 0x40160000
SLOT_CONTEXT_TABLE = 0xA0305DD28
SLOT_CONTEXT_STRIDE = 0x90
SLOT_CONTEXT_OFFSET = 8

# 0x40328998: x8 = [0xA0305DD28]; x8 += w0 * 0x90; x0 = [x8 + 8]; ret
SLOT_CONTEXT_GETTER = (0x40328998, 0x28,
                       "9e190e8d5c907faae04c89fd1dd715d6f96c58fb1c667ce5bb0f64f324953aef")

# (site, BL target, first instruction word, function window sha256)
FORMAT_SITES = (
    ("format.slot0", 0x40328388, 0x402E428C, 0x97FEEFC1, 0x403282F0,
     "ef2cd70da3b21ef7b8494e8d37d85a1a4ee5cd70090710b84fe22443ec64f288"),
    ("format.slot1", 0x403284F4, 0x402E3D28, 0x97FEEE0D, 0x40328418,
     "7f9a4a28759cbd33c4e2eb5470369f736b854ca08b956a23b68fd979fee0fd71"),
)

# PrFILE2 wrappers: lock 0xA02FB6080, call the core, unlock. The delete cores
# differ only in the attribute mask they pass: 0x10000000 (no DIR bit) unlinks a
# file, 0x10000010 (DIR bit) removes a directory.
FS_CALLS = (
    ("unlink", 0x402E673C, 72, "26cd8246cea1c8210cf8cf032804c52086f088f946a0f5f7e75492cbd3753beb"),
    ("rmdir", 0x402E692C, 80, "b1cbb7ccfa8102717e595f3aeeff5c2a0a46097c9e38cf27ec62aae834ff237e"),
    ("mkdir", 0x402E68CC, 72, "b448e77f4f4da4a5b3b5ef58d40d87897a81c13fd61fe439fa3538a585778828"),
    ("setattr", 0x402E687C, 80, "b282a7f7625fab32039054dabf115b6ae2b487aeb6389685b99746aae9127193"),
)

# 8-byte core prologues proving the unlink/rmdir split and the setattr shape.
CORE_WORDS = (
    (0x40907FA4, "0100a25238ffff17"),  # mov w1,#0x10000000 ; b 0x40907c88
    (0x40907C7C, "010280520100a272"),  # mov w1,#0x10000010 ; b 0x40907c88
)

VTABLES = (
    # A:/SD class: +0x68 -> "A:", +0x78 -> "SD", +0x90 -> 0x403282f0
    (0x42B6B860, 0x90, 0x403282F0, 0x68, 0x42114629, 0x78, 0x44B5DB2D),
    # B:/XQD class: +0x68 -> "B:", +0x78 -> "XQD", +0x00 -> 0x40328418
    (0x42B6B7D0, 0x00, 0x40328418, 0x68, 0x42B6BA09, 0x78, 0x42114738),
)


def _word(image, address):
    return int.from_bytes(image[address - BASE:address - BASE + 4], "little")


def _quad(image, address):
    return int.from_bytes(image[address - BASE:address - BASE + 8], "little")


def _bl_target(address, word):
    if (word >> 26) != 0x25:
        raise ValueError(f"C2.01 {address:#x} is not a BL")
    imm = word & 0x3FFFFFF
    if imm & (1 << 25):
        imm -= 1 << 26
    return address + imm * 4


def validate(original):
    """Raise ValueError on any preimage drift; return the site list."""
    expected = os.environ.get('FENESTRA_C201_IMAGE_SHA256', '').strip().lower()
    if expected and sha256(original).hexdigest() != expected:
        raise ValueError('expected exact Nikon Z6III C2.01 stock application')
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
    for address, hex_bytes in CORE_WORDS:
        if original[address - BASE:address - BASE + 8].hex() != hex_bytes:
            raise ValueError(f"C2.01 safe-format delete core differs at {address:#x}")
    for table, format_off, format_fn, drive_off, drive, kind_off, kind in VTABLES:
        if _quad(original, table + format_off) != format_fn:
            raise ValueError(f"C2.01 storage vtable {table:#x}+{format_off:#x} is not the format slot")
        if _quad(original, table + drive_off) != drive or _quad(original, table + kind_off) != kind:
            raise ValueError(f"C2.01 storage vtable {table:#x} drive/media identity differs")
        for address in (drive, kind):
            end = original.index(b"\0", address - BASE)
            if original[address - BASE:end] not in (b"A:", b"B:", b"SD", b"XQD"):
                raise ValueError(f"C2.01 storage vtable literal at {address:#x} differs")
    return FORMAT_SITES
