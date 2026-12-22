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
        self.assertLess(port.index('fx_z63_bootdiag_write(src == 1u ? "app_ready"'),
                        port.index('fx_z63_bootdiag_enable()'))
        startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
        self.assertIn("fx_z63_diag_dump_now(state)", startup)
        self.assertIn("fx_z63_bootdiag_set_app_ready", port)
        self.assertIn("fx_z63_bootdiag_set_app_ready", startup)
        self.assertIn("uint32_t fx_z63_diag_dump_now(FxZ63PortState *)", header)
        for field in (
            "log_type=", "log_selected=", "log_detect=", "file_type=",
            "tone_key=", "tone=", "tone_read_ok=", "tone_write_ok=",
            "lut_selected=", "lut_file_idx=", "lut_slot=", "lut_active=",
            "lut_size=", "lut_generation=", "lut_route=", "lut_kind=",
            "lut_error=", "va_mirror=", "va_selected=", "va_native=",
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
        self.assertIn("#define LOG3G10_SLOT_COUNT 10u", preload)
        self.assertNotIn(
            "s[10] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_GAMUT_ENTRY", preload)

    def test_opengate_diag_is_dumped_and_refreshes_signature(self):
        bridge = (ROOT / "src/platform/z63_c201/debug_primitives.c").read_text(
            encoding="utf-8")
        startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
        opengate = (ROOT / "src/platform/z63_c201/opengate.c").read_text(encoding="utf-8")
        for field in (
            "og_policy=", "og_live=", "og_sync=", "og_sens=", "og_rec=",
            "og_cls5=", "og_cls_act=", "og_cls_n=", "og_fix=",
        ):
            self.assertIn(field, bridge)
        self.assertIn("fx_z63_opengate_diag_sig", startup)
        self.assertIn("fx_z63_opengate_diag_sig", opengate)
        self.assertIn("fx_z63_opengate_diag(FxZ63OpenGateDiag *out)", opengate)


    def test_opengate_ogdump_contract(self):
        bridge = (ROOT / "src/platform/z63_c201/debug_primitives.c").read_text(
            encoding="utf-8")
        startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
        opengate = (ROOT / "src/platform/z63_c201/opengate.c").read_text(encoding="utf-8")
        header = (ROOT / "src/platform/z63_c201/opengate.h").read_text(encoding="utf-8")
        pre = (ROOT / "src/platform/z63_c201/sdk_services/z63_raw_precapture.c").read_text(
            encoding="utf-8")
        # Fixed binary layout and fail-closed record boundaries.
        self.assertIn("FX_Z63_OGDUMP_RECORD_BYTES 0x135000u", header)
        self.assertIn("FX_Z63_OGDUMP_SNAPSHOT_COUNT 4u", header)
        self.assertIn("og_record_check", opengate)
        self.assertIn("OG_RECORD_CAPACITY 0x140000u", opengate)
        self.assertIn("lookup_scan_index", opengate)
        self.assertIn("0xA04CE57F0", opengate)
        self.assertIn("FX_Z63_OG_SNAP_BURST", header)
        self.assertIn("FX_Z63_OG_SAMPLE_PHOTO_MARK", header)
        self.assertIn("FX_Z63_OG_SNAP_NORMAL_16_9", header)
        # Hot paths only sample into RAM; the card writer is post-APP_READY and idle.
        self.assertIn("fx_z63_opengate_snapshot_sample(0u)", startup)
        self.assertIn("fx_z63_opengate_snapshot_sample(1u)", pre)
        self.assertIn("fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_PLAN)", opengate)
        self.assertIn("fx_z63_opengate_snapshot_sample(FX_Z63_OG_SAMPLE_CLASSIFY)", opengate)
        self.assertIn("fx_z63_ogdump_tick", startup)
        self.assertIn("OGDUMP.BIN", bridge)
        self.assertIn("OGDUMP.NEW", bridge)
        self.assertIn("ogdump=", bridge)
        writer = bridge.split("void fx_z63_ogdump_tick(", 1)[1].split("static uint32_t probe_diag_read(", 1)[0]
        self.assertIn("fx_card_port_boot_aborted()", writer)
        self.assertIn("fx_card_port_card_mounted()", writer)
        self.assertIn("fx_z63_opengate_dump_idle()", writer)
        self.assertIn("fx_z63_opengate_dump_validate", writer)
        self.assertIn("fx_z63_opengate_dump_begin()", writer)
        self.assertIn("fx_z63_opengate_dump_end()", writer)
        self.assertIn("lock(state)", writer)
        self.assertNotIn("fx_z63_nvm", writer)
        self.assertNotIn("fx_z63_flash", writer)
        self.assertNotIn("fx_z63_port_state", writer)

if __name__ == "__main__":
    unittest.main()
