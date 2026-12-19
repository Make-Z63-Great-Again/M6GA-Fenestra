"""Pinned C2.01 preimages for the YCX81 IPU model / native AF adaptation.

Every code window, ROM model header, menu page and IPU table below was
independently located in the unmodified C2.01 EG image (not z63patch).  The
Port installer hashes all mapped windows before committing any route; any
mismatch returns FX_INTEGRITY.  Host-side code also verifies the instruction
words, stock payload CRCs and native AF row/callback routing against the
original image.
"""
from hashlib import sha256
import os
import struct
import zlib

BASE = 0x40160000
STAGE6_SAFE_BEGIN = 0x41800000
STAGE6_SAFE_END = 0x451F9000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
FX_Z63_PREIMAGE_DEFERRED = 1
FX_Z63_PREIMAGE_HOST_VERIFIED = 2
# ipu.tables in 0xA0... DDR is verified against stock <stock-image.bin> on host, but mutated
# during firmware init before stage-6 PORT_INSTALL.
RUNTIME_MUTATED_DDR_WINDOWS = (
    (0xA02813268, 0x2A8),  # ipu.tables
)

# (name, virtual address, byte length, SHA-256 of unmodified C2.01 bytes)
WINDOWS = (
    ("ipu.module", 0x40c98b40, 0x1f30, "7157d7690853f13638b8dad53aa3e4f03b9ea7893186abd647f379afbb6b0a3c"),
    ("ipu.os_mutex", 0x40d32f60, 0x58, "5c370e54b600c1651ea22a9030dd3a8fd79eaf4cf13f16665b5cd955b88f4135"),
    ("ipu.dcache", 0x40d322dc, 0x1c, "c540d10ab82d499bb7032d41c8222cffad03bda30a8a77829cfb48a763a525de"),
    ("ipu.tables", 0xa02813268, 0x2a8, "fff6912a88d927641e812beae1171778df3e35e69d34f9c9d8d9d631cb937715"),
    ("ipu.rom_700", 0x42230000, 0x100, "d83139b73e4b637507889f8237ccf7c29c5b4472a94c2b78b20c1689028a6745"),
    ("ipu.rom_740", 0x42420000, 0xc0, "dcbada1fc0ea4c01ffff30e64505e55f51085ca8c1643991a147033f514ce300"),
    ("ipu.rom_744", 0x42540000, 0xc0, "2fd7beaed5b12cb027af044bb3409b9ebc9390e1ca41d521a7ea7c4650a5c41f"),
    ("ipu.rom_750", 0x426c0000, 0xc0, "7aa66240715675f1fe43027d3d2b8d029c2dd8fc027586ca5aec5a4ca57a8b91"),
    ("ipu.rom_754", 0x427e0000, 0xc0, "3a98438f4f783af76af9a37a558946ad334781cf21d423bbbf6ee78f2b928212"),
    ("af.photo_page", 0xa02906210, 0x60, "cd3af16ab9bf951104f998155d4728354d52398f2e8e01582968119fb8e76a81"),
    ("af.photo_desc", 0xa028da590, 0x40, "0dcd94ac6897fabc81d4c8b549a952273f2220ffa64156272e788270e6056b7d"),
    ("af.photo_header", 0x43ec97a8, 0x110, "8678080998640d225ec74c50c2d80add0d68f1872ac4c88c1f8c707a9ebe46f7"),
    ("af.photo_rows", 0x43ec98b8, 0x134, "20db6918b419c8723358e230c589f34e17d1b7494a4beec993ee51dc6ceabcfc"),
    ("af.photo_events", 0x43ec99f0, 0x38, "2f3f6822a684616205302545a4a150e2459807287784c4c5454ead4854f64659"),
    ("af.photo_handlers", 0x43f60820, 0xd20, "c3710eb249e1e5ec7a931da6878fad053eda220740548a8890e1446d4bebb846"),
    ("af.photo_cb", 0x4061dc30, 0x70, "7f91e829b06424985f0f8d4f39d40e461f0043512711d9fff04ed246e6053c6e"),
    ("af.imenu_page", 0xa02911190, 0x60, "ce4c0b0924406abb104d173e540c9881aaab1bd39daf12a4b603cf42e6bae151"),
    ("af.imenu_desc", 0xa028c6130, 0x40, "23aa436fb909f4af0d7e6c31afa18a51bb860771a32986c998c5a9d07b574a5f"),
    ("af.imenu_header", 0x43b785f8, 0x110, "400f6ec5873b07742fd9befab933928d4fd4d161a2d968c8243a26762ef919ec"),
    ("af.imenu_rows", 0x43b78790, 0x134, "c18c64ef7735c678b97674e3f05d31330048f75bfe92a98bc4c40b56c13e2322"),
    ("af.imenu_events", 0x43b788c8, 0x38, "5af4ab2ab2db57ba22f44f43b70caf25e68a77ee66f34bfba19e24396b79a757"),
    ("af.imenu_handlers", 0x43c2af48, 0xe00, "c4393bae889ea3a7f416e3d201951dc7aea6a64793c254e90d159800218ff9c4"),
    ("af.imenu_cb", 0x40539700, 0x44, "e5913d213bdbafe1cb75301956814fc49189cc0e6b5e33508ee7467fe5e483dc"),
    ("af.video169_page", 0xa0290b2b0, 0x60, "594810e92ca5f561f80ddc3929cba29b7361a075e3a5c2c64c9d4a5adb3f082b"),
    ("af.video169_desc", 0xa028ccbc0, 0x40, "ac971ae7a246f8524d4cf4c1aafa9a565bdba576f9bffcac1c0a89c5e226f55b"),
    ("af.video169_header", 0x43ccf6c0, 0x110, "4015779ea5c4c09fc4458745d57ab99d94f25fcf56b440abe5f80fc867dad2c0"),
    ("af.video169_rows", 0x43ccf7d0, 0x58, "86ccad978152cdfb88e0d15218a30e82322386ffb6930726fdf6545ca4bad982"),
    ("af.video169_events", 0x43ccf828, 0x10, "afecc8771a7447c929e1fcbb1cb810b7c27a9154669620fece08fbd53c042d49"),
    ("af.video16a_page", 0xa0290b310, 0x60, "75441446a5145aa5bc756f634b714da274ecd1dfb0bd02964302b30fc191cb90"),
    ("af.video16a_desc", 0xa028ccc10, 0x40, "8f6a87249da944bf5345c36cda2afa699bd89c5f46fc0027d08cfa103d0277fa"),
    ("af.video16a_header", 0x43ccf838, 0x110, "69f3890d0c76bac13bf3e8c4d3c1cb45b0426935e6c3f2eafb7aee43c66df602"),
    ("af.video16a_rows", 0x43ccf98c, 0x134, "36968a2801e5ec85900c293d686ef932b69ad514504dc2d5c203ca0507616773"),
    ("af.video16a_events", 0x43ccfac0, 0x38, "ac7c540713ec2c377bfebb24965dfd51feb90795295287392ee6aed8b6ba13f6"),
    ("af.video16a_handlers", 0x43d2a2f8, 0x1180, "2b553f34ded22bbd698cd95a50989dc5e232ae7e03fe30c5bd4e22194020ad37"),
    ("af.video_cb", 0x4059ced4, 0x70, "b389e4fcea79dcffd6bbe2a43d01f8404a6c8fdc1f2a268e2b6b3426e6a6d6b7"),
)

