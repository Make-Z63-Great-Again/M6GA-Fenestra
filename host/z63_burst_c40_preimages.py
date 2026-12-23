"""Check the stock C2.01 image against everything the C40 prototype relies on.

    python -B host/z63_burst_c40_preimages.py <stock C2.01 EG image>

Raises if a call, table, count or instruction differs, otherwise prints a line
starting with OK and then who refers to the count tables and frame counter.
The reference list follows MOVZ/MOVK/ADRP/ADD/LDR/STR only: it finds readers,
it does not prove there are no others.
"""
from hashlib import sha256
import json
import re
import struct
import sys

BASE = 0x40160000
TEXT_END = 0x41800000
DIVIDER, DIVIDER_END = 0x40F6D8BC, 0x40F6D91C
CALLS = ((0x40F6AB60, 0x94000B57), (0x40F6B244, 0x9400099E))
DATA_FILE, DATA_RAM = 0x451F5000, 0xA02808000     # .data: image and run address.
FRAME_COUNTER = 0xA03D811D0

TARGET_TABLE = 0x454FBA80         # Release 3..6: C30, C120, C60, C15.
BASE_TABLE = 0x454FAF78
MODE_TABLE = 0x455B48D0           # Sensor mode -> highest BASE_TABLE index.
PRE_TABLE = 0x454FB8E8            # Runs at 0xA02B0E8E8.
SHOTS_TABLE = 0x441C1C24
OTHER_TABLE = 0x441E2578
C60_COUNTS = (18, 30, 60)
TABLES = (
    ("target rate", TARGET_TABLE, (30, 120, 60, 15)),
    ("base rate", BASE_TABLE, (240, 200, 120, 100, 60, 50, 30, 25, 24, 15, 8, 4)),
    ("mode rate", MODE_TABLE, (4, 4, 2, 4, 2, 2, 0, 2, 2, 2)),
    ("pre-release count", PRE_TABLE, C60_COUNTS),
    ("remaining-shots count", SHOTS_TABLE, C60_COUNTS),
    ("third count", OTHER_TABLE, C60_COUNTS),
)
CODE = CALLS + (
    # C60 post-release count: choice * 60 + 60 for choice 0..2.
    (0x40F829EC, 0x52800788),     # mov w8,#60
    (0x40F829F0, 0x321E0FE9),     # orr w9,wzr,#60
    (0x40F829F4, 0x1400000B),     # b 0x40f82a20
    (0x40F82A20, 0x1B082400),     # madd w0,w0,w8,w9
    (0x40F82A24, 0xD65F03C0),     # ret
    (0x40F6AB64, 0x36000040),     # tbz w0,#0,0x40f6ab6c: the count goes on
)
UNKNOWN_16683 = (0x4116B964, 0x4117654C)


def ram(address):
    return address - DATA_FILE + DATA_RAM


# Each count table is four triples, C60 third. For the third table that layout
# is assumed from the other two.
REFERENCES = {
    "frame_counter": (FRAME_COUNTER, 4),
    "mode_rate_table": (ram(MODE_TABLE), 40),
    "pre_release_counts": (ram(PRE_TABLE) - 24, 48),
    "remaining_shots_counts": (SHOTS_TABLE - 24, 48),
    "third_counts": (OTHER_TABLE - 24, 48),
}


def words(image, address, count):
    start = address - BASE
    if start < 0 or start + 4 * count > len(image):
        raise ValueError(f"{address:#x} is outside the image")
    return struct.unpack_from(f"<{count}I", image, start)


def scan(image, top_bytes):
    """(address, word) of code words whose top byte matches a byte class."""
    text = bytes(image[:TEXT_END - BASE])
    for match in re.finditer(top_bytes, text[3::4], re.DOTALL):
        i = match.start()
        yield BASE + 4 * i, struct.unpack_from("<I", text, 4 * i)[0]


def signed(value, bits):
    return value - (1 << bits) if value >> (bits - 1) else value


def bl_target(word, site):
    return site + 4 * signed(word & 0x03FFFFFF, 26) if word >> 26 == 0x25 else None


