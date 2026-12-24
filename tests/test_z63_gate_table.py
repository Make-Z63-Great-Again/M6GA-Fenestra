"""Host regression for table-driven gate feature lifecycle dispatch."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

FIXTURE_C = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>

#include "fenestra_gate.h"
#include "sdk_services/z63_gate.h"
#include "z63_feature_catalog.h"
#include "boot_package_cache.h"
#include "z63_assets.h"

/* Minimal Port / card / menu stubs so fenestra_gate.c + z63_gate.c run solo. */
static FxZ63PortState g_port;
static int g_record_busy;
static int g_lut_boot_calls;
static int g_menu_handle_seq;
static char g_menu_handles[64];

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
int fx_card_port_boot_aborted(void) { return 0; }
int fx_card_port_card_mounted(void) { return 1; }
int fx_z63_item51_record_busy(void) { return g_record_busy; }
int fx_z63_item51_master(const FxZ63Item51 *s) {
    return s && atomic_load_explicit(&s->master, memory_order_acquire) == FX_Z63_MASTER_ON;
}
int fx_z63_lut3d_config_boot(FxZ63PortState *p) { (void)p; ++g_lut_boot_calls; return 0; }
int fx_z63_assets_font_boot(FxZ63PortState *p) { (void)p; return 0; }
int fx_z63_assets_font_restore(FxZ63PortState *p) { (void)p; return 0; }
z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *p) {
    static z63_assets_backend_t backend;
    (void)p;
    return &backend;
}
void fx_z63_menu_sync_projection(FxZ63PortState *p) { (void)p; }
int z63_svc_menu_register(void *ctx, const z63_extension_desc_t *desc, void **out) {
    (void)ctx; (void)desc;
    *out = &g_menu_handles[++g_menu_handle_seq % 64];
    return 0;
}
int z63_svc_menu_show(void *ctx, void *h, int v) { (void)ctx; (void)h; (void)v; return 0; }
int z63_svc_menu_unregister(void *ctx, void *h) { (void)ctx; (void)h; return 0; }
int z63_svc_menu_dispatch(void *ctx, void *h, uint32_t e, uint32_t v) {
    (void)ctx; (void)h; (void)e; (void)v; return 0;
}
void fx_z63_af_overlay_port_reset(FxZ63PortState *p) { (void)p; }
static uint8_t g_gate_cfg[64];
static uint32_t g_gate_cfg_len;
static int g_gate_is_new;
static uint32_t g_gate_cfg_pos;

int32_t fx_card_boot_open(void *o, const char *p, uint32_t f) {
    (void)o; (void)f;
    if (p && strstr(p, g_gate_is_new ? "GATE.NEW" : "GATE.CFG") && g_gate_cfg_len) {
        g_gate_cfg_pos = 0u;
        return 1;
    }
    return g_gate_is_new ? (int32_t)UINT32_C(0x80000010) : -1;
}
uint32_t fx_card_boot_read_native(void *o, int32_t fd, void *d, uint32_t n, uint32_t *a) {
    (void)o;
    if (fd != 1 || g_gate_cfg_pos >= g_gate_cfg_len) {
        if (a) *a = 0u;
        return 0u;
    }
    uint32_t rem = g_gate_cfg_len - g_gate_cfg_pos;
    uint32_t take = n < rem ? n : rem;
    memcpy(d, g_gate_cfg + g_gate_cfg_pos, take);
    g_gate_cfg_pos += take;
    if (a) *a = take;
    return 0u;
}
uint32_t fx_card_boot_close(void *o, int32_t fd) { (void)o; (void)fd; return 0u; }
uint64_t fx_card_boot_clock_ms(void *o) { (void)o; return 1000u; }
int32_t fx_z63_journal_native_open(const char *p, uint32_t f, uint32_t a) {
    (void)p; (void)f; (void)a;
    g_gate_cfg_len = 0u;
    return 2;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *d, uint32_t n, uint32_t *a, void *ctx) {
    (void)fd; (void)ctx;
    if (g_gate_cfg_len + n <= sizeof(g_gate_cfg)) {
        memcpy(g_gate_cfg + g_gate_cfg_len, d, n);
        g_gate_cfg_len += n;
    }
    if (a) *a = n;
    return 0u;
}
uint32_t fx_z63_journal_native_remove(const char *p) {
    (void)p;
    g_gate_cfg_len = 0u;
    return 0u;
}
uint32_t fx_z63_pixel_card_rename(const char *a, const char *b) {
    (void)a; (void)b;
    return 0u;
}
int fx_z63_callback_attached(uint32_t id) { (void)id; return 0; }
int32_t fx_z63_callback_post(uint32_t id, uint32_t op, uint32_t a, uint32_t b) {
    (void)id; (void)op; (void)a; (void)b; return -1;
}
FxResult fx_z63_callback_result(uint32_t id, uint32_t seq) {
    (void)id; (void)seq; return FX_CAPABILITY;
}
int fx_z63_font_callback_result(FxResult r) { return (int)r; }
void fx_z63_boot_pkg_sync_notify(const FxZ63PortState *p) { (void)p; }
void fx_z63_boot_pkg_get_meta(FxZ63BootPkgMeta *m) { if (m) memset(m, 0, sizeof(*m)); }

/* Trace recorder for every feature lifecycle operation. */
typedef struct {
    uint32_t id_code;
    uint32_t op;
} TraceEvent;

enum { TRACE_CAP = 256u };
static TraceEvent g_trace[TRACE_CAP];
static uint32_t g_trace_len;
static uint32_t g_fail_arm_id;
static uint32_t g_fail_rollback_id;
static uint32_t g_active_id;

static void trace_clear(void) { g_trace_len = 0u; }

static int spy_ctrl(FxZ63PortState *port, uint32_t op, uint32_t id_code)
{
    (void)port;
    if (op == Z63_GATE_OP_IS_ENABLED)
        return id_code == g_active_id ? 1 : 0;
    assert(g_trace_len < TRACE_CAP);
    g_trace[g_trace_len].id_code = id_code;
    g_trace[g_trace_len].op = op;
    ++g_trace_len;
    if (op == Z63_GATE_OP_ARM && id_code == g_fail_arm_id)
        return -1;
    if (op == Z63_GATE_OP_ROLLBACK && id_code == g_fail_rollback_id)
        return -1;
    return 0;
}

#define DEFINE_SPY(N) \
    static int spy_##N(FxZ63PortState *p, uint32_t op) { return spy_ctrl(p, op, (N)); } \
    static z63_gate_feature_ops_t g_spy_ops_##N;

DEFINE_SPY(1)  DEFINE_SPY(2)  DEFINE_SPY(3)  DEFINE_SPY(4)  DEFINE_SPY(5)  DEFINE_SPY(6)
DEFINE_SPY(7)  DEFINE_SPY(8)  DEFINE_SPY(9)  DEFINE_SPY(10) DEFINE_SPY(11) DEFINE_SPY(12)
DEFINE_SPY(13) DEFINE_SPY(14) DEFINE_SPY(15) DEFINE_SPY(16) DEFINE_SPY(17) DEFINE_SPY(18)
DEFINE_SPY(19) DEFINE_SPY(20) DEFINE_SPY(21) DEFINE_SPY(22) DEFINE_SPY(23) DEFINE_SPY(24)
DEFINE_SPY(25) DEFINE_SPY(26) DEFINE_SPY(27) DEFINE_SPY(28) DEFINE_SPY(29) DEFINE_SPY(30)
DEFINE_SPY(31) DEFINE_SPY(32) DEFINE_SPY(33) DEFINE_SPY(34) DEFINE_SPY(35)

static int (*const k_spies[35])(FxZ63PortState *, uint32_t) = {
    spy_1,  spy_2,  spy_3,  spy_4,  spy_5,  spy_6,  spy_7,  spy_8,  spy_9,  spy_10, spy_11,
    spy_12, spy_13, spy_14, spy_15, spy_16, spy_17, spy_18, spy_19, spy_20, spy_21, spy_22,
    spy_23, spy_24, spy_25, spy_26, spy_27, spy_28, spy_29, spy_30, spy_31, spy_32, spy_33,
    spy_34, spy_35,
};

static z63_gate_feature_ops_t *k_ops_objs[35] = {
    &g_spy_ops_1,  &g_spy_ops_2,  &g_spy_ops_3,  &g_spy_ops_4,  &g_spy_ops_5,  &g_spy_ops_6,
    &g_spy_ops_7,  &g_spy_ops_8,  &g_spy_ops_9,  &g_spy_ops_10, &g_spy_ops_11, &g_spy_ops_12,
    &g_spy_ops_13, &g_spy_ops_14, &g_spy_ops_15, &g_spy_ops_16, &g_spy_ops_17, &g_spy_ops_18,
    &g_spy_ops_19, &g_spy_ops_20, &g_spy_ops_21, &g_spy_ops_22, &g_spy_ops_23, &g_spy_ops_24,
    &g_spy_ops_25, &g_spy_ops_26, &g_spy_ops_27, &g_spy_ops_28, &g_spy_ops_29, &g_spy_ops_30,
    &g_spy_ops_31, &g_spy_ops_32, &g_spy_ops_33, &g_spy_ops_34, &g_spy_ops_35,
};

static void register_all_spies(void)
{
    z63_gate_feature_clear_dynamic();
    for (uint32_t i = 0u; i < 35u; ++i) {
        uint32_t id = i + 1u;
        uint16_t flags = Z63_GATE_FF_NONE;
        if (id == Z63_FEATURE_DEHAZE) flags |= Z63_GATE_FF_BUSY_BLOCK_SET;
        if (id == Z63_FEATURE_R3D_NE)        flags |= Z63_GATE_FF_BUSY_BLOCK_OFF_IF_ACTIVE;
        if (id == Z63_FEATURE_ZH_FONT)       flags |= Z63_GATE_FF_DEFER_FONT | Z63_GATE_FF_USER_OFF_STICKY;
        if (id == Z63_FEATURE_VIDEO_COLOR_LUT) flags |= Z63_GATE_FF_ROLLBACK_ON_OFF;
        if (id == Z63_FEATURE_3D_LUT)        flags |= Z63_GATE_FF_LUT_CONFIG_SYNC;
        *k_ops_objs[i] = (z63_gate_feature_ops_t){
            .id_code = id,
            .flags = flags,
            .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK |
                        Z63_GATE_HAS_RESET | Z63_GATE_HAS_IS_ENABLED,
            .control = k_spies[i],
        };
        assert(z63_gate_feature_register(k_ops_objs[i]) == Z63_GATE_OK);
    }
    assert(z63_gate_feature_count() == 35u);
}

static uint64_t fbit(uint32_t id) { return UINT64_C(1) << id; }

int main(void)
{
    size_t cat_count = 0u;
    const z63_extension_desc_t *cat = z63_feature_catalog(&cat_count);
    assert(cat_count == 35u);

    register_all_spies();
    memset(&g_port, 0, sizeof(g_port));
    atomic_store_explicit(&g_port.app_ready, 1u, memory_order_release);

    /* 1. Boot with defer_font: zh_font must NOT invoke ARM callback, and
     *    arm_entry immediately rolls it back after Z63_GATE_ERR_ARM; all other
     *    default-on non-hidden entries arm strictly in catalog order. */
    trace_clear();
    /* A plugin that asks before the saved switches are loaded is told to ask
     * again. It must not be told "off". */
    for (size_t i = 0u; i < cat_count; ++i)
        assert(z63_svc_gate_get(&g_port, cat[i].id_code) == Z63_GATE_ERR_STATE);
    assert(fx_z63_fenestra_gate_boot_defer_font(&g_port) == Z63_GATE_OK);
    for (size_t i = 0u; i < cat_count; ++i)
        assert(z63_svc_gate_get(&g_port, cat[i].id_code) ==
               fx_z63_fenestra_gate_feature_enabled(&g_port, cat[i].id_code));
    TraceEvent expected_boot[34];
    uint32_t expected_boot_n = 0u;
    for (size_t i = 0u; i < cat_count; ++i) {
        if ((cat[i].flags & Z63_EXT_FLAG_HIDDEN) != 0u ||
            (cat[i].flags & Z63_EXT_FLAG_DEFAULT_OFF) != 0u)
            continue;
        if (cat[i].id_code == Z63_FEATURE_ZH_FONT) {
            expected_boot[expected_boot_n++] = (TraceEvent){cat[i].id_code, Z63_GATE_OP_ROLLBACK};
            continue;
        }
        expected_boot[expected_boot_n++] = (TraceEvent){cat[i].id_code, Z63_GATE_OP_ARM};
    }
    assert(g_trace_len == expected_boot_n);
    for (uint32_t i = 0u; i < expected_boot_n; ++i) {
        assert(g_trace[i].id_code == expected_boot[i].id_code);
        assert(g_trace[i].op == expected_boot[i].op);
        if (expected_boot[i].op == Z63_GATE_OP_ARM)
            assert((g_port.fenestra_armed_mask & fbit(expected_boot[i].id_code)) != 0u);
    }
    assert((g_port.fenestra_armed_mask & fbit(Z63_FEATURE_ZH_FONT)) == 0u);

    /* 2. Test EVERY visible non-hidden feature: enable -> arm, disable -> rollback,
     *    arm failure -> immediate rollback & armed_mask unset, rollback failure ->
     *    ERR_ROLLBACK & armed_mask stays set. */
    for (size_t i = 0u; i < cat_count; ++i) {
        const z63_extension_desc_t *d = &cat[i];
        if ((d->flags & Z63_EXT_FLAG_HIDDEN) != 0u)
            continue;
        uint32_t id = d->id_code;
        int is_on = fx_z63_fenestra_gate_feature_enabled(&g_port, id);
        if (is_on) {
            trace_clear();
            assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 0) == Z63_GATE_OK);
            if (id != Z63_FEATURE_ZH_FONT) {
                assert(g_trace_len >= 1u);
                assert(g_trace[0].id_code == id && g_trace[0].op == Z63_GATE_OP_ROLLBACK);
            } else {
                /* Deferred font was never armed during boot_defer_font. */
                assert(g_trace_len == 0u);
            }
            assert((g_port.fenestra_armed_mask & fbit(id)) == 0u);
        }

        if (id == Z63_FEATURE_ZH_FONT) {
            /* Turned on after start-up the font is only asked for: the plugin
             * whose switch this is loads it, so nothing may wait for it here. */
            trace_clear();
            assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 1) == Z63_GATE_OK);
            assert(g_trace_len == 0u && (g_port.fenestra_armed_mask & fbit(id)) == 0u);
            assert(fx_z63_fenestra_gate_feature_enabled(&g_port, id));
            assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 0) == Z63_GATE_OK);
            assert(g_trace_len == 1u && g_trace[0].op == Z63_GATE_OP_ROLLBACK);
            assert(!fx_z63_fenestra_gate_feature_enabled(&g_port, id));
            continue;
        }

        /* Enable succeeds. */
        trace_clear();
        assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 1) == Z63_GATE_OK);
        assert(g_trace_len == 1u);
        assert(g_trace[0].id_code == id && g_trace[0].op == Z63_GATE_OP_ARM);
        assert((g_port.fenestra_armed_mask & fbit(id)) != 0u);

        /* Disable fails rollback -> ERR_ROLLBACK, armed_mask bit stays set. */
        g_fail_rollback_id = id;
        trace_clear();
        assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 0) == Z63_GATE_ERR_ROLLBACK);
        assert(g_trace[0].id_code == id && g_trace[0].op == Z63_GATE_OP_ROLLBACK);
        assert((g_port.fenestra_armed_mask & fbit(id)) != 0u);
        g_fail_rollback_id = 0u;

        /* Re-enable (already off in enabled_mask) succeeds after clearing failure. */
        trace_clear();
        assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 1) == Z63_GATE_OK);
        assert((g_port.fenestra_armed_mask & fbit(id)) != 0u);

        /* Clean disable. */
        trace_clear();
        assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 0) == Z63_GATE_OK);
        assert(g_trace[0].id_code == id && g_trace[0].op == Z63_GATE_OP_ROLLBACK);
        assert((g_port.fenestra_armed_mask & fbit(id)) == 0u);

        /* Arm failure -> immediate rollback, ERR_ARM, armed_mask stays clear. */
        g_fail_arm_id = id;
        trace_clear();
        assert(fx_z63_fenestra_gate_set_feature(&g_port, id, 1) == Z63_GATE_ERR_ARM);
        assert(g_trace_len == 2u);
        assert(g_trace[0].id_code == id && g_trace[0].op == Z63_GATE_OP_ARM);
        assert(g_trace[1].id_code == id && g_trace[1].op == Z63_GATE_OP_ROLLBACK);
        assert((g_port.fenestra_armed_mask & fbit(id)) == 0u);
        g_fail_arm_id = 0u;
    }

    /* 3. Flag semantics: BUSY_BLOCK_SET, BUSY_BLOCK_OFF_IF_ACTIVE, ROLLBACK_ON_OFF,
     *    LUT_CONFIG_SYNC, and z63_gate_feature_is_enabled probe. */
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_DEHAZE, 0) == Z63_GATE_OK);
    g_record_busy = 1;
    trace_clear();
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_DEHAZE, 1) == Z63_GATE_ERR_STATE);
    assert(g_trace_len == 0u);
    g_active_id = Z63_FEATURE_R3D_NE;
    assert(z63_gate_feature_is_enabled(&g_port, Z63_FEATURE_R3D_NE) == 1);
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_R3D_NE, 0) == Z63_GATE_ERR_STATE);
    assert(g_trace_len == 0u);
    g_active_id = 0u;
    assert(z63_gate_feature_is_enabled(&g_port, Z63_FEATURE_R3D_NE) == 0);
    g_record_busy = 0;

    /* VIDEO_COLOR_LUT: first clear any stale enabled bit left by step 2's
     * failed arm, then verify ROLLBACK_ON_OFF fires once when disarmed and
     * twice when armed (once in disable_entry, once for ROLLBACK_ON_OFF). */
    trace_clear();
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_VIDEO_COLOR_LUT, 0) == Z63_GATE_OK);
    assert(g_trace_len == 1u && g_trace[0].id_code == Z63_FEATURE_VIDEO_COLOR_LUT &&
           g_trace[0].op == Z63_GATE_OP_ROLLBACK);
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_VIDEO_COLOR_LUT, 1) == Z63_GATE_OK);
    trace_clear();
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_VIDEO_COLOR_LUT, 0) == Z63_GATE_OK);
    assert(g_trace_len == 2u && g_trace[0].op == Z63_GATE_OP_ROLLBACK && g_trace[1].op == Z63_GATE_OP_ROLLBACK);

    /* 3D_LUT config sync on enable. */
    g_lut_boot_calls = 0;
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_3D_LUT, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&g_port, Z63_FEATURE_3D_LUT, 1) == Z63_GATE_OK);
    assert(g_lut_boot_calls == 1);

    /* 4. Master OFF rolls back ALL 35 catalog entries in reverse order. */
    trace_clear();
    assert(fx_z63_fenestra_gate_set_master(&g_port, 0) == Z63_GATE_OK);
    assert(g_trace_len == 35u);
    for (uint32_t i = 0u; i < 35u; ++i) {
        assert(g_trace[i].id_code == cat[34u - i].id_code);
        assert(g_trace[i].op == Z63_GATE_OP_ROLLBACK);
    }
    assert(g_port.fenestra_armed_mask == 0u);

    /* 5. Restore factory runs rollback for all 35 entries and reset for all
     *    34 non-font entries in reverse order (adapter skips Z63_EXT_KIND_FONT). */
    trace_clear();
    assert(fx_z63_fenestra_gate_restore_factory(&g_port) == Z63_GATE_OK);
    assert(g_trace_len == 69u);
    uint32_t ti = 0u;
    for (uint32_t i = 0u; i < 35u; ++i) {
        const z63_extension_desc_t *e = &cat[34u - i];
        assert(g_trace[ti].id_code == e->id_code && g_trace[ti].op == Z63_GATE_OP_ROLLBACK);
        ++ti;
        if (e->kind != Z63_EXT_KIND_FONT) {
            assert(g_trace[ti].id_code == e->id_code && g_trace[ti].op == Z63_GATE_OP_RESET);
            ++ti;
        }
    }
    assert(ti == 69u);
    assert(g_port.fenestra_armed_mask == 0u);

    /* 6. Unregistered feature with NULL ops is a clean no-op for is_enabled fallback. */
    z63_gate_feature_clear_dynamic();
    assert(z63_gate_feature_count() == 0u);
    assert(z63_gate_feature_is_enabled(&g_port, Z63_FEATURE_SAFE_FORMAT) ==
           fx_z63_fenestra_gate_feature_enabled(&g_port, Z63_FEATURE_SAFE_FORMAT));

    puts("PASS gate-table: all 35 feature sequences, error codes, flags, and masks verified");
    /* 9. Power was cut between removing GATE.CFG and renaming GATE.NEW: the
     * checked copy counts. A damaged one does not. */
    for (int damaged = 0; damaged < 2; ++damaged) {
        const uint64_t only_one = UINT64_C(1) << (Z63_FEATURE_DEHAZE - 1u);
        uint8_t record[Z63_GATE_RECORD_BYTES];
        assert(z63_gate_record_encode(1, only_one, record) == Z63_GATE_OK);
        if (damaged) record[12] ^= 1u;
        memcpy(g_gate_cfg, record, sizeof(record));
        g_gate_cfg_len = (uint32_t)sizeof(record);
        g_gate_is_new = 1;
        memset(&g_port, 0, sizeof(g_port));
        trace_clear();
        (void)fx_z63_fenestra_gate_boot_defer_font(&g_port);
        const uint64_t got = g_port.fenestra_adapter.gate.enabled_mask;
        assert(damaged ? got != only_one : got == only_one);
        g_gate_is_new = 0;
    }

    /* 10. A file written while 3:2 recording still existed: its bit loads
     * nothing, and the features saved around it keep their own bits. */
    {
        const uint64_t retired = UINT64_C(1) << 26;
        const uint64_t others = (UINT64_C(1) << 25) | (UINT64_C(1) << 28);
        assert(z63_feature_catalog(0)[26].id_code == Z63_FEATURE_RETIRED_30);
        uint8_t record[Z63_GATE_RECORD_BYTES];
        assert(z63_gate_record_encode(1, retired | others, record) == Z63_GATE_OK);
        memcpy(g_gate_cfg, record, sizeof(record));
        g_gate_cfg_len = (uint32_t)sizeof(record);
        memset(&g_port, 0, sizeof(g_port));
        trace_clear();
        (void)fx_z63_fenestra_gate_boot_defer_font(&g_port);
        assert(g_port.fenestra_master_on == 1u);
        assert((g_port.fenestra_adapter.gate.enabled_mask & others) == others);
        assert(!fx_z63_fenestra_gate_feature_enabled(&g_port, Z63_FEATURE_RETIRED_30));
        assert(!fx_z63_fenestra_feature_allowed(&g_port, "nraw_opengate"));
        for (uint32_t i = 0u; i < g_trace_len; ++i)
            assert(g_trace[i].id_code != Z63_FEATURE_RETIRED_30);
    }
    return 0;
}
"""


