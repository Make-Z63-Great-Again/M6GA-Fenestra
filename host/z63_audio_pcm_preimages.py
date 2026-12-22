"""Pinned C2.01 preimages for the AUCTRL msg 0x111 PCM capture hook.

Source of truth: Make-Z63-Great-Again/Z-Firmware-Analysis
docs/Z6_3/AUDIO_PCM_CAPTURE.md (commit b2cf447).  WINDOWS/SITES and the
structural checks below are copied verbatim from that repository's
scripts/z63_audio_pcm_preimages.py; only ENTRY_SITE is added for the Port
route table.  Tuple layout matches the other host/z63_*_preimages.py.
"""
from hashlib import sha256
import struct

BASE = 0x40160000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
DATA_BYTES = 0x3D9028
STAGE6_SAFE_BEGIN = 0x41800000
STAGE6_SAFE_END = 0x451F9000
STAGE6_DDR_BEGIN = 0xA00000000
STAGE6_DDR_END = 0xA40000000
FX_Z63_PREIMAGE_DEFERRED = 1
FX_Z63_PREIMAGE_HOST_VERIFIED = 2
IMAGE_SHA256 = "236bbd874e0942fd91fb54a99af456f4ebcc0fd966af930753c43efd1839fe87"

WINDOWS = (
    ("pcm.msg111", 0x40c81400, 0x200, "f9245120a574f40a914688b6a901bc0e157cfe1ec0a36b9056bba95b3ff7426e"),
    ("auctrl.msg122", 0x40c81600, 0x200, "908bcabf6fb5b7fcb3a41ab833d1b1232eba90947b50898b3f696b918f3dfb69"),
    ("auctrl.msg123", 0x40c81800, 0x200, "88d5318b189b3700cb55fd57c33fa554874aca2371631fa047cf9b8f5762f28a"),
    ("auctrl.svc", 0x40c80600, 0x200, "7df8268717fd1ffe458d0d90c2ccb1ceccce37dfb73c7abb920d148d45674f10"),
    ("auctrl.create", 0x40c7ee00, 0x200, "946082dfaf84a9ed6af4451f60b4e53260e44581c59b3b354ff32c32cd6ecf23"),
    ("auctrl.start", 0x40c7aa00, 0x200, "4b3fdb04f881a8e2da99270e8c3284df17feb2a2c3a159a091eb59450ae18ee5"),
    ("task.prim", 0x40c00a00, 0x200, "a174d2708915d63b54730fbc71f17a9936f0d53593e384d40ff6077ff99b3bf0"),
    ("aubuff.msg702", 0x40c7ae00, 0x200, "50cabfd0c2c29a12e196efbfb82b3e2e88afd387d8f06c50a707f6dd138d8490"),
    ("aubuff.msg704", 0x40c7b000, 0x200, "7139e2974f8f3d8669fa16b20aef88479e010d96ae7ee68ac3d8b79af9ce18b6"),
    ("aubuff.msg70c", 0x40c7b400, 0x200, "44ad379e8e9340e6b70fdab0678184746fd79fbf1ba0fa51ea4273f96e244e8c"),
    ("aubuff.dma", 0x40c7c000, 0x200, "1b280417fee5b449557f187d3df62c249dbe6003e73e83873a5ccff5186a97f3"),
    ("aubuff.rd_task", 0x40c7bc00, 0x200, "61e6525c9aa12a4a63a04c86c8111f4190e1d30151adae033bfc775cb3d3b02b"),
    ("aubuff.cb_a", 0x40c82c00, 0x200, "62131d646e012a8b0532f7ce4621a4ceaa0dd0a32c6e26ab1dc1bab8a075678f"),
    ("aubuff.cb_b", 0x40c82e00, 0x200, "f6df27e0d4a9a10b75f6f8a9babc6009dbf3e67f22f297bf12539059443edda7"),
    ("audap.handler", 0x40e46e00, 0x200, "c2bf06b0760ec2ea7096ab974fe2ad83800d7dd137197ffe4d771c1c8b9370f5"),
    ("audap.movie_a", 0x40e46a00, 0x200, "189f6e7176ce7ecfdd1b4c5e25135d8d8108de5b13ff05a957ffeb2da00a30b8"),
    ("audap.capture_cb", 0x40e47200, 0x200, "8f3f051b33dcf502a7694994dc51051d827fdc7f70b6ba5daaf72b104b510fb2"),
    ("audap.wav", 0x40e47800, 0x200, "bb2247dd4d8d01b29893ec3dd9519648f506795a656489b8bef84d14e78bbf0e"),
    ("audap.lpcms", 0x40e47a00, 0x200, "c62864fe6b193e4b912feaee0daf43a18d656f081be368136fef4fe3b20f013f"),
    ("lpcms.sync", 0x40ca0a00, 0x200, "47532670bc85767030d6b3798f86dc5f50424eb9628d69fac0d82d9d5b051c33"),
    ("config.svc", 0x40d27600, 0x200, "b3eea314bb75f9ad33601d163edfe8916b265ad16e4f8cdabe665110a2c3ff66"),
    ("config.submit", 0x40d28000, 0x200, "5cfc649b3d6df4af4716354939323baa4c694f650550f719d4eb2673fbd5f0dc"),
    ("config.handler", 0x40d29400, 0x200, "34a578c651912a337fcfd07339b8e36485a7eedb029255db050d296ee1e15a0b"),
    ("ro.rate_tables", 0x41864000, 0x200, "9afdcab029779e803bfc02585836a24983cb9c0414ab648f46bb1e67564a2689"),
    ("ro.dma_cfgA", 0x4184b400, 0x200, "c85d21fab8ae344149d6ac977fc0657dd901bd8644d9f0042973981fcfadc68f"),
    ("ro.dma_cfgB", 0x4184b600, 0x200, "94a890979eb86c783c6891f6e80183199499b4fff769477fccef76e11133dcb8"),
    ("ro.wav_tpl", 0x440b9600, 0x200, "b9adb36c59430a4382850f536cfc1cee71faad0f938d04411bb42a9bd9419640"),
    ("ro.lpcms", 0x42ac0200, 0x200, "f92c9fabd718a7497f1943e753b328838dd71974871ffab1c24b057a4ff1c063"),
    ("ro.cb_jump", 0x41863e00, 0x200, "95cb8b248fe0592b264488dc1b6e100bcbc8d12931d6f72118ee0315d114af21"),
)

