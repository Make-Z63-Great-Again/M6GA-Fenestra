"""Host check for the container tag and luma Log/SDR classifier."""
from pathlib import Path
import importlib.util
import unittest


ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    "check_log_video", ROOT / "tools" / "check_log_video.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


class CheckLogVideoTests(unittest.TestCase):
    def test_tags(self):
        self.assertEqual(mod.tag_kind({
            "color_primaries": "bt709", "color_transfer": "bt709",
            "color_space": "bt709"}), "sdr709")
        self.assertEqual(mod.tag_kind({
            "color_primaries": "unknown", "color_transfer": "unknown",
            "color_space": "unknown"}), "log_unspecified")
        self.assertEqual(mod.tag_kind({}), "log_unspecified")
        self.assertEqual(mod.tag_kind({
            "color_primaries": "bt2020", "color_transfer": "arib-std-b67",
            "color_space": "bt2020nc"}), "hlg")

    def test_synthetic_sdr_and_log_luma(self):
        # Full-range SDR ramp reaches white; compressed log ramp sits low.
        sdr = bytes(min(255, 16 + i * 219 // 255) for i in range(256)) * 4
        log = bytes(min(160, 95 + i * 55 // 255) for i in range(256)) * 4
        self.assertEqual(mod.classify_luma(mod.luma_stats(sdr)), "sdr_like")
        self.assertEqual(mod.classify_luma(mod.luma_stats(log)), "log_like")
        self.assertEqual(mod.verdict("sdr709", "log_like"),
                         "log_curve_but_sdr_tag")
        self.assertEqual(mod.verdict("sdr709", "sdr_like"), "sdr")
        self.assertEqual(mod.verdict("log_unspecified", "log_like"), "log")

    def test_clipped_sdr_is_not_log(self):
        clipped = bytes([251] * 200 + [255] * 56) * 4
        self.assertEqual(mod.classify_luma(mod.luma_stats(clipped)), "sdr_like")


if __name__ == "__main__":
    unittest.main()
