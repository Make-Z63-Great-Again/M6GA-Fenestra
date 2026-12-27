"""Host regression for recording-start orientation samples."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'

HARNESS = r'''
#include <assert.h>
#include <string.h>
#include "video_orientation.h"

static uint32_t posture = POSTURE_NEEDS_CW90;
uint32_t fx_orientation_posture(void) { return posture; }
uint32_t fx_orientation_place(void) { return ORIENTATION_READY; }

static void select_mode(uint32_t dir) {
    const OrientationSet set = {dir, 0u};
    FxServiceRequest q = {.bytes = sizeof(set)};
    FxServiceReply a;
    memcpy(q.data, &set, sizeof(set));
    assert(fx_orientation_call(0, ORIENTATION_SET, &q, &a) == FX_OK);
}

static uint8_t identity[36] = {[1] = 1, [17] = 1, [32] = 64};
static uint8_t matrix[36];
static int build(uint64_t writer) {
    memset(matrix, 0, sizeof(matrix));
    return fx_orientation_build_matrix(writer, identity, 1920, 1080, matrix);
}

int main(void) {
    select_mode(ORIENTATION_AUTO);
    fx_orientation_sample(4u);
    posture = POSTURE_NEEDS_CCW90;
    fx_orientation_sample(8u);
    select_mode(ORIENTATION_OFF);
    fx_orientation_sample(12u);
    assert(build(4u) && matrix[5] == 1 && matrix[24] == 4 && matrix[25] == 56);
    assert(build(8u) && matrix[4] == 255 && matrix[28] == 7 && matrix[29] == 128);
    select_mode(ORIENTATION_180);
    assert(!build(12u) && !build(16u) && !build(0u) && !build(5u));
    fx_orientation_sample(4u);
    assert(build(4u) && matrix[5] == 1);
    fx_orientation_close(4u);
    assert(!build(4u));
    fx_orientation_sample(4u);
    assert(build(4u) && matrix[0] == 255 && matrix[25] == 128 && matrix[29] == 56);
    identity[1] = 2;
    assert(!build(4u));
    identity[1] = 1;
    fx_orientation_stop();
    select_mode(ORIENTATION_AUTO);
    assert(!build(4u) && !build(8u));
    posture = POSTURE_UNKNOWN;
    fx_orientation_sample(4u);
    posture = POSTURE_NEEDS_CW90;
    assert(!build(4u));
    fx_orientation_close(4u);
    for (unsigned i = 1; i <= 8; ++i) fx_orientation_sample(4u * i);
    posture = POSTURE_UPSIDE_DOWN;
    fx_orientation_sample(36u);
    assert(!build(36u));
    for (unsigned i = 1; i <= 8; ++i) assert(build(4u * i) && matrix[5] == 1);
    return 0;
}
'''


class VideoOrientationTests(unittest.TestCase):
    def test_lock_per_writer(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('no host C compiler')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'orientation.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-I', ROOT / 'include', '-I', MS / 'core', '-I', MS / 'port_abi',
                            MS / 'core/video_orientation.c', ROOT / 'src/memory.c',
                            '-x', 'c', '-', '-o', exe], input=HARNESS, text=True, check=True)
            subprocess.run([exe], check=True)
