"""Independently verify C15/C30 RAW pre-capture hooks against C2.01 EG."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_raw_precapture_preimages as preimages  # noqa: E402

try:
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
except ImportError:
    Cs = None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original", type=Path, required=True)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    original = args.original.read_bytes()
    errors = []
    rows = []
    try:
        rows = preimages.validate(original)
    except ValueError as error:
        errors.append(str(error))

    if not errors:
        if Cs is None:
            errors.append("Capstone is required for disassembly")
        else:
            md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)

            def disasm(address, size):
                start = preimages.offset(address)
                return list(md.disasm(original[start:start + size], address))

            def text(address, size):
                return " ; ".join(f"{item.mnemonic} {item.op_str}"
                                  for item in disasm(address, size))

            for name, site, _word, target, _link in preimages.SITES:
                items = disasm(site, 4)
                if (not items or items[0].mnemonic != "bl" or
                        preimages.branch_target(
                            struct.unpack_from("<I", original,
                                               preimages.offset(site))[0],
                            site) != target):
                    errors.append(f"{name}: unexpected BL at {site:#x}")
            for name, site, _word, _resume in preimages.ENTRY_SITES:
                if name in ("pc.tier", "pc.star"):
                    items = disasm(site, 20)
                    if ([item.mnemonic for item in items] !=
                            ["sub", "cmp", "ccmp", "ldr", "csel"] or
                            struct.unpack_from(
                                "<I", original, preimages.offset(site))[0] != _word):
                        errors.append(f"{name}: HSFC quality selector changed")
                    continue
                items = disasm(site, 4)
                if (not items or items[0].mnemonic != "str" or
                        items[0].op_str != "x30, [sp, #-0x20]!"):
                    errors.append(f"{name}: entry first instruction changed")

            hsfc = text(0x403BDD94, 0x50)
            for needle in ("#0x2100", "#0x2026", "#0x208c",
                           "sub w8, w19, #3", "cmp w8, #4"):
                if needle not in hsfc:
                    errors.append(f"HSFC predicate lost {needle}")
            quality = text(0x40500E7C, 0xB0)
            if ("#0x403bdd94" not in quality or "#0x502" not in quality or
                    "#0x600" not in quality):
                errors.append("native image-quality view lost HSFC/key 0x502")
            setter = text(0x405057F0, 0x38)
            if "#0x403bdd94" not in setter:
                errors.append("native image-quality setter lost HSFC predicate")
            comp = text(0x40608058, 0x3C)
            for needle in ("#0x507", "#0x600", "cmp w0, #3",
                           "cmp w0, #4", "#0x2d79", "#0x2d7a"):
                if needle not in comp:
                    errors.append(f"native RAW recording selector lost {needle}")
            mark = text(0x40F7F300, 0x100)
            for needle in ("#0x26c", "#0x2498", "#0x710", "#0x120",
                           "#0x40f703d4"):
                if needle not in mark:
                    errors.append(f"frame marking call lost {needle}")
            tdec = text(0x40E89700, 0x1A0)
            for needle in ("#0x6c0", "#0x41045c14",
                           "#0x40c7a5f0", "mov x0, sp", "str xzr, [x23, #0x6c0]"):
                if needle not in tdec:
                    errors.append(f"TDEC strip lifecycle lost {needle}")
            fill = text(0x40E91DA0, 0x48)
            if "#0x620" not in fill or "#0x40e91e44" not in fill:
                errors.append("RAW entry fill call moved from Y/R+0x620")
            fill_impl = text(0x40E91E44, 0x100)
            for needle in ("#0x710", "#0x50", "#0x2c0"):
                if needle not in fill_impl:
                    errors.append(f"RAW entry builder lost {needle}")
            actions = text(0x4061D000, 0xE0)
            for needle in ("#0x9a24", "#0x9a48", "#0x42bd", "#0x403ffcec"):
                if needle not in actions:
                    errors.append(f"C15/C30 native release action lost {needle}")
            callback = text(0x40EC8AE4, 0x100)
            if "#0x2026" not in callback:
                errors.append("release callback no longer emits runtime key 0x2026")
            # Strip lifecycle: the ledger is only correct while the
            # stock release is a plain, refcount-free free and the job
            # teardown frees R+0x6c0 exactly once.
            pool_free = text(0x4103EB20, 0xB4)
            for needle in ("ldr w1, [x0, #0x10]", "#0xa", "#0x41049cec",
                           "#0x40cdc564", "#0x41048f5c"):
                if needle not in pool_free:
                    errors.append(f"pool_free lost {needle}")
            pool_free_impl = text(0x40CDC564, 0xF0)
            for needle in ("ldr x8, [x0, #8]", "ldrsw x21, [x0, #0x10]",
                           "#0x40cc7efc", "#0x40c78404"):
                if needle not in pool_free_impl:
                    errors.append(f"pool_free_impl lost {needle} (refcount-free release)")
            teardown = text(0x40E84C04, 0x24)
            if ("ldr x0, [x19, #0x6c0]" not in teardown or
                    "#0x41045c14" not in teardown or
                    "str xzr, [x19, #0x6c0]" not in teardown):
                errors.append("job teardown no longer frees R+0x6c0 exactly once")
            combo = text(0x40EC1DBC, 0x50)
            for needle in ("sub w11, w28, #3", "cmp w11, #3", "#0x90",
                           "mov w21, #3", "#0x94"):
                if needle not in combo:
                    errors.append(f"forced-combination gate lost {needle}")
            raw_job = text(0x40E8A580, 0xB0)
            for needle in ("#0x41051880", "#0x61", "#0x4200000",
                           "#0x41044af0", "#0x41046450", "#0x3f0"):
                if needle not in raw_job:
                    errors.append(f"RAW job gate lost {needle}")
            raw_pred = text(0x41051880, 0x28)
            if "ldr w8, [x0, #0x28]" not in raw_pred or "cmp w8, #3" not in raw_pred:
                errors.append("RAW predicate no longer keyed on ctx+0x28")

    report = {
        "schema": "fenestra.z63-raw-precapture-preimages/v1",
        "original": str(args.original),
        "bytes": len(original),
        "sha256": hashlib.sha256(original).hexdigest().upper(),
        "base": preimages.BASE,
        "windows": [
            {"name": name, "address": f"{address:#x}", "bytes": size,
             "flags": preimages.window_flags(address, size),
             "sha256": digest.hex().upper()}
            for name, address, size, digest in rows
        ],
        "audit": preimages.audit_ranges(),
        "sites": [
            {"name": name, "site": f"{site:#x}", "word": f"{word:#010x}",
             "target": f"{target:#x}", "link": link}
            for name, site, word, target, link in preimages.SITES
        ],
        "entry_sites": [
            {"name": name, "site": f"{site:#x}", "word": f"{word:#010x}",
             "resume": f"{resume:#x}"}
            for name, site, word, resume in preimages.ENTRY_SITES
        ],
        "errors": errors,
        "passed": not errors,
    }
    output = json.dumps(report, indent=2)
    if args.json:
        args.json.write_text(output + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "windows": len(rows),
                      "sites": len(preimages.SITES),
                      "errors": errors[:8], "sha256": report["sha256"]}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
