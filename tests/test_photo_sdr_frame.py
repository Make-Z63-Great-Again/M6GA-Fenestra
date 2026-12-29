"""No sensor, file system or image codec is simulated in this identity test."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SERVICES = ROOT / 'src/platform/z63_c201/module_services'

PROGRAM = r'''
#include <assert.h>
#include <string.h>
#include <stdint.h>
#include "photo_sdr_frame.h"

static uint32_t failed;
void fx_z63_photo_tools_sdr_failed(uint32_t sequence) { failed = sequence; }
uint64_t pt_sc_entry(uintptr_t, uintptr_t, uintptr_t, unsigned);


typedef struct {
    uint64_t c[0x3000/8], j[0x720/8], work[0x6900/8], tag[2];
} Frame;
static Frame shots[161];

static void store32(void *p, unsigned n, uint32_t v) { memcpy((char *)p+n,&v,sizeof v); }
static uintptr_t key(const void *p) { return (uintptr_t)p; }
static void setup(Frame *f, uint32_t id, uint32_t q)
{
    memset(f,0,sizeof *f);
    f->j[0x710/8] = key(f->c);
    f->tag[0] = 1;
    f->tag[1] = key(f->c);
    f->work[3] = key(f->j);
    store32(f->work,0,id);
    store32(f->j,0,id);
    store32(f->c,0x294,q);
    store32(f->c,0x2fc,1);
    store32(f->c,0x4d0,1);
}
static uint64_t start(Frame *f)
{
    pt_sdr_prepare(key(f->work));
    assert(!pt_sdr_job_token(key(f->j)));
    assert(pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_COLOR));
    assert(pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
    uint64_t t=pt_sdr_job_token(key(f->j));
    assert(t && pt_sdr_token_valid(t));
    return t;
}
/* The writer carries a packed card/directory/file/type key. The preview
 * builder has resolved the type to a container before computing its tags. */
static void check_dcf(Frame *f, int paired)
{
    const uint32_t ids[] = {0, (100u << 19) | (1u << 5),
        (1u << 29) | (151u << 19) | (3843u << 5),
        (2u << 29) | (999u << 19) | (9999u << 5)};
    uintptr_t ctx = key(f->c), owner = key(f->tag);
    for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; ++i) {
        for (unsigned k = 0; k < 16; ++k) {
            f->tag[0] = ids[i] | k;
            assert(pt_sdr_project(ctx, owner, PT_SDR_FILE_TONE) ==
                   (k == 1 ? 3 : (k == 2 && paired)));
            assert(pt_sdr_project(ctx, owner, PT_SDR_FILE_COLOR) == (k == 1));
        }
        f->tag[0] = ids[i] | 1;
        f->tag[1] = ctx + 0x40;
        assert(!pt_sdr_project(ctx, owner, PT_SDR_FILE_TONE));
        assert(!pt_sdr_project(ctx, owner, PT_SDR_FILE_COLOR));
        f->tag[1] = ctx;
    }
    f->tag[0] = 1;
    for (unsigned k = 0; k < 10; ++k)
        assert(pt_sdr_project(ctx, k, PT_SDR_EMBEDDED) ==
               (k == 3 ? 3 : (k == 1 && paired)));
}
static void check(Frame *f, uint64_t t)
{
    assert(pt_sdr_token_valid(t));
    assert(pt_sdr_job_token(key(f->j))==t);
    assert(pt_sdr_project(key(f->c),0,PT_SDR_TONE));
    assert(pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_COLOR));
    f->tag[0]=2;
    assert(!pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_COLOR));
    f->tag[0]=1;
    f->tag[1]=key(f->c)+0x40;
    assert(!pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_COLOR));
    f->tag[1]=key(f->c);
    uint64_t copy[0x720/8];memcpy(copy,f->j,sizeof copy);
    assert(pt_sdr_job_token(key(copy))==t);
    store32(copy,0,72);
    assert(!pt_sdr_job_token(key(copy)));
    assert(!pt_sdr_project(key(f->c),key(copy),PT_SDR_ISP_TONE));
    assert(!pt_sdr_project(key(f->c),0,PT_SDR_ISP_TONE));
}
int main(void)
{
    uint64_t t[128];
    /* A planned HEIF with no ISP selection or only one load cannot pass
     * for an unrelated native HLG file at delivery. No write is started. */
    for (unsigned i=0;i<2;i++) {
        Frame *f=shots;
        setup(f,31+i,i?3:0);
        assert(pt_sdr_track(key(f->c),31+i,i?3:0));
        if (i) {
            pt_sdr_prepare(key(f->work));
            assert(pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_COLOR));
        }
        assert(!pt_sdr_job_token(key(f->j)));
        assert(!pt_sc_entry(key(f->j),key(f->work),0,3));
        assert(((uint8_t *)f->work)[4]==1);
        assert(failed==31+i);
        pt_sdr_forget(key(f->c));
        setup(f,31+i,i?3:0);
        assert(!pt_sc_entry(key(f->j),key(f->work),0,3));
        assert(!((uint8_t *)f->work)[4]);
    }
    assert(!pt_sdr_token_valid(0) && !pt_sdr_token_valid(UINT64_MAX));
    assert(!pt_sdr_track(0,1,3));
    assert(!pt_sdr_track(key(shots[0].c),1,2));
    assert(!pt_sdr_track(key(shots[0].c),UINT32_MAX,0));
    for(unsigned i=0;i<128;i++){
        Frame *f=shots+i;
        uint32_t id=9+256*i, q=i&1?0:3;
        setup(f,id,q);
        assert(pt_sdr_track(key(f->c),id,q));
        assert(!pt_sdr_job_token(key(f->j)));
        assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
        assert(!pt_sdr_project(key(f->c),0,PT_SDR_TONE));
        assert(pt_sdr_project(key(f->c),0,PT_SDR_CACHE_TONE));
        assert(pt_sdr_project(key(f->c),0,PT_SDR_CACHE_COLOR));
        assert(!pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_TONE));
        t[i]=start(f);
        for(unsigned k=0;k<i;k++) assert(t[k]!=t[i]);
    }
    assert(!pt_sdr_track(key(shots[128].c),3,0));
    for(int i=127;i>=0;i--) check(shots+i,t[i]);
    for(unsigned i=0;i<128;i++){
        Frame *f=shots+i;
        pt_sdr_forget(key(f->c));
        assert(!pt_sdr_token_valid(t[i]));
        pt_sdr_prepare(key(f->work));
        assert(!pt_sdr_job_token(key(f->j)) && !pt_sdr_project(key(f->c),0,PT_SDR_TONE));
        assert(pt_sdr_track(key(f->c),0,i&1?0:3));
        uint64_t next=start(f);
        assert(next!=t[i] && !pt_sdr_token_valid(t[i]));
        pt_sdr_retire(t[i]);
        check(f,next);
        store32(f->c,0x2fc,0);
        assert(!pt_sdr_job_token(key(f->j)));
        pt_sdr_forget(key(f->c));
    }
    Frame *f=shots;
    setup(f,7,3);
    assert(pt_sdr_track(key(f->c),8,3));
    pt_sdr_prepare(key(f->work));
    assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
    pt_sdr_forget(key(f->c));
    assert(pt_sdr_track(key(f->c),7,3));
    store32(f->work,0x68d4,1);
    pt_sdr_prepare(key(f->work));
    assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
    pt_sdr_forget(key(f->c));
    setup(f,7,3);
    assert(pt_sdr_track(key(f->c),7,3));
    pt_sdr_prepare(key(f->work));
    assert(!pt_sdr_project(key(f->c),1,PT_SDR_ISP_COLOR));
    assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
    uint64_t good=start(f);
    check_dcf(f,0);
    assert(pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_TONE)==3);
    f->tag[0]=2;
    assert(!pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_TONE));
    pt_sdr_retire(good);
    assert(!pt_sdr_project(key(f->c),3,PT_SDR_EMBEDDED));
    assert(!pt_sdr_job_token(key(f->j)) && !pt_sdr_token_valid(good));
    setup(f,7,0);
    assert(pt_sdr_track(key(f->c),7,0));
    uint64_t paired=start(f);
    check_dcf(f,1);
    f->tag[0]=2;
    assert(pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_TONE)==1);
    assert(!pt_sdr_project(key(f->c),key(f->tag),PT_SDR_FILE_COLOR));
    pt_sdr_retire(good);
    assert(pt_sdr_job_token(key(f->j))==paired);
    for (unsigned i=0; i<4; ++i) {
        unsigned char *bad[] = {(unsigned char*)f->c+0x2ce,(unsigned char*)f->c+0x2578,
                                (unsigned char*)f->work+0x68d4,(unsigned char*)f->j+0x397};
        *bad[i]=1;
        pt_sdr_prepare(key(f->work));
        assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_COLOR));
        assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
        /* A previously rendered frame cannot grant a new codec operation
         * after a rejected retry. The request remains recognizable. */
        assert(pt_sdr_request(key(f->j))==paired);
        assert(!pt_sdr_job_token(key(f->j)) && !pt_sdr_token_valid(paired));
        assert(!pt_sdr_project(key(f->c),0,PT_SDR_TONE));
        *bad[i]=0;
        pt_sdr_prepare(key(f->work));
        assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
        assert(pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_COLOR));
        assert(!pt_sdr_job_token(key(f->j)));
        assert(pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_TONE));
        assert(pt_sdr_job_token(key(f->j))==paired);
    }
    /* Reconstructed jobs share the exposure, not a prior attempt's ISP
     * selection. Another sequence must not revoke the current one. */
    uint64_t copy[0x720/8];memcpy(copy,f->j,sizeof copy);
    f->work[3]=key(copy);
    store32(copy,0,8);
    pt_sdr_prepare(key(f->work));
    assert(pt_sdr_job_token(key(f->j))==paired);
    store32(copy,0,7);
    pt_sdr_prepare(key(f->work));
    assert(!pt_sdr_job_token(key(copy)) && !pt_sdr_job_token(key(f->j)));
    assert(!pt_sdr_project(key(f->c),key(f->j),PT_SDR_ISP_COLOR));
    assert(pt_sdr_project(key(f->c),key(copy),PT_SDR_ISP_COLOR));
    assert(!pt_sdr_job_token(key(copy)));
    assert(pt_sdr_project(key(f->c),key(copy),PT_SDR_ISP_TONE));
    assert(pt_sdr_job_token(key(copy))==paired);
    pt_sdr_retire(paired);
    assert(!pt_sdr_project(key(f->c),0,PT_SDR_CACHE_TONE));
    assert(!pt_sdr_project(key(f->c),0,PT_SDR_CACHE_COLOR));
    return 0;
}
'''


class FrameIdentity(unittest.TestCase):
    @unittest.skipUnless(shutil.which('clang'), 'needs clang')
    def test_slots_and_native_reuse(self):
        with tempfile.TemporaryDirectory() as td:
            p = Path(td)
            (p / 'frame_test.c').write_text(PROGRAM)
            cmd = ['clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2', '-I', SERVICES,
                   p / 'frame_test.c', SERVICES / 'photo_sdr_frame.c',
                   SERVICES / 'photo_sdr_codec.c', '-o', p / 'frame-test']
            subprocess.run(cmd, check=True)
            subprocess.run([p / 'frame-test'], check=True, cwd=td)
