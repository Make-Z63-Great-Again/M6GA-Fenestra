"""Pinned C2.01 preimages for the Item 51 in-camera pixel-shift slice.

Every code window, native retouch page, pixel-shift setting key and completion
event site used by the Port is pinned against the unmodified C2.01 image.
Mapped windows are hashed at runtime; windows outside the stage-6 page-table
range are host-verified and marked flags=0x3 so the runtime never faults on
them.  The stock image has no NEFX string, extension or writer, so this slice
uses an explicit FNX1 stream envelope and never claims Nikon NX compatibility.
"""
from hashlib import sha256
import struct

BASE = 0x40160000
STAGE6_SAFE_BEGIN = 0x41800000
STAGE6_SAFE_END = 0x451F9000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
IMAGE_SHA256 = __import__('os').environ.get('FENESTRA_C201_IMAGE_SHA256', "0000000000000000000000000000000000000000000000000000000000000000")
FX_Z63_PREIMAGE_DEFERRED = 1
FX_Z63_PREIMAGE_HOST_VERIFIED = 2

# (name, virtual address, byte length, SHA-256 of unmodified C2.01 bytes)
WINDOWS = (
    ("pixel.cfg", 0x441e473c, 0x90, "8877b6bdf874e1edc1df7883292bfb930dfa7818cf94626db6eb09b312e6f5e0"),
    ("pixel.mode_read", 0x40894cf8, 0x44, "a2aca196af8c716f8f2b995411f741f0c7643696dd838368eb740aeeaf12f511"),
    ("pixel.count_read", 0x40894fa8, 0x40, "65032ef3f62626789dcb3d0ee57d96c591b474e7500678c0c153f92126aa583b"),
    ("pixel.delay_read", 0x40895260, 0x38, "931f13d546e8e1d046fa588bdda9175655246620244c20a2f4d359bf69cb97c1"),
    ("pixel.interval_read", 0x40895508, 0x60, "6ff09be10a9761d2261356b4c37f9147b597e5b589cc9d231b6fc720fe017315"),
    ("pixel.mode_write", 0x40894dc4, 0x58, "4c3d0d07d49e6bfe7c30ed9fd31364a0ec6c91fe9bf46178cd346ff4ce557400"),
    ("pixel.count_write", 0x40895074, 0x50, "1e2a6f1e09d04fe4ed8056f6e8baef0792ad72db944d5efdfc428b8ebf1eda36"),
    ("pixel.delay_write", 0x40895328, 0x54, "fae00f34a813d80fc5f57fe3735a109021d0ef52b120ca775846f22ef640dd4a"),
    ("pixel.interval_write", 0x408955a8, 0x34, "9e3a6a54d2bf1e390f0fb4d2dcc3de634813dd81942b23821edf7f40b8875a1f"),
    ("pixel.menu", 0x40626380, 0x680, "faaa5ada48f2b3ff2ed6e105c832d0a8e370aacec0dc1a6006b825c38a50012e"),
    ("pixel.engine", 0x40faa660, 0x100, "9de9e6f3027718890f73f6eeb33bffa9fd0ae1c5a062a711c8b4d933c5d4fce6"),
    ("pixel.complete", 0x40e83108, 0x110, "9426e19525fe704caa705597db9f2681371eebab70cb358e02234f525f041906"),
    ("pixel.complete_alt", 0x40e81d98, 0x50, "aaf5493e30a1c538884c0b1ef42557ca24b98f8a4c7c107434b0ebe7c0eb1275"),
    ("pixel.job_create", 0x40e7edf8, 0xf0, "1ec54aa8b145494f54f73e8e97f3fd74729571e7785cf7f3c290930407edb764"),
    ("pixel.retouch_page", 0xa02916170, 0x60, "39d3bb6c1a91c3f7c645a2459b384980ccfe96f7fee02404126b2a927cf87102"),
    ("pixel.retouch_desc", 0xa028c65e0, 0x40, "de286dffb536ac090605ae04eb2209084a1eeba68ac3ea1bbddd63904ea9fc75"),
    ("pixel.retouch_header", 0x43c2f168, 0x110, "7449296d9bb8aad154c9bc672a7e09c93e266c5d27429f9de82fc0b2ec536986"),
    ("pixel.retouch_rows", 0x43c2f1f0, 0x1e4, "4b32aff08210142efcd8022fd532d221b597294528b4e018b4a1bb6f2dee2e40"),
    ("pixel.retouch_events", 0x43c2f3d8, 0x58, "eff3d85c68259c2dc9eef80d468366cca280e16c50b6aa6acdf65fc1517f343e"),
    ("pixel.retouch_callbacks", 0xa028fae00, 0x28, "311ce8feb246290227547ab2c6384078254818544f5b40fa0893035323123a4d"),
    ("pixel.retouch_handlers", 0x43c5c2f8, 0x240, "38830315b661e9b7875d8cc5b0bd71f6506bf515c675a38f28f66a04ba3f1165"),
    ("pixel.retouch_registry", 0x45303170, 0x58, "f54a7fb1b431a350ce8f7383596c66e028f9a393bd3492195c243c7650d070a6"),
    ("pixel.card_rename", 0x402e66ec, 0x30, "c75c493d6f3b4c9d2f215da09938a4f7e980ebdfc3f703ccbf26d00e118dc4a8"),
    ("pixel.card_open", 0x402e3674, 0x60, "a06921944206e714eec637b7e697852e152841aceab1e39b476bc123db37b407"),
    ("pixel.card_write", 0x402e37e0, 0x70, "93fa3a08ec6a2457845ceb4ea3870a23e9bc14a36e9c12af8e85184fe37c25c9"),
    ("pixel.card_remove", 0x402e673c, 0x50, "76b0cc43df6b8253ae498de19b281bf315c81ead87d2b0a33feaa98289234442"),
    ("pixel.dir_open", 0x402e695c, 0x60, "b231515625bb188d77c3f7d9d7544ac4c3d7369a529af41274caaa80667f3b18"),
    ("pixel.dir_next", 0x402e6a0c, 0x50, "201f324f80a8ab463984db55c5fea5a0c0224070124917fa85a012a39d848d15"),
    ("pixel.dir_close", 0x402e6a5c, 0x30, "3c3727ec7198912f71126a65479a4ba0655badd9f41f1e3ee8dff48e7c31514f"),
    ("pixel.setting_get", 0x403ffcd0, 0x4, "46ddad87c3894407756c6f2563431fa6563d5a8dad4e12ec7dce2b0c04c308a8"),
)

