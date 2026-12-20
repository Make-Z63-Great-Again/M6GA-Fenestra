"""Static contract for the shared APP_READY Log/LUT diagnostic dump."""
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class LogDiagTests(unittest.TestCase):
    def test_app_ready_uses_common_dump_and_exposes_log_lut_fields(self):
        port = (ROOT / "src/platform/z63_c201/port.c").read_text(encoding="utf-8")
        startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
        bridge = (ROOT / "src/platform/z63_c201/debug_bridge.c").read_text(encoding="utf-8")
        header = (ROOT / "src/platform/z63_c201/debug_bridge.h").read_text(encoding="utf-8")
        self.assertIn("fx_z63_startup_after_app_ready(state)", port)
        self.assertIn("fx_z63_diag_dump_now(state)", startup)
        self.assertIn("uint32_t fx_z63_diag_dump_now(void *context)", header)
        for field in (
            "log_type=", "log_selected=", "log_detect=", "file_type=",
            "tone_key=", "tone=", "tone_read_ok=", "tone_write_ok=",
            "lut_selected=", "lut_file_idx=", "lut_slot=", "lut_active=",
            "lut_size=", "lut_generation=", "lut_route=", "lut_kind=",
            "lut_error=", "va_mirror=", "va_selected=", "va_native=",
            "va_native_ok=", "assets_log_cave_read=", "assets_log_cave_write=",
        ):
            self.assertIn(field, bridge)


if __name__ == "__main__":
    unittest.main()
