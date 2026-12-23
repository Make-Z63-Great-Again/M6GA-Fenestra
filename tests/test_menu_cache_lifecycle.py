"""Host tests for FXMC01 menu declaration cache lifecycle and corrupt-cache safety."""
from pathlib import Path
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PLUGINS_ROOT = Path(os.environ["M6GA_PLUGINS_DIR"]) if os.environ.get("M6GA_PLUGINS_DIR") else None

EXPECTED_CARD_PLUGINS = {
    "afoverly": ("af_overlay", "cat_focus"),
    "aimodels": ("ai_model_switch", "cat_focus"),
    "blklvl":   ("blacklevel", "native_monitor_row"),
    "cfgmenu":  ("cfgmenu", "native_setup"),
    "desq":     ("desqueeze", "cat_video"),
    "gyroside": ("gyro_sidecar", "cat_system"),
    "h265q":    ("h265_quality", "native_video_h265"),
    "nlog_nr":  ("nlog_nr", "cat_video"),
    "nrawtier": ("nraw_tier", "native_video_nraw"),
    "opengate": ("opengate", "native_video_file"),
    "photenh":  ("photo_enhance", "cat_photo"),
    "prorctl":  ("prores_ctrl", "native_video_file"),
    "pxshift":  ("pixel_shift", "cat_photo"),
    "r3d_ne":   ("r3d_ne", "native_video_file"),
    "rawprec":  ("raw_precapture", "cat_photo"),
    "videocol": ("video_color_lut", "native_video_tone"),
    "wavshut":  ("wav_shutter", "native_sound_row"),
    "zhfont":   ("zh_font", "cat_system"),
}

