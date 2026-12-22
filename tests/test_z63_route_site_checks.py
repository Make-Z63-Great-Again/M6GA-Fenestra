"""Tests for the build check in host/z63_route_site_checks.py."""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_route_site_checks as checks  # noqa: E402

SITE = 0x403FFCD4


class RouteSiteChecks(unittest.TestCase):
    def test_direct_and_named_reads_are_found(self):
        direct = "return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd4) == STOCK;\n"
        named = "#define SETTER UINT64_C(0x403ffcd4)\nif (READ_WORD(SETTER) != STOCK) return 0;\n"
        self.assertEqual(checks.offenders({"a.c": direct}, {SITE}), ["a.c:1 0x403ffcd4"])
        self.assertEqual(checks.offenders({"b.c": named}, {SITE}), ["b.c:2 0x403ffcd4"])

    def test_site_intact_and_unpatched_sites_pass(self):
        good = "return fx_card_port_site_intact(UINT64_C(0x403ffcd4), STOCK);\n"
        self.assertEqual(checks.offenders({"a.c": good}, {SITE}), [])
        followed = "return fx_z63_route_site_ok(\n    (const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd4), STOCK, gate);\n"
        self.assertEqual(checks.offenders({"a.c": followed}, {SITE}), [])
        other = "return READ_WORD(0x403ffcd8) == STOCK;\n"
        self.assertEqual(checks.offenders({"a.c": other}, {SITE}), [])

    def test_current_sources_pass_for_the_photo_setter(self):
        checks.validate(ROOT / "src/platform/z63_c201", {SITE, 0x41051CDC, 0x41025464})


if __name__ == "__main__":
    unittest.main()
