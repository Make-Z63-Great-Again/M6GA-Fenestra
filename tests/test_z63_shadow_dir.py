"""A missing or unreadable entry must never be mistaken for an empty directory."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ShadowDir(unittest.TestCase):
    def test_boot_card_eject_stops_once_and_blocks_stale_io(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / 'media.exe'
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc/platform/common', '-Isrc/platform/z63_c201',
                            'src/memory.c', 'src/startup.c',
                            'src/startup_service.c', 'src/startup_files.c', '-x', 'c', '-', '-o', exe],
                           cwd=ROOT, input=MEDIA, text=True, check=True)
            subprocess.run([exe], check=True)

    def test_empty_only_after_clean_end(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / 'dir.exe'
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc/platform/common', '-x', 'c', '-', '-o', exe],
                           cwd=ROOT, input=DRIVER, text=True, check=True)
            subprocess.run([exe], check=True)


MEDIA = r'''
#include <assert.h>
#include <string.h>
#define FX_Z63_SHUTDOWN_CLEANUP 1
#include "port_media.h"
#include "port_card_dma.h"
_Atomic uint32_t fx_port_media_lost, fx_port_media_epoch[2];
_Atomic uint32_t fx_port_format_state;
char fx_port_media_drive;
#include "z63_c201_addrs.h"
#undef Z63_C201_FILE_RESULT
#undef Z63_C201_FILE_TRANSLATE
static uint32_t request_result, calls, expected_loss;
static uint64_t translate(uint64_t drive) {
    ++calls;
    assert(fx_port_media_removed() == expected_loss);
    return drive + UINT64_C(0x100000000);
}
#define Z63_C201_FILE_RESULT ((uintptr_t)&request_result)
#define Z63_C201_FILE_TRANSLATE ((uintptr_t)translate)
#include "z63_media.c"
static int mounted, failed, probes, reads;
static unsigned delays, cancel;
int fx_card_port_stopping(void) { return fx_port_media_removed() || cancel; }
static FxResult settle(uint32_t ticks) {
    assert(ticks == 5);
    if (++delays == 3) fx_port_format_state = 0;
    return FX_OK;
}
FxCardMountState fx_card_port_boot_status(void) {
    ++probes; return failed ? FX_CARD_MOUNT_FAILED : mounted ? FX_CARD_MOUNT_READY : FX_CARD_MOUNT_PENDING;
}
static FxStartupService s;
static unsigned stops;
static FxResult stop(void *ctx, uint32_t epoch) {
    assert(fx_sd_same_active(&s.shutdown_epoch, epoch));
    return ++stops < 3 ? FX_BUSY : FX_OK;
}
static uint32_t read_chunk(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    ++reads; *done = n; fx_port_latch_loss(&s); return 0;
}
int main(void) {
    uint32_t msg[11] = {0};
    const uint32_t errors[] = {0x80005010u, 0x80005011u, -0x332u, -0x333u, 0, 0x80005013u, 0x90000002u};
    const char drives[] = {'A','B','a','b',0,'P'};
    for (unsigned boot = 0; boot < 2; ++boot) {
        fx_port_media_drive = 'A' + boot;
        for (unsigned slot = 0; slot <= 2; ++slot) {
            msg[10] = slot;
            for (unsigned e = 8; e <= 29; ++e) {
                unsigned a = fx_port_drive_epoch('A'), b = fx_port_drive_epoch('B');
                unsigned loss = e == 24 || e == 26 || e == 27 || e == 28;
                assert(fx_port_loss_event(msg,e) == (slot==boot && (e==24 || e==26 || e==27 || e==28)));
                assert(fx_port_drive_epoch('a') == a + (loss && slot == 0));
                assert(fx_port_drive_epoch('b') == b + (loss && slot == 1));
            }
            /* Safe Format's own unmount-complete (27) is ignored only inside the
             * format window; eject (24) and errors (26/28) still latch loss. */
            msg[10]=boot; fx_port_format_state=FX_PORT_FORMAT_ACTIVE;
            assert(!fx_port_loss_event(msg,27) && fx_port_loss_event(msg,24) && fx_port_loss_event(msg,26) && fx_port_loss_event(msg,28));
            fx_port_format_state=FX_PORT_FORMAT_SETTLE;
            assert(!fx_port_loss_event(msg,27) && fx_port_loss_event(msg,24));
            fx_port_format_state=0;
            assert(fx_port_loss_event(msg,27));
            msg[10]=boot;
        }
        for (unsigned i = 0; i < sizeof(errors)/sizeof(errors[0]); ++i) {
            request_result = errors[i];
            for (unsigned j = 0; j < sizeof(drives); ++j) {
                fx_port_media_lost = calls = 0;
                expected_loss = i < 4 && (j == boot || j == boot + 2);
                unsigned before = fx_port_drive_epoch(drives[j]);
                assert(fx_z63_media_error_gate(drives[j]) == UINT64_C(0x100000000) + drives[j]);
                assert(fx_port_drive_epoch(drives[j]) == before + (i < 4 && j < 4));
                assert(calls == 1 && !probes);
            }
        }
    }
    assert(!fx_port_loss_event(NULL,24));
    request_result = 0x80005010u; expected_loss = 1;
    fx_z63_media_error_gate('B');
    request_result = 0; fx_z63_media_error_gate('A');
    assert(fx_port_media_removed() && !fx_startup_service_shutting_down(&s));
    assert(fx_port_latch_loss(&s) && fx_startup_service_shutting_down(&s));
    assert(!fx_port_loader_ready(&s,1) && !probes);
    memset(&s,0,sizeof(s)); fx_port_media_lost=0;
    assert(!fx_port_loader_ready(&s,0) && !fx_port_media_removed());
    mounted=1; assert(fx_port_loader_ready(&s,0) && probes==2);
    mounted=0; fx_port_format_state=FX_PORT_FORMAT_ACTIVE;
    cancel=1; assert(fx_port_wait_format(settle)==FX_INTERRUPTED && !delays);
    cancel=0; assert(fx_port_wait_format(settle)==FX_OK && delays==3);
    fx_port_format_state=FX_PORT_FORMAT_ACTIVE;
    assert(fx_port_wait_format(settle)==FX_TIMEOUT && delays==2003);
    assert(!fx_port_loader_ready(&s,1) && probes==2 && !fx_port_media_removed());
    msg[10]=1; assert(fx_port_loss_event(msg,24) && fx_port_loss_event(msg,26));
    fx_port_format_state=FX_PORT_FORMAT_SETTLE;
    assert(!fx_port_loader_ready(&s,1) && !fx_port_media_removed());
    mounted=1; assert(fx_port_loader_ready(&s,0) && !fx_port_format_state);
    mounted=0; fx_port_format_state=2;
    assert(!fx_port_loader_ready(&s,1) && !fx_port_media_removed() && fx_port_format_state==1);
    assert(!fx_port_loader_ready(&s,0) && fx_port_media_removed());
    assert(!fx_port_loader_ready(&s,0) && fx_port_media_removed());
    unsigned epoch=s.shutdown_epoch, before=probes;
    mounted=1; assert(!fx_port_loader_ready(&s,1) && probes==before);
    assert(!fx_port_latch_loss(&s) && fx_startup_service_begin_shutdown(&s)==epoch);
    s.backend.stop = stop;
    for (unsigned i=0; i<5; ++i) fx_startup_service_tick(&s);
    assert(stops==3 && fx_startup_service_shutdown_completed(&s,epoch));
    fx_port_media_lost=0; assert(!fx_port_loader_ready(&s,1) && !fx_port_media_removed());
    memset(&s,0,sizeof(s)); failed=1; mounted=0;
    assert(!fx_port_loader_ready(&s,0) && fx_port_media_removed());
    memset(&s,0,sizeof(s)); fx_port_media_lost=0;
    uint8_t dst[1024], bounce[512] __attribute__((aligned(512))); uint32_t done=0;
    assert(fx_port_card_read_bounced_buf(read_chunk,1,dst,sizeof(dst),&done,bounce,sizeof(bounce)));
    assert(reads==1 && fx_startup_service_shutting_down(&s));
}
'''


DRIVER = r'''
#include <assert.h>
#include <string.h>
#include <stdint.h>
static uint32_t close_dir(int32_t fd);
#define FX_PORT_SHIM_TEST 1
#define FX_PORT_CARD_DIR_CLOSE close_dir
#include "port_nvm_dir.h"
static int mode, reads, closes;
int fx_card_port_boot_aborted(void) { return mode == 6 && reads; }
uint32_t fx_port_shim_test_dir_open(const char *path, int32_t *fd) {
    assert(!strcmp(path, "B:\\FENESTRA\\NVM\\236BBD"));
    *fd = 7;
    return mode == 3;
}
uint32_t fx_port_shim_test_dir_next(int32_t fd, void *data) {
    assert(fd == 7); ++reads;
    if (mode == 4) return 1;
    if (mode == 0 || reads > 2) return 0x80000030u;
    if (mode == 7) return 0;
    strcpy(data, mode == 2 ? "B_0D.0" : reads == 1 ? "." : "..");
    return 0;
}
static uint32_t close_dir(int32_t fd) { assert(fd == 7); ++closes; return mode == 5; }
int main(void) {
    const FxResult expected[] = {FX_EMPTY, FX_EMPTY, FX_OK, FX_IO, FX_IO, FX_CLOSE, FX_INTERRUPTED, FX_OK};
    for (mode = 0; mode < 8; ++mode) {
        reads = closes = 0;
        assert(fx_port_shadow_dir('B', "236BBD", NULL) == expected[mode]);
        assert(closes == (mode != 3));
    }
}
'''
