"""Pinned C2.01 preimages for Item 51 C15/C30/C60/C120 RAW pre-capture.

The addresses below were checked independently against the unmodified C2.01
EG image.  Windows outside the stage-6 initial page tables carry flags=0x3
(host-verified + deferred): the build pins their hash, while the card check
records the host verification without dereferencing an unmapped window.
"""
from hashlib import sha256
import os
import struct

BASE = 0x40160000
STAGE6_SAFE_BEGIN = 0x41800000
STAGE6_SAFE_END = 0x451F9000
STAGE6_DDR_BEGIN = 0xA00000000
STAGE6_DDR_END = 0xA40000000
FX_Z63_PREIMAGE_DEFERRED = 1
FX_Z63_PREIMAGE_HOST_VERIFIED = 2

# (name, virtual address, byte length, SHA-256 of the unmodified image bytes)
WINDOWS = (
    ("pc.star", 0x40EC2928, 0x5EC, "46fc03ae2bdfebb331823d9b080f2bbca54663eede1a812ad7caaa80129caf2d"),
    ("pc.tier", 0x40EC0DF4, 0x5F8, "de5c2f84304be8375fbc2bdf81037c9f6ec4371c62565dfb1077995858ffc8cf"),
    ("pc.setting_get", 0x403FFCD0, 0x40, "56d728f66fe71ee4ea36f8c7e869e087190bcdd483eea377780c2b0370b08a8e"),
    ("pc.hsfc_predicate", 0x403BDD94, 0x50, "babd0f356b2eac9caf6f93094615c658b846c178c1d30b35abdba7bde7783397"),
    ("pc.quality_view", 0x40500E7C, 0xB0, "a859e304b9756b5dea926f1577bf9dee25859a0d64b4687f51deeebb2b6b0911"),
    ("pc.quality_set", 0x405057F0, 0x38, "5c49fee87b4c6ce5b23f9cd4e6d797683d01c113dc3bfce2cca3981c1fcd25da"),
    ("pc.compression_menu", 0x40608058, 0x3C, "19b39f3231045296d6ced110de0feaa6d253765ce156588fe1cf824fd32f42a3"),
    ("pc.mark_call", 0x40F7F300, 0x100, "4833047595f442ecd0b7c98c7dcc9237e3854fa4d1a4cc981fac668a11e80c0d"),
    ("pc.mark_impl", 0x40F703D4, 0x180, "f685acb5557a0641f12eed1b904dc5c49c9eb6bae005df22d69129b0eb3310b5"),
    ("pc.tdec", 0x40E89700, 0x1A0, "cd3c77526dfcbc91b14a6006f2c5d8c3fbe89b65a565cdfddca751df3c0c3199"),
    ("pc.free_entry", 0x41045C14, 0x4, "87d090c7fb9d6ffb51691694c485b64072926b7d6b0415ba071649f49e04ed02"),
    ("pc.pool_free", 0x4103EB20, 0xB4, "165bd1f015f773275da567e67d6c18f15b73823ec63f82840c2bdece686041ac"),
    ("pc.now", 0x40C7A5F0, 0x2C, "9105d60ad854af06ae0375bf943fab7b33e90346acf7140759289158fd2aa557"),
    ("pc.fill_call", 0x40E91DA0, 0x48, "f2cdfe3330b32eebde036742ce5666baf1cd354aba818e19e02eaf330f933895"),
    ("pc.fill_impl", 0x40E91E44, 0x100, "85a814f989771dcc8bb614822d3d0daaa2ee01807c511d3e8b7f634f352234cd"),
    ("release.c15_c30_actions", 0x4061D000, 0xE0, "9e6b153e7dcd6074d65675d72409c1901873001fd94964e6dc2e0411705badfd"),
    # C60/C120 run the same release-action shape as C15/C30 (key vector
    # 0x42BD9A48, value triple, stock batch setter 0x403FFCEC).  Their two
    # action bodies and value triples are pinned separately so the high-speed
    # modes cannot drift out of the C2.01 source image unnoticed.
    ("release.c60_c120_actions", 0x4061D0E0, 0xE0, "c97b579276b086ec7d4af6c052953cfcfc3cc3e2a796c3482919643788cd9a95"),
    ("release.callback_020b", 0x40EC8AE4, 0x100, "ea3ee09e26022b8c4319eb336420a449bbff86c9f55ea3cc70d82d55150c8b20"),
    ("release.c15_c30_keys", 0x42BD9A48, 0xC, "0a0cfd9024fb50b4a9eaa45d5b765237e1aeafda5023d537c7d5e1c0f3fc6554"),
    ("release.c15_c30_values", 0x42BD9A24, 0x18, "d10b64c36bc70e06a9df0776bec4755ec50455a5881a9c76ace15edf06d3cafd"),
    ("release.c60_c120_values", 0x42BD9A3C, 0x30, "38dd2bb965cfaec63472515340dd10f80969ab0bc423daf05f1bc0f617160846"),
    ("release.mode_table", 0x42BDB528, 0x1C, "b6288270c3487aee58d9df63e76f19a0d0a3fc7b73722666c860c6966031d861"),
    ("release.menu_rows", 0x43EC8C20, 0xB0, "6ef5cd03cfca12887077148b777d45db7eb66cbbe815465d67482a841a2bf354"),
    ("raw.compression_rows", 0x43EAD788, 0x84, "6a50cd6a83343a92f01e203a547897b012d0458f5626cbae8ee6d1b1e0e58508"),
    ("raw.setting_0507", 0x4554E430, 0x30, "d3f2be6f7ed9331533c744831f37e16483ad26e0e360b053248a2cf2b2dd5ef1"),
    ("release.setting_020b", 0x4554E9A0, 0x30, "e42906e21f689cf2f2885a2a937ed0f4c16722df4c427fa5c3d7888dd39d172c"),
    # Strip lifecycle ledger (deep HSFC trace). The stock release path
    # has no reference count, so these pin the exact code the ledger
    # relies on: pool_free's real free, the job-teardown free of
    # R+0x6c0, the forced-combination gate, the 66 MiB RAW job gate and
    # the RAW predicate.
    ("ring.pool_free_impl", 0x40CDC564, 0xF0, "0e5acbd2800c5e1f6632ed12be78534bd9feac70f4ae885ae5cb6191ba1f66f7"),
    ("ring.job_teardown_free", 0x40E84C04, 0x24, "e05b600684b5f7f4e219aeb1c4d56df9cea212e4ac5107f1323f40b1ee103d64"),
    ("ring.forced_combo_gate", 0x40EC1DBC, 0x50, "fc3ca5656b456f5f657487919eab9fff4745f5f69ace72bf7f6fb47aae962bae"),
    ("ring.raw_job_gate", 0x40E8A580, 0xB0, "fd8146b81f919b16b939136c25ead94d2da78649f5264717e5e514f9f3bed1b8"),
    ("ring.raw_predicate", 0x41051880, 0x28, "5c7389516976d6d5f579c374a32120166968490e98c0ec2636f5a444a78d26b4"),
)

