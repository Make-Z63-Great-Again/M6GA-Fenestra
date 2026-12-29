"""Exercise the real photo service with shutdown between two writes."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.test_z63_milestone3a_host import MS, MS_INCLUDES, ROOT


class PhotoShutdown(unittest.TestCase):
    def test_inflight_picture(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as d:
            exe = Path(d) / 'shutdown.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Werror', *(f'-I{p}' for p in MS_INCLUDES),
                            ROOT / 'src/memory.c', MS / 'core/photo_finish.c', '-x', 'c', '-', '-o', exe],
                           input=CASE, text=True, check=True)
            subprocess.run([exe], timeout=5, check=True)


CASE = r'''
#include <assert.h>
#include <string.h>
#include "photo_finish.h"
#include "fenestra_resources.h"
static FxPlatformOwner owner, other;
static unsigned mode, ticks, written, syncs;
static uint8_t image[80][18], chroma[80][18], row[16];
static FxServiceReply reply;
uint32_t fx_photo_finish_place(void) { return 0; }
uint32_t fx_photo_log_place(void) { return 0; }
uint32_t fx_photo_ms(void) { return ticks; }
void fx_photo_sync(void *p, uint64_t n) { assert(p && n == 79*18+16); ++syncs; }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t a, uint32_t n, uint32_t w) {
    assert(o == &owner && a == (uintptr_t)row && n == 16 && !w); return FX_OK;
}
static FxResult call(uint32_t op, const void *p, uint32_t n) {
    FxServiceRequest q = {.bytes=n}; q.arg[2] = op;
    if (n) memcpy(q.data,p,n);
    return fx_photo_finish(FX_RESOURCE_CALL,&owner,11,&q,&reply);
}
int fx_photo_wait(void) {
    static FxPhotoPicture pic;
    if (!ticks) {
        assert(call(FX_PHOTO_TAKE,0,0) == FX_OK);
        memcpy(&pic,reply.data,sizeof pic);
        assert(pic.lease && pic.width == 16 && pic.height == 80);
    }
    ++ticks;
    FxPhotoRows r = {.lease=pic.lease, .first=written, .rows=1, .every=1, .stride=16, .c=(uintptr_t)row};
    if (mode == 1) {
        assert(!fx_photo_defer_stop(&owner));
        assert(call(FX_PHOTO_WRITE,&r,sizeof r) == FX_INTERRUPTED);
        assert(fx_photo_finish(FX_RESOURCE_DETACH,&owner,11,0,0) == FX_OK);
        return 1;
    }
    if (written) {
        assert(!fx_photo_defer_stop(&other));
        assert(fx_photo_defer_stop(&owner));
        if (mode == 2) {
            ticks = 1001;
            assert(!fx_photo_defer_stop(&owner));
            assert(call(FX_PHOTO_WRITE,&r,sizeof r) == FX_INTERRUPTED);
            return 1;
        }
    }
    assert(call(FX_PHOTO_WRITE,&r,sizeof r) == FX_OK);
    if (++written == 80) {
        FxPhotoDone d = {pic.lease,1};
        assert(call(FX_PHOTO_DONE,&d,sizeof d) == FX_OK);
        assert(!fx_photo_defer_stop(&owner));
    }
    return 1;
}
int main(void) {
    memset(row,128,sizeof row);
    for (mode=0; mode<3; ++mode) {
        memset(chroma,22,sizeof chroma); ticks=written=syncs=0;
        assert(fx_photo_finish(FX_RESOURCE_ATTACH,&owner,11,0,0) == FX_OK);
        FxPhotoRegister reg = {.limit_ms=1000};
        assert(call(FX_PHOTO_REGISTER,&reg,sizeof reg) == FX_OK);
        FxPhotoFound f = {.picture={.width=16,.height=80},.y=image[0],.c=chroma[0],.y_stride=18,.c_stride=18};
        fx_photo_finished(&f);
        assert(!fx_photo_defer_stop(&owner));
        assert(written == (mode == 0 ? 80 : mode == 1 ? 0 : 1));
        assert(syncs == (written ? 4 : 2));
        for(unsigned i=0;i<80;++i) for(unsigned j=0;j<18;++j)
            assert(chroma[i][j] == (i < written && j < 16 ? 128 : 22));
        assert(fx_photo_finish(FX_RESOURCE_DETACH,&owner,11,0,0) == FX_OK);
    }
}
'''
