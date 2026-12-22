import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CORE_C = ROOT / "src" / "platform" / "z63_c201" / "photo_waveform_core.c"
CORE_INC = ROOT / "src" / "platform" / "z63_c201"


FIXTURE_C = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "photo_waveform_core.h"

static void fill_solid_nv12(uint8_t *y, uint8_t *uv, uint32_t w, uint32_t h,
                            uint8_t r, uint8_t g, uint8_t b)
{
    int32_t yv = (54 * r + 183 * g + 18 * b + 128) >> 8;
    int32_t u = 128 + ((-29 * r - 99 * g + 128 * b + 128) >> 8);
    int32_t v = 128 + ((128 * r - 116 * g - 12 * b + 128) >> 8);
    if (yv < 0) yv = 0; if (yv > 255) yv = 255;
    if (u < 0) u = 0; if (u > 255) u = 255;
    if (v < 0) v = 0; if (v > 255) v = 255;
    memset(y, (uint8_t)yv, (size_t)w * h);
    for (size_t i = 0; i < (size_t)w * (h / 2u); i += 2u) {
        uv[i] = (uint8_t)u;
        uv[i + 1u] = (uint8_t)v;
    }
}

int main(void)
{
    const uint32_t w = 320u, h = 180u;
    uint8_t *y = (uint8_t *)malloc((size_t)w * h);
    uint8_t *uv = (uint8_t *)malloc((size_t)w * (h / 2u));
    uint8_t *rgba = (uint8_t *)malloc((size_t)PWF_MAX_W * PWF_MAX_H * 4u);
    PwfScratch *sc = (PwfScratch *)malloc(sizeof(PwfScratch));
    assert(y && uv && rgba && sc);

    PwfFrame frame = { y, uv, w, h, w, w, 0u, PWF_MATRIX_BT709, 1u, 0u };

    /* 1. Dimensions & 4-corner viewport placement (even X for YUV422) */
    uint32_t dw = 0, dh = 0, ox = 0, oy = 0;
    pwf_get_dimensions(PWF_SIZE_STANDARD, &dw, &dh);
    assert(dw == 240u && dh == 135u);
    pwf_get_dimensions(PWF_SIZE_LARGE, &dw, &dh);
    assert(dw == 360u && dh == 199u);
    pwf_place_in_viewport(PWF_POS_BOTTOM_RIGHT, 360u, 199u, 1024u, 640u, 16u, 20u, &ox, &oy);
    assert(ox == 648u && oy == 421u && (ox & 1u) == 0u);
    pwf_place_in_viewport(PWF_POS_TOP_LEFT, 240u, 128u, 1024u, 640u, 15u, 20u, &ox, &oy);
    assert(ox == 14u && oy == 20u);

    /* 2. Fail-closed checks */
    PwfOptions lopt = { PWF_MODE_LUMA, PWF_SIZE_LARGE, PWF_POS_BOTTOM_RIGHT, 2u, 0u };
    assert(pwf_render_rgba(NULL, &lopt, sc, rgba, PWF_LRG_W * 4u) == -1);
    assert(pwf_render_rgba(&frame, &lopt, sc, rgba, PWF_STD_W * 4u) == -1);
    PwfFrame no_uv = frame;
    no_uv.uv_plane = NULL;
    PwfOptions popt = { PWF_MODE_RGB_PARADE, PWF_SIZE_STANDARD, PWF_POS_BOTTOM_RIGHT, 2u, 0u };
    assert(pwf_render_rgba(&no_uv, &popt, sc, rgba, PWF_STD_W * 4u) == -1);
    PwfOptions sopt = { PWF_MODE_LUMA, PWF_SIZE_STANDARD, PWF_POS_BOTTOM_RIGHT, 2u, 0u };
    assert(pwf_render_rgba(&no_uv, &sopt, sc, rgba, PWF_STD_W * 4u) == 0);

    /* 3. ACR/PS clipping triangle colors: midtone (idle), pure white (HI=white),
     *    pure black (SH=white), pure red (HI=red), yellow (HI=yellow). */
    fill_solid_nv12(y, uv, w, h, 128, 128, 128);
    assert(pwf_render_rgba(&frame, &popt, sc, rgba, PWF_STD_W * 4u) == 0);
    assert(sc->last_clip.sh_rgb[0] == 0 && sc->last_clip.sh_rgb[1] == 0 && sc->last_clip.sh_rgb[2] == 0);
    assert(sc->last_clip.hi_rgb[0] == 0 && sc->last_clip.hi_rgb[1] == 0 && sc->last_clip.hi_rgb[2] == 0);

    fill_solid_nv12(y, uv, w, h, 255, 255, 255);
    assert(pwf_render_rgba(&frame, &popt, sc, rgba, PWF_STD_W * 4u) == 0);
    assert(sc->last_clip.hi_rgb[0] == 255 && sc->last_clip.hi_rgb[1] == 255 && sc->last_clip.hi_rgb[2] == 255);

    fill_solid_nv12(y, uv, w, h, 0, 0, 0);
    assert(pwf_render_rgba(&frame, &popt, sc, rgba, PWF_STD_W * 4u) == 0);
    assert(sc->last_clip.sh_rgb[0] == 255 && sc->last_clip.sh_rgb[1] == 255 && sc->last_clip.sh_rgb[2] == 255);

    fill_solid_nv12(y, uv, w, h, 255, 255, 64);
    assert(pwf_render_rgba(&frame, &popt, sc, rgba, PWF_STD_W * 4u) == 0);
    assert(sc->last_clip.hi_rgb[0] == 255 && sc->last_clip.hi_rgb[1] == 255 && sc->last_clip.hi_rgb[2] == 0);

    /* 3b. Scheme B column-clip bar: R & G columns clipped, B column idle (parade) */
    assert(sc->col_hi_r[0] > 0u && sc->col_hi_g[0] > 0u && sc->col_hi_b[0] == 0u);
    /* Yellow bar in LUMA mode */
    assert(pwf_render_rgba(&frame, &sopt, sc, rgba, PWF_STD_W * 4u) == 0);
    assert(sc->col_hi_r[10] > 0u && sc->col_hi_g[10] > 0u && sc->col_hi_b[10] == 0u);
    /* Verify top recessed band pixel at x=14, y=19 (bottom row of trough in Std: hdr=14, y=15..19) */
    uint8_t *bp = rgba + (19u * PWF_STD_W + 14u) * 4u;
    assert(bp[0] == 255u && bp[1] == 255u && bp[2] == 0u && bp[3] == 255u);

    /* 4. Transparency levels change backdrop alpha monotonically (1 > 2 > 3). */
    uint8_t a_vals[3];
    for (uint8_t tr = 1u; tr <= 3u; ++tr) {
        PwfOptions topt = { PWF_MODE_LUMA, PWF_SIZE_STANDARD, PWF_POS_BOTTOM_RIGHT, tr, 0u };
        assert(pwf_render_rgba(&frame, &topt, sc, rgba, PWF_STD_W * 4u) == 0);
        a_vals[tr - 1u] = rgba[(3u * PWF_STD_W + 40u) * 4u + 3u];
    }
    assert(a_vals[0] > a_vals[1] && a_vals[1] > a_vals[2]);

    /* 5. slot0 YUV422+Alpha blit and erase roundtrip */
    const uint32_t sw = 720u, sh = 480u;
    uint8_t *sc_col = (uint8_t *)calloc((size_t)sw * 2u * sh, 1u);
    uint8_t *sc_alp = (uint8_t *)calloc((size_t)sw * sh, 1u);
    assert(sc_col && sc_alp);
    pwf_blit_slot0_yuv422(rgba, PWF_STD_W, PWF_STD_H, PWF_STD_W * 4u,
                          sc_col, sw * 2u, sc_alp, sw, 464u, 332u, sw, sh);
    uint32_t nz = 0u;
    for (size_t i = 0; i < (size_t)sw * sh; ++i) if (sc_alp[i]) nz++;
    assert(nz == PWF_STD_W * PWF_STD_H);
    pwf_erase_slot0_alpha(sc_alp, sw, 464u, 332u, PWF_STD_W, PWF_STD_H, sw, sh);
    nz = 0u;
    for (size_t i = 0; i < (size_t)sw * sh; ++i) if (sc_alp[i]) nz++;
    assert(nz == 0u);

    /* 5b. Pre-packed YUV422+Alpha cache copy matches direct blit byte-for-byte */
    uint8_t *pk_col = (uint8_t *)calloc((size_t)PWF_STD_W * 2u * PWF_STD_H, 1u);
    uint8_t *pk_alp = (uint8_t *)calloc((size_t)PWF_STD_W * PWF_STD_H, 1u);
    uint8_t *sc_col2 = (uint8_t *)calloc((size_t)sw * 2u * sh, 1u);
    uint8_t *sc_alp2 = (uint8_t *)calloc((size_t)sw * sh, 1u);
    assert(pk_col && pk_alp && sc_col2 && sc_alp2);
    pwf_blit_slot0_yuv422(rgba, PWF_STD_W, PWF_STD_H, PWF_STD_W * 4u,
                          sc_col, sw * 2u, sc_alp, sw, 464u, 332u, sw, sh);
    pwf_pack_yuv422(rgba, PWF_STD_W, PWF_STD_H, PWF_STD_W * 4u,
                    pk_col, PWF_STD_W * 2u, pk_alp, PWF_STD_W);
    pwf_copy_slot0_yuv422(pk_col, PWF_STD_W * 2u, pk_alp, PWF_STD_W,
                          PWF_STD_W, PWF_STD_H,
                          sc_col2, sw * 2u, sc_alp2, sw, 464u, 332u, sw, sh);
    assert(memcmp(sc_col, sc_col2, (size_t)sw * 2u * sh) == 0);
    assert(memcmp(sc_alp, sc_alp2, (size_t)sw * sh) == 0);
    /* Also check odd-multiple-of-2 offset (x=466 -> col+932, 4B aligned not 8B) */
    memset(sc_col2, 0, (size_t)sw * 2u * sh);
    memset(sc_alp2, 0, (size_t)sw * sh);
    memset(sc_col, 0, (size_t)sw * 2u * sh);
    memset(sc_alp, 0, (size_t)sw * sh);
    pwf_blit_slot0_yuv422(rgba, PWF_STD_W, PWF_STD_H, PWF_STD_W * 4u,
                          sc_col, sw * 2u, sc_alp, sw, 466u, 332u, sw, sh);
    pwf_copy_slot0_yuv422(pk_col, PWF_STD_W * 2u, pk_alp, PWF_STD_W,
                          PWF_STD_W, PWF_STD_H,
                          sc_col2, sw * 2u, sc_alp2, sw, 466u, 332u, sw, sh);
    assert(memcmp(sc_col, sc_col2, (size_t)sw * 2u * sh) == 0);
    assert(memcmp(sc_alp, sc_alp2, (size_t)sw * sh) == 0);
    free(pk_col); free(pk_alp); free(sc_col2); free(sc_alp2);

    /* 6. RGB Overlay mode renders cleanly on Large size */
    fill_solid_nv12(y, uv, w, h, 200, 120, 80);
    PwfOptions oopt = { PWF_MODE_RGB_OVERLAY, PWF_SIZE_LARGE, PWF_POS_TOP_RIGHT, 2u, 0u };
    assert(pwf_render_rgba(&frame, &oopt, sc, rgba, PWF_LRG_W * 4u) == 0);

    free(sc_col); free(sc_alp); free(sc); free(rgba); free(uv); free(y);
    return 0;
}
"""


class PhotoWaveformTests(unittest.TestCase):
    def test_core_fixture_host(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("clang or gcc required for host waveform fixture")
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "fixture.c"
            exe = Path(tmp) / ("fixture.exe" if os.name == "nt" else "fixture")
            src.write_text(FIXTURE_C, encoding="utf-8")
            cmd = [cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"]
            if os.name == "nt":
                cmd.append("-D_CRT_SECURE_NO_WARNINGS")
            cmd += [f"-I{CORE_INC}", str(CORE_C), str(src), "-o", str(exe)]
            subprocess.run(cmd, check=True)
            subprocess.run([str(exe)], check=True)

    @unittest.skipUnless(
        os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
        "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to verify 0x402b39c4 preimage",
    )
    def test_stock_display_layer_request_preimage(self):
        import sys
        sys.path.insert(0, str(ROOT / "host"))
        import build_z63_card_port as bcp
        fw_path = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ["Z63_STOCK_EG_201"]
        original = Path(fw_path).read_bytes()
        routes = bcp.photo_waveform_routes(original)
        self.assertEqual(len(routes), 1)
        self.assertEqual(routes[0][0], 0x402B39C4)
        self.assertEqual(routes[0][3], "fx_z63_wf_layer_request")
        # Mutated word must fail closed.
        mutated = bytearray(original)
        off = 0x402B39C4 - bcp.BASE
        mutated[off] ^= 0xFF
        with self.assertRaises(ValueError):
            bcp.photo_waveform_routes(bytes(mutated))


if __name__ == "__main__":
    unittest.main()
