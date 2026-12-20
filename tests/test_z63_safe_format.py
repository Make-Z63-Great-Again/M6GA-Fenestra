"""C2.01 in-camera Safe Format: pinned preimages, slot-0 identity and gate decisions."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

import sys
sys.path.insert(0, str(ROOT / "host"))
import z63_safe_format_preimages as preimages  # noqa: E402

STOCK_IMAGE = "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image"
EG_PATH = (os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201")
           or os.environ.get("Z63_STOCK_EG"))
EG = Path(EG_PATH) if EG_PATH else None


class SafeFormatPreimageTests(unittest.TestCase):
    def test_pinned_chain_against_c201_image(self):
        if EG is None:
            self.skipTest(STOCK_IMAGE)
        sites = preimages.validate(EG.read_bytes())
        self.assertEqual([s[0] for s in sites], ["format.slot0", "format.slot1"])
        self.assertEqual(sites[0][1:4], (0x40328388, 0x402E428C, 0x97FEEFC1))
        self.assertEqual(sites[1][1:4], (0x403284F4, 0x402E3D28, 0x97FEEE0D))

    def test_drift_is_rejected(self):
        if EG is None:
            self.skipTest(STOCK_IMAGE)
        image = bytearray(EG.read_bytes())
        image[0x40328388 - preimages.BASE] ^= 0xFF
        with self.assertRaises(ValueError):
            preimages.validate(bytes(image))
        image = bytearray(EG.read_bytes())
        image[0x42B6B860 - preimages.BASE + 0x90] ^= 0x01
        with self.assertRaises(ValueError):
            preimages.validate(bytes(image))

    def test_build_routes_only_slot0_and_pins_rmdir_setattr(self):
        build = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        self.assertIn("safe_format_preimages.validate(original)", build)
        self.assertIn("'fx_z63_safe_format_rmdir'", build)
        self.assertIn("'fx_z63_safe_format_setattr'", build)
        self.assertIn("'src/card_safe_format.c', 'src/memory.c'", build)
        routes = (ROOT / "src/platform/z63_c201/safe_format_routes.S").read_text(encoding="ascii")
        self.assertIn(".quad 0xa0305dd28, 0xa0305ddb8", routes)
        self.assertNotIn("403284f4", routes.lower())
        self.assertNotIn("0x402e3d28", routes.lower())


FIXTURE = r"""
#include "port.h"
#include "item51.h"
#include "z63_feature_catalog.h"
#include "fenestra_safe_format.h"
#include "safe_format.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState g_port;
static int g_master = 1, g_feature = 1, g_mounted = 1, g_aborted = 0;
static uint32_t g_stock_calls = 0u;
static int g_fenestra_exists = 1, g_dcim_exists = 1;
static uint32_t g_unlinks = 0u, g_rmdirs = 0u, g_mkdirs = 0u;

static uintptr_t g_row0[0x90 / 8], g_row1[0x90 / 8];
const uintptr_t fx_z63_safe_format_slot_rows[2] = {
    (uintptr_t)g_row0, (uintptr_t)g_row1
};
#define SLOT0_CTX ((uint64_t)0xAAAA0000u)
#define SLOT1_CTX ((uint64_t)0xBBBB0000u)

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
int fx_z63_item51_master(const FxZ63Item51 *s) { (void)s; return g_master; }
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *p, uint32_t id) {
    (void)p; return id == Z63_FEATURE_SAFE_FORMAT ? g_feature : 0;
}
int fx_card_port_card_mounted(void) { return g_mounted; }
int fx_card_port_boot_aborted(void) { return g_aborted; }
void *fx_card_boot_allocate(void *c, uint32_t n) { (void)c; return malloc(n); }
void fx_card_boot_release(void *c, void *p) { (void)c; free(p); }

uint64_t fx_z63_safe_format_stock(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++g_stock_calls;
    return 0u;
}

