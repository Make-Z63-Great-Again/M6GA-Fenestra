"""C2.01 in-camera Safe Format: pinned preimages, slot identity and gate decisions."""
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
        # Slot 0 is the CFexpress slot (A:), slot 1 the SD slot (B:).
        self.assertEqual(sites[0][1:4], (0x403284F4, 0x402E3D28, 0x97FEEE0D))
        self.assertEqual(sites[1][1:4], (0x40328388, 0x402E428C, 0x97FEEFC1))

    def test_drift_is_rejected(self):
        if EG is None:
            self.skipTest(STOCK_IMAGE)
        image = bytearray(EG.read_bytes())
        for address in (0x403284F4, 0x40328388, 0x42B6B7A8 + 8, 0x42B6B7A8 + 0x28,
                        0x42B6B8C8 + 0x10, 0x403288E4, 0x40327B50, 0x40327E78, 0x40327E80):
            with self.subTest(hex(address)):
                offset = address - preimages.BASE
                image[offset] ^= 0x01
                with self.assertRaises(ValueError):
                    preimages.validate(bytes(image))
                image[offset] ^= 0x01

    def test_called_functions_are_entries(self):
        """0x402e692c, the address used before, is inside the rmdir wrapper."""
        if EG is None:
            self.skipTest(STOCK_IMAGE)
        image = EG.read_bytes()
        at = 0x402E692C - preimages.BASE
        old = ("rmdir", 0x402E692C, 80, preimages.sha256(image[at:at + 80]).hexdigest())
        calls = preimages.FS_CALLS
        try:
            preimages.FS_CALLS = (old,)
            with self.assertRaisesRegex(ValueError, "not a function entry"):
                preimages.validate(image)
        finally:
            preimages.FS_CALLS = calls

    def test_build_routes_both_slots_and_pins_calls(self):
        if EG is not None:
            import build_z63_card_port as port_build
            routes, flags = port_build.safe_format_routes(EG.read_bytes())
            self.assertEqual([r[:2] for r in routes], [
                (0x403284F4, 0x97FEEE0D), (0x40328388, 0x97FEEFC1), (0x40327E78, 0x9400030B)])
            self.assertEqual([r[3] for r in routes], [
                "fx_z63_safe_format_gate_thunk", "fx_z63_safe_format_sd_gate_thunk",
                "fx_z63_safe_format_erase_gate_thunk"])
            self.assertEqual(set(flags), {
                "--defsym=fx_z63_safe_format_rmdir=0x402e6914",
                "--defsym=fx_z63_safe_format_setattr=0x402e687c",
                "--defsym=fx_z63_safe_format_mount=0x402e35c8",
                "--defsym=fx_z63_safe_format_unmount=0x402e3628"})
        build = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        self.assertIn("safe_format_preimages.validate(original)", build)
        self.assertIn("'src/card_safe_format.c', 'src/memory.c'", build)
        routes = (ROOT / "src/platform/z63_c201/safe_format_routes.S").read_text(encoding="ascii")
        self.assertIn(".quad 0xa0305db30, 0xa0305db60", routes)
        self.assertIn("ldr x16, 1f", routes)
        self.assertIn("1:  .quad 0x402e3d28", routes)
        self.assertIn("1:  .quad 0x402e428c", routes)
        # The Port's own file wrappers may redirect A:\\FENESTRA to the boot card.
        source = (ROOT / "src/platform/z63_c201/safe_format.c").read_text(encoding="utf-8")
        for name in ("fx_z63_journal_native_remove", "fx_z63_card_mkdir", "fx_z63_directory_open",
                     "fx_z63_directory_next", "fx_z63_directory_close", "port_drive()"):
            self.assertNotIn(name, source)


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
static int g_master = 1, g_feature = 1, g_mounted = 0, g_aborted = 0;
static uint32_t g_stock_calls = 0u;
static int g_fenestra_exists = 1, g_dcim_exists = 1;
static uint32_t g_unlinks = 0u, g_rmdirs = 0u, g_mkdirs = 0u;

/* CardService data of the two slots; the volumes start unmounted. g_slot is the
 * card the test formats: a call for the other one is an error. */
static uint32_t g_slot = 0u;
static uint8_t g_volume[2][0x20];
static uint8_t *g_volume_row[2] = {g_volume[0], g_volume[1]};
static uint64_t g_media[2][3] = {{11u, 22u, 33u}, {44u, 55u, 66u}};
static uint64_t *g_media_row[2] = {g_media[0], g_media[1]};
uintptr_t const fx_z63_safe_format_volume[2] = {
    (uintptr_t)g_volume_row, (uintptr_t)g_media_row
};
static uint32_t g_mount_calls = 0u, g_unmount_calls = 0u, g_mount_status[2];
#define SLOT0_CTX ((uint64_t)(uintptr_t)"A:")
#define SLOT1_CTX ((uint64_t)(uintptr_t)"B:")
#define CTX (g_slot ? SLOT1_CTX : SLOT0_CTX)