FIXTURE_C = r"""
#include "sdk_services/z63_menu_declare.h"
#include "fenestra_boot_package.h"
#include "fenestra_memory.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState g_port;
static uint32_t g_gate_enabled[64];
static int g_gate_dirty_calls;
static int g_sync_calls;

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) { (void)ctx; return calloc(1u, bytes ? bytes : 1u); }
void fx_card_boot_release(void *ctx, void *p) { (void)ctx; free(p); }
uint32_t fx_card_boot_wait_ms(void *ctx, uint32_t ms) { (void)ctx; (void)ms; return 0u; }
z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *p) { (void)p; return NULL; }
int z63_font_glyph_present(const struct z63_font_ops *ops, uint32_t cp) { (void)ops; (void)cp; return 1; }
int fx_z63_item51_record_busy(void) { return 0; }
void fx_z63_menu_sync_projection(FxZ63PortState *p) { (void)p; ++g_sync_calls; }
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *p, uint32_t code) {
    (void)p;
    return code < 64u ? (int)g_gate_enabled[code] : 0;
}
int fx_z63_fenestra_gate_set_feature(FxZ63PortState *p, uint32_t code, int on) {
    (void)p;
    if (code == 0u || code >= 64u) return -1;
    g_gate_enabled[code] = on ? 1u : 0u;
    return 0;
}
void fx_z63_fenestra_gate_mark_dirty(FxZ63PortState *p) {
    (void)p;
    ++g_gate_dirty_calls;
}

static void put_u16(uint16_t *dst, const char *ascii) {
    for (uint32_t i = 0u; ascii[i]; ++i) dst[i] = (uint16_t)(uint8_t)ascii[i];
}

static void make_entry(FxBootMenuCacheEntry *e, const char *mod, const char *fid,
                       const char *rid, uint32_t place, int32_t order, const char *title) {
    memset(e, 0, sizeof(*e));
    strncpy(e->mod_id, mod, FX_BPKG_MENU_MOD_BYTES - 1u);
    strncpy(e->feature_id, fid, FX_BPKG_MENU_FID_BYTES - 1u);
    strncpy(e->row_id, rid, FX_BPKG_MENU_ROW_BYTES - 1u);
    e->place = place;
    e->order = order;
    e->flags = FX_BPKG_MENU_FLAG_HAS_MENU;
    put_u16(e->title_zh, title);
    put_u16(e->title_en, title);
}

/* Does the row's own text contain this character? */
static int has_note(FxZ63Menu2Slot *slot, uint16_t character) {
    FxZ63Menu2Text ids = {0};
    const uint16_t *text = 0;
    uint32_t bytes = 0u;
    z63_menu2_text_ids(slot, &ids);
    assert(z63_menu2_text(0, (int32_t)ids.title, &text, &bytes) && text);
    for (uint32_t i = 0u; i < bytes / 2u; ++i)
        if (text[i] == character) return 1;
    return 0;
}

/* A caller may pass one entry just to ask "are there rows"; the list must keep
 * the first rows by order and never touch the entry behind the capacity. */
static void test_short_lists(void) {
    static FxZ63Menu2Slot fence;
    memset(&g_port, 0, sizeof(g_port));
    atomic_store(&g_port.fenestra_master_on, 1u);
    for (uint32_t i = 0u; i < 5u; ++i) {
        FxZ63Menu2Slot *slot = &g_port.menu2.slots[i];
        slot->in_use = slot->visible = slot->enabled = 1u;
        slot->owner = 4u;
        slot->place = FX_Z63_MENU_PLACE_OWN_PAGE;
        slot->order = 50 - (int32_t)i * 10;
    }
    fence.order = 1000;
    FxZ63Menu2Slot *out[3] = {&fence, &fence, &fence};
    assert(z63_menu2_own_page(&g_port, 4u, out, 1u) == 1u);
    assert(out[0] == &g_port.menu2.slots[4] && out[1] == &fence);
    assert(z63_menu2_own_page(&g_port, 4u, out, 2u) == 2u);
    assert(out[0] == &g_port.menu2.slots[4] && out[1] == &g_port.menu2.slots[3] &&
           out[2] == &fence);
    /* Entries behind the capacity may be anything, also no pointer at all. */
    out[1] = (FxZ63Menu2Slot *)(uintptr_t)0x1000u;
    assert(z63_menu2_own_page(&g_port, 4u, out, 1u) == 1u);
    for (uint32_t i = 0u; i < 5u; ++i)
        g_port.menu2.slots[i].place = FX_Z63_MENU_PLACE_CAT_PHOTO;
    assert(z63_menu2_category(&g_port, FX_Z63_MENU_PLACE_CAT_PHOTO, out, 1u) == 1u);
    assert(out[0] == &g_port.menu2.slots[4]);
}

/* The rows a plugin adds to the image area page exclude each other. */
static void test_photo_area_rows_are_exclusive(void) {
    memset(&g_port, 0, sizeof(g_port));
    atomic_store(&g_port.fenestra_master_on, 1u);
    for (uint32_t i = 0u; i < 3u; ++i) {
        FxZ63Menu2Slot *slot = &g_port.menu2.slots[i];
        slot->in_use = slot->visible = slot->enabled = 1u;
        slot->owner = 4u;
        slot->control = FX_Z63_MENU2_CONTROL_TOGGLE;
        slot->place = i < 2u ? FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA
                             : FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE;
    }
    FxZ63Menu2Slot *a = &g_port.menu2.slots[0], *b = &g_port.menu2.slots[1];
    g_port.menu2.slots[2].value = 1u;
    assert(z63_menu2_select(a) == 1u && a->value == 1u && b->value == 0u);
    assert(z63_menu2_select(b) == 1u && a->value == 0u && b->value == 1u);
    assert(z63_menu2_select(b) == 1u && a->value == 0u && b->value == 0u);
    assert(g_port.menu2.slots[2].value == 1u);
}

int main(void) {
    test_short_lists();
    test_photo_area_rows_are_exclusive();
    memset(&g_port, 0, sizeof(g_port));
    atomic_store(&g_port.fenestra_master_on, 1u);

    /* Feature_id resolution covers org.m6ga.* prefix and legacy aliases. */
    assert(z63_feature_code_for_manifest_id("org.m6ga.video_color_lut") == Z63_FEATURE_VIDEO_COLOR_LUT);
    assert(z63_feature_code_for_manifest_id("org.m6ga.blacklevel") == Z63_FEATURE_BLACKLEVEL);
    assert(z63_feature_code_for_manifest_id("org.m6ga.gyro_sidecar") == Z63_FEATURE_GYRO_GCSV);
    assert(z63_feature_code_for_manifest_id("org.m6ga.nlog_nr") == Z63_FEATURE_NLOG_NR);
    assert(z63_feature_code_for_manifest_id("org.m6ga.opengate") == Z63_FEATURE_NRAW_OPENGATE);
    assert(z63_feature_code_for_manifest_id("org.m6ga.pixel_shift") == Z63_FEATURE_PIXEL_SHIFT);
    assert(z63_feature_code_for_manifest_id("org.m6ga.nonexistent") == 0u);

    FxBootMenuCacheEntry ents[3];
    make_entry(&ents[0], "h265q",    "org.m6ga.h265_quality",    "h265.tier",    FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265, 10, "H265");
    make_entry(&ents[1], "videocol", "org.m6ga.video_color_lut", "videocol.log", FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE, 40, "LUT");
    make_entry(&ents[2], "desq",     "org.m6ga.desqueeze",       "desq.mode",    FX_Z63_MENU_PLACE_CAT_VIDEO,         30, "Desq");

    uint8_t blob[FX_BPKG_MENU_HEADER_BYTES + 3u * FX_BPKG_MENU_ENTRY_BYTES];
    uint32_t bytes = 0u;
    assert(fx_boot_menu_cache_encode(ents, 3u, blob, sizeof(blob), &bytes) == FX_OK);

    /* Corrupt cache tests: bad magic, wrong version, flipped CRC byte, truncated. */
    uint8_t bad[sizeof(blob)];
    memcpy(bad, blob, bytes); bad[0] ^= 1u;
    assert(z63_menu2_load_cache(&g_port, bad, bytes, NULL, 0u) == FX_INTEGRITY);
    memcpy(bad, blob, bytes); bad[8] = 99u;
    assert(z63_menu2_load_cache(&g_port, bad, bytes, NULL, 0u) == FX_INTEGRITY);
    memcpy(bad, blob, bytes); bad[FX_BPKG_MENU_HEADER_BYTES + 5u] ^= 0xffu;
    assert(z63_menu2_load_cache(&g_port, bad, bytes, NULL, 0u) == FX_INTEGRITY);
    assert(z63_menu2_load_cache(&g_port, blob, bytes - 1u, NULL, 0u) == FX_INTEGRITY);

    /* Valid load with all 3 unloaded (feature OFF): all 3 appear as TOGGLE rows. */
    char present[3][FX_BPKG_MENU_MOD_BYTES] = {"h265q", "videocol", "desq"};
    assert(z63_menu2_load_cache(&g_port, blob, bytes, present, 3u) == FX_OK);
    FxZ63Menu2Slot *h265_slot = z63_menu2_place_slot(&g_port, FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265);
    assert(h265_slot && z63_menu2_is_cached(h265_slot));
    assert(h265_slot->control == FX_Z63_MENU2_CONTROL_TOGGLE && h265_slot->value == 0u);

    /* Click cached offline toggle -> flips ON immediately, updates gate, marks dirty. */
    assert(z63_menu2_select(h265_slot) == 1u);
    assert(h265_slot->value == 1u);
    assert(g_gate_enabled[Z63_FEATURE_H265_QUALITY] == 1u);
    assert(g_gate_dirty_calls == 1);

    /* Native option pages press by value: same gate path, no queued event. */
    assert(z63_menu2_select_value(h265_slot, 2u) == 0u);
    assert(z63_menu2_select_value(h265_slot, 0u) == 1u);
    assert(h265_slot->value == 0u && h265_slot->event_count == 0u);
    assert(g_gate_enabled[Z63_FEATURE_H265_QUALITY] == 0u);
    assert(z63_menu2_select_value(h265_slot, 1u) == 1u);
    assert(g_gate_enabled[Z63_FEATURE_H265_QUALITY] == 1u && g_gate_dirty_calls == 3);

    /* Switched on without a running plugin: it is to be loaded, once. Off again takes the wish back. */
    char wanted[FX_BPKG_MENU_MOD_BYTES];
    assert(z63_menu2_next_load(&g_port, wanted) == 1 && !strcmp(wanted, "h265q"));
    assert(has_note(h265_slot, 0x8f7du) && !has_note(h265_slot, 0x91cdu));
    assert(z63_menu2_select_value(h265_slot, 0u) == 1u && !z63_menu2_next_load(&g_port, wanted));
    assert(!has_note(h265_slot, 0x8f7du));
    assert(z63_menu2_select_value(h265_slot, 1u) == 1u && z63_menu2_next_load(&g_port, wanted) == 1);
    z63_menu2_load_result(&g_port, "videocol", 0); /* another plugin */
    assert(z63_menu2_next_load(&g_port, wanted) == 1);
    z63_menu2_load_result(&g_port, "h265q", 0);
    assert(!z63_menu2_next_load(&g_port, wanted) && has_note(h265_slot, 0x91cdu));
    z63_menu2_load_result(&g_port, "h265q", 1);
    assert(!has_note(h265_slot, 0x91cdu));

    /* It registered its row and then failed: the row that comes back from the cache says so too. */
    {
        FxZ63Menu2Row begun;
        memset(&begun, 0, sizeof(begun));
        begun.size = sizeof(begun);
        begun.version = FX_Z63_MENU2_VERSION;
        strcpy(begun.id, "h265.tier");
        begun.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265;
        begun.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        put_u16(begun.title_zh, "H265");
        put_u16(begun.title_en, "H265");
        begun.visible = begun.enabled = 1u;
        FxPlatformOwner who = {.owner = 41u};
        uint32_t h = 0u;
        FxZ63Menu2Text ids = {0};
        const uint16_t *shown_text = 0;
        uint32_t shown_bytes = 0u;
        assert(z63_menu2_select_value(h265_slot, 0u) && z63_menu2_select_value(h265_slot, 1u));
        z63_menu2_text_ids(h265_slot, &ids);
        assert(z63_menu2_text(0, (int32_t)ids.title, &shown_text, &shown_bytes));
        assert(z63_menu2_register(&g_port, &begun, &who, 1u, &h) == FX_OK);
        assert(&g_port.menu2.slots[h - 1u] == h265_slot); /* the open page keeps its row */
        /* and its text: the camera draws the old length from the same buffer */
        assert(h265_slot->text_buf == shown_text && !memcmp(shown_text, "H\0002\0006\0005\000", 8));
        for (uint32_t i = 0u; i < shown_bytes / 2u; ++i)
            assert(shown_text[i] && shown_text[i] != 0x8f7du && shown_text[i] != 0x91cdu);
        assert(z63_menu2_unregister(&g_port, h) == FX_OK);
        for (uint32_t i = 0u; i < shown_bytes / 2u; ++i) assert(shown_text[i]);
        assert(z63_menu2_load_cache(&g_port, blob, bytes, present, 3u) == FX_OK);
        h265_slot = z63_menu2_place_slot(&g_port, FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265);
        assert(h265_slot && z63_menu2_is_cached(h265_slot) && h265_slot->value == 1u);
        z63_menu2_load_result(&g_port, "h265q", 0);
        assert(has_note(h265_slot, 0x91cdu) && !z63_menu2_next_load(&g_port, wanted));
    }

    /* Simulate next boot: live plugin registers same row_id -> evicts cached slot (no duplicate). */
    FxZ63Menu2Row live;
    memset(&live, 0, sizeof(live));
    live.size = sizeof(live);
    live.version = FX_Z63_MENU2_VERSION;
    strcpy(live.id, "h265.tier");
    live.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265;
    live.control = FX_Z63_MENU2_CONTROL_SUBPAGE;
    live.order = 10;
    put_u16(live.title_zh, "H265Live");
    put_u16(live.title_en, "H265Live");
    live.visible = 1u; live.enabled = 1u;
    FxPlatformOwner owner = {.owner = 42u};
    uint32_t handle = 0u;
    assert(z63_menu2_register(&g_port, &live, &owner, 1u, &handle) == FX_OK && handle > 0u);
    FxZ63Menu2Slot *rows[8];
    assert(z63_menu2_place_rows(&g_port, FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265, rows, 8u) == 1u);
    assert(!z63_menu2_is_cached(rows[0]) && rows[0]->control == FX_Z63_MENU2_CONTROL_SUBPAGE);

    /* Uninstalled plugin (desq removed from card): prune removes its cached row. */
    char still_present[2][FX_BPKG_MENU_MOD_BYTES] = {"h265q", "videocol"};
    z63_menu2_prune_missing(&g_port, still_present, 2u);
    assert(z63_menu2_place_rows(&g_port, FX_Z63_MENU_PLACE_CAT_VIDEO, rows, 8u) == 0u);
    assert(z63_menu2_place_rows(&g_port, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE, rows, 8u) == 1u);

    puts("MENU_CACHE_LIFECYCLE PASS");
    assert(g_sync_calls > 0);
    return 0;
}
"""