class Z63GateTableTests(unittest.TestCase):
    def test_fenestra_gate_has_no_per_feature_switches(self):
        gate = (ROOT / "src/platform/z63_c201/fenestra_gate.c").read_text(encoding="utf-8")
        self.assertNotIn("switch (desc->id_code)", gate)
        self.assertNotIn("switch (feature)", gate)
        self.assertNotIn("reset_item51_extension", gate)
        self.assertIn("z63_gate_feature_lookup(desc->id_code)", gate)
        self.assertIn("z63_gate_feature_lookup(id_code)", gate)

    def test_all_features_call_sequence_and_error_semantics(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-gate-table-", dir=build) as tmp:
            td = Path(tmp)
            (td / "card_boot_profile.h").write_text(
                '#define FX_BOOT_APPLICATION_SHA {0}\n'
                '#define FX_BOOT_FIRMWARE_TAG "236BBD"\n'
                '#define FX_BOOT_APP_READY 20u\n'
                '#define FX_BOOT_SHUTDOWN 8u\n',
                encoding="ascii",
            )
            src = td / "fixture.c"
            src.write_text(FIXTURE_C, encoding="utf-8")
            exe = td / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                "-I", "core/extension_gate", "-I", "adapters/fenestra",
                "-I", str(td),
                "core/extension_gate/z63_feature_catalog.c",
                "core/extension_gate/z63_extension_gate.c",
                "adapters/fenestra/z63_fenestra_adapter.c",
                "src/platform/z63_c201/fenestra_gate.c",
                "src/platform/z63_c201/sdk_services/z63_gate.c",
                "src/memory.c",
                str(src),
                "-o", str(exe),
            ], cwd=ROOT, capture_output=True, text=True, timeout=180)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=60)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("PASS gate-table:", ran.stdout)


if __name__ == "__main__":
    unittest.main()
