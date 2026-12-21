"""Regression guards for the B2 cleanup batch."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]


class B2CleanupTests(unittest.TestCase):
    def test_journal_write_declaration_and_implementation_are_consolidated(self):
        declarations = []
        for path in (ROOT / "src").rglob("*"):
            if path.suffix in (".c", ".h"):
                text = path.read_text(encoding="utf-8")
                if "extern uint32_t fx_z63_journal_native_write" in text:
                    declarations.append(path.relative_to(ROOT).as_posix())
        self.assertEqual(declarations, ["src/platform/z63_c201/save_diag.h"])

        gyro = (ROOT / "src/platform/z63_c201/gyro_sidecar.c").read_text(
            encoding="utf-8")
        self.assertNotIn("fx_z63_journal_native_write(int32_t", gyro)
        movie = (ROOT / "src/platform/z63_c201/movie_trace_bridge.c").read_text(
            encoding="utf-8")
        self.assertEqual(movie.count("fx_z63_journal_native_write(int32_t"), 1)


if __name__ == "__main__":
    unittest.main()
