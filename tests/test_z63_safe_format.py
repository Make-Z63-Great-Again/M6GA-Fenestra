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
import build_card_fenestra as builder

STOCK_IMAGE = "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image"
EG_PATH = (os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201")
           or os.environ.get("Z63_STOCK_EG"))
EG = Path(EG_PATH) if EG_PATH else None


class SafeFormatPreimageTests(unittest.TestCase):
    def test_pinned_chain_against_c201_image(self):
        if EG is None:
            self.skipTest(STOCK_IMAGE)
        info = builder._inspect_port_tables(dict(target='z63-c201', routes=[]), EG.read_bytes())
        selected = {r['site']: r['link'] for r in info['routes'] if 'safe_format' in r['symbol']}
        self.assertEqual(selected, {0x403284F4: True, 0x40328388: True, 0x40327E78: True})
        import z63_safe_format_preimages as preimages
        sites = preimages.validate(EG.read_bytes())
        self.assertEqual([s[0] for s in sites], ["format.slot0", "format.slot1"])
        # Slot 0 is the CFexpress slot (A:), slot 1 the SD slot (B:).
        self.assertEqual(sites[0][1:4], (0x403284F4, 0x402E3D28, 0x97FEEE0D))
        self.assertEqual(sites[1][1:4], (0x40328388, 0x402E428C, 0x97FEEFC1))

    def test_drift_is_rejected(self):
        if EG is None:
            self.skipTest(STOCK_IMAGE)
        import z63_safe_format_preimages as preimages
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
        import z63_safe_format_preimages as preimages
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