# (name, address, expected instruction word, branch target, link)
SITES = (
    ("mode.read", 0x40894d04, 0x941dbcda, 0x4100406c, True),
    ("mode.write", 0x40894e04, 0x320787e0, None, False),
    ("mode.write_call", 0x40894e08, 0x94004121, 0x408a528c, True),
    ("count.read", 0x40894fb4, 0x941dbc2e, 0x4100406c, True),
    ("count.write_call", 0x408950bc, 0x94004074, 0x408a528c, True),
    ("delay.read", 0x4089526c, 0x941dbb80, 0x4100406c, True),
    ("delay.write_call", 0x40895368, 0x94003fc9, 0x408a528c, True),
    ("interval.read", 0x40895518, 0x941dbad5, 0x4100406c, True),
    ("interval.write_call", 0x408955c0, 0x94003f33, 0x408a528c, True),
    ("engine.count", 0x40faa6e4, 0x940165a2, 0x41003d6c, True),
    ("engine.interval", 0x40faa6f4, 0x9401659e, 0x41003d6c, True),
    ("engine.delay", 0x40faa700, 0x9401659b, 0x41003d6c, True),
    ("menu.mode", 0x4062653c, 0x97f765e5, 0x403ffcd0, True),
    ("menu.count", 0x406265c4, 0x97f765c3, 0x403ffcd0, True),
    ("menu.delay", 0x406267e4, 0x97f7653b, 0x403ffcd0, True),
    ("menu.interval", 0x406268cc, 0x97f76501, 0x403ffcd0, True),
)

