"""Static contract for the shared APP_READY Log/LUT diagnostic dump."""
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class LogDiagTests(unittest.TestCase):
    def test_app_ready_uses_common_dump_and_exposes_log_lut_fields(self):
        port = (ROOT / "src/platform/z63_c201/port.c").read_text(encoding="utf-8")
        startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
        bridge = "\n".join(
            (ROOT / rel).read_text(encoding="utf-8")
            for rel in ("src/platform/z63_c201/debug_bridge.c",
                        "src/platform/z63_c201/debug_primitives.c"))
        header = (ROOT / "src/platform/z63_c201/debug_bridge.h").read_text(encoding="utf-8")
        # The Sysc dispatch returns 0 bytes on the camera, so Port only raises the
        # pending bits (1|2|4|8 = 15u) and the settings worker dumps on its next tick.
        self.assertIn("boot_files_pending, 15u", port)
        self.assertNotIn("fx_z63_diag_dump_now(state)", port)
        # app_ready is recorded before the enable, so that call cannot write.
        record = 'fx_z63_bootdiag_write(src == 1u ? "app_ready"'
        self.assertIn(record, port)
        self.assertLess(port.index(record),
                        port.index("fx_z63_bootdiag_enable()"))
        startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
        self.assertIn("fx_z63_diag_dump_now(state)", startup)
        self.assertIn("fx_z63_bootdiag_set_app_ready", port)
        self.assertIn("fx_z63_bootdiag_set_app_ready", startup)
        self.assertIn("uint32_t fx_z63_diag_dump_now(FxZ63PortState *)", header)
        for field in (
            "log_type=", "log_selected=", "log_detect=", "file_type=",
            "tone_key=", "tone=", "tone_read_ok=", "tone_write_ok=",
            "log_chain_ok=", "log_last_error=", "curve_type_effective=",
            "curve_hook_hits=", "curve_hook_copies=", "colr_hook_len_hits=",
            "colr_hook_payload_writes=", "log_gamut=", "log_gamut_applied=",
            "file_color_tag=",
            "lut_selected=", "lut_file_idx=", "lut_slot=", "lut_active=",
            "lut_size=", "lut_generation=", "lut_route=", "lut_kind=",
            "lut_error=", "lut_file=", "lut_empty_folder=", "ui_view_present=",
            "ui_view_active=", "va_mirror=", "va_selected=", "va_native=",
            "va_native_ok=", "assets_log_cave_read=", "assets_log_cave_write=",
            "gamut_probe=", "gamut_row", "gamut_cct=", "gamut_gain=",
        ):
            self.assertIn(field, bridge)

    def test_gamut_probe_is_record_only(self):
        preload = (ROOT / "src/platform/z63_c201/assets/log_preload.c").read_text(
            encoding="utf-8")
        self.assertIn("a64_movk(13u, 0u, 48u, 1u)", preload)
        # scratch pair is x3/x4; x16/x17 carry live C7/C3 products at 0x4111D12C
        self.assertIn("a64_ldr_lit(3u,", preload)
        block = preload.split("LOG3G10_GAMUT @")[1].split("a64_emit_b")[0]
        self.assertNotIn("(16u,", block)
        self.assertNotIn("(17u,", block)
        self.assertIn("a64_movz(3u, 3u, 0u, 0u)", block)  # w3 rebuilt to the stock constant
        # the probe trampoline must not rebase the gamut row pointer
        self.assertNotIn("mov_reg(13u, 16u", preload)

    def test_m1_probe_slot_is_not_installed(self):
        preload = (ROOT / "src/platform/z63_c201/assets/log_preload.c").read_text(
            encoding="utf-8")
        self.assertIn("#define LOG3G10_SLOT_COUNT 3u", preload)
        self.assertNotIn("Z63_VA_LOG3G10_GAMUT_ENTRY", preload.split("build_log_type_cave")[0])
        self.assertNotIn("Z63_VA_LOG3G10_TONE_SITE", preload)
        self.assertNotIn("Z63_VA_LOG3G10_COLR_LEN", preload)
        self.assertNotIn("Z63_VA_LOG3G10_COLR_PAY", preload)
        # All three bl-memcpy call sites MUST be patched with a64_bl (never a64_b),
        # otherwise memcpy returns before the call and loops infinitely on frame 1.
        self.assertIn("a64_bl(Z63_VA_LOG3G10_RGB_COPY", preload)
        self.assertIn("a64_bl(Z63_VA_LOG3G10_NLG_A_ENTRY", preload)
        self.assertIn("a64_bl(Z63_VA_LOG3G10_NLG_B_ENTRY", preload)
        self.assertNotIn("a64_b(Z63_VA_LOG3G10_RGB_COPY", preload)
        self.assertNotIn("a64_b(Z63_VA_LOG3G10_NLG_A_ENTRY", preload)
        self.assertNotIn("a64_b(Z63_VA_LOG3G10_NLG_B_ENTRY", preload)


if __name__ == "__main__":
    unittest.main()
