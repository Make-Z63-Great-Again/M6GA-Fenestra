"""Host-side codec contracts. No image data, device services or firmware required."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

SERVICES = Path(__file__).resolve().parents[1] / 'src/platform/z63_c201/module_services'
CC = shutil.which('clang') or shutil.which('cc')

PROGRAM = r'''
#include <assert.h>
#include <string.h>
#include "photo_sdr_frame.h"
#include "photo_sdr_codec_addrs.h"

typedef uintptr_t U;
typedef uint64_t T;
/* C entry points normally called by the assembly gates. */
void pt_sc_prepare(U,U,unsigned,unsigned,U,U);
void pt_sc_vui(U,uint8_t *);
void pt_sc_sync(U,unsigned);
void pt_sc_wait(U,unsigned);
void pt_sc_finish(U);
void pt_sc_copy(U,U,unsigned,U);
T pt_sc_entry(U,U,U,unsigned);
void pt_sc_entry_result(T,U,U,U,unsigned);
int pt_sc_box(U,T *);
void pt_sc_nclx(U,U,uint16_t *);
unsigned pt_sc_check(U,T,unsigned);
int pt_sdr_codec_ready(T);
T pt_sc_detach(U);

static unsigned failures;
void fx_z63_photo_tools_sdr_failed(uint32_t seq) { assert(seq==37); ++failures; }

enum Case { SYNC, HLG, BAD_DEPTH, ENCODE, COPY, WRONG_ENTRY, NO_COLOR, BOX_ERROR,
            NO_RESULT, HEADER_ONLY, EMPTY, TOO_MANY, BAD_SUM, HIGH_WORD, FULL_VECTOR,
            SECOND_MISSING, SECOND_VALID, SECOND_SAME, RETRY_FAIL, RECYCLE, ASYNC,
            PAIRED, SHORT_PAIR, DURING_WRITER };
static struct {
    U ctx[0x2600/8], job[0x720/8], work[0x6900/8], file[0x980/8], pool[16];
    U request[10], params[20], out[2], stage[2], raw[4], status, entry[0x300/8], nef[0x300/8];
} f;
static void word(U p,uint32_t v) { memcpy((void *)p,&v,sizeof v); }
static void link_to(U p,U v) { memcpy((void *)p,&v,sizeof v); }

static void encode(enum Case test, unsigned n)
{
    int pair=test>=PAIRED, queued=pair || test==ASYNC;
    unsigned role=n==1?0:(n%2?1:2);
    U ret=!queued?SC_RET_SYNCR:n==1?SC_RET_MAIN:role==1?SC_RET_SMALL:SC_RET_LARGE;
    U src=(U)f.pool+(role==0?0x30:role==1?0x20:0x48), args=(U)&f.request[2];
    U p=(U)f.params, out=(U)f.out, status=(U)&f.status;
    U dest[] = {0,(U)f.file+0x1b8,(U)f.file+0x758,(U)f.file+0x578,(U)f.raw,(U)&f.raw[2]};
    unsigned size=1024*n;
    word(src,2); word(src+4,1); word(src+16,size);
    link_to(src+24,(U)f.pool); link_to(src+32,(U)&f.pool[1]);
    link_to(args-16,src); link_to(args-8,out); link_to(args+0x30,status);
    pt_sc_prepare((U)f.job,args,role,n>=4,ret,(U)f.work);
    memcpy((void *)(p+0x38),(void *)src,40);
    word(p+0x64,test==BAD_DEPTH?1:2); word(p+0x68,1);
    link_to(p+0x90,args); link_to(p+0x98,out);
    uint8_t cfg[64]={0}, expected[64]={0};
    memcpy(cfg+56,(uint8_t[]){9,18,9,1},4);
    memcpy(expected,cfg,sizeof cfg);
    if (test!=HLG && test!=BAD_DEPTH && test!=RETRY_FAIL) memcpy(expected+56,(uint8_t[]){1,13,6},3);
    pt_sc_vui(p,cfg);
    assert(!memcmp(cfg,expected,sizeof cfg));
    if (queued) {
        pt_sc_wait((U)f.job,1);
        f.status=1;
        pt_sc_finish(status);
    } else pt_sc_sync(p,test==ENCODE);
    U result=queued && n<(pair?5u:3u)?(U)f.stage:out;
    word(result+8,size);
    pt_sc_copy(result,dest[n],test==COPY,n==4?SC_RET_RAW_LARGE:n==5?SC_RET_RAW_SMALL:0);
}

static void exercise(enum Case test)
{
    memset(&f,0,sizeof f);
    failures=0;
    int pair=test>=PAIRED, native=test==HLG;
    U c=(U)f.ctx, j=(U)f.job, w=(U)f.work, file=(U)f.file, e=(U)f.entry;
    U a=e+0x48, payload=e+0x278, main_image=file+0x1b8;
    word(j,37); word(w,37); word(c+0x294,pair?0:3); word(c+0x2fc,1);
    link_to(w+0x18,j); link_to(j+0x710,c); link_to(j+0x620,file);
    link_to(j+0x600,(U)f.pool); link_to(j+0x618,(U)f.pool); link_to(w+0x68c0,(U)f.stage);
    link_to(file+0x958,(U)f.raw); link_to(file+0x940,(U)&f.raw[2]);
    if (!native) assert(pt_sdr_track(c,37,pair?0:3));
    pt_sdr_prepare(w);
    assert(pt_sdr_project(c,j,PT_SDR_ISP_COLOR)==!native);
    assert(pt_sdr_project(c,j,PT_SDR_ISP_TONE)==!native);
    T t=pt_sdr_job_token(j);
    assert(!!t==!native);
    for (unsigned n=1;n<=(test==SHORT_PAIR?4:pair?5:test==ASYNC?3:1);n++) {
        if ((test==RETRY_FAIL && n==1) || (test==DURING_WRITER && n==2)) {
            ((uint8_t *)w)[0x68d4]=1;
            pt_sdr_prepare(w);
            assert(!pt_sdr_project(c,j,PT_SDR_ISP_COLOR));
            assert(!pt_sdr_project(c,j,PT_SDR_ISP_TONE));
            assert(!pt_sdr_job_token(j) && pt_sdr_request(j)==t);
            assert(pt_sdr_token_valid(t)==(test==DURING_WRITER));
            ((uint8_t *)w)[0x68d4]=0;
        }
        encode(test,n);
    }
    link_to(e,main_image);
    if (pair || test==ASYNC) { link_to(e+8,file+0x578); link_to(e+16,file+0x758); }
    link_to(e+0x50,c); link_to(e+0x58,test==WRONG_ENTRY?e+8:e); word(e+0x2b8,3);
    if (test==RECYCLE) {
        pt_sdr_forget(c);
        word(j,38); word(w,38);
        assert(!pt_sdr_request(j) && !pt_sc_entry(j,w,e,3));
        assert(!failures && !((uint8_t *)w)[4] && !pt_sc_detach(file));
        return;
    }
    T entry=pt_sc_entry(j,w,e,3);
    if (test==RETRY_FAIL) {
        assert(!entry && ((uint8_t *)w)[4]==1 && failures==1);
        assert(!pt_sc_detach(file));
        pt_sdr_forget(c);
        assert(!pt_sdr_request(j));
        return;
    }
    int refused=(test>=BAD_DEPTH && test<=WRONG_ENTRY) || test==SHORT_PAIR;
    assert(entry==(refused?0:t) && !pt_sdr_codec_ready(t));
    if (!refused) {
        memcpy((void *)payload,(void *)e,24);
        T box=UINT64_MAX;
        assert(!pt_sc_box(payload,&box) && box==t);
        uint16_t col[]={9,18,9,1};
        if (test!=NO_COLOR) pt_sc_nclx(payload,main_image,col);
        assert(!memcmp(col,native || test==NO_COLOR?(uint16_t[]){9,18,9,1}:
                       (uint16_t[]){1,13,6,1},sizeof col));
        unsigned rc=test==BOX_ERROR?12:0;
        assert(pt_sc_check(payload,box,rc)==(test==NO_COLOR?2:rc));
        if (native) assert(pt_sc_check(payload,box,12)==12);
        link_to(a+0x78,(U)f.pool); word(a+0x80,128);
        link_to(a+0x88,main_image); word(a+0x90,test==EMPTY?0:1024);
        unsigned count=test==HEADER_ONLY?1:test==FULL_VECTOR?27:test==TOO_MANY?28:2;
        U total=test==HEADER_ONLY || test==EMPTY?128:test==BAD_SUM?1153:1152;
        for (unsigned i=2;i<count && i<27;i++) {
            link_to(a+0x78+16*i,(U)f.pool);
            word(a+0x80+16*i,16);
            total+=16;
        }
        word(a+0x228,count);
        word(a+0x22c,(uint32_t)total);
        link_to(a+0x40,total+(test==HIGH_WORD?(UINT64_C(1)<<32):0));
        pt_sc_entry_result(entry,j,w,a,test==NO_RESULT?0:64);
        if (test==SECOND_MISSING || test==SECOND_SAME || test==SECOND_VALID) {
            U second=test==SECOND_SAME?e:(U)f.nef;
            if (second!=e) memcpy(f.nef,f.entry,sizeof f.entry);
            link_to(second+0x58,second);
            assert(pt_sdr_codec_ready(t) && pt_sc_entry(j,w,second,3)==t);
            assert(!pt_sdr_codec_ready(t));
            if (test==SECOND_VALID) {
                U p=second+0x278;
                uint16_t other[]={9,18,9,1};
                assert(!pt_sc_box(p,&box) && box==t);
                pt_sc_nclx(p,main_image,other);
                assert(!pt_sc_check(p,box,0) && other[1]==13);
            }
            pt_sc_entry_result(t,j,w,second+0x48,64);
        }
    }
    if (test==PAIRED || test==DURING_WRITER) {
        U raw=(U)f.nef;
        link_to(raw+8,file+0x938); link_to(raw+16,file+0x950);
        link_to(raw+0x50,c); link_to(raw+0x58,raw); word(raw+0x2b8,1);
        assert(pt_sc_entry(j,w,raw,1)==t);
        link_to(raw+0x88,4096);
        pt_sc_entry_result(t,j,w,raw+0x48,64);
    }
    unsigned ok=test==SYNC || test==FULL_VECTOR || test==PAIRED || test==DURING_WRITER ||
                test==ASYNC || test==SECOND_VALID;
    assert(pt_sdr_codec_ready(t)==(int)ok);
    assert(failures==(!native && !ok) && ((uint8_t *)w)[4]==failures);
    assert(pt_sc_detach(file)==t && !pt_sc_detach(file));
    assert(!pt_sdr_codec_ready(t));
    pt_sdr_retire(t);
    assert(!pt_sdr_token_valid(t));
}

int main(void)
{
    for (int i=SYNC;i<=DURING_WRITER;i++) exercise((enum Case)i);
    exercise(HLG);
    exercise(SYNC);
    return 0;
}
'''


QUALITY_PROGRAM = r'''
#include <assert.h>
#include <string.h>
#include "photo_sdr_frame.h"
static int race_at_lookup(uint64_t token);
#define pt_sdr_is_ultra race_at_lookup
#include "photo_sdr_codec.c"
#undef pt_sdr_is_ultra

typedef struct {
    U ctx[0x2600/8], job[0x720/8], work[0x6900/8], file[0x980/8], pool[16];
    U request[12], out[2], stage[2], status;
} Frame;
static Frame first, second;
static U preempt;
void fx_z63_photo_tools_sdr_failed(uint32_t seq) { (void)seq; assert(0); }
static int race_at_lookup(T token)
{
    if (preempt) pt_sc_prepare((U)second.job,preempt,0,0,SC_RET_MAIN,(U)second.work);
    return pt_sdr_is_ultra(token);
}
static void put(U p,uint32_t v) { memcpy((void *)p,&v,sizeof v); }
static void start(Frame *f,U a,U out,int ultra)
{
    memset(f,0,sizeof *f);
    U c=(U)f->ctx, j=(U)f->job, w=(U)f->work, src=(U)f->pool+0x30;
    unsigned seq=f==&first?37:38;
    put(j,seq); put(w,seq); put(c+0x294,3); put(c+0x2fc,1);
    *(U *)(w+0x18)=j; *(U *)(j+0x710)=c; *(U *)(j+0x620)=(U)f->file;
    *(U *)(j+0x600)=(U)f->pool; *(U *)(w+0x68c0)=(U)f->stage;
    if (ultra>=0) {
        assert(pt_sdr_track_quality(c,seq,3,ultra));
        pt_sdr_prepare(w);
        assert(pt_sdr_project(c,j,PT_SDR_ISP_COLOR));
        assert(pt_sdr_project(c,j,PT_SDR_ISP_TONE));
    }
    put(src,2); put(src+4,1); put(src+16,6048u|(4032u<<16));
    *(U *)(src+24)=(U)f->pool; *(U *)(src+32)=(U)&f->pool[1];
    *(U *)(a-16)=src; *(U *)(a-8)=out; *(U *)(a+0x30)=(U)&f->status;
    pt_sc_prepare(j,a,0,0,SC_RET_MAIN,w);
}
static void check(U a,unsigned expected)
{
    uint32_t stock[3]={0,16,16}, ctrl[10]={2857680,3706053,2277213};
    uint32_t fine[3]={17146080,20573063,13707933}, basic[3]={2857680,3706053,2277213};
    memcpy(ctrl+4,&a,sizeof a);
    put(a+20,2); put(a+24,0);
    const uint32_t *row=pt_sc_quality(stock,a,(U)ctrl);
    assert(row[0]==0 && row[1]==expected && row[2]==expected);
    assert((row==stock)==(expected==16));
    assert(!memcmp(ctrl,expected==1?fine:basic,sizeof fine));
    ctrl[6]=1;
    assert(pt_sc_quality(stock,a,(U)ctrl)==row);
}
int main(void)
{
    U a=(U)&first.request[2], b=(U)&second.request[2], out=(U)first.out;
    for (int i=0;i<4;i++) {
        start(&first,a,out,i!=1);
        check(a,i==1?11:1);
        start(&second,a,i==2?(U)second.out:out,i==1?1:i==3?-1:0);
        check(a,i==1?1:i==3?16:11);
        pt_sdr_forget((U)second.ctx);
        check(a,16); /* An older token must never reappear. */
        pt_sdr_forget((U)first.ctx);
    }
    start(&first,a,out,1);
    start(&second,b,(U)second.out,0);
    check(b,11); check(a,1);
    pt_sdr_forget((U)second.ctx);
    check(a,1);
    Shot *s=by_job((U)first.job);
    assert(s && !__atomic_test_and_set(&s->busy,__ATOMIC_ACQUIRE));
    check(a,16);
    leave(s);
    assert(!s->poison);
    check(a,1);
    int offsets[]={-16,-8,0x30};
    for (unsigned i=0;i<3;i++) {
        U *field=(U *)(a+offsets[i]), old=*field;
        *field=1; check(a,16);
        *field=old; check(a,1);
    }
    /* Native prepare preempts the selector with every live pointer reused. */
    preempt=a; check(a,16); preempt=0;
    check(a,16);
    assert(!s->bad && !s->poison && s->pending && s->args==a);
    pt_sdr_forget((U)first.ctx);
    return 0;
}
'''


class PhotoCodec(unittest.TestCase):
    @unittest.skipUnless(CC and struct.calcsize('P') == 8 and sys.byteorder == 'little',
                         'needs a little-endian 64-bit C11 host')
    def test_hif_commit_and_release(self):
        self.compile_and_run(PROGRAM, SERVICES / 'photo_sdr_codec.c')

    @unittest.skipUnless(CC and struct.calcsize('P') == 8 and sys.byteorder == 'little',
                         'needs a little-endian 64-bit C11 host')
    def test_request_reuse_and_quality_race(self):
        self.compile_and_run(QUALITY_PROGRAM)

    def compile_and_run(self, program, *extra):
        with tempfile.TemporaryDirectory() as td:
            source = Path(td) / 'codec_test.c'
            binary = Path(td) / 'codec-test'
            source.write_text(program, encoding='utf-8')
            subprocess.run([CC, '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2',
                            '-I', SERVICES, source, SERVICES / 'photo_sdr_frame.c',
                            *extra, '-o', binary], check=True, cwd=td)
            subprocess.run([binary], check=True, cwd=td)
