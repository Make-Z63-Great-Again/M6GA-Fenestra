"""Host regressions for clean-room C2.01 Log gamut/metadata/label pipeline."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

FIXTURE_C = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "log_pipeline.h"

static uint32_t g_stock_tag_calls;
static uint32_t g_stock_name_calls;
static uint32_t g_stock_tag_value = 2u;
static char g_last_nctg_name[32];

uint32_t fx_z63_log_stock_nctg_tag(void *src, void *dst)
{
    (void)src;
    g_stock_tag_calls++;
    *(uint32_t *)((uint8_t *)dst + 0xB0u) = g_stock_tag_value;
    return 1u;
}

uint32_t fx_z63_log_stock_nctg_name(void *src, void *dst)
{
    (void)src;
    g_stock_name_calls++;
    /* Real C2.01 0x40707EA8 copies 20 bytes from src+0x300 into dst+0x360. */
    memset((uint8_t *)dst + 0x360u, 0, 20u);
    memcpy((uint8_t *)dst + 0x360u, "N-LOG", 6u);
    memcpy(g_last_nctg_name, (const uint8_t *)dst + 0x360u, 20u);
    g_last_nctg_name[20] = '\0';
    return 1u;
}

static int iabs_diff(int a, int b) { return a > b ? a - b : b - a; }

int main(void)
{
    /* 1. Stock (type=0): every filter is a strict no-op. */
    fx_z63_log_pipeline_reset_for_test();
    fx_z63_log_pipeline_sync(0u);
    assert(fx_z63_log_pipeline_active_type() == 0u);
    int16_t id[9] = {512, 0, 0, 0, 512, 0, 0, 0, 512};
    fx_z63_log_m1_transform_3x3(id, 0u);
    assert(id[0] == 512 && id[4] == 512 && id[8] == 512 && id[1] == 0);
    assert(fx_z63_log_prores_kc_filter(3u) == 3u);
    uint64_t len = 0x16u;
    const void *nlog_key = (const void *)(uintptr_t)0x441BA681ULL;
    assert(fx_z63_log_prores_copy_filter(nlog_key, &len) == nlog_key && len == 0x16u);
    assert(fx_z63_log_prores_next_adjust(0x2Eu) == 0x2Eu);
    assert(strcmp(fx_z63_log_label_filter("N-Log"), "N-Log") == 0);

    /* 2. M1 neutral-grey preservation: every row sum stays exact. */
    int16_t m_s[9] = {512, 0, 0, 0, 512, 0, 0, 0, 512};
    fx_z63_log_m1_transform_3x3(m_s, 1u); /* S-Gamut3.Cine */
    for (int r = 0; r < 3; ++r) {
        int sum = m_s[r * 3] + m_s[r * 3 + 1] + m_s[r * 3 + 2];
        assert(iabs_diff(sum, 512) <= 1);
    }
    assert(m_s[0] == 532 && m_s[1] == -49 && m_s[2] == 29);

    int16_t m_r[9] = {512, 0, 0, 0, 512, 0, 0, 0, 512};
    fx_z63_log_m1_transform_3x3(m_r, 2u); /* REDWideGamutRGB */
    for (int r = 0; r < 3; ++r) {
        int sum = m_r[r * 3] + m_r[r * 3 + 1] + m_r[r * 3 + 2];
        assert(iabs_diff(sum, 512) <= 1);
    }
    assert(m_r[0] == 437 && m_r[4] == 414 && m_r[8] == 379);

    /* 3. M1 ctx post-hook only transforms when cfg[+0xB8] != 0. */
    uint8_t ctx[0xC0] = {0}, cfg[0xC0] = {0}, out[0x40] = {0};
    *(void **)(ctx + 0x40) = cfg;
    *(void **)(ctx + 0xA0) = out;
    int16_t stock_mat[9] = {512, 0, 0, 0, 512, 0, 0, 0, 512};
    memcpy(out + 0x12, stock_mat, sizeof(stock_mat));
    fx_z63_log_pipeline_sync(1u);
    *(uint32_t *)(cfg + 0xB8) = 0u;
    fx_z63_log_m1_post(ctx);
    assert(memcmp(out + 0x12, stock_mat, sizeof(stock_mat)) == 0);
    *(uint32_t *)(cfg + 0xB8) = 1u;
    fx_z63_log_m1_post(ctx);
    assert(memcmp(out + 0x12, m_s, sizeof(m_s)) == 0);

    /* 4. ProRes keys & next-offset pairing. */
    len = 0x16u;
    const char *sk = (const char *)fx_z63_log_prores_copy_filter(nlog_key, &len);
    assert(len == 0x14u && memcmp(sk, "com.sony.sgamut3cine", 20u) == 0);
    assert(fx_z63_log_prores_next_adjust(0x2Eu) == 0x2Cu);
    /* Second adjust must not double-subtract. */
    assert(fx_z63_log_prores_next_adjust(0x2Eu) == 0x2Eu);
    assert(fx_z63_log_prores_kc_filter(3u) == 3u); /* S-Log3 keeps 3 keys */
    assert(strcmp(fx_z63_log_label_filter("N-Log"), "S-Log3") == 0);
    assert(strcmp(fx_z63_log_label_filter("HLG"), "HLG") == 0);

    fx_z63_log_pipeline_sync(2u);
    assert(fx_z63_log_prores_kc_filter(3u) == 2u); /* Log3G10 drops N-Log key */
    assert(fx_z63_log_prores_kc_filter(2u) == 2u);
    assert(strcmp(fx_z63_log_label_filter("N-Log"), "Log3G10") == 0);

    /* 5. NCTG tone_tag and post-stock 20-byte pc_name overwrite. */
    uint8_t nctg_dst[0x380] = {0};
    g_stock_tag_value = 2u;
    assert(fx_z63_log_nctg_tone_tag(NULL, nctg_dst) == 1u);
    assert(*(uint32_t *)(nctg_dst + 0xB0) == 1u);
    assert(fx_z63_log_nctg_pc_name(NULL, nctg_dst) == 1u);
    assert(strcmp(g_last_nctg_name, "N-LOG") == 0);
    assert(strcmp((const char *)(nctg_dst + 0x360), "Log3G10") == 0);

    fx_z63_log_pipeline_sync(1u);
    assert(fx_z63_log_nctg_pc_name(NULL, nctg_dst) == 1u);
    assert(strcmp((const char *)(nctg_dst + 0x360), "S-Log3") == 0);

    fx_z63_log_pipeline_sync(0u);
    assert(fx_z63_log_nctg_pc_name(NULL, nctg_dst) == 1u);
    assert(strcmp((const char *)(nctg_dst + 0x360), "N-LOG") == 0);
    fx_z63_log_pipeline_sync(1u);

    /* 6. Diag snapshot reflects live hits. */
    FxZ63LogPipelineDiag d = {0};
    fx_z63_log_pipeline_diag(&d);
    assert(d.active_type == 1u && d.gamut_id == 1u);
    assert(d.m1_hits == 2u && d.m1_applied == 1u);
    assert(d.prores_kc_hits == 1u && d.prores_copy_hits == 1u);
    assert(d.nctg_tag_hits == 1u && d.nctg_name_hits == 2u);
    assert(d.label_hits == 2u);
    assert(g_stock_tag_calls == 1u && g_stock_name_calls == 3u);

    puts("log_pipeline fixture: ok");
    return 0;
}
"""


class LogPipelineTests(unittest.TestCase):
    def test_log_pipeline_host_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-logpipe-", dir=build) as tmp:
            src = Path(tmp) / "fixture.c"
            exe = Path(tmp) / "fixture.exe"
            src.write_text(FIXTURE_C, encoding="utf-8")
            cmd = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wshadow",
                "-DFX_LOG_PIPELINE_HOST=1",
                "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/log_pipeline.c",
                str(src), "-o", str(exe),
            ]
            built = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, timeout=60)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL"),
                         "set FENESTRA_Z63_ORIGINAL to a C2.01 EG image")
    def test_log_pipeline_preimages_match_image(self):
        import sys
        sys.path.insert(0, str(ROOT / "host"))
        import build_z63_card_port as b  # noqa: E402
        data = Path(os.environ["FENESTRA_Z63_ORIGINAL"]).read_bytes()
        routes = b.log_pipeline_routes(data)
        self.assertEqual(len(routes), 7)
        self.assertEqual(len({r[0] for r in routes}), 7)


if __name__ == "__main__":
    unittest.main()