# (name, site address, original instruction word, branch target, link)
SITES = (
    ("pc.mark", 0x40F7F3E4, 0x97FFC3FC, 0x40F703D4, True),
    ("pc.keep", 0x40E89878, 0x9406F0E7, 0x41045C14, True),
    ("pc.restore", 0x40E89884, 0x97F7C35B, 0x40C7A5F0, True),
    ("pc.fill", 0x40E91DE0, 0x94000019, 0x40E91E44, True),
    # UI effective-quality (0x2403) readers. The stock producer derives the
    # i-menu/LiveView enum from the HSFC-forced combination and grade, so these
    # four call sites are re-routed to the Port's ordinary-key mirror.
    ("pc.qmenu_icon_read", 0x404FE6D0, 0x97FC0580, 0x403FFCD0, True),
    ("pc.view_q_read_a", 0x404EDFCC, 0x97FC4741, 0x403FFCD0, True),
    ("pc.view_q_read_b", 0x404EE0BC, 0x97FC4705, 0x403FFCD0, True),
    ("pc.ui_batch_get", 0x406E8978, 0x97FFC486, 0x406D9B90, True),
)

# Function-entry replacement: the gate replays this first instruction when the
# Port is inactive, so the hash and exact word are pinned separately.
ENTRY_SITES = (
    ("pc.star", 0x40EC2ED4, 0x51000F89, 0x40EC2ED8),
    ("pc.tier", 0x40EC13AC, 0x51000FAA, 0x40EC13B0),
    ("pc.hsfc_entry", 0x403BDD94, 0xF81E0FFE, 0x403BDD98),
)


def offset(address):
    if BASE <= address < BASE + 0x40000000:
        return address - BASE
    raise ValueError(f"C2.01 address {address:#x} is outside the pinned image")


def word(original, address):
    return struct.unpack_from("<I", original, offset(address))[0]


def branch_target(branch, site):
    immediate = branch & 0x03FFFFFF
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return (site + (immediate << 2)) & 0xFFFFFFFFFFFFFFFF


def in_stage6_mapped(address, size):
    if size <= 0:
        return False
    end = address + size
    return ((STAGE6_SAFE_BEGIN <= address and end <= STAGE6_SAFE_END) or
            (STAGE6_DDR_BEGIN <= address and end <= STAGE6_DDR_END))