WORDS = (
    ("mode.key.read", 0x40894d00, 0x320787e0),
    ("mode.key.write", 0x40894e04, 0x320787e0),
    ("count.key.read", 0x40894fac, 0x5280c020),
    ("count.key.write_hi", 0x408950b8, 0x72a04000),
    ("delay.key.read", 0x40895264, 0x5280c040),
    ("delay.key.write", 0x40895360, 0x5280c040),
    ("interval.key.read", 0x40895510, 0x5280c060),
    ("interval.key.write", 0x408955b8, 0x5280c060),
    ("menu.mode.read", 0x40626538, 0x320787e0),
    ("menu.mode.write", 0x4062658c, 0x320787e0),
    ("menu.count.read", 0x406265bc, 0x5280c020),
    ("menu.delay.read", 0x406267dc, 0x5280c040),
    ("menu.interval.read", 0x406268c0, 0x5280c060),
    ("engine.count", 0x40faa6d8, 0x5280c033),
    ("engine.interval", 0x40faa6ec, 0x5280c060),
    ("engine.delay_add", 0x40faa6fc, 0x11000660),
    ("complete.move9", 0x40e831f8, 0x52800120),
    ("complete.movek40e", 0x40e83200, 0x72a081c0),
    ("complete.branch", 0x40e83210, 0xd61f0040),
    ("complete_alt.move9", 0x40e81dc8, 0x52800120),
    ("complete_alt.movek40e", 0x40e81dd4, 0x72a081c0),
    ("complete_alt.branch", 0x40e81ddc, 0xd61f0040),
    ("job.callback.lo", 0x40e7eea4, 0xd2862109),
    ("job.callback.hi", 0x40e7eeac, 0xf2a81d09),
    ("job.callback.store", 0x40e7eed0, 0xf9027289),
)

RETOUCH_TEXTS = (0x3b3, 0x3ad, 0x3b6, 0x3ac, 0x448, 0x3b7,
                 0x3b8, 0x3bb, 0x3ae, 0x3b2, 0x577)
RETOUCH_IDS = (0x3c49, 0x3df7, 0x3c08, 0x3d0b, 0x3d12, 0x3d17,
               0x3d1b, 0x3d21, 0x3dfa, 0x3caa, 0x3c21)
RETOUCH_CALLBACKS = (0x405622ac, 0, 0x403c32c8, 0x405622fc, 0)
RETOUCH_LABELS = (
    "RAW processing", "Trim", "Resize", "D-Lighting", "Disable",
    "Straighten", "Distortion control", "Perspective control",
    "Monochrome", "Overlay pictures", "Trim video",
)
ENGLISH_TEXT_META = 0x433505B8
ENGLISH_TEXT_BASE = 0x433C9468


def offset(address):
    if BASE <= address < BASE + 0x40000000:
        return address - BASE
    if DATA_VA <= address < DATA_VA + 0x3D9028:
        return address - DATA_VA + DATA_OFFSET
    raise ValueError(f"C2.01 address {address:#x} is outside the pinned image")


def branch_target(word, site):
    immediate = word & 0x03FFFFFF
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return (site + (immediate << 2)) & 0xFFFFFFFFFFFFFFFF


def in_stage6_mapped(address, size):
    end = address + size
    return ((STAGE6_SAFE_BEGIN <= address and end <= STAGE6_SAFE_END) or
            (0xA00000000 <= address and end <= 0xA40000000))


def in_safe_rodata(address, size):
    return size > 0 and 0x41800000 <= address and address + size <= 0x451F9000


def window_flags(address, size):
    if in_stage6_mapped(address, size):
        return 0
    return FX_Z63_PREIMAGE_DEFERRED | FX_Z63_PREIMAGE_HOST_VERIFIED


def _word(original, address):
    return struct.unpack_from("<I", original, offset(address))[0]


def english_text(original, text_id):
    start = struct.unpack_from("<I", original, offset(ENGLISH_TEXT_META) + text_id * 4)[0]
    end = struct.unpack_from("<I", original, offset(ENGLISH_TEXT_META) + (text_id + 1) * 4)[0]
    base = offset(ENGLISH_TEXT_BASE)
    if end < start or base + end > len(original):
        raise ValueError(f"English text {text_id} is outside the pinned table")
    return original[base + start:base + end].decode("utf-16le")


