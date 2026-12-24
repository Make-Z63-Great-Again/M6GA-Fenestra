"""Check the embedded S-Log3 / Log3G10 rows against Sony / RED published OETFs."""

import math
import re
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


def _parse_curve(name):
    source = (ROOT / "src/platform/z63_c201/assets/log_preload.c").read_text(
        encoding="utf-8")
    body = source.split(
        f"const uint16_t {name}[229] = {{", 1)[1].split("};", 1)[0]
    return [int(value, 16) for value in re.findall(r"0x([0-9A-Fa-f]+)u", body)]


class SLog3CurveTests(unittest.TestCase):
    def test_log3g10_229_points_use_red_formula(self):
        values = _parse_curve("fx_z63_log3g10_curve")
        self.assertEqual(len(values), 229)
        self.assertEqual(values, sorted(values))
        self.assertTrue(all(values[i] < values[i + 1] for i in range(228)))
        # Evaluated at L = node * 0.18 / 400.0 (node[0]=0, [41]=416, [189]=28928, [228]=65535).
        def curve(x):
            return 0.224282 * math.log10((x + 0.01) * 155.975327 + 1.0)
        def q15(x):
            return int(math.floor(curve(x) * 32768.0 + 0.5))
        for idx, node in ((0, 0), (41, 416), (100, 6144), (189, 28928), (228, 65535)):
            self.assertEqual(values[idx], q15(node * 0.18 / 400.0))
        self.assertEqual((values[0], values[228]), (0x0BB8, 0x6928))

    def test_229_points_use_sony_oetf_and_q15_rounding(self):
        values = _parse_curve("fx_z63_slog3_curve")
        self.assertEqual(len(values), 229)
        self.assertEqual(values, sorted(values))
        self.assertTrue(all(values[i] < values[i + 1] for i in range(228)))
        def oetf(x):
            if x < 0.01125:
                return (x * (171.2102946929 - 95.0) / 0.01125 + 95.0) / 1023.0
            return (420.0 + 261.5 * math.log10((x + 0.01) / 0.19)) / 1023.0
        def q15(x):
            return int(math.floor(oetf(x) * 32768.0 + 0.5))
        for idx, node in ((0, 0), (41, 416), (100, 6144), (189, 28928), (228, 65535)):
            self.assertEqual(values[idx], q15(node * 0.18 / 400.0))
        self.assertEqual((values[0], values[228]), (0x0BE3, 0x7C3E))


    def test_nlog_base_uses_nikon_formula(self):
        values = _parse_curve("fx_z63_nlog_curve")
        self.assertEqual(len(values), 229)
        self.assertEqual(values, sorted(values))
        def curve(x):
            if x < 0.328:
                return 650.0 * (x + 0.0075) ** (1.0 / 3.0) / 1023.0
            return (150.0 * math.log(x) + 619.0) / 1023.0
        for idx, node in ((0, 0), (41, 416), (100, 6144), (189, 28928), (228, 65535)):
            want = math.floor(curve(node * 0.18 / 400.0) * 32768.0 + 0.5)
            self.assertEqual(values[idx], min(32767, want))


if __name__ == "__main__":
    unittest.main()