def window_flags(address, size):
    if in_stage6_mapped(address, size):
        return 0
    return FX_Z63_PREIMAGE_DEFERRED | FX_Z63_PREIMAGE_HOST_VERIFIED


def audit_ranges():
    deferred = []
    for name, address, size, _digest in WINDOWS:
        flags = window_flags(address, size)
        if flags:
            deferred.append({"name": name, "address": f"{address:#x}",
                             "bytes": size, "flags": flags})
    return {
        "safe_rodata_range": [f"{STAGE6_SAFE_BEGIN:#x}", f"{STAGE6_SAFE_END - 1:#x}"],
        "stage6_mapped_code_range": [f"{BASE:#x}", f"{STAGE6_SAFE_BEGIN - 1:#x}"],
        "windows_deferred": deferred,
    }


def validate(original):
    """Return pinned rows or raise ValueError with the first mismatch."""
    digest = sha256(original).hexdigest()
    expected_sha = os.environ.get("FENESTRA_C201_IMAGE_SHA256", "").strip().lower()
    if expected_sha and digest != expected_sha:
        raise ValueError(f"C2.01 image SHA-256 differs: {digest}")
    rows = []
    for name, address, size, expected in WINDOWS:
        start = offset(address)
        actual = sha256(original[start:start + size]).hexdigest()
        if actual != expected:
            raise ValueError(f"{name} preimage differs at {address:#x}+{size:#x}")
        rows.append((name, address, size, bytes.fromhex(expected)))
    for name, site, expected, target, link in SITES:
        actual = word(original, site)
        if actual != expected:
            raise ValueError(f"{name} instruction differs at {site:#x}: {actual:#010x}")
        opcode = actual >> 26
        if opcode not in ((0x25,) if link else (0x05,)):
            raise ValueError(f"{name} is not a {'BL' if link else 'B'} at {site:#x}")
        if branch_target(actual, site) != target:
            raise ValueError(f"{name} branch target differs at {site:#x}")
    for name, site, expected, resume in ENTRY_SITES:
        actual = word(original, site)
        if actual != expected:
            raise ValueError(f"{name} entry word differs at {site:#x}: {actual:#010x}")
        if resume != site + 4:
            raise ValueError(f"{name} resume mismatch")
    values = struct.unpack_from("<6I", original, offset(0x42BD9A24))
    if values != (0, 1, 6, 0, 1, 3):
        raise ValueError("C15/C30 release value vectors differ")
    c60_values = struct.unpack_from("<3I", original, offset(0x42BD9A3C))
    c120_values = struct.unpack_from("<3I", original, offset(0x42BD9A54))
    if c60_values != (0, 1, 5) or c120_values != (0, 1, 4):
        raise ValueError("C60/C120 release value vectors differ")
    keys = struct.unpack_from("<3I", original, offset(0x42BD9A48))
    if keys != (0x0600020A, 0x06000209, 0x0600020B):
        raise ValueError("C15/C30 release key vector differs")
    modes = struct.unpack_from("<7I", original, offset(0x42BDB528))
    if modes != (0x2E12, 0x2E13, 0x2E14, 0x2E15, 0x2EA8, 0x2EA7, 0x2ECE):
        raise ValueError("release mode table differs")
    record = struct.unpack_from("<6Q", original, offset(0x4554E430))
    if record != (0x06000507, 0, 0xA02B69740, 0xA02B69750, 0x40EB7298, 0x40EB74DC):
        raise ValueError("RAW recording 0x06000507 setting record differs")
    release_record = struct.unpack_from("<6Q", original, offset(0x4554E9A0))
    if release_record != (0x0600020B, 0xA02B69BF0, 0xA02B69C00, 0xA02B69C10,
                          0x40EC8AE4, 0x40EC8EE8):
        raise ValueError("release mode 0x0600020b setting record differs")
    he_star = struct.unpack_from("<11I", original, offset(0x43EAD7B4))
    he = struct.unpack_from("<11I", original, offset(0x43EAD7E0))
    if he_star[6] != 0x2D79 or he[6] != 0x2D7A:
        raise ValueError("HE/HE* RAW recording rows differ")
    return rows


def assembly_rows(rows):
    lines = [".p2align 3", ".global fx_z63_raw_precapture_preimages",
             "fx_z63_raw_precapture_preimages:"]
    for _name, address, size, expected in rows:
        flags = window_flags(address, size)
        lines.append(f".quad {address:#x}")
        lines.append(f".word {size:#x},{flags:#x}")
        lines.append(".byte " + ",".join(str(byte) for byte in expected))
    lines.extend((".quad 0", ".word 0,0", ".byte " + ",".join("0" for _ in range(32))))
    return lines
