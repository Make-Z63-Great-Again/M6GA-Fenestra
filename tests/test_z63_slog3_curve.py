"""Check the embedded S-Log3 row against Sony's published OETF."""

import math
import re
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class SLog3CurveTests(unittest.TestCase):
    def test_log3g10_229_points_use_red_formula(self):
        source = (ROOT / "src/platform/z63_c201/assets/log_preload.c").read_text(
            encoding="utf-8")
        body = source.split(
            "const uint16_t fx_z63_log3g10_curve[229] = {", 1)[1].split("};", 1)[0]
        values = [int(value, 16) for value in re.findall(r"0x([0-9A-Fa-f]+)u", body)]
        self.assertEqual(len(values), 229)

        # RED Log3G10, input x in [0, 1] (0.18 grey = 0.18), L = x + 0.01.
        def curve(x):
            return 0.224282 * math.log10((x + 0.01) * 155.975327 + 1.0)

        expected = [int(math.floor(curve(i / 228.0) * 32768.0 + 0.5))
                    for i in range(229)]
        self.assertEqual(values, expected)
        self.assertEqual(values, sorted(values))
        # Code values, full range, 10-bit: 0% / 18% / 90% scene reflectance.
        def code10(x):
            t = x * 228.0
            i = min(int(t), 228)
            v = values[i] if i == 228 else values[i] + (values[i + 1] - values[i]) * (t - i)
            return int(round(v / 32768.0 * 1023.0))
        self.assertEqual([code10(x) for x in (0.0, 0.18, 0.90)], [94, 341, 494])

    def test_229_points_use_sony_oetf_and_q15_rounding(self):
        source = (ROOT / "src/platform/z63_c201/assets/log_preload.c").read_text(
            encoding="utf-8")
        body = source.split(
            "const uint16_t fx_z63_slog3_curve[229] = {", 1)[1].split("};", 1)[0]
        values = [int(value, 16) for value in re.findall(r"0x([0-9A-Fa-f]+)u", body)]
        self.assertEqual(len(values), 229)

        def oetf(x):
            if x < 0.01125:
                return (x * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0
            return (420.0 + 261.5 * math.log10((x + 0.01) / 0.19)) / 1023.0

        expected = [int(math.floor(oetf(i / 228.0) * 32768.0 + 0.5))
                    for i in range(229)]
        self.assertEqual(values, expected)
        self.assertEqual(values, sorted(values))
        def code10(x):
            t = x * 228.0
            i = min(int(t), 228)
            v = values[i] if i == 228 else values[i] + (values[i + 1] - values[i]) * (t - i)
            return int(round(v / 32768.0 * 1023.0))
        self.assertEqual([code10(x) for x in (0.0, 0.18, 0.90)], [95, 420, 598])


if __name__ == "__main__":
    unittest.main()
