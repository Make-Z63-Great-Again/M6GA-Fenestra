"""Inspect a recorded video for SDR tags versus Log-like luminance.

Usage: python tools/check_log_video.py <video> [--frames N] [--json]

Container colour tags are read with ffprobe. Luminance quantiles come from a
downscaled 8-bit grey decode with ffmpeg. No files are written. The verdict is
a check aid, not real-camera acceptance; a dark SDR scene can look log-like.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
from pathlib import Path

# ffprobe omits nclc 2/2/2 (unspecified) tags as empty strings.
LOG_TRANSFERS = {"", "unknown", "unspecified", "reserved"}
SDR_TRANSFERS = {"bt709", "smpte170m", "gamma22", "gamma28", "iec61966-2-1"}
WIDTH = 160
HEIGHT = 90


def find_tool(env_name: str, exe: str) -> str | None:
    configured = os.environ.get(env_name)
    if configured and Path(configured).is_file():
        return configured
    return shutil.which(exe)


def probe_stream(path: str, ffprobe: str) -> dict[str, str]:
    cmd = [
        ffprobe, "-v", "error", "-select_streams", "v:0",
        "-show_entries",
        "stream=codec_name,profile,codec_tag_string,pix_fmt,color_range,"
        "color_space,color_primaries,color_transfer",
        "-of", "json", path,
    ]
    done = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    if done.returncode != 0:
        raise SystemExit(f"ffprobe failed: {done.stderr.strip()[:300]}")
    streams = json.loads(done.stdout).get("streams") or []
    if not streams:
        raise SystemExit("no video stream")
    return {k: str(v) for k, v in streams[0].items()}


def tag_kind(stream: dict[str, str]) -> str:
    transfer = stream.get("color_transfer", "").lower()
    primaries = stream.get("color_primaries", "").lower()
    matrix = stream.get("color_space", "").lower()
    if transfer in LOG_TRANSFERS and primaries in LOG_TRANSFERS and matrix in LOG_TRANSFERS:
        return "log_unspecified"
    if transfer in SDR_TRANSFERS and primaries in SDR_TRANSFERS and matrix in SDR_TRANSFERS:
        return "sdr709"
    if transfer == "arib-std-b67":
        return "hlg"
    if transfer == "smpte2084":
        return "pq"
    return "other:" + "/".join((primaries or "?", transfer or "?", matrix or "?"))


def decode_luma(path: str, ffmpeg: str, frames: int) -> bytes:
    cmd = [
        ffmpeg, "-v", "error", "-i", path, "-vf",
        f"scale={WIDTH}:{HEIGHT},format=gray", "-frames:v", str(frames),
        "-f", "rawvideo", "-",
    ]
    done = subprocess.run(cmd, capture_output=True, timeout=60)
    if done.returncode != 0 or not done.stdout:
        raise SystemExit(f"ffmpeg decode failed: {done.stderr.decode(errors='replace')[:300]}")
    return done.stdout


def luma_stats(data: bytes) -> dict[str, float]:
    if not data:
        raise ValueError("empty luma frame")
    s = sorted(data)
    n = len(s)

    def q(frac: float) -> float:
        return float(s[min(n - 1, max(0, int(frac * (n - 1))))])

    return {
        "samples": n,
        "min": q(0.0),
        "p1": q(0.01),
        "p5": q(0.05),
        "p50": q(0.50),
        "p95": q(0.95),
        "p99": q(0.99),
        "max": q(1.0),
        "std": round(statistics.pstdev(data), 2),
        "clip_hi": round(sum(1 for v in data if v >= 250) / n, 4),
    }


def classify_luma(stats: dict[str, float]) -> str:
    if stats["p99"] >= 225.0 or stats["p50"] >= 200.0 or stats["clip_hi"] >= 0.01:
        return "sdr_like"
    if (stats["p99"] <= 210.0 and stats["p95"] <= 200.0 and
            stats["max"] <= 220.0 and stats["p95"] - stats["p5"] <= 180.0):
        return "log_like"
    return "indeterminate"


def verdict(tag: str, luma: str) -> str:
    if luma == "unknown":
        return "tag_only:" + tag
    if tag == "log_unspecified":
        return "log" if luma == "log_like" else "log_tag_but_" + luma
    if tag == "sdr709":
        if luma == "log_like":
            return "log_curve_but_sdr_tag"
        return "sdr" if luma == "sdr_like" else "sdr_tag_indeterminate"
    return f"{tag}_with_{luma}"


def inspect(path: str, frames: int = 3, ffprobe: str | None = None,
            ffmpeg: str | None = None) -> dict:
    ffprobe = ffprobe or find_tool("FFPROBE", "ffprobe")
    ffmpeg = ffmpeg or find_tool("FFMPEG", "ffmpeg")
    if not ffprobe:
        raise SystemExit("ffprobe not found (set FFPROBE)")
    stream = probe_stream(path, ffprobe)
    tag = tag_kind(stream)
    luma = "unknown"
    stats: dict[str, float] = {}
    if ffmpeg:
        stats = luma_stats(decode_luma(path, ffmpeg, frames))
        luma = classify_luma(stats)
    return {
        "file": str(path),
        "stream": stream,
        "tag": tag,
        "luma_class": luma,
        "luma": stats,
        "verdict": verdict(tag, luma),
    }


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("video")
    parser.add_argument("--frames", type=int, default=3)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--ffprobe")
    parser.add_argument("--ffmpeg")
    args = parser.parse_args(argv[1:])
    result = inspect(args.video, args.frames, args.ffprobe, args.ffmpeg)
    if args.json:
        print(json.dumps(result, indent=2, ensure_ascii=False))
    else:
        s = result["stream"]
        l = result["luma"]
        print(
            f"{result['verdict']}: {Path(args.video).name} "
            f"{s.get('codec_name')}/{s.get('profile')} {s.get('pix_fmt')} "
            f"range={s.get('color_range')} "
            f"tags={s.get('color_primaries')}/{s.get('color_transfer')}/{s.get('color_space')}"
        )
        if l:
            print(
                f"luma[{result['luma_class']}] n={int(l['samples'])} "
                f"p1={l['p1']:.0f} p5={l['p5']:.0f} p50={l['p50']:.0f} "
                f"p95={l['p95']:.0f} p99={l['p99']:.0f} max={l['max']:.0f} "
                f"std={l['std']:.1f} clip_hi={l['clip_hi']:.4f}"
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
