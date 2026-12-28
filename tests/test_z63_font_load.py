"""Host test for aligned HIF reads and cancellation at file-service boundaries."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tests.test_z63_milestone2_host import STUB_PROFILE

ROOT = Path(__file__).resolve().parents[1]
CASE = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "z63_font_runtime.c"
static FxZ63FeatureState fs;
static FxPortState state = {.feature_state=&fs};
static FxStartupService startup;
static void test_idle_block_reclaim(void);
static unsigned mode, pos, opens, reads, closes, allocations;
static unsigned char image[284876] = {'h','i','f',1,[40]=52,[44]=68,[48]=80,[52]=2};
static unsigned assets;
FxResult fx_port_bootpkg_read_asset(FxBootPkg *pkg, uint8_t *out, uint32_t size) {
    ++assets;
    assert(size==sizeof(image) && out==fs.font.blocks[0].hif);
    memcpy(out,image,size);
    if (mode==1) out[90]^=1;
    if (mode==2) { out[40]=0; fx_sha256(out,size,pkg->directory); }
    if (mode==3) fx_startup_service_begin_shutdown(&startup);
    return FX_OK;
}
_Atomic uint32_t fx_port_media_lost;
FxPortState *fx_port_state(void) { return &state; }
FxStartupService *fx_port_core_startup(FxPortState *s) { return &startup; }
int fx_z63_gate_get_feature(FxZ63FeatureState *f, uint32_t k) { return 1; }
void fx_z63_sync_text_styles(FxPortState *s) {}
void *fx_port_allocate(uint32_t n) { ++allocations; return malloc(n); }
void fx_port_release(void *p) { --allocations; free(p); }
int32_t test_card_open(const char *p, uint32_t a, uint32_t b) { ++opens; pos=0; return 1; }
uint32_t test_card_close(int32_t fd) { ++closes; return mode==4; }
static uint32_t seek_file(int32_t fd, int64_t off, uint32_t how, uint64_t *out) {
    *out=how==FX_SEEK_END ? sizeof(image) : 0;
    return 1;
}
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *got) {
    assert(!((uintptr_t)buf & 511) && (n<=32768 || (mode!=7 && n<=sizeof(image))));
    if (!mode) assert(buf==fs.font.blocks[0].hif+pos);
    if (++reads==1 && mode==1) n=63;
    if (mode==2) fx_port_media_lost=1;
    if (mode==3) fx_startup_service_begin_shutdown(&startup);
    if (mode==5) n=0;
    if (mode==6) return 1;
    if (n>sizeof(image)-pos) n=sizeof(image)-pos;
    memcpy(buf,image+pos,n); pos+=n; *got=n; return 0;
}
int main(void) {
    const FxNamedBinding bind={.name="camera.card.seek64",.kind=FX_BIND_FUNCTION,
        .abi=FX_CALL_U64_8,.address=(uintptr_t)seek_file};
    fs.platform.bindings=&bind; fs.platform.count=1; fs.gate.master_on=1;
    uint8_t digest[32];
    FxBootPkg pkg={.asset_bytes=sizeof(image), .directory=digest, .directory_bytes=32};
    for(mode=0;mode<=3;++mode) {
        fx_sha256(image,sizeof(image),digest);
        fx_z63_font_init(&fs); assets=startup.shutdown_epoch=0;
        fx_z63_font_stage_asset(&state,&pkg);
        assert(!fs.font.font_active && assets==1 && !opens);
        if (mode!=3) {
            assert(fs.font.pending_handle && !block_of(&fs.font,fs.font.pending_handle));
            assert(!fs.font.blocks[0].file_size);
        }
        fx_z63_font_autoload(&state);
        if (mode) {
            assert(!allocations && !fs.font.autoload_handle && fs.font.last_error!=FX_OK);
            fx_z63_font_autoload(&state);
            assert(!opens && !fs.font.font_active);
            continue;
        }
        assert(fs.font.font_active && fs.boot_log.font_bytes==sizeof(image) && !opens);
        fx_z63_font_detach(&state); fs.font.autoload_done=0;
        assert(!fs.boot_log.font_cached);
        memset(&fs.boot_log,0,sizeof(fs.boot_log));
        fx_z63_font_stage_asset(&state,&pkg);
        fx_z63_font_autoload(&state);
        assert(fs.font.font_active && assets==1 && allocations==1 && !opens && fs.boot_log.font_cached);
        fx_z63_font_detach(&state); fx_port_release(fs.font.blocks[0].raw);
    }
    for(mode=0;mode<=7;++mode) {
        if (mode==7) fs.platform.count=0;
        opens=reads=closes=fx_port_media_lost=startup.shutdown_epoch=0;
        fx_z63_font_init(&fs);
        fx_z63_font_autoload(&state);
        assert(opens==1 && closes==(mode!=2));
        if (mode<=1 || mode==7) {
            assert(allocations==1 && fs.font.font_active && fs.font.blocks[0].file_size==sizeof(image));
            assert(!memcmp(image,fs.font.blocks[0].hif,sizeof(image)));
            if (!mode) assert(reads==1);
            if (mode==1) assert(reads==3);
            if (mode==7) assert(reads==10);
            fx_z63_font_detach(&state); fs.font.autoload_done=0;
            memset(&fs.boot_log,0,sizeof(fs.boot_log));
            FxServiceRequest q={.arg={[2]=FX_Z63_FONT_MATCH},.bytes=sizeof(FxZ63FontMatch)+1};
            FxServiceReply a={0};
            uint64_t cookie=1;
            FxZ63FontMatch key={sizeof(image),sizeof(image)-1};
            memcpy(q.data,&key,sizeof(key));
            q.data[sizeof(key)]=image[sizeof(image)-1];
            assert(fx_z63_font_resource(0,FX_RESOURCE_CALL,0,0,1,&cookie,&q,&a)==FX_OK);
            assert(a.value[0]==1 && !fs.font.font_active && allocations==1);
            q.data[sizeof(key)]^=1;
            assert(font_match(&fs.font,&q,&a)==FX_OK && !a.value[0]);
            ++q.bytes;
            assert(font_match(&fs.font,&q,&a)==FX_BOUNDS);
            q.bytes=sizeof(key);
            assert(font_match(&fs.font,&q,&a)==FX_ARGUMENT);
            FxZ63FontChunk write={.handle=1,.size=1};
            q.bytes=sizeof(write)+1;
            memcpy(q.data,&write,sizeof(write));
            assert(font_block_op(&state,&fs,FX_Z63_FONT_WRITE,&q,&a)==FX_STATE);
            assert(!memcmp(image,fs.font.blocks[0].hif,sizeof(image)));
            fx_z63_font_autoload(&state);
            assert(fs.font.font_active && opens==1 && fs.boot_log.font_cached);
            fx_z63_font_detach(&state); fx_port_release(fs.font.blocks[0].raw);
        } else {
            assert(!allocations && !fs.font.font_active && fs.font.last_error!=FX_OK);
            if (mode==2 || mode==3) assert(reads==1);
        }
    }
    test_idle_block_reclaim();
}
static void test_idle_block_reclaim(void) {
    fx_z63_font_init(&fs);
    allocations=0;
    uint32_t h=0;
    assert(font_alloc_slot(&fs.font, 1024, &h) && h==1 && allocations==1);
    fs.font.blocks[0].file_size=1024;
    fs.font.font_active=1u;
    assert(font_active_handle(&fs.font)==1u);
    assert(font_alloc_slot(&fs.font, 1024, &h) && h==2 && allocations==2);
    fs.font.blocks[1].file_size=1024;
    /* Slot 2 is not active and not pinned by the (host-stubbed) firmware cache: reaped. */
    assert(font_alloc_slot(&fs.font, 1024, &h) && h==2 && allocations==2);
    assert(fs.font.blocks[0].used && fs.font.blocks[0].file_size==1024);
    /* Once detached, both idle blocks can be reclaimed and slot 1 is available again. */
    fx_z63_font_detach(&state);
    assert(font_alloc_slot(&fs.font, 1024, &h) && h==1);
    fx_port_release(fs.font.blocks[0].raw); memset(&fs.font.blocks[0],0,sizeof(fs.font.blocks[0]));
    fx_port_release(fs.font.blocks[1].raw); memset(&fs.font.blocks[1],0,sizeof(fs.font.blocks[1]));
}
'''


class FontLoadTests(unittest.TestCase):
    def test_direct_short_cached_and_interrupted(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as temp:
            d = Path(temp)
            (d / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf8')
            (d / 'case.c').write_text(CASE, encoding='ascii')
            exe = d / 'case.exe'
            subprocess.run([cc, '-std=c11', '-DFX_Z63_SHUTDOWN_CLEANUP=1', f'-I{d}', '-I.', '-Iinclude',
                            '-Isrc', '-Isrc/platform/common', '-Isrc/platform/z63_c201', str(d / 'case.c'),
                            'src/memory.c', 'src/sha256.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=10)
