"""Compare embedded Log3G10 / S-Log3 Q15 tables with public formulas.

Usage: python tools/log_formula_report.py <repo-or-plugin-root> [...]
Prints max/mean absolute error in Q15 LSBs and in 10-bit code values.
Also prints public chromaticity-derived RGB->BT.2020 reference matrices;
these are references only (the current code does not embed a gamut matrix).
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


def inv3(m: list[list[float]]) -> list[list[float]]:
    a, b, c = m[0]
    d, e, f = m[1]
    g, h, i = m[2]
    cof = [
        [e * i - f * h, c * h - b * i, b * f - c * e],
        [-(d * i - f * g), a * i - c * g, c * d - a * f],
        [d * h - e * g, -(a * h - b * g), a * e - b * d],
    ]
    det = a * cof[0][0] + b * cof[1][0] + c * cof[2][0]
    return [[cof[r][c] / det for c in range(3)] for r in range(3)]


def mul3(a: list[list[float]], b: list[list[float]]) -> list[list[float]]:
    return [[sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)]
            for r in range(3)]


def rgb_to_xyz(primaries: list[tuple[float, float]],
               white: tuple[float, float] = (0.3127, 0.3290)) -> list[list[float]]:
    m = [[0.0] * 3 for _ in range(3)]
    for j, (x, y) in enumerate(primaries):
        m[0][j] = x / y
        m[1][j] = 1.0
        m[2][j] = (1.0 - x - y) / y
    wx, wy = white
    w = [wx / wy, 1.0, (1.0 - wx - wy) / wy]
    mi = inv3(m)
    scale = [sum(mi[r][k] * w[k] for k in range(3)) for r in range(3)]
    for j in range(3):
        for r in range(3):
            m[r][j] *= scale[j]
    return m


def gamut_matrix(src: list[tuple[float, float]],
                 dst: list[tuple[float, float]]) -> list[list[float]]:
    return mul3(inv3(rgb_to_xyz(dst)), rgb_to_xyz(src))


BT2020 = [(0.708, 0.292), (0.170, 0.797), (0.131, 0.046)]
RWG = [(0.780308, 0.304253), (0.121595, 1.493994), (0.095612, -0.084589)]
SGAMUT3_CINE = [(0.766, 0.275), (0.225, 0.800), (0.089, -0.087)]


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
    for label, primaries in (("Log3G10 RWG->BT.2020", RWG),
                             ("S-Log3 S-Gamut3.Cine->BT.2020", SGAMUT3_CINE)):
        matrix = gamut_matrix(primaries, BT2020)
        rows = "; ".join(" ".join(f"{v:+.6f}" for v in row) for row in matrix)
        print(f"{label}: {rows} (reference only; no gamut matrix embedded)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