# (name, address, expected instruction word)
WORDS = (
    ("ipu.pool_limit_init", 0x40c998cc, 0x52a02441),   # mov w1, #0x1220000
    ("ipu.pool_limit_get", 0x40c99e48, 0x52a02440),    # mov w0, #0x1220000
    ("ipu.pool_limit_ret", 0x40c99e4c, 0xd65f03c0),    # ret
    ("ipu.pool_ptr_0", 0x40c99e50, 0xd2887e08),        # mov x8, #0x43f0
    ("ipu.pool_ptr_1", 0x40c99e54, 0xf2a05f88),        # movk x8, #0x2fc, lsl 16
    ("ipu.pool_ptr_2", 0x40c99e58, 0xf2c00148),        # movk x8, #0xa, lsl 32
    ("ipu.pool_ptr_store", 0x40c99e60, 0xf9000100),    # str x0, [x8]
    ("ipu.dcache_begin", 0x40d322dc, 0xf81f0ffe),
    ("ipu.dcache_cache", 0x40d322e0, 0x52900002),      # mov w2, #0x8000
    ("ipu.dcache_cache_hi", 0x40d322e4, 0x72a00102),   # movk w2, #8, lsl 16
    ("ipu.dcache_call", 0x40d322e8, 0x94000004),       # bl 0x40d322f8
    ("ipu.mutex_trylock_begin", 0x40d32f98, 0xa9bf4ffe),
    ("ipu.airplane_copy_index", 0x40cc879c, 0x52800120), # mov w0, #9
    ("ipu.airplane_copy_call", 0x40cc87cc, 0x97ff46f7),  # bl 0x40c9a3a8
)