FIXTURE = r"""
#include "fenestra_safe_format.h"
#include "fenestra_startup_service.h"
#define FX_Z63_SHUTDOWN_CLEANUP 1
#include "../common/port_media.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static int g_feature = 1, g_aborted, g_ready = 1;
static unsigned fail_close, fail_unmount, fail_open, probe_close_fail;
static unsigned files, cursor, stop_after_first;
static uint32_t g_stock_calls = 0u;
static int g_fenestra_exists = 1, g_dcim_exists = 1;
static uint32_t g_unlinks = 0u, g_rmdirs = 0u, g_mkdirs = 0u;
static int g_loader_checks, g_loader_lost_seen;

/* CardService data of the two slots. */
static uint32_t g_slot = 0u;
static int g_mounted[2];
static uint8_t g_volume[2][0x20];
static uint8_t *g_volume_row[2] = {g_volume[0], g_volume[1]};
static uint64_t g_media[2][3] = {{11u, 22u, 33u}, {44u, 55u, 66u}};
static uint64_t *g_media_row[2] = {g_media[0], g_media[1]};

static uint32_t g_mount_calls = 0u, g_unmount_calls = 0u, g_mount_status[2];
#define SLOT0_CTX ((uint64_t)(uintptr_t)"A:")
#define SLOT1_CTX ((uint64_t)(uintptr_t)"B:")
#define CTX (g_slot ? SLOT1_CTX : SLOT0_CTX)

static void check_drive(const char *path) {
    assert(path[0] == (g_slot ? 'B' : 'A') && path[1] == ':');
}
_Atomic uint32_t fx_port_format_state;
_Atomic uint32_t fx_port_media_lost;
static FxStartupService g_startup;
static void check_loader_during_unmounted(void) {
    if (!g_loader_checks || fx_port_format_state != FX_PORT_FORMAT_ACTIVE) return;
    assert(!fx_port_loader_ready(&g_startup, 1));
    if (fx_port_media_removed()) g_loader_lost_seen = 1;
}

uint32_t fx_z63_safe_format_mount(const char *drive, void *volume, const uint64_t *media) {
    check_drive(drive);
    assert(!drive[2] && volume == g_volume[g_slot]);
    assert(media != g_media[g_slot] && !memcmp(media, g_media[g_slot], sizeof(g_media[0])));
    uint32_t status = g_mount_calls == 0u ? g_mount_status[0] : g_mount_status[1];
    ++g_mount_calls;
    g_mounted[g_slot] = !status;
    return status;
}
uint32_t fx_z63_safe_format_unmount(const char *drive) {
    check_drive(drive);
    assert(!drive[2]);
    if (fail_unmount && g_mounted[g_slot]) return FX_SAFE_FORMAT_ERROR;
    if (g_mounted[g_slot]) { g_unmount_calls++; check_loader_during_unmounted(); }
    g_mounted[g_slot] = 0;
    return 0u;
}

int fx_port_safe_format_enabled(void) { return g_feature; }
int fx_z63_app_ready(void) { return g_ready; }
int fx_card_port_stopping(void) { return g_aborted; }
static void *sf_alloc(uint32_t n, uint32_t flags) { assert(!flags); return malloc(n); }
static uint64_t stock(uint32_t slot, uint64_t a0, uint64_t a7) {
    /* FileService unmounts internally (0x402e6b8c) before formatting. */
    g_mounted[slot] = 0;
    assert(slot == g_slot && a0 && a7 == 7u);
    /* Stock format runs inside the ACTIVE protection window on the boot card. */
    assert(fx_port_format_state == (fx_port_media_drive == (slot ? 'B' : 'A') ? FX_PORT_FORMAT_ACTIVE : 0u));
    ++g_stock_calls;
    /* CardService mounts the volume again after stock format completes. */
    g_mounted[slot] = 1;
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
static uint32_t g_erases = 0u, g_card_state = 0u;
uint64_t fx_z63_safe_format_erase_stock(uint32_t slot, uint32_t *state) {
    assert(slot == g_slot && state == &g_card_state);
    assert(fx_port_format_state == (fx_port_media_drive == (slot ? 'B' : 'A') ? FX_PORT_FORMAT_ACTIVE : 0u));
    ++g_erases;
    return 0u;
}

static uint32_t mock_dir_open(const char *path, int32_t *fd) {
    assert(g_mounted[g_slot]);
    check_drive(path);
    if (strstr(path, "FENESTRA")) {
        if (fail_open) return FX_SAFE_FORMAT_ERROR;
        if (!g_fenestra_exists) return FX_SAFE_FORMAT_MISSING;
    } else if (strstr(path, "MISC")) {
        return FX_SAFE_FORMAT_MISSING;
    } else if (strstr(path, "DCIM") && !g_dcim_exists) {
        return FX_SAFE_FORMAT_MISSING;
    }
    *fd = strstr(path, "DCIM") ? 8 : 7;
    cursor = 0;
    return 0u;
}
static uint32_t mock_dir_next(int32_t fd, void *entry) {
    check_loader_during_unmounted(); /* simulate loader ticks mid-clean */
    if (fd != 8 || cursor >= files) return FX_SAFE_FORMAT_DIR_END;
    strcpy(entry, cursor++ ? "IMG2.JPG" : "IMG1.JPG");
    return 0;
}
uint32_t fx_z63_stock_journal_native_remove(const char *p) {
    check_drive(p);
    assert(!g_aborted && files && strstr(p, "DCIM"));
    --files;
    ++g_unlinks;
    if (stop_after_first) g_aborted = 1;
    return 0;
}
uint32_t fx_z63_safe_format_rmdir(const char *p) { check_drive(p); ++g_rmdirs; return 0u; }
uint32_t fx_z63_stock_card_mkdir(const char *p) { check_drive(p); ++g_mkdirs; return 0u; }
uint32_t fx_z63_safe_format_setattr(const char *p, uint32_t a) { (void)p; (void)a; return 0u; }
uint32_t fx_z63_stock_directory_open(const char *p, int32_t *fd) { return mock_dir_open(p, fd); }
uint32_t fx_z63_stock_directory_next(int32_t fd, void *e) { return mock_dir_next(fd, e); }
uint32_t fx_z63_stock_directory_close(int32_t fd) {
    (void)fd;
    if (fail_close || probe_close_fail) return FX_SAFE_FORMAT_ERROR;
    return 0u;
}


#define FX_PORT_SF_ALLOC sf_alloc
#define FX_PORT_SF_RELEASE free
#define FX_PORT_SF_DIR_OPEN fx_z63_stock_directory_open
#define FX_PORT_SF_DIR_NEXT fx_z63_stock_directory_next
#define FX_PORT_SF_DIR_CLOSE fx_z63_stock_directory_close
#define FX_PORT_SF_UNLINK fx_z63_stock_journal_native_remove
#define FX_PORT_SF_RMDIR fx_z63_safe_format_rmdir
#define FX_PORT_SF_MKDIR fx_z63_stock_card_mkdir
#define FX_PORT_SF_SETATTR fx_z63_safe_format_setattr
#define FX_PORT_SF_VOLUME g_volume_row
#define FX_PORT_SF_MEDIA g_media_row
#define FX_PORT_SF_MOUNT fx_z63_safe_format_mount
#define FX_PORT_SF_UNMOUNT fx_z63_safe_format_unmount
#define FX_PORT_SF_STOCK_A fx_z63_safe_format_stock
#define FX_PORT_SF_STOCK_B fx_z63_safe_format_sd_stock
#define FX_PORT_SF_ERASE fx_z63_safe_format_erase_stock
#include "safe_format.c"

char fx_port_media_drive = 'A';
static FxCardMountState g_boot_mount_state = FX_CARD_MOUNT_PENDING;
FxCardMountState fx_card_port_boot_status(void) { return g_boot_mount_state; }

static uint64_t format(uint64_t context) {
    return (g_slot ? fx_z63_safe_format_sd_gate : fx_z63_safe_format_gate)(context, 1, 2, 3, 4, 5, 6, 7);
}

static void reset_case(void) {
    fx_port_format_state = 0;
    fx_port_media_lost = 0;
    memset(&g_startup, 0, sizeof(g_startup));
    g_mounted[g_slot] = 1;
    g_stock_calls = g_erases = g_unmount_calls = g_mount_calls = g_mkdirs = 0u;
    g_mount_status[0] = g_mount_status[1] = 0;
    g_dcim_exists = g_fenestra_exists = g_feature = 1;
    g_ready = 1; g_aborted = 0;
    fail_close = fail_unmount = fail_open = probe_close_fail = 0;
    stop_after_first = 0;
    g_loader_lost_seen = 0;
    g_unlinks = g_rmdirs = 0u; files = 0; cursor = 0;
}

static void check_slot(uint32_t slot) {
    g_slot = slot;
    const int is_boot = (slot == 0u); /* fx_port_media_drive is 'A' */

    reset_case();
    g_ready = 0;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    g_ready = 1; g_aborted = 1;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    g_aborted = 0;
    assert(format(0) == FX_SAFE_FORMAT_ERROR);
    assert(format(slot ? SLOT0_CTX : SLOT1_CTX) == FX_SAFE_FORMAT_ERROR);
    fx_z63_safe_format_erase_gate(2, &g_card_state);
    assert(!g_stock_calls && !g_erases && !g_mount_calls);

    /* 1. Intercept with FENESTRA: volume must be REMOUNTED on return, stock format
     * never called, loader never latches loss during the temporary unmount. */
    files = 3;
    g_loader_checks = 1;
    g_boot_mount_state = FX_CARD_MOUNT_PENDING; /* loader sees unmounted/pending */
    assert(!format(CTX));
    g_loader_checks = 0;
    assert(g_mounted[g_slot] == 1 && !g_stock_calls && g_unlinks == 3);
    assert(!g_loader_lost_seen && !fx_port_media_removed());
    assert(fx_port_format_state == (is_boot ? FX_PORT_FORMAT_SETTLE : 0u));
    /* Erase gate with FENESTRA must not erase and must leave card mounted. */
    reset_case();
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases && g_mounted[g_slot] == 1);
    /* Probe dir_close failure must fail closed (never erase). */
    probe_close_fail = 1;
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases && g_mounted[g_slot] == 1);

    /* 2. Missing DCIM is recreated. */
    reset_case();
    g_dcim_exists = 0;
    assert(!format(CTX) && g_mkdirs == 1 && g_mounted[g_slot] == 1 && !g_stock_calls);

    /* 3. Partition retry (0x80001006 first mount -> 0x0b -> success). */
    reset_case();
    g_mount_status[0] = g_mount_status[1] = 0x80001006u; /* both mount tries fail -> unformatted card */
    assert(!format(CTX) && g_mount_calls == 2 && g_volume[g_slot][0x15] == 0x0b);
    assert(g_stock_calls == 1 && g_mounted[g_slot] == 1);
    assert(fx_port_format_state == (is_boot ? FX_PORT_FORMAT_SETTLE : 0u));
    /* Single transient 0x80001006 on first mount try then success on retry. */
    reset_case();
    files = 1;
    g_mount_status[0] = 0x80001006u; g_mount_status[1] = 0;
    assert(!format(CTX) && g_mount_calls == 3 && g_stock_calls == 0 && g_unlinks == 1 && g_mounted[g_slot] == 1);

    /* 4. Ambiguous mount errors must fail closed and NEVER call stock format. */
    reset_case();
    g_mount_status[0] = g_mount_status[1] = 0x80005010u;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR && !g_stock_calls);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases);
    g_mount_status[0] = g_mount_status[1] = 0x80008002u; /* damaged exFAT header */
    assert(format(CTX) == 0x80008002u && !g_stock_calls);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases);

    /* 5. Non-FAT partition type 0x80006003 authorizes stock format. */
    reset_case();
    g_mount_status[0] = g_mount_status[1] = 0x80006003u;
    assert(!format(CTX) && g_stock_calls == 1 && g_mounted[g_slot] == 1);

    /* 6. Open/close/unmount failures fail closed, never stock. */
    reset_case(); fail_open = 1;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR && !g_stock_calls && g_mounted[g_slot] == 1);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases);
    reset_case(); fail_close = 1;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR && !g_stock_calls);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases);
    reset_case(); fail_unmount = 1; g_fenestra_exists = 0;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR && !g_stock_calls);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(!g_erases);

    /* 7. Plain card without FENESTRA: stock format/erase allowed, window ACTIVE during stock. */
    reset_case(); g_fenestra_exists = 0;
    assert(!format(CTX) && g_stock_calls == 1 && g_mounted[g_slot] == 1);
    assert(fx_port_format_state == (is_boot ? FX_PORT_FORMAT_SETTLE : 0u));
    reset_case(); g_fenestra_exists = 0;
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 1);

    /* 8. Feature off: straight to stock. */
    reset_case(); g_feature = 0;
    assert(!format(CTX) && g_stock_calls == 1);
    fx_z63_safe_format_erase_gate(slot, &g_card_state);
    assert(g_erases == 1 && !g_unlinks && !g_rmdirs);

    /* 9. Stopping mid-clean: already deleted stays deleted, refuse stock format. */
    reset_case(); files = 2; stop_after_first = 1;
    assert(format(CTX) == FX_SAFE_FORMAT_ERROR);
    assert(g_unlinks == 1 && files == 1 && g_stock_calls == 0 && g_erases == 0);
    reset_case(); g_fenestra_exists = 0; stop_after_first = 1;
    assert(g_unlinks == 0 && g_stock_calls == 0);
    fx_port_format_state = 0;
}
int main(void) { check_slot(0); check_slot(1); return 0; }
"""


class SafeFormatGateTests(unittest.TestCase):
    def test_gate_decisions(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / 'harness.c').write_text(FIXTURE, encoding='ascii')
            (folder / 'card_port_generated_data.h').touch()
            exe = folder / 'harness.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Iinclude', '-Isrc',
                            '-Isrc/platform/z63_c201', '-I'+tmp, 'src/card_safe_format.c', 'src/memory.c',
                            folder / 'harness.c', '-o', exe], cwd=ROOT, check=True)
            subprocess.run([exe], check=True, timeout=10)