def references(image, wanted):
    """Sites whose simple address arithmetic lands inside a wanted range."""
    found = {name: [] for name in wanted}
    ranges = [(a, a + n, name) for name, (a, n) in wanted.items()]
    regs = {}

    def note(site, address, kind):
        for low, high, name in ranges:
            if low <= address < high:
                found[name].append(f"{site:#x} {kind}")

    # Moves, ADRP, ADD, loads/stores with an unsigned offset, and branches.
    relevant = rb"[\xd2\xf2\x90\xb0\xd0\xf0\x91\x39\x3d\x79\x7d\xb9\xbd\xf9\xfd\x14-\x17\x94-\x97\xd6]"
    for site, w in scan(image, relevant):
        rd, rn = w & 31, (w >> 5) & 31
        if w & 0xFF800000 == 0xD2800000:                     # movz x
            regs[rd] = ((w >> 5) & 0xFFFF) << ((w >> 21 & 3) * 16)
        elif w & 0xFF800000 == 0xF2800000:                   # movk x
            if rd not in regs:
                continue
            shift = (w >> 21 & 3) * 16
            regs[rd] = regs[rd] & ~(0xFFFF << shift) | ((w >> 5) & 0xFFFF) << shift
        elif w & 0x9F000000 == 0x90000000:                   # adrp
            page = signed((w >> 5 & 0x7FFFF) << 2 | w >> 29 & 3, 21)
            regs[rd] = (site & ~0xFFF) + (page << 12)
            continue                                         # A page is not yet a use.
        elif w & 0xFF800000 == 0x91000000 and rn in regs:    # add x,#imm
            regs[rd] = regs[rn] + ((w >> 10 & 0xFFF) << (12 if w >> 22 & 1 else 0))
        elif w & 0x3B000000 == 0x39000000:                   # ldr/str unsigned offset
            if rn in regs:
                vector = w >> 26 & 1
                size = 4 if vector and w >> 23 & 1 else w >> 30
                store = not w >> 22 & 1 and (vector or not w >> 23 & 1)
                note(site, regs[rn] + ((w >> 10 & 0xFFF) << size), "store" if store else "load")
            if not w >> 26 & 1 and w >> 22 & 3:
                regs.pop(rd, None)
            continue
        elif w & 0xFC000000 == 0x94000000 or w & 0xFFFFFC1F == 0xD63F0000:
            for r in range(19):
                regs.pop(r, None)
            continue
        elif w & 0xFC000000 == 0x14000000 or w & 0xFFFFFC1F in (0xD65F0000, 0xD61F0000):
            regs.clear()
            continue
        else:
            continue
        note(site, regs[rd], "address")
    # Tables can also be reached through a stored 64-bit pointer.
    for high in {struct.pack("<Q", a)[2:] for a, _, _ in ranges}:
        at = image.find(high)
        while at >= 0:
            if at % 8 == 2:
                note(BASE + at - 2, struct.unpack_from("<Q", image, at - 2)[0], "pointer")
            at = image.find(high, at + 1)
    return found


def locate(image):
    for name, address, expected in TABLES:
        actual = words(image, address, len(expected))
        if actual != expected:
            raise ValueError(f"{name} table differs at {address:#x}: {actual}")
    for site, expected in CODE:
        actual, = words(image, site, 1)
        if actual != expected:
            raise ValueError(f"instruction at {site:#x} is {actual:#010x}, not {expected:#010x}")
    callers = [site for site, w in scan(image, rb"[\x94-\x97]") if bl_target(w, site) == DIVIDER]
    if callers != [site for site, _ in CALLS]:
        raise ValueError(f"divider callers differ: {[hex(c) for c in callers]}")
    body = words(image, DIVIDER, (DIVIDER_END - DIVIDER) // 4)
    if not any(w & 0x7FE0FC00 == 0x1AC00800 for w in body):
        raise ValueError(f"no UDIV in the divider at {DIVIDER:#x}")
    return {
        "divider_sha256": sha256(image[DIVIDER - BASE:DIVIDER_END - BASE]).hexdigest(),
        "references": references(image, REFERENCES),
        "constant_16683_words": {f"{a:#x}": f"{words(image, a, 1)[0]:#010x}"
                                 for a in UNKNOWN_16683},
    }


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as stream:
        report = locate(stream.read())
    print(f"OK: {len(CODE)} instructions, {len(TABLES)} tables, 2 divider callers match")
    print(json.dumps(report, indent=2))