static void check_drive(const char *path) {
    assert(path[0] == (g_slot ? 'B' : 'A') && path[1] == ':');
}
uint32_t fx_z63_safe_format_mount(const char *drive, void *volume, const uint64_t *media) {
    check_drive(drive);
    assert(!drive[2] && volume == g_volume[g_slot]);
    assert(media != g_media[g_slot] && !memcmp(media, g_media[g_slot], sizeof(g_media[0])));
    uint32_t status = g_mount_status[g_mount_calls++ & 1u];
    g_mounted = !status;
    return status;
}
uint32_t fx_z63_safe_format_unmount(const char *drive) {
    check_drive(drive);
    assert(!drive[2]);
    g_unmount_calls += (uint32_t)g_mounted;
    g_mounted = 0;
    return 0u;
}

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
int fx_z63_item51_master(const FxZ63Item51 *s) { (void)s; return g_master; }
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *p, uint32_t id) {
    (void)p; return id == Z63_FEATURE_SAFE_FORMAT ? g_feature : 0;
}
int fx_card_port_stopping(void) { return g_aborted; }
void *fx_card_boot_allocate(void *c, uint32_t n) { (void)c; return malloc(n); }
void fx_card_boot_release(void *c, void *p) { (void)c; free(p); }

static uint64_t stock(uint32_t slot, uint64_t a0, uint64_t a7) {
    assert(!g_mounted); /* the stock format expects an unmounted volume */
    assert(slot == g_slot && a0 && a7 == 7u);
    ++g_stock_calls;
    return 0u;
}
uint64_t fx_z63_safe_format_stock(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6;
    return stock(0u, a0, a7);
}
uint64_t fx_z63_safe_format_sd_stock(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6;
    return stock(1u, a0, a7);
}
static uint64_t format(uint64_t context) {
    return (g_slot ? fx_z63_safe_format_sd_gate : fx_z63_safe_format_gate)(context, 1, 2, 3, 4, 5, 6, 7);
}

static uint32_t g_erases = 0u, g_card_state = 0u;
uint64_t fx_z63_safe_format_erase_stock(uint32_t slot, uint32_t *state) {
    assert(slot == g_slot && state == &g_card_state && !g_mounted);
    ++g_erases;
    return 0u;
}

