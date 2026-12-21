"""Compare embedded Log3G10 / S-Log3 Q15 tables with public formulas.

Usage: python tools/log_formula_report.py <repo-or-plugin-root> [...]
Prints max/mean absolute error in Q15 LSBs and in 10-bit code values.
No firmware images or private analysis artifacts are read.
"""
from __future__ import annotations

import math
import re
import sys
from pathlib import Path


def red_log3g10(x: float) -> float:
    return 0.224282 * math.log10((x + 0.01) * 155.975327 + 1.0)


def sony_slog3(x: float) -> float:
    if x < 0.01125:
        return (x * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0
    return (420.0 + 261.5 * math.log10((x + 0.01) / 0.19)) / 1023.0


def read_table(path: Path, symbol: str) -> list[int]:
    text = path.read_text(encoding="utf-8", errors="replace")
    match = re.search(
        re.escape(symbol) + r"\s*\[[^\]]*\]\s*=\s*\{(.*?)\};", text, re.S
    )
    if not match:
        raise SystemExit(f"table {symbol} not found in {path}")
    values = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]+)", match.group(1))]
    if len(values) != 229:
        raise SystemExit(f"table {symbol}: expected 229 points, got {len(values)}")
    return values


def error_stats(values: list[int], formula) -> dict[str, float]:
    diffs = []
    for i, actual in enumerate(values):
        ideal = formula(i / 228.0) * 32768.0
        diffs.append(actual - ideal)
    abs_d = [abs(d) for d in diffs]
    return {
        "max_q15": max(abs_d),
        "mean_q15": sum(abs_d) / len(abs_d),
        "rmse_q15": math.sqrt(sum(d * d for d in diffs) / len(diffs)),
        "max_10bit": max(abs_d) * 1023.0 / 32768.0,
        "mean_10bit": (sum(abs_d) / len(abs_d)) * 1023.0 / 32768.0,
    }


def find_tables(root: Path) -> list[tuple[str, Path, str, object]]:
    hits: list[tuple[str, Path, str, object]] = []
    candidates = [
        root / "src/platform/z63_c201/assets/log_preload.c",
        root / "plugins/video_color_lut/src/log_curves.c",
    ]
    for path in candidates:
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for symbol, formula, label in (
            ("fx_z63_log3g10_curve", red_log3g10, "Log3G10"),
            ("fx_z63_slog3_curve", sony_slog3, "S-Log3"),
            ("vcl_log3g10_curve", red_log3g10, "Log3G10"),
            ("vcl_slog3_curve", sony_slog3, "S-Log3"),
        ):
            if symbol in text:
                hits.append((label, path, symbol, formula))
    return hits


def main(argv: list[str]) -> int:
    roots = [Path(a).resolve() for a in argv[1:]] or [Path(__file__).resolve().parents[1]]
    seen = 0
    for root in roots:
        for label, path, symbol, formula in find_tables(root):
            values = read_table(path, symbol)
            stats = error_stats(values, formula)
            seen += 1
            print(
                f"{label} {path.relative_to(root).as_posix()} {symbol}: "
                f"max_q15={stats['max_q15']:.3f} mean_q15={stats['mean_q15']:.3f} "
                f"rmse_q15={stats['rmse_q15']:.3f} "
                f"max_10bit={stats['max_10bit']:.4f} mean_10bit={stats['mean_10bit']:.4f}"
            )
    if not seen:
        raise SystemExit("no Log curve tables found")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