static uint32_t mock_dir_open(const char *path, int32_t *fd) {
    if (strstr(path, "FENESTRA")) {
        if (!g_fenestra_exists) return FX_SAFE_FORMAT_MISSING;
    } else if (strstr(path, "MISC")) {
        return FX_SAFE_FORMAT_MISSING;
    } else if (strstr(path, "DCIM") && !g_dcim_exists) {
        return FX_SAFE_FORMAT_MISSING;
    }
    *fd = 7;
    return 0u;
}
static uint32_t mock_dir_next(int32_t fd, void *entry) {
    (void)fd; (void)entry; return FX_SAFE_FORMAT_DIR_END;
}
uint32_t fx_z63_journal_native_remove(const char *p) { (void)p; ++g_unlinks; return 0u; }
uint32_t fx_z63_safe_format_rmdir(const char *p) { (void)p; ++g_rmdirs; return 0u; }
uint32_t fx_z63_card_mkdir(const char *p) { (void)p; ++g_mkdirs; return 0u; }
uint32_t fx_z63_safe_format_setattr(const char *p, uint32_t a) { (void)p; (void)a; return 0u; }
uint32_t fx_z63_directory_open(const char *p, int32_t *fd) { return mock_dir_open(p, fd); }
uint32_t fx_z63_directory_next(int32_t fd, void *e) { return mock_dir_next(fd, e); }
uint32_t fx_z63_directory_close(int32_t fd) { (void)fd; return 0u; }

int main(void) {
    memset(&g_port, 0, sizeof(g_port));
    g_row0[1] = (uintptr_t)SLOT0_CTX;
    g_row1[1] = (uintptr_t)SLOT1_CTX;

    assert(fx_z63_safe_format_is_slot0(SLOT0_CTX) == 1);
    assert(fx_z63_safe_format_is_slot0(SLOT1_CTX) == 0);
    assert(fx_z63_safe_format_is_slot0(0u) == 0);
    assert(fx_z63_safe_format_is_slot0(0xDEAD0000u) == 0);

    /* 1. Slot 0, on, A:\FENESTRA present: intercepted, stock never runs. */
    g_feature = 1; g_fenestra_exists = 1; g_mounted = 1;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 0u);
    assert(atomic_load(&g_port.safe_format.intercepts) == 1u);
    assert(g_mkdirs == 0u); /* DCIM already exists: not re-created */

    /* 1b. DCIM missing: re-created so the camera sees a usable card. */
    g_dcim_exists = 0;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 0u);
    assert(g_mkdirs == 1u);
    assert(atomic_load(&g_port.safe_format.intercepts) == 2u);
    g_dcim_exists = 1;

    /* 2. Slot 1 with the feature on: stock runs. */
    assert(fx_z63_safe_format_gate(SLOT1_CTX, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 1u);
    assert(atomic_load(&g_port.safe_format.hits) == 2u);

    /* 3. Feature off: stock runs even on slot 0. */
    g_feature = 0;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 2u);
    assert(atomic_load(&g_port.safe_format.hits) == 2u);

    /* 4. Master off behaves like feature off. */
    g_feature = 1; g_master = 0;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 3u);
    g_master = 1;

    /* 5. A card without A:\FENESTRA is a plain card: stock format passes. */
    g_fenestra_exists = 0;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 4u);
    assert(atomic_load(&g_port.safe_format.passes) == 1u);
    g_fenestra_exists = 1;

    /* 6. Card not mounted / boot aborted: fail closed, stock never runs. */
    g_mounted = 0;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == FX_SAFE_FORMAT_ERROR);
    assert(g_stock_calls == 4u);
    assert(atomic_load(&g_port.safe_format.errors) == 1u);
    g_mounted = 1; g_aborted = 1;
    assert(fx_z63_safe_format_gate(SLOT0_CTX, 1, 2, 3, 4, 5, 6, 7) == FX_SAFE_FORMAT_ERROR);
    assert(g_stock_calls == 4u);
    g_aborted = 0;

    /* 7. Unknown context object: never treated as slot 0. */
    assert(fx_z63_safe_format_gate(0xDEAD0000u, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(g_stock_calls == 5u);
    (void)g_unlinks; (void)g_rmdirs;
    return 0;
}
"""


class SafeFormatGateTests(unittest.TestCase):
    def test_gate_decisions(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-sf-", dir=build) as tmp:
            folder = Path(tmp)
            (folder / "harness.c").write_text(FIXTURE, encoding="ascii")
            binary = folder / "harness.exe"
            built = subprocess.run(
                [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                 "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                 "-I", "core/extension_gate", "-I", "adapters/fenestra",
                 "src/card_safe_format.c", "src/memory.c",
                 "src/platform/z63_c201/safe_format.c", str(folder / "harness.c"),
                 "-o", str(binary)],
                cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    unittest.main()