# (name, site, expected word, resume VA).  The route replaces the movz at the
# site with `b z63_audio_nf_gate`; the gate filters, then executes the
# displaced movz/movk chain and branches to resume.
ENTRY_SITE = ("pcm.msg111.hook_mov", 0x40C814C8, 0xD29F4B08, 0x40C814DC)

SITES = (
    ("pcm.msg111.cb1_call", 0x40C81500, 0xD63F0100),
    ("pcm.msg111.cb2_call", 0x40C8152C, 0xD63F0100),
)

CALLBACK_JUMP = bytes((0x22, 0x00, 0x05, 0x0A, 0x0F, 0x14, 0x19, 0x1E))
FORMAT_TABLE_2 = bytes((1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2))
WAV16_VA = 0x440B9644
WAV24_VA = 0x440B9670
WAV_FMT = struct.Struct("<4sI8sIHHIIHH4sI")
AUDAP_CONST_VA = 0x440B96D0


def offset(address):
    if DATA_VA <= address < DATA_VA + DATA_BYTES:
        return address - DATA_VA + DATA_OFFSET
    if BASE <= address < BASE + 0x40000000:
        return address - BASE
    raise ValueError(f"C2.01 address {address:#x} is outside the pinned image")


def read_words(original, address, count):
    return struct.unpack_from(f"<{count}I", original, offset(address))


def movz_movk(original, addresses):
    value = None
    for index, site in enumerate(addresses):
        word = struct.unpack_from("<I", original, offset(site))[0]
        op = word & 0xFF800000
        if index == 0:
            if op != 0xD2800000:
                return None
            value = (word >> 5) & 0xFFFF
        elif op == 0xF2800000:
            shift = ((word >> 21) & 3) * 16
            value |= ((word >> 5) & 0xFFFF) << shift
        else:
            return None
    return value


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


def validate(original):
    if sha256(original).hexdigest() != IMAGE_SHA256:
        raise ValueError("C2.01 image SHA-256 differs")
    rows = []
    for name, address, size, expected in WINDOWS:
        start = offset(address)
        if sha256(original[start:start + size]).hexdigest() != expected:
            raise ValueError(f"{name} preimage differs at {address:#x}+{size:#x}")
        rows.append((name, address, size, bytes.fromhex(expected)))
    name, site, expected, _resume = ENTRY_SITE
    if struct.unpack_from("<I", original, offset(site))[0] != expected:
        raise ValueError(f"{name} hook word differs at {site:#x}")
    for name, site, expected in SITES:
        if struct.unpack_from("<I", original, offset(site))[0] != expected:
            raise ValueError(f"{name} word differs at {site:#x}")
    if movz_movk(original, (0x40C814C8, 0x40C814D0, 0x40C814D4, 0x40C814D8)) != 0xA02E7FA58:
        raise ValueError("msg 0x111 first callback slot chain differs")
    if movz_movk(original, (0x40C81504, 0x40C81508, 0x40C8150C, 0x40C81510)) != 0xA02E7FAC8:
        raise ValueError("msg 0x111 second callback slot chain differs")
    if read_words(original, 0x40C8184C, 2) != (0xF9000128, 0xA9007D5F):
        raise ValueError("msg 0x122 slot install differs")
    if original[offset(0x41863F88):offset(0x41863F88) + 8] != CALLBACK_JUMP:
        raise ValueError("callback slot jump table differs")
    if original[offset(0x4186401C):offset(0x4186401C) + 12] != FORMAT_TABLE_2:
        raise ValueError("format code table differs")
    if read_words(original, AUDAP_CONST_VA, 4) != (2, 0x780, 0, 0x1E0):
        raise ValueError("AudAp capture constant differs")
    h16 = WAV_FMT.unpack_from(original, offset(WAV16_VA))
    h24 = WAV_FMT.unpack_from(original, offset(WAV24_VA))
    if h16 != (b"RIFF", 0xAFC824, b"WAVEfmt ", 16, 1, 2, 48000, 0x2EE00, 4, 16,
               b"data", 0xAFC800):
        raise ValueError("16-bit WAV template differs")
    if h24 != (b"RIFF", 0x107AC24, b"WAVEfmt ", 16, 1, 2, 48000, 0x46500, 6, 24,
               b"data", 0x107AC00):
        raise ValueError("24-bit WAV template differs")
    return rows


def assembly_rows(rows):
    lines = [".p2align 3", ".global fx_z63_audio_pcm_preimages",
             "fx_z63_audio_pcm_preimages:"]
    for _name, address, size, expected in rows:
        flags = window_flags(address, size)
        lines.append(f".quad {address:#x}")
        lines.append(f".word {size:#x},{flags:#x}")
        lines.append(".byte " + ",".join(str(byte) for byte in expected))
    lines.extend((".quad 0", ".word 0,0", ".byte " + ",".join("0" for _ in range(32))))
    return lines