def validate(original):
    digest = sha256(original).hexdigest()
    if digest != IMAGE_SHA256:
        raise ValueError(f"C2.01 image SHA-256 differs: {digest}")
    rows = []
    for name, address, size, expected in WINDOWS:
        start = offset(address)
        actual = sha256(original[start:start + size]).hexdigest()
        if actual != expected:
            raise ValueError(f"{name} preimage differs at {address:#x}+{size:#x}")
        rows.append((name, address, size, bytes.fromhex(expected)))
    for name, site, expected, target, link in SITES:
        actual = _word(original, site)
        if actual != expected:
            raise ValueError(f"{name} instruction differs at {site:#x}: {actual:#010x}")
        if target is not None:
            opcode = actual >> 26
            if opcode not in ((0x25,) if link else (0x05,)) or branch_target(actual, site) != target:
                raise ValueError(f"{name} branch differs at {site:#x}")
    for name, site, expected in WORDS:
        actual = _word(original, site)
        if actual != expected:
            raise ValueError(f"{name} word differs at {site:#x}: {actual:#010x}")

    page = struct.unpack_from("<12Q", original, offset(0xA02916170))
    if page[0] != 0x33B0002 or page[5] != 0xA028FAE00 or page[10] != 0xA028C65E0:
        raise ValueError("retouch page 0x33b identity/linkage differs")
    desc = struct.unpack_from("<8Q", original, offset(0xA028C65E0))
    if desc[:4] != (0x1002, 0x43C2F168, 0x43C2F1F0, 0x43C2F3D8) or desc[4] != 11:
        raise ValueError("retouch page descriptor differs")
    rows_off = offset(0x43C2F1F0)
    for index, (text, row_id) in enumerate(zip(RETOUCH_TEXTS, RETOUCH_IDS)):
        row = struct.unpack_from("<11I", original, rows_off + 44 * index)
        if row[0] != text or row[6] != row_id:
            raise ValueError(f"retouch row {index} differs")
    if english_text(original, 2501) != "Retouch":
        raise ValueError("text 2501 is no longer Retouch")
    if english_text(original, 2195) != "Pixel shift shooting" or \
            english_text(original, 2196) != "Pixel shift shooting mode":
        raise ValueError("pixel-shift resource labels differ")
    if tuple(english_text(original, text_id) for text_id in RETOUCH_TEXTS) != RETOUCH_LABELS:
        raise ValueError("retouch page row labels differ")
    callbacks = struct.unpack_from("<5Q", original, offset(0xA028FAE00))
    if callbacks != RETOUCH_CALLBACKS:
        raise ValueError("retouch callbacks differ")
    registry = struct.unpack_from("<11Q", original, offset(0x45303170))
    if registry[0] != 0x33B0002 or registry[5] != 0xA028FAE00 or registry[10] != 0xA028C65E0:
        raise ValueError("retouch dynamic registry differs")
    if b"NEFX" in original or b"N\x00E\x00F\x00X\x00" in original:
        raise ValueError("unexpected NEFX token in stock C2.01 image")
    return rows


def audit_ranges():
    return {
        "stage6_mapped_code": [f"{STAGE6_SAFE_BEGIN:#x}", f"{STAGE6_SAFE_END - 1:#x}"],
        "stage6_mapped_ddr": [f"{0xA00000000:#x}", f"{0xA40000000 - 1:#x}"],
        "outside_safe_rodata": [
            {
                "name": name, "address": f"{address:#x}", "bytes": size,
                "flags": window_flags(address, size),
            }
            for name, address, size, _digest in WINDOWS
            if not in_safe_rodata(address, size)
        ],
        "deferred": [
            {"name": name, "address": f"{address:#x}", "bytes": size,
             "flags": window_flags(address, size)}
            for name, address, size, _digest in WINDOWS
            if window_flags(address, size) != 0
        ],
    }


def assembly_rows(rows):
    lines = [".p2align 3", ".global fx_z63_c24_preimages", "fx_z63_c24_preimages:"]
    for _name, address, size, expected in rows:
        flags = window_flags(address, size)
        lines.append(f".quad {address:#x}")
        lines.append(f".word {size:#x},{flags:#x}")
        lines.append(".byte " + ",".join(str(byte) for byte in expected))
    lines.extend((".quad 0", ".word 0,0",
                  ".byte " + ",".join("0" for _ in range(32))))
    return lines
