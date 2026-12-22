#!/usr/bin/env python3
"""Rebuild the remaining portable legacy .wlm clients and copy them into a card dir."""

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
    "false_color", "paired_hdr", "photo_presets",
    "raw_quality", "video_color_lut",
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
            if spec.get("menu"):
                doc["menu"] = spec["menu"]
            (out_dir / manifest.name).write_text(json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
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
    meta_map = {
        "false_color": {
            "switch": {"id": "false_color", "name_zh": "伪色监看", "description": "按亮度显示伪色辅助测光", "default": False, "group": "video"},
            "menu": {"id": "falsecol.gate", "place": "cat_video", "order": 10, "title_zh": "伪色监看", "title_en": "False color", "help_zh": "按亮度显示伪色辅助测光", "help_en": "Colorize luminance for exposure"},
        },
        "paired_hdr": {
            "switch": {"id": "paired_hdr", "name_zh": "双曝光 HDR", "description": "交替短长曝光合成视频", "default": False, "group": "photo"},
            "menu": {"id": "pairedhd.gate", "place": "cat_photo", "order": 15, "title_zh": "双曝光 HDR", "title_en": "Paired HDR", "help_zh": "交替短长曝光合成视频", "help_en": "Alternate short/long exposures"},
        },
        "photo_presets": {
            "switch": {"id": "photo_presets", "name_zh": "拍照色彩预设", "description": "快速切换常用色彩与白平衡", "default": False, "group": "photo"},
            "menu": {"id": "photopre.gate", "place": "cat_photo", "order": 20, "title_zh": "拍照色彩预设", "title_en": "Photo presets", "help_zh": "快速切换常用色彩与白平衡", "help_en": "Quick color and WB presets"},
        },
        "raw_quality": {
            "switch": {"id": "raw_quality", "name_zh": "RAW 画质档位", "description": "调节照片 RAW 压缩画质", "default": False, "group": "photo"},
            "menu": {"id": "rawquali.gate", "place": "cat_photo", "order": 25, "title_zh": "RAW 画质档位", "title_en": "RAW quality", "help_zh": "调节照片 RAW 压缩画质", "help_en": "Adjust RAW compression quality"},
        },
        "video_color_lut": {
            "switch": {"id": "video_color_lut", "name_zh": "Log 与 3D LUT", "description": "视频 Log 曲线与 LUT 监看", "default": False, "group": "video"},
        },
    }
    specs = [{
        "id": pid, "source": HERE / f"{pid}.c", "required": "0x370000",
        "includes": (HERE,),
        "switch": meta_map[pid]["switch"],
        "menu": meta_map[pid].get("menu"),
    } for pid in BCLASS]
    specs += [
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
