"""Startup-order regression for the C2.01 debug bridge PTP readiness gate."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]


class DebugStartupReadinessTests(unittest.TestCase):
    def test_startup_probes_ptp_before_gate_and_arm_requires_ready(self):
        port = (ROOT / "src" / "platform" / "z63_c201" / "port.c").read_text(
            encoding="utf-8")
        attach = port.split("FxResult fx_z63_card_port_attach(void)", 1)[1].split(
            "uint64_t fx_z63_card_port_dispatch", 1)[0]
        self.assertLess(attach.index("fx_z63_ptp_probe(state);"),
                        attach.index("(void)fx_z63_fenestra_gate_boot_defer_font(state);"))
        bridge = (ROOT / "src" / "platform" / "z63_c201" / "debug_bridge.c").read_text(
            encoding="utf-8")
        arm = bridge.split("int fx_z63_debug_arm(FxZ63PortState *state)", 1)[1].split(
            "int fx_z63_debug_write_arm", 1)[0]
        self.assertIn("state->ptp_ready", arm)
        self.assertIn("state->debug.preimage_ok", arm)


if __name__ == "__main__":
    unittest.main()
