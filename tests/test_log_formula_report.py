import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    "log_formula_report", ROOT / "tools" / "log_formula_report.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


class LogFormulaReportTests(unittest.TestCase):
    def test_public_gamut_reference_matrices(self):
        rwg = mod.gamut_matrix(mod.RWG, mod.BT2020)
        self.assertAlmostEqual(rwg[0][0], 1.180431, places=5)
        self.assertAlmostEqual(rwg[1][1], 1.311442, places=5)
        self.assertAlmostEqual(rwg[2][2], 1.436437, places=5)
        cine = mod.gamut_matrix(mod.SGAMUT3_CINE, mod.BT2020)
        self.assertAlmostEqual(cine[0][0], 0.960046, places=5)
        self.assertAlmostEqual(cine[1][1], 1.264306, places=5)
        self.assertAlmostEqual(cine[2][2], 1.088361, places=5)
        for matrix in (rwg, cine):
            for row in matrix:
                self.assertAlmostEqual(sum(row), 1.0, places=6)


if __name__ == "__main__":
    unittest.main()