class MenuCacheLifecycleTests(unittest.TestCase):
    def test_plugin_json_places(self):
        if not PLUGINS_ROOT or not PLUGINS_ROOT.is_dir():
            self.skipTest("M6GA_PLUGINS_DIR not set")
        for short, (dir_name, want_place) in EXPECTED_CARD_PLUGINS.items():
            pj = PLUGINS_ROOT / dir_name / "plugin.json"
            self.assertTrue(pj.is_file(), f"missing {pj}")
            doc = json.loads(pj.read_text(encoding="utf-8-sig"))
            self.assertIn("menu", doc, f"{short} missing menu metadata")
            self.assertEqual(doc["menu"]["place"], want_place, short)

    def test_option_page_plugins_stay_loaded(self):
        """A cached row is only on/off; plugins whose native page lists options
        must stay in the boot package or that page cannot be opened again."""
        if not PLUGINS_ROOT or not PLUGINS_ROOT.is_dir():
            self.skipTest("M6GA_PLUGINS_DIR not set")
        for name in ("ai_model_switch", "desqueeze", "h265_quality", "nraw_tier",
                     "prores_ctrl", "r3d_ne", "video_color_lut"):
            doc = json.loads((PLUGINS_ROOT / name / "plugin.json").read_text(encoding="utf-8-sig"))
            self.assertIs(doc.get("always_keep"), True, name)

    def test_offline_cache_toggle_takeover_prune_and_corrupt(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        with tempfile.TemporaryDirectory() as td:
            src = Path(td) / "fixture.c"
            exe = Path(td) / "fixture.exe"
            src.write_text(FIXTURE_C, encoding="utf-8")
            built = subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", "include", "-I", "src/platform/z63_c201",
                "src/boot_package.c", "src/sha256.c", "src/memory.c",
                "core/extension_gate/z63_feature_catalog.c",
                "src/platform/z63_c201/sdk_services/z63_menu_declare.c",
                str(src), "-o", str(exe),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("MENU_CACHE_LIFECYCLE PASS", ran.stdout)


if __name__ == "__main__":
    unittest.main()