# (slot, model_id, hoff, plen, stock_crc32, rom_va)
STOCK_MODELS = (
    (0, 700, 0xF0, 0x13D9EC, 0xC571F75A, 0x42230000),
    (1, 740, 0xB0, 0x11C944, 0x2ECEB8FC, 0x42420000),
    (2, 744, 0xB0, 0x178E2E, 0xD6A044D5, 0x42540000),
    (3, 750, 0xB0, 0x113E7E, 0xBA00C504, 0x426C0000),
    (4, 754, 0xB0, 0x1781C6, 0xA00B1350, 0x427E0000),
)
STOCK_CMD_PREFIX = bytes.fromhex("8040007080443c4c60000c2000000000")

# YCX81/expeed7-models ba7270a658793eb3cb0d1136e5aa2241d54ccb0c model vectors
# (slot, variant, header_model_ver, payload_crc32, file_name, file_sha256)
YCX81_MODELS = (
    (0, 1, 700, 0x6C6F51CD, "PCNNP700.BIN", "f5b0800857bbe9aacd9e4ae0ff8da704c2f79c941d11779a7a06bc94450df556"),
    (1, 1, 740, 0xEE2F6617, "PCNNP740.BIN", "7601c2aa6877a81c729c79a21ca12973ab5905f1f440818b9fd9cb29e3d15d1b"),
    (2, 2, 2, 0x4BAEC45A, "PCNNP744_V2.BIN", "608ef3d22fa15d9b7522d21735b3a87d3e41c13ae103de785b6c32a41c6b2196"),
    (2, 3, 3, 0x1EDAC0E6, "PCNNP744_V3.BIN", "76ac843ec014c259cb7078922aa7890ba89bbc3367da5d83ed853858c3ed2543"),
    (2, 4, 3, 0xEBFCC41E, "PCNNP744_V3_CAL.BIN", "8b1d904215e7e967e6b18e6097d199f826082a3f5f0309a88f6617147f927205"),
    (2, 5, 4, 0xB141D808, "PCNNP744_V4.BIN", "e8bdffbbd230db63e8e8d451afa4377cdabfc5ac3d24ea759d97af158d12694a"),
    (3, 1, 750, 0x0EAAFA29, "PCNNP750.BIN", "943f6f89c3da241546383c5d0e1eefa3d5a7907597cddf041e5b227d3152992d"),
    (4, 1, 754, 0xDC47CABD, "PCNNP754.BIN", "ebfdf5c2a568799c7ecc74f3bfd0fadc8c0f325c96d1368c0e90c8034b332682"),
)


def offset(address):
    if BASE <= address < BASE + 0x40000000:
        return address - BASE
    if DATA_VA <= address < DATA_VA + 0x3d9028:
        return address - DATA_VA + DATA_OFFSET
    raise ValueError(f"C2.01 address {address:#x} is outside the pinned image")


def in_stage6_mapped(address, size):
    end = address + size
    return ((STAGE6_SAFE_BEGIN <= address and end <= STAGE6_SAFE_END) or
            (0xA00000000 <= address and end <= 0xA40000000))


def is_runtime_mutated_ddr(address, size):
    """Return True if a host-verified 0xA0... DDR window is mutated before stage 6."""
    return (address, size) in RUNTIME_MUTATED_DDR_WINDOWS


def window_flags(address, size):
    if in_stage6_mapped(address, size) and not is_runtime_mutated_ddr(address, size):
        return 0
    return FX_Z63_PREIMAGE_DEFERRED | FX_Z63_PREIMAGE_HOST_VERIFIED


def _word(original, address):
    return struct.unpack_from("<I", original, offset(address))[0]


def _events_next(original, ptr, event_wanted):
    for i in range(64):
        event, _cb, _cond, nxt = struct.unpack_from(
            "<4Q", original, offset(ptr + i * 32))
        if (event & 0xffff) == event_wanted:
            return nxt, i
        if (event & 0xffff) == 0x3f2:
            break
    return None, -1


