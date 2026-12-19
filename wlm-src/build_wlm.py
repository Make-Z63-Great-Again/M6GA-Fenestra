#!/usr/bin/env python3
"""Rebuild the 14 localized portable .wlm clients and copy them into a card dir."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parent

BCLASS = (
    "ai_model_switch", "false_color", "gyro_gcsv", "h265_quality",
    "nraw_tier", "paired_hdr", "photo_presets", "prores_ctrl",
    "r3d_ne", "raw_quality", "video_color_lut",
)


def build_one(fenestra_sdk: Path, python: str, out_dir: Path, spec: dict) -> dict:
    fenestra = fenestra_sdk / "fenestra.py"
    cmd = [
        python, "-B", str(fenestra), "module", str(spec["source"]),
        "--id", spec["id"], "--portable", "--required", spec["required"],
        "--optimize", "2", "--include-dir", str(fenestra_sdk / "include"),
        "--emit-manifest",
    ]
    for inc in spec.get("includes", ()):
        cmd += ["--include-dir", str(inc)]
    for src in spec.get("supports", ()):
        cmd += ["--source", str(src)]
    if spec.get("feature_id"):
        cmd += ["--feature-id", spec["feature_id"]]
    for svc in spec.get("provides", ()):
        cmd += ["--provides", svc]
    with tempfile.TemporaryDirectory(prefix="wlm-build-") as tmp:
        work = Path(tmp) / spec["id"]
        cmd += ["--output-dir", str(work)]
        subprocess.run(cmd, check=True)
        wlm = work / f"{spec['id']}.wlm"
        manifest = work / f"{spec['id']}.manifest.json"
        shutil.copy2(wlm, out_dir / wlm.name)
        if manifest.exists():
            doc = json.loads(manifest.read_text(encoding="utf-8"))
            if spec.get("switch"):
                doc["switch"] = spec["switch"]
            (out_dir / manifest.name).write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
        data = json.loads((work / "module.json").read_text(encoding="utf-8"))
    return {
        "id": spec["id"],
        "file": f"{spec['id']}.wlm",
        "bytes": (out_dir / f"{spec['id']}.wlm").stat().st_size,
        "module": data,
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fenestra-sdk", type=Path, default=REPO)
    ap.add_argument("--python", default=sys.executable)
    ap.add_argument("--output-dir", type=Path,
                    default=REPO / "build" / "c201-integrated" / "card" / "FENESTRA")
    ap.add_argument("--jobs", type=int, default=1,
                    help="accepted for make-card-pkg compatibility")
    args = ap.parse_args()
    sdk = args.fenestra_sdk.resolve(strict=True)
    out_dir = args.output_dir
    out_dir.mkdir(parents=True, exist_ok=True)
    specs = [{
        "id": pid, "source": HERE / f"{pid}.c", "required": "0x370000",
        "includes": (HERE,),
        "switch": {"id": pid, "name_zh": pid, "description": "Fenestra extension", "default": False, "group": "general"},
    } for pid in BCLASS]
    specs += [
        {
            "id": "battery_guard", "source": HERE / "battery_guard" / "module.c",
            "required": "0x370000",
            "switch": {"id": "battery_guard", "name_zh": "电池保护", "description": "电池状态保护", "default": False, "group": "system"},
        },
        {
            "id": "cfgmenu", "source": HERE / "cfgmenu" / "module.c",
            "required": "0x370000",
            "includes": (HERE / "cfgmenu",),
            "supports": (HERE / "cfgmenu" / "config_codec.c",
                         HERE / "cfgmenu" / "gcsv_codec.c"),
            "switch": {"id": "cfgmenu", "name_zh": "配置菜单", "description": "查看扩展配置", "default": False, "group": "system"},
        },
        {
            "id": "compose", "source": HERE / "compose" / "module.c",
            "required": "0x370000",
            "includes": (HERE / "compose",),
            "supports": (HERE / "compose" / "geometry.c",
                         sdk / "src" / "hud.c"),
            "feature_id": "org.fenestra.composition_guide",
            "provides": ("fenestra.compose.guide.v1",),
            "switch": {"id": "compose", "name_zh": "构图辅助", "description": "显示构图参考线", "default": False, "group": "photo"},
        },
    ]
    results = []
    for spec in specs:
        result = build_one(sdk, args.python, out_dir, spec)
        results.append(result)
        print(f"{result['id']}.wlm  {result['bytes']} B")
    (out_dir.parent / "wlm-build.json").write_text(
        json.dumps({"modules": results}, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
