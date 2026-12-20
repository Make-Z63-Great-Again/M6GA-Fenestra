#!/usr/bin/env python3
"""Read-only Route B evidence capture for Z6III C2.01.

This tool never opens the camera by itself and has no write operation. In
--camera mode it only invokes `host/z63_debug_cli.py read` for addresses in
the debug bridge's accept-only DDR window. Offline `--verify-stock` checks the
four planned Route B patch sites and the forbidden shared points against the
pinned C2.01 stock EG.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

BASE = 0x40160000
STOCK_SIZE = 88830365
STOCK_SHA256 = "<stock-image-sha256>"
DDR_MIN = 0xA00000000
DDR_MAX = 0xA40000000
MAX_BRIDGE_READ = 512

# Stock instruction words from the evidence report and disassembly.
STOCK_WORDS = {
    "routeb.jpeg_site": (0x40E8F278, 0x97FF437B, 0x40E60064),
    "routeb.heif_site": (0x40E8F764, 0x97FF4180, 0x40E5FD64),
    "routeb.lv_site": (0x40E7A570, 0x9407783D, 0x41058664),
    "routeb.af_site": (0x40FDD540, 0x9401CAFA, 0x41050128),
    "routeb.jpeg_entry": (0x40E8F100, 0xD10483FF, None),
    "routeb.heif_entry": (0x40E8F5E0, 0xF81C0FFD, None),
    "routeb.lv_entry": (0x40E7A554, 0xD10103FF, None),
    "routeb.af_entry": (0x40FDD4A8, 0xD10143FF, None),
    "stock.jpeg_queue": (0x40E60064, 0xA9BB6FFE, None),
    "stock.heif_queue": (0x40E5FD64, 0xA9BE57FE, None),
    "stock.lv_getter": (0x41058664, 0xF81E0FFE, None),
    "stock.af_mapper": (0x41050128, 0xD10103FF, None),
    "forbidden.shared_range": (0x410565B0, 0xD101C3FF, None),
    "forbidden.shared_stride": (0x410568FC, 0xAA0003E8, None),
    "forbidden.getter_1": (0x4105FB64, 0xB9400009, None),
    "forbidden.getter_2": (0x4105F830, 0xB9400009, None),
    "format.jpeg_gate": (0x410518A8, 0xB9409008, None),
    "format.heif_gate": (0x410518D4, 0xB9409008, None),
}

# SHA-256 of the first 32 bytes at each shared/target entry, pinned so an
# unrelated patch is caught even if its first instruction is unchanged.
STOCK_WINDOWS = {
    0x40E60064: "3b582428d3fa65e5986e89aad24057c89655fb19c88178a41b85890b4da77da8",
    0x40E5FD64: "0f6520664b390616951390af8f854627adf86642fad17e385458b753c5b2d8e4",
    0x41058664: "ceee84a9be0f9da7d464c9602576afe27dc4bea79ae4f2de0a2997e6276bed40",
    0x41050128: "9c870c4a2af80a695a7aa0090df585899ade12d8e6ad9efc8eebe983df375d04",
    0x410565B0: "f41bb12c1432ce57141e612ec814f74bfd9440d9e940a9d7de8d6d453b16823d",
    0x410568FC: "888b4b5043b4c099cc627eadabdb1b57e3cb4f6d12a1ecf65db88759bec295ec",
    0x4105FB64: "ca0af82a54056d91e308a97e9fc98b5ebc0db70fa1db13d9aa230571ffc294db",
    0x4105F830: "57652a05cd8d68f13a6bad8a9d7a35a7656ae17f9bceec81e21eea322980d900",
    0x410518A8: "d02dfde979cc79b64e928e6c2b02ce344ea93aa2631ab725a0b4587704633bf1",
    0x410518D4: "baa753e4ae91904d59aefa96b976aa6673f1c1368a5465a62f7e744f490425b8",
}

SCENES = (
    "fx-jpeg-l", "fx-heif", "fx-raw", "dx-jpeg", "16:9", "1:1",
)
SCENE_AREA = {
    "fx-jpeg-l": 0, "fx-heif": 0, "fx-raw": 0,
    "dx-jpeg": 1, "16:9": 4, "1:1": 8,
}

FIXED_READS = (
    ("shot_counter", 0xA03D849E0, 4),
    ("heif_request", 0xA03D21CD8, 0x40),
    ("heif_params", 0xA03D21D10, 0x40),
    ("jpeg_slot_table_a", 0xA02E62328, 0x20),
    ("jpeg_slot_table_b", 0xA02E623A8, 0x20),
    ("lv_matrix_x", 0xA023DC418, 4),
    ("lv_matrix_y", 0xA023DC41C, 4),
)

K_OFFSETS = (
    ("k_job_id", 0x00, 4),
    ("k_primary", 0x600, 8),
    ("k_file", 0x620, 8),
    ("k_context", 0x710, 8),
    ("k_session", 0xA58, 8),
)

BRIDGE_FORBIDDEN_RESULT_KEYS = (
    "flash_write", "nvm_write", "firmware_write", "arbitrary_memory_write",
)


def u16(buf, off):
    return int.from_bytes(buf[off:off + 2], "little")


def u32(buf, off):
    return int.from_bytes(buf[off:off + 4], "little")


def u64(buf, off):
    return int.from_bytes(buf[off:off + 8], "little")


def in_ddr(address, length):
    return (
        DDR_MIN <= address < DDR_MAX
        and 0 < length <= MAX_BRIDGE_READ
        and address + length <= DDR_MAX
    )


def in_ddr_span(address, length):
    return (
        DDR_MIN <= address and address + length <= DDR_MAX
        and (address & 3) == 0
    )


def verify_stock(path):
    data = Path(path).read_bytes()
    if len(data) < STOCK_SIZE:
        raise ValueError(f"stock EG too short: {len(data)} < {STOCK_SIZE}")
    prefix = data[:STOCK_SIZE]
    digest = hashlib.sha256(prefix).hexdigest()
    errors = []
    if STOCK_SHA256 != "<stock-image-sha256>" and digest != STOCK_SHA256:
        errors.append(f"stock EG SHA-256 mismatch: {digest}")
    words = {}
    for name, (address, expected, target) in STOCK_WORDS.items():
        offset = address - BASE
        actual = int.from_bytes(prefix[offset:offset + 4], "little")
        words[name] = hex(actual)
        if actual != expected:
            errors.append(f"{name} at 0x{address:x}: {actual:#010x} != {expected:#010x}")
        if target is not None:
            immediate = actual & 0x03FFFFFF
            if immediate & 0x02000000:
                immediate -= 0x04000000
            resolved = (address + (immediate << 2)) & 0xFFFFFFFFFFFFFFFF
            if resolved != target:
                errors.append(
                    f"{name} BL target at 0x{address:x}: 0x{resolved:x} != 0x{target:x}"
                )
    windows = {}
    for address, expected in STOCK_WINDOWS.items():
        offset = address - BASE
        actual = hashlib.sha256(prefix[offset:offset + 32]).hexdigest()
        windows[f"0x{address:x}"] = actual
        if actual != expected:
            errors.append(f"stock window at 0x{address:x} differs")
    return {
        "read_only": True,
        "source": str(Path(path).resolve()),
        "stock_sha256": digest,
        "words": words,
        "windows": windows,
        "passed": not errors,
        "errors": errors,
    }


def bridge_command(python, bridge, address, length):
    if not in_ddr(address, length):
        raise ValueError(f"address outside read-only DDR window: 0x{address:x}")
    return [
        str(python), str(bridge), "read",
        "--address", f"0x{address:x}",
        "--length", str(length),
    ]


def build_read_plan(k=None, s=None, p=None, f=None, c=None):
    """Return the fixed and optional object read plan; no camera access."""
    plan = [{"label": label, "address": f"0x{addr:x}", "length": length}
            for label, addr, length in FIXED_READS]
    if k is not None:
        for label, offset, length in K_OFFSETS:
            plan.append({"label": label, "address": f"0x{k + offset:x}",
                         "length": length})
    for name, value in (("p", p), ("f", f), ("c", c), ("s", s)):
        if value is None:
            continue
        if name == "p":
            plan.append({"label": "p_descriptor", "address": f"0x{value + 0x30:x}",
                         "length": 0x28})
        elif name == "f":
            for label, off in (("f_state_18", 0x18), ("f_state_30", 0x30),
                               ("f_output_38", 0x38)):
                plan.append({"label": label, "address": f"0x{value + off:x}",
                             "length": 4})
        elif name == "c":
            for label, off, length in (
                ("c_2578", 0x2578, 4), ("c_71", 0x71, 1),
                ("c_26c_2fc", 0x26C, 0x94),
            ):
                plan.append({"label": label, "address": f"0x{value + off:x}",
                             "length": length})
        elif name == "s":
            for label, off, length in (
                ("s_380_394", 0x380, 0x18), ("s_390_3e4", 0x390, 0x58),
                ("s_8e8", 0x8E8, 4),
            ):
                plan.append({"label": label, "address": f"0x{value + off:x}",
                             "length": length})
    return plan


class CameraReader:
    def __init__(self, python, bridge, timeout=15.0):
        self.python = Path(python)
        self.bridge = Path(bridge)
        self.timeout = timeout
        self.steps = []

    def read(self, label, address, length):
        command = bridge_command(self.python, self.bridge, address, length)
        completed = subprocess.run(
            command, capture_output=True, text=True, timeout=self.timeout)
        if completed.returncode != 0:
            raise RuntimeError(
                f"bridge read failed ({completed.returncode}): "
                f"{completed.stdout}{completed.stderr}")
        reply = json.loads(completed.stdout)
        if (reply.get("command") != "read"
                or reply.get("command_is_read_only") is not True
                or any(reply.get(key) for key in BRIDGE_FORBIDDEN_RESULT_KEYS)):
            raise RuntimeError("bridge reply is not a read-only read")
        payload = bytes.fromhex(reply["result"]["hex"])
        if len(payload) != length:
            raise RuntimeError(
                f"short read at 0x{address:x}: {len(payload)} != {length}")
        self.steps.append({
            "label": label, "address": f"0x{address:x}", "length": length,
            "sha256": hashlib.sha256(payload).hexdigest(),
        })
        return payload


def decode_snapshot(reads, scene, previous=None):
    values = {}
    shot = reads.get("shot_counter")
    if shot:
        values["shot_counter"] = u32(shot, 0)
    for name, length in (("heif_request", 0x40), ("heif_params", 0x40),
                         ("jpeg_slot_table_a", 0x20), ("jpeg_slot_table_b", 0x20)):
        data = reads.get(name)
        if data:
            values[name] = data.hex()
    for name in ("lv_matrix_x", "lv_matrix_y"):
        data = reads.get(name)
        if data:
            values[name] = u32(data, 0)
    if "k_job_id" in reads:
        values["k_job_id"] = u32(reads["k_job_id"], 0)
    for name in ("k_primary", "k_file", "k_context", "k_session"):
        if name in reads:
            values[name] = f"0x{u64(reads[name], 0):x}"
    checks = {}
    if "k_primary" in reads:
        p = u64(reads["k_primary"], 0)
        f = u64(reads["k_file"], 0)
        c = u64(reads["k_context"], 0)
        s = u64(reads["k_session"], 0)
        checks["k_pointer_plan"] = {
            "primary": f"0x{p:x}", "file": f"0x{f:x}",
            "context": f"0x{c:x}", "session": f"0x{s:x}",
        }
    if "p_descriptor" in reads:
        d = reads["p_descriptor"]
        values["descriptor"] = {
            "format": u32(d, 0x00), "plane_mode": u32(d, 0x04),
            "pitch": u16(d, 0x08), "pitch2": u16(d, 0x0A),
            "width1": u16(d, 0x0C), "height1": u16(d, 0x0E),
            "width2": u16(d, 0x10), "height2": u16(d, 0x12),
            "origin_x": u16(d, 0x14), "origin_y": u16(d, 0x16),
            "base": f"0x{u64(d, 0x18):x}", "end": f"0x{u64(d, 0x20):x}",
        }
        checks["descriptor_fx_baseline"] = (
            values["descriptor"]["width1"] == 6048
            and values["descriptor"]["height1"] == 4032
            and values["descriptor"]["width2"] == 6048
            and values["descriptor"]["height2"] == 4032
            and values["descriptor"]["pitch"] == values["descriptor"]["pitch2"]
        )
    if "c_26c_2fc" in reads:
        block = reads["c_26c_2fc"]
        values["c_image_area"] = u32(block, 0x00)
        values["c_combination"] = u32(block, 0x28)
        values["c_format_mode"] = u32(block, 0x90)
        values["c_normal_2578"] = u32(reads.get("c_2578", b"\0\0\0\0"), 0)
        values["c_flag_71"] = reads.get("c_71", b"\0")[0]
    if "s_380_394" in reads:
        block = reads["s_380_394"]
        values["s_scale_380"] = u32(block, 0)
        values["s_scale_388"] = u32(block, 8)
        values["s_image_area"] = u32(block, 0x10)
        values["s_geometry_394"] = u32(block, 0x14)
    if "s_390_3e4" in reads:
        block = reads["s_390_3e4"]
        values["s_3a4"] = u32(block, 0x14)
        values["s_3bc"] = u32(block, 0x2C)
        values["s_3d0"] = u32(block, 0x40)
        values["s_3d4"] = u32(block, 0x44)
        values["s_3e0"] = u32(block, 0x50)
    if "s_8e8" in reads:
        values["s_8e8"] = u32(reads["s_8e8"], 0)
    if "c_image_area" in values and "s_image_area" in values:
        checks["area_context_matches_session"] = (
            values["c_image_area"] == values["s_image_area"])
    expected = SCENE_AREA.get(scene)
    if expected is not None and "s_image_area" in values:
        checks["scene_area_matches"] = values["s_image_area"] == expected
    if previous:
        prev_values = previous.get("values", {})
        if "shot_counter" in values and "shot_counter" in prev_values:
            checks["shot_counter_delta"] = (
                values["shot_counter"] - prev_values["shot_counter"])
        if "k_job_id" in values and "k_job_id" in prev_values:
            checks["same_k_job_id"] = values["k_job_id"] == prev_values["k_job_id"]
    return {"values": values, "checks": checks}


def camera_capture(args):
    reader = CameraReader(args.python, args.bridge, args.timeout)
    reads = {}
    for label, address, length in FIXED_READS:
        reads[label] = reader.read(label, address, length)
    values = {}
    if args.k is not None:
        if not in_ddr_span(args.k, 0xA60):
            raise ValueError(f"--k outside DDR window: 0x{args.k:x}")
        for label, offset, length in K_OFFSETS:
            reads[label] = reader.read(label, args.k + offset, length)
        p = u64(reads["k_primary"], 0)
        f = u64(reads["k_file"], 0)
        c = u64(reads["k_context"], 0)
        s = u64(reads["k_session"], 0)
        values = {"p": p, "f": f, "c": c, "s": s}
    for name in ("p", "f", "c", "s"):
        override = getattr(args, name)
        if override is not None:
            if name in values:
                raise ValueError(f"--{name} duplicates pointer from --k")
            values[name] = override
    plan = {
        name: value for name, value in values.items()
        if value is not None
    }
    if "p" in plan and plan["p"]:
        reads["p_descriptor"] = reader.read("p_descriptor", plan["p"] + 0x30, 0x28)
    if "f" in plan and plan["f"]:
        reads["f_state_18"] = reader.read("f_state_18", plan["f"] + 0x18, 4)
        reads["f_state_30"] = reader.read("f_state_30", plan["f"] + 0x30, 4)
        reads["f_output_38"] = reader.read("f_output_38", plan["f"] + 0x38, 4)
    if "c" in plan and plan["c"]:
        reads["c_2578"] = reader.read("c_2578", plan["c"] + 0x2578, 4)
        reads["c_71"] = reader.read("c_71", plan["c"] + 0x71, 1)
        reads["c_26c_2fc"] = reader.read("c_26c_2fc", plan["c"] + 0x26C, 0x94)
    if "s" in plan and plan["s"]:
        reads["s_380_394"] = reader.read("s_380_394", plan["s"] + 0x380, 0x18)
        reads["s_390_3e4"] = reader.read("s_390_3e4", plan["s"] + 0x390, 0x58)
        reads["s_8e8"] = reader.read("s_8e8", plan["s"] + 0x8E8, 4)
    previous = None
    if args.previous is not None:
        previous = json.loads(Path(args.previous).read_text(encoding="utf-8"))
    decoded = decode_snapshot(reads, args.scene, previous)
    return {
        "read_only": True,
        "operation": "routeb_readonly_snapshot",
        "scene": args.scene,
        "bridge": str(Path(args.bridge).resolve()),
        "reads": reader.steps,
        "values": decoded["values"],
        "checks": decoded["checks"],
        "notes": [
            "snapshot only; queue path and field semantics still require the report's controlled trace",
            "this tool only issues host/z63_debug_cli.py read",
        ],
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify-stock", type=Path)
    parser.add_argument("--camera", action="store_true")
    parser.add_argument("--scene", choices=SCENES, default="fx-jpeg-l")
    parser.add_argument("--k", type=lambda value: int(value, 0))
    parser.add_argument("--p", type=lambda value: int(value, 0))
    parser.add_argument("--f", type=lambda value: int(value, 0))
    parser.add_argument("--c", type=lambda value: int(value, 0))
    parser.add_argument("--s", type=lambda value: int(value, 0))
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--list-reads", action="store_true")
    parser.add_argument(
        "--bridge", type=Path,
        default=Path(__file__).resolve().parents[1] / "host" / "z63_debug_cli.py")
    parser.add_argument("--python", default=sys.executable)
    parser.add_argument("--timeout", type=float, default=15.0)
    args = parser.parse_args(argv)
    result = {}
    if args.verify_stock is not None:
        result["stock_check"] = verify_stock(args.verify_stock)
    if args.list_reads:
        result["read_plan"] = build_read_plan(
            args.k, args.s, args.p, args.f, args.c)
    if args.camera:
        result["snapshot"] = camera_capture(args)
    if not result:
        parser.error("choose --verify-stock, --camera or --list-reads")
    text = json.dumps(result, indent=2, ensure_ascii=False)
    if args.out is not None:
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    print(text)
    if "stock_check" in result and not result["stock_check"]["passed"]:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