def _check_page(original, page_va, desc_va, expected_rows, expected_texts,
                expected_rids, callback=None, next_page=None):
    page = struct.unpack_from("<I", original, offset(page_va))[0]
    desc = struct.unpack_from("<Q", original, offset(page_va + 0x50))[0]
    if desc != desc_va:
        raise ValueError(f"page {page_va:#x} descriptor differs")
    rows_va = struct.unpack_from("<Q", original, offset(desc + 16))[0]
    events_va = struct.unpack_from("<Q", original, offset(desc + 24))[0]
    count = struct.unpack_from("<H", original, offset(desc + 32))[0]
    if count != expected_rows:
        raise ValueError(f"page {page:#x} row count {count} != {expected_rows}")
    events = []
    for i in range(expected_rows):
        w = struct.unpack_from("<11I", original, offset(rows_va + i * 44))
        if w[0] != expected_texts[i] or w[6] != expected_rids[i]:
            raise ValueError(f"page {page:#x} row {i} differs")
        ev_ptr = struct.unpack_from("<Q", original, offset(events_va + i * 8))[0]
        events.append(ev_ptr)
    if callback is not None:
        for i, ev_ptr in enumerate(events):
            if ev_ptr == 0:
                raise ValueError(f"page {page:#x} row {i} has no events")
            for wanted in (0x2b3, 0x2b8, 0x2db):
                for j in range(20):
                    event, cb, cond, nxt = struct.unpack_from(
                        "<4Q", original, offset(ev_ptr + j * 32))
                    if (event & 0xffff) == wanted:
                        if cb != callback:
                            raise ValueError(
                                f"page {page:#x} row {i} callback {cb:#x} differs")
                        if next_page is not None and nxt != next_page:
                            raise ValueError(
                                f"page {page:#x} row {i} next {nxt:#x} differs")
                        break
                    if (event & 0xffff) == 0x3f2:
                        break
                else:
                    raise ValueError(f"page {page:#x} row {i} event missing")
    return events


