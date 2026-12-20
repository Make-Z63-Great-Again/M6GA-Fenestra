"""Pinned Z6III C2.01 stock windows consumed by the Dehaze preimage gate."""
from hashlib import sha256

BASE = 0x40160000

WINDOWS = (
    ("dehaze.send.classifier", 0x40C9076C, 0x40,
     "b7e66797ca3b0004912abb9feb57b8af6136d53f690ddd08a1822e0f4b3faff9"),
    ("dehaze.send.limit", 0x40C90B94, 0x24,
     "8833872abd8a3b3f931eac2c5d8c1e1a30834b00c8359cf0c19203a4d049bbd4"),
    ("dehaze.send.table", 0x41878FC4, 0x4C,
     "81d4944893a5c6d5f3789e802e1af99c8b0a5fc0502dd242b766ca1916384d0e"),
    ("dehaze.ceva.table", 0x41884988, 0x100,
     "0e620bf81d6ac20a5f1280dea0aeb5e419a7d9ab2458e4d7eb70201ed1cd1f3e"),
    ("dehaze.ceva.nop", 0x418F2790, 0x0E,
     "4b23668d431b9a9d02ceb663fafe6939cad626dbb9b8ec06f323db3748ceb61b"),
)


def validate(original):
    """Return rows or raise on the first changed stock preimage."""
    rows = []
    for name, address, size, expected in WINDOWS:
        offset = address - BASE
        if offset < 0 or offset + size > len(original):
            raise ValueError(f"{name} preimage outside image")
        digest = sha256(original[offset:offset + size]).hexdigest()
        if digest != expected:
            raise ValueError(f"{name} preimage differs at {address:#x}")
        rows.append((name, address, size, bytes.fromhex(expected)))
    return rows


def assembly_rows(rows):
    lines = [".p2align 3", ".global fx_z63_dehaze_preimages",
             "fx_z63_dehaze_preimages:"]
    for _name, address, size, expected in rows:
        lines.append(f".quad {address:#x}")
        lines.append(f".word {size:#x},0x0")
        lines.append(".byte " + ",".join(str(byte) for byte in expected))
    lines.extend((".quad 0", ".word 0,0",
                  ".byte " + ",".join("0" for _ in range(32))))
    return lines
