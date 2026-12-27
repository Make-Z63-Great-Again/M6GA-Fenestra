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
static unsigned mode, pos, opens, reads, closes, allocations;
static unsigned char image[284876] = {'h','i','f',1,[40]=52,[44]=68,[48]=80,[52]=2};
static unsigned assets;
FxResult fx_port_bootpkg_read_asset(FxBootPkg *pkg, uint8_t *out, uint32_t size) {
    ++assets;
    assert(size==sizeof(image) && out==fs.font.blocks[0].hif);
    memcpy(out,image,size);
    if (mode==1) return FX_INTEGRITY;
    if (mode==2) out[40]=0;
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
    assert(!((uintptr_t)buf & 511) && n<=32768);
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
    FxBootPkg pkg={.asset_bytes=sizeof(image)};
    for(mode=0;mode<=3;++mode) {
        fx_z63_font_init(&fs); assets=startup.shutdown_epoch=0;
        fx_z63_font_stage_asset(&state,&pkg);
        assert(!fs.font.font_active && assets==1 && !opens);
        if (mode) {
            assert(!allocations && !fs.font.autoload_handle && fs.font.last_error!=FX_OK);
            fx_z63_font_autoload(&state);
            assert(!opens && !fs.font.font_active);
            continue;
        }
        fx_z63_font_autoload(&state);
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
            if (!mode) assert(reads==9);
            fx_z63_font_detach(&state); fs.font.autoload_done=0;
            memset(&fs.boot_log,0,sizeof(fs.boot_log));
            fx_z63_font_autoload(&state);
            assert(fs.font.font_active && opens==1 && fs.boot_log.font_cached);
            fx_z63_font_detach(&state); fx_port_release(fs.font.blocks[0].raw);
        } else {
            assert(!allocations && !fs.font.font_active && fs.font.last_error!=FX_OK);
            if (mode==2 || mode==3) assert(reads==1);
        }
    }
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
                            'src/memory.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=10)