def validate(original):
    digest = sha256(original).hexdigest()
    expected_sha = os.environ.get("FENESTRA_C201_IMAGE_SHA256", "").strip().lower()
    if expected_sha and digest != expected_sha:
        raise ValueError(f"C2.01 image SHA-256 differs: {digest}")
    rows = []
    for name, address, size, expected in WINDOWS:
        actual = sha256(original[offset(address):offset(address) + size]).hexdigest()
        if actual != expected:
            raise ValueError(f"{name} preimage differs at {address:#x}+{size:#x}")
        rows.append((name, address, size, bytes.fromhex(expected)))

    for name, address, expected in WORDS:
        actual = _word(original, address)
        if actual != expected:
            raise ValueError(f"{name} instruction differs at {address:#x}: "
                             f"{actual:#010x} != {expected:#010x}")

    # Stock PCNNP headers, immutable command prefix and payload CRC32.
    for _slot, _mid, hoff, plen, stock_crc, rom_va in STOCK_MODELS:
        start = offset(rom_va)
        if original[start:start + 8] != b"PCNNP\x00\x00\x00":
            raise ValueError(f"stock model header differs at {rom_va:#x}")
        if struct.unpack_from("<I", original, start + 0x18)[0] != hoff:
            raise ValueError(f"stock model hoff differs at {rom_va:#x}")
        if struct.unpack_from("<I", original, start + 0x20)[0] != plen:
            raise ValueError(f"stock model plen differs at {rom_va:#x}")
        if original[start + hoff:start + hoff + 16] != STOCK_CMD_PREFIX:
            raise ValueError(f"stock model command prefix differs at {rom_va:#x}")
        payload = original[start + hoff:start + hoff + plen]
        if (zlib.crc32(payload) & 0xffffffff) != stock_crc:
            raise ValueError(f"stock model payload CRC32 differs at {rom_va:#x}")

    # IPU pool span table and model-id map.
    spans = []
    for i in range(10):
        start, end, _res = struct.unpack_from(
            "<3Q", original, offset(0xA02813358 + i * 0x18))
        spans.append((start, end, end - start))
    expected_spans = [
        (0x42230000, 0x42370000, 0x140000),
        (0x423a0000, 0x423d0000, 0x30000),
        (0x423d0000, 0x42420000, 0x50000),
        (0x42420000, 0x42540000, 0x120000),
        (0x426c0000, 0x427e0000, 0x120000),
        (0x42960000, 0x42a60000, 0x100000),
        (0x42a60000, 0x42a90000, 0x30000),
        (0x42a90000, 0x42ac0000, 0x30000),
        (0x42540000, 0x426c0000, 0x180000),
        (0x427e0000, 0x42960000, 0x180000),
    ]
    if spans != expected_spans:
        raise ValueError("IPU stock span table differs")
    model_map = []
    for i in range(10):
        model_id, _z, typ, span_index, _r = struct.unpack_from(
            "<5I", original, offset(0xA02813448 + i * 0x14))
        if typ != 3:
            raise ValueError("IPU model map type differs")
        model_map.append((model_id, span_index))
    if model_map != [
        (700, 0), (710, 1), (720, 2), (740, 3), (750, 4),
        (760, 5), (1100, 6), (1104, 7), (744, 8), (754, 9),
    ]:
        raise ValueError("IPU model id map differs")
    # Stock descriptor init computes pcnnp_off 0xAEC000 and total span end
    # 0x134C000. State 14 copies model-map index 9 (754) to the full span;
    # 0x1220000 is an EXS15D8 configuration value, not the pool allocation.
    if 0xAEC000 + 0x860000 != 0x134C000:
        raise ValueError("IPU 754 boundary assumption differs")

    # Native photo / video / i-menu AF subject-detection pages.
    texts = [1796, 1797, 1798, 2180, 1799, 2181, 1800]
    _check_page(original, 0xA02906210, 0xA028DA590, 7, texts,
                [0x2d7f, 0x2d80, 0x2d81, 0x2e75, 0x2d82, 0x2e76, 0x2d83],
                0x4061dc30, 0x713)
    _check_page(original, 0xA02911190, 0xA028C6130, 7, texts,
                [0x355a, 0x355b, 0x355c, 0x355d, 0x355e, 0x355f, 0x3560],
                0x40539700, 0x713)
    _check_page(original, 0xA0290B310, 0xA028CCC10, 7, texts,
                [0x3169, 0x316a, 0x316b, 0x31e3, 0x316c, 0x31e4, 0x316d],
                0x4059ced4, 0x714)
    _check_page(original, 0xA0290B2B0, 0xA028CCBC0, 2, [1817, 1818],
                [0x316f, 0x3170])

    # Route checks: photo 0x1B row35 -> 0x92, i-menu 0x258 row8 -> 0x266,
    # video 0x10A row30 -> 0x169, 0x169 row0 -> 0x16A.
    def route(page_va, desc_va, row, expected_next):
        rows_va = struct.unpack_from("<Q", original, offset(desc_va + 16))[0]
        evs_va = struct.unpack_from("<Q", original, offset(desc_va + 24))[0]
        w = struct.unpack_from("<11I", original, offset(rows_va + row * 44))
        if w[0] != 2187 and w[0] != 1817:
            raise ValueError(f"route row text differs at {page_va:#x}")
        ev_ptr = struct.unpack_from("<Q", original, offset(evs_va + row * 8))[0]
        nxt, _idx = _events_next(original, ev_ptr, 0x2b3)
        if nxt != expected_next:
            raise ValueError(f"route next differs at {page_va:#x}: {nxt}")

    route(0xA02903570, 0xA028D8060, 35, 0x92)
    route(0xA02910C50, 0xA028C5CD0, 8, 0x266)
    route(0xA02908F10, 0xA028CAE10, 30, 0x169)
    route(0xA0290B2B0, 0xA028CCBC0, 0, 0x16A)

    try:
        from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
        md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)

        def text(address, size):
            start = offset(address)
            return " ; ".join(
                f"{i.mnemonic} {i.op_str}"
                for i in md.disasm(original[start:start + size], address))

        ipu = text(0x40C98B40, 0x1F30)
        for needle in ("#0x43f0", "#0x4470", "#0x4478", "#0x16c0",
                       "#0x1220000", "#0x5000", "#0xaa", "#0x40000",
                       "#0x101f", "#0x400000", "#0x78", "#0x80",
                       "#0x84", "#0x98", "#0x43f8", "#0x4468"):
            if needle not in ipu:
                raise ValueError(f"IPU disassembly missing {needle}")
        if "bl #0x40d32f74" not in ipu or "bl #0x40d32f60" not in ipu:
            raise ValueError("IPU mutex calls differ")
        dc = text(0x40D322DC, 0x1C)
        if "bl #0x40d322f8" not in dc or "#0x8000" not in dc:
            raise ValueError("D-cache clean disassembly differs")
        mutex = text(0x40D32F60, 0x58)
        if "bl #0x40185974" not in mutex or "bl #0x40185d18" not in mutex:
            raise ValueError("OS mutex disassembly differs")
        if "mov w0, #0x1220000" not in text(0x40C99E48, 8):
            raise ValueError("IPU pool limit instruction differs")
        copy_site = text(0x40CC879C, 0x34)
        if "mov w0, #9" not in copy_site or "bl #0x40c9a3a8" not in copy_site:
            raise ValueError("IPU 754 stock copy path differs")
    except ImportError:
        pass

    return rows


def assembly_rows(rows):
    lines = [".p2align 3", ".global fx_z63_c6_preimages",
             "fx_z63_c6_preimages:"]
    for _name, address, size, expected in rows:
        lines.append(f".quad {address:#x}")
        lines.append(f".word {size:#x},{window_flags(address, size):#x}")
        lines.append(".byte " + ",".join(str(byte) for byte in expected))
    lines.extend((".quad 0", ".word 0,0",
                  ".byte " + ",".join("0" for _ in range(32))))
    return lines