static uint32_t mock_dir_open(const char *path, int32_t *fd) {
    assert(g_mounted);
    check_drive(path);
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
uint32_t fx_z63_stock_journal_native_remove(const char *p) { check_drive(p); ++g_unlinks; return 0u; }
uint32_t fx_z63_safe_format_rmdir(const char *p) { check_drive(p); ++g_rmdirs; return 0u; }
uint32_t fx_z63_stock_card_mkdir(const char *p) { check_drive(p); ++g_mkdirs; return 0u; }
uint32_t fx_z63_safe_format_setattr(const char *p, uint32_t a) { (void)p; (void)a; return 0u; }
uint32_t fx_z63_stock_directory_open(const char *p, int32_t *fd) { return mock_dir_open(p, fd); }
uint32_t fx_z63_stock_directory_next(int32_t fd, void *e) { return mock_dir_next(fd, e); }
uint32_t fx_z63_stock_directory_close(int32_t fd) { (void)fd; return 0u; }

/* Every decision, for the card in one slot. */
static void check_slot(uint32_t slot) {
    g_slot = slot;
    memset(&g_port, 0, sizeof(g_port));
    atomic_store(&g_port.fenestra_booted, 1u);
    memset(g_volume, 0, sizeof(g_volume));
    g_stock_calls = g_erases = g_mkdirs = g_mount_calls = g_unmount_calls = 0u;

    /* 1. On, FENESTRA folder present: intercepted, stock never runs. */
    g_feature = 1; g_fenestra_exists = 1;
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 0u);
    assert(atomic_load(&g_port.safe_format.intercepts) == 1u);
    assert(g_mount_calls == 1u && g_unmount_calls == 1u && !g_mounted);
    assert(g_mkdirs == 0u); /* DCIM already exists: not re-created */

    /* 1b. DCIM missing: re-created so the camera sees a usable card. */
    g_dcim_exists = 0;
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 0u);
    assert(g_mkdirs == 1u);
    assert(atomic_load(&g_port.safe_format.intercepts) == 2u);
    g_dcim_exists = 1;

    /* 2. The name of the other drive or an unknown one: refused, no card is touched. */
    assert(format(slot ? SLOT0_CTX : SLOT1_CTX) == FX_SAFE_FORMAT_ERROR);
    assert(format((uint64_t)(uintptr_t)"C:") == FX_SAFE_FORMAT_ERROR);
    assert(g_stock_calls == 0u);
    assert(atomic_load(&g_port.safe_format.hits) == 2u);
    assert(atomic_load(&g_port.safe_format.errors) == 2u);
    assert(g_mount_calls == 2u);

    /* 3. Feature off: stock runs. */
    g_feature = 0;
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 1u);
    assert(atomic_load(&g_port.safe_format.hits) == 2u);

    /* 3b. The switches are not read yet: protected, as on a new card. */
    atomic_store(&g_port.fenestra_booted, 0u);
    uint32_t before = atomic_load(&g_port.safe_format.intercepts);
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 1u && atomic_load(&g_port.safe_format.intercepts) == before + 1u);
    atomic_store(&g_port.fenestra_booted, 1u);
    atomic_store(&g_port.safe_format.hits, 2u);

    /* 4. Master off behaves like feature off. */
    g_feature = 1; g_master = 0;
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 2u);

    /* 4b. Corrupted GATE.CFG (gate_state_error = 1): Safe Format stays ON even
     * while master_on and feature are 0, protecting both quick and full format. */
    g_feature = 0; g_master = 0;
    atomic_store(&g_port.gate_state_error, 1u);
    uint32_t saved_intercepts = atomic_load(&g_port.safe_format.intercepts);
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 2u && atomic_load(&g_port.safe_format.intercepts) == saved_intercepts + 1u);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 0u);
    atomic_store(&g_port.gate_state_error, 0u);
    g_feature = 1; g_master = 1;
    atomic_store(&g_port.safe_format.hits, 2u);

    /* 5. A card without the folder is a plain card: stock format passes. */
    g_fenestra_exists = 0;
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 3u);
    assert(atomic_load(&g_port.safe_format.passes) == 1u);
    g_fenestra_exists = 1;

    /* 6. Card I/O error or the Port stopping: fail closed, stock never runs. */
    g_mount_calls = 0u; g_mount_status[0] = UINT32_C(0x80005011);
    assert(format(CTX) == 0x80005011u);
    assert(g_stock_calls == 3u && g_mount_calls == 1u);
    assert(atomic_load(&g_port.safe_format.errors) == 3u);
    g_mount_calls = 0u; g_mount_status[0] = 0u; g_aborted = 1;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR);
    assert(g_stock_calls == 3u && g_mount_calls == 0u);
    g_aborted = 0;

    /* 6b. No volume data yet: also refused. */
    g_volume_row[slot] = 0;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR);
    assert(g_stock_calls == 3u && g_mount_calls == 0u);
    g_volume_row[slot] = g_volume[slot];

    /* 7. Second mount try, as in the stock code: works, then protected. */
    uint32_t kept = atomic_load(&g_port.safe_format.intercepts);
    g_mount_status[0] = UINT32_C(0x80001006);
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 3u && g_mount_calls == 2u && g_volume[slot][0x15] == 0x0bu);
    assert(atomic_load(&g_port.safe_format.intercepts) == kept + 1u);

    /* 8. Unformatted card: no folder to keep, stock formats it. */
    g_mount_calls = 0u; g_mount_status[1] = UINT32_C(0x80001006);
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 4u && g_mount_calls == 2u);
    g_mount_calls = 0u; g_mount_status[0] = UINT32_C(0x80006003);
    assert(format(CTX) == 0u);
    assert(g_stock_calls == 5u && g_mount_calls == 1u);

    /* 8b. Any other mount result does not say what is on the card: refused, nothing erased. */
    static const uint32_t unclear[] = {0x80000061u, 0x80000900u, 0x80000905u, 0x80001003u, 0x80001005u, 0x80002010u,
        0x80002011u, 0x80002013u, 0x80005000u, 0x80005010u, 0x80005011u, 0x80005012u, 0x80005014u, 0x80008001u, 0x80008002u};
    for (uint32_t i = 0u; i < sizeof(unclear) / sizeof(unclear[0]); ++i) {
        g_mount_status[0] = g_mount_status[1] = unclear[i];
        assert(format(CTX) == unclear[i]);
        fx_z63_safe_format_erase_gate(slot, &g_card_state);
        assert(g_stock_calls == 5u && g_erases == 0u);
    }
    g_mount_status[0] = g_mount_status[1] = 0u;

    /* 9. Full format: the erase is skipped only for a card with the folder. */
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 0u && !g_mounted);
    g_mount_calls = 0u;
    g_feature = 0;
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 1u && g_mount_calls == 0u);
    g_feature = 1; g_fenestra_exists = 0;
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 2u && !g_mounted);
    g_fenestra_exists = 1; g_mount_calls = 0u;
    g_mount_status[0] = UINT32_C(0x80005010); /* card error: erase nothing */
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 2u);
    g_mount_calls = 0u; g_mount_status[0] = g_mount_status[1] = UINT32_C(0x80001006);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 3u); /* unformatted */
    g_mount_status[0] = g_mount_status[1] = 0u;

    /* 10. Neither slot: nothing is erased while the feature is on. */
    fx_z63_safe_format_erase_gate(2u, &g_card_state);
    assert(g_erases == 3u);
}

int main(void) {
    assert(fx_z63_safe_format_is_drive(SLOT0_CTX, 0u) && fx_z63_safe_format_is_drive(SLOT1_CTX, 1u));
    assert(!fx_z63_safe_format_is_drive(SLOT1_CTX, 0u) && !fx_z63_safe_format_is_drive(SLOT0_CTX, 1u));
    assert(!fx_z63_safe_format_is_drive(0u, 0u) && !fx_z63_safe_format_is_drive(SLOT0_CTX, 2u));
    assert(!fx_z63_safe_format_is_drive((uint64_t)(uintptr_t)"A:X", 0u));
    check_slot(0u);
    check_slot(1u);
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
