"""The boot parent hint never supplies the result of an individual file probe."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BootParent(unittest.TestCase):
    def test_scoped_cursor_reuse(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / 'parent.exe'
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc/platform/common', '-Isrc/platform/z63_c201',
                            'src/memory.c', '-x', 'c', '-', '-o', exe], input=DRIVER, text=True,
                           cwd=ROOT, check=True)
            subprocess.run([exe], check=True)


DRIVER = r"""
#include <assert.h>
#include <string.h>
#include "z63_boot_parent.h"
static unsigned scans, failure;
static uint32_t stock(uint32_t volume, const char *name, uint32_t attr, uint32_t create,
                      void *file, uint64_t *cluster, uint64_t *cursor) {
    ++scans;
    if (failure) return failure;
    *cluster = 123 + volume;
    cursor[1] = 2; cursor[3] = 4; cursor[4] = 3; cursor[6] = 32768; cursor[7] = 1;
    return 0;
}
static FxBootParent p;
static uint32_t request(unsigned stage, unsigned serial, unsigned volume, uint64_t tick) {
    uint64_t out[10] = {0};
    uintptr_t base = (uintptr_t)&out - 32768;
    assert(fx_boot_parent_begin(&p,base,stage)==&p);
    assert(!fx_boot_parent_begin(&p,base,stage));
    uint32_t rc=fx_z63_resolve_parent(&p,serial,tick,1000,stock,volume,"FENESTRA",16,0,0,out,out+1);
    fx_boot_parent_end(&p);
    if (!rc) {
        uint64_t expected[]={123+volume,0,2,0,4,3,0,32768,1,0};
        assert(!memcmp(out,expected,sizeof(out)));
    }
    return rc;
}
int main(void) {
    assert(!fx_boot_parent_begin(&p,0,1));
    assert(!fx_boot_loader_stack(100,99) && !fx_boot_loader_stack(100,65636));
    assert(fx_z63_parent_name("FENESTRA") && !fx_z63_parent_name("FENESTRA2") && !fx_z63_parent_name("FEN"));
    for(unsigned i=1;i<=5;++i) assert(!request(i,i,0,i*300));
    assert(scans==1 && p.hits==4 && p.lookups==1 && !p.cluster && !p.request);
    assert(!request(1,6,0,2000) && scans==2);
    assert(!request(2,7,1,2100) && scans==3); /* different volume */
    assert(!request(3,9,1,2200) && scans==4); /* interleaved lookup */
    assert(!request(4,10,1,4200) && scans==5); /* stale */
    assert(!request(4,11,1,4201) && scans==6); /* retry */
    failure=12;
    assert(request(1,12,1,4300)==12 && !p.cluster);
    assert(request(2,13,1,4301)==12 && scans==8);
    failure=0;
    assert(!request(3,14,1,4302) && scans==9);
    assert(!request(5,15,1,4303) && scans==10); /* skipped stage */
    /* The directory probe ends the first batch. Replaying A/B always starts fresh. */
    uintptr_t stack = (uintptr_t)&stack - 32768;
    assert(!fx_boot_parent_begin(&p,stack,FX_PARENT_REPLAY));
    p.replay_limit=22;
    unsigned old_hits=p.hits;
    for(unsigned i=0;i<22;++i) assert(!request(FX_PARENT_REPLAY,16+i,1,4310+i));
    assert(scans==11 && p.hits==old_hits+21 && p.replay_opens==22 && !p.cluster);
    assert(!fx_boot_parent_begin(&p,stack,FX_PARENT_REPLAY));
    p.replay_opens=0; p.replay_limit=4;
    assert(!request(FX_PARENT_REPLAY,38,1,4400) && scans==12);
    assert(!request(FX_PARENT_REPLAY,40,1,4401) && scans==13); /* other lookup */
    assert(!request(FX_PARENT_REPLAY,41,0,4402) && scans==14); /* different card */
    assert(!request(FX_PARENT_REPLAY,42,0,6402) && scans==15 && !p.cluster);
    return 0;
}
"""
