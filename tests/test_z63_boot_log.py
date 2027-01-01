"""Exercise the loader's deferred boot reports with an in-memory card backend."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tests.test_z63_milestone2_host import STUB_PROFILE

ROOT = Path(__file__).resolve().parents[1]
DRIVER = r'''
#include <assert.h>
#include <string.h>
#include "z63_features.h"
#include "card_port_timing.h"
#include "fenestra_core_port.h"
_Atomic uint32_t fx_port_media_lost;
static FxZ63InstallTiming early = {2000, 2020, 2100, 2160, 2200};
static unsigned reads, unavailable;
#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
char fx_core_boot_drive(void) { return 'B'; }
uint32_t fx_core_loader_version(void) { return FX_LOADER_VERSION_PACK(0,1,7,0); }
#endif
#ifdef FX_CORE_BOOT_TIMING
int fx_core_boot_timing(FxCoreBootTiming *out) {
    *out = (FxCoreBootTiming){.entry=1200, .to_install=800, .file=660, .before_open=10,
        .open=600, .read=34, .read_max=18, .close=4, .read_calls=3, .file_bytes=120000,
        .port_crc32=42, .validate=80, .memory=36, .protect=20, .image_bytes=300000};
    return !unavailable;
}
#endif
const FxZ63InstallTiming *fx_z63_install_timing(uint64_t start) {
    assert(start == 2400); ++reads; return unavailable ? 0 : &early;
}
#define fx_load_frq_hz() 2000u
#define fx_load_ticks_now() 3000u
/* macOS arm64 runs the host fixture in EL0, without translation registers. */
#if defined(__APPLE__) && defined(__aarch64__)
#include "fenestra_translation.h"
#define FENESTRA_NATIVE_TRANSLATION_IMPL_H
static inline uint64_t fx_translation_probe(uint64_t va, uint64_t kind) {
    (void)va; (void)kind; return 1u;
}
#endif
#include "z63_boot_log.c"
static FxPortState state;
static FxZ63FeatureState fs;
static FxStartupService startup;
static FxLoadTiming timing = {.bootpkg_bytes = 146748u, .modules_accepted = 7u};
static unsigned ready, aborting, opens[3], closes;
static char logs[3][8192];
int fx_z63_app_ready(void) { return ready; }
int fx_card_port_boot_aborted(void) { return aborting; }
int fx_card_port_card_mounted(void) { return 1; }
FxStartupService *fx_port_core_startup(FxPortState *s) { return &startup; }
FxLoadTiming *fx_port_core_load_timing(FxPortState *s) { return &timing; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { return FX_PORT_WORKER_FAULT; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { return FX_BUDGET; }
uint32_t fx_resident_phase(const FxResident *r) { return 0; }
FxResult fx_resident_error(const FxResident *r) { return FX_OK; }
uint32_t test_card_unlink(const char *p) { assert(ready && !aborting); return 0; }
int32_t test_card_open(const char *p, uint32_t flags, uint32_t attr) {
    assert(ready && !aborting && flags == 0x302u && attr == 0x20u);
    assert(!strcmp(p + 1, ":\\FENESTRA\\LOADTIME.TXT") || !strcmp(p + 1, ":\\FENESTRA\\BOOTDIAG.TXT") ||
           !strcmp(p + 1, ":\\FENESTRA\\BOOTREC.TXT"));
    int fd = strstr(p,"LOADTIME") ? 0 : strstr(p,"BOOTREC") ? 1 : 2;
    ++opens[fd]; return fd;
}
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x) {
    assert(n < 8192u); memcpy(logs[fd],buf,n); logs[fd][n]=0;
    *done = fd == 1 && opens[fd] == 1 ? n-1 : n;
    return 0;
}
uint32_t test_card_close(int32_t fd) { ++closes; return 0; }
static void tick(void) {
    for (int i=0;i<32;++i) {
        unsigned before=closes;
        fx_z63_boot_log_tick(&state, &fs);
        assert(closes-before<=1);
    }
}
int main(void) {
    _Atomic(FxPortModuleWorker *) workers[] = {(void *)1}; FxResident *residents[] = {0};
    state.workers=workers; state.residents=residents; state.modules=1;
    state.loader_start=2400; state.load_start=2600; state.load_finish=2800;
    state.boot_timing.loader_enter=2420; state.boot_timing.loader_card_ready=2450;
    fs.boot_log.gate_ticks=50;
    fs.boot_log.root_scan=(FxZ63RootScan){.ticks=32,.reads=2,.sectors=33,.hits=30,.capacity=256,.io_ticks=24,.views=23};
    fs.boot_log.gate_open=38; state.boot_timing.package_open=14; state.boot_timing.nvm_open=12;
    state.boot_timing.slot_open[0]=8; state.boot_timing.slot_open[1]=34;
    state.boot_timing.slot_ticks[0]=20; state.boot_timing.slot_reads[0]=1;
    state.boot_timing.slot_ticks[1]=40; state.boot_timing.slot_reads[1]=2;
    state.guard_ticks=24; state.boot_timing.nvm_scan_ticks=18;
    timing.io_ticks=34; fs.boot_log.font_read=8;
    state.static_gates=1; state.wlm_reads=13; state.wlm_seeks=10;
    state.boot_timing.preload_bytes=123456; state.boot_timing.preload_read=24;
    state.boot_timing.preload_seek=4; state.boot_timing.preload_close=6;
    strcpy(state.boot_rows[0].id,"fixture"); fs.boot_log.register_error[0]=FX_STATE;
    tick(); state.boot_settled=1; tick(); ready=1; aborting=1; tick(); assert(!closes);
    aborting=0; tick(); assert(closes==3 && fs.boot_log.written==5);
    tick(); tick(); assert(closes==4 && fs.boot_log.written==7);
    assert(strstr(logs[0],"source=BOOTPKG.BIN") && strstr(logs[0],"bootpkg_bytes=146748"));
    assert(strstr(logs[0],"loader_start_uptime_ms=") && strstr(logs[0]," worker_start_ms="));
#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
    assert(strstr(logs[0],"boot_drive=B loader=v0.1.7 loader_crc32=unavailable"));
#endif
#ifdef FX_CORE_BOOT_TIMING
    assert(strstr(logs[0],"core_entry_uptime_ms=600 core_to_install_ms=400"));
    assert(strstr(logs[0],"core_port_open_ms=300 core_port_read_ms=17 core_port_read_max_ms=9"));
    assert(strstr(logs[0],"core_port_read_calls=3 core_port_bytes=120000 port_crc32=42"));
    assert(strstr(logs[0],"core_port_file_other_ms=6"));
    assert(strstr(logs[0],"core_port_validate_ms=40 core_port_memory_ms=18"));
#else
    assert(strstr(logs[0],"core_port_timing=unavailable"));
#endif
    assert(!strstr(logs[1],"core_entry_") && !strstr(logs[2],"core_entry_"));
    assert(strstr(logs[0],"\r\npre_task_ms=10 pre_card_ready_ms=15 pre_gate_ms=25 "
                         "pre_slot0_ms=10 pre_slot0_attempts=1 pre_slot1_ms=20 "
                         "pre_slot1_attempts=2 pre_other_ms=20\r\n"));
    assert(strstr(logs[0],"gate_open_ms=19 slot0_open_ms=4 slot1_open_ms=17 pkg_open_ms=7 nvm_dir_open_ms=6"));
    assert(strstr(logs[0],"gate_parent_ms=16 gate_other_open_ms=3 root_reads=2 root_sectors=33 root_hits=30"));
    assert(strstr(logs[0],"root_window_sectors=256 root_io_ms=12 root_other_ms=4 root_views=23"));
    assert(strstr(logs[0],"load_finish_after_loader_ms=200 report_after_load_ms=100"));
    assert(strstr(logs[0],"nvm_guard_ms=12 replay_pairs=0 finish_ms=0"));
    assert(strstr(logs[0],"nvm_dir_scan_ms=9 nvm_other_ms=3"));
    assert(strstr(logs[0]," read_ms=17 preflight_ms="));
    assert(strstr(logs[0]," font_read_ms=4 close_ms="));
    assert(strstr(logs[0]," wlm_reads=13 wlm_seeks=10"));
    assert(strstr(logs[0],"preload_bytes=123456 preload_seek_ms=2 preload_read_ms=12 preload_close_ms=3"));
    assert(strstr(logs[0],"font_opens=0 reads=0 bytes=0 cached=0") && strstr(logs[0]," publish_ms="));
    assert(!strstr(strstr(logs[0],"font_opens=")," read_ms="));
    assert(strstr(logs[0],"\r\ninstall_uptime_ms=1000 pre_claim_ms=10 claim_ms=40 routes_ms=30 "
                         "attach_uptime_ms=1100 attach_to_loader_ms=100\r\nreport_after_loader_ms=300"));
    assert(reads==1 && !strstr(logs[1],"install_uptime") && !strstr(logs[2],"install_uptime"));
    assert(strstr(logs[1],"fixture") && strstr(logs[1],"rc=4/budget") && strstr(logs[1],"menu=2/state"));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.warm_count=1; state.static_gates=0; state.bootpkg_result=FX_EMPTY;
    tick(); assert(closes==7 && strstr(logs[2],"warm cycle=1") && strstr(logs[2],"source=directory"));
    assert(reads==1 && strstr(logs[0],"\r\nearly=warm\r\n") && !strstr(logs[0],"claim_ms="));
    assert(strstr(logs[0],"core_port_timing=warm") && !strstr(logs[0],"core_entry_"));
    state.guard_ticks=0; state.boot_timing.slot_ticks[0]=300;
    state.warm_count=0; unavailable=1;
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.bootpkg_result=FX_CLOSE;
    tick(); assert(strstr(logs[0],"source=aborted package_rc=11/close"));
    assert(strstr(logs[0],"\r\nearly=unavailable\r\n") && !strstr(logs[0],"attach_to_loader_ms="));
    assert(strstr(logs[0],"core_port_timing=unavailable") && !strstr(logs[0],"core_port_open_ms="));
    assert(strstr(logs[0]," pre_other_ms=0\r\n") && strstr(logs[0]," nvm_other_ms=0\r\n"));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.static_gates=1; state.bootpkg_result=FX_INTEGRITY;
    tick(); assert(strstr(logs[0],"source=aborted package_rc=10/integrity"));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.load_start=0; startup.config_error=FX_INTEGRITY;
    tick(); assert(strstr(logs[2],"source=not_started") && strstr(logs[2],"config_rc=10/integrity"));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); startup.config_error=0;
    tick(); assert(strstr(logs[2],"source=disabled"));
    assert(!strstr(logs[0],"load_finish_after_loader_ms="));
}
'''


class BootLogTests(unittest.TestCase):
    def test_ready_retry_and_warm_resume(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as temp:
            d = Path(temp)
            (d / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf8')
            (d / 'case.c').write_text(DRIVER, encoding='ascii')
            exe = d / 'case.exe'
            dynamic = ['-DFX_CORE_PORT_DYNAMIC_DRIVE=1']
            for flags in ([], dynamic, [*dynamic, '-DFX_CORE_BOOT_TIMING=1']):
                with self.subTest(flags=flags):
                    subprocess.run([cc, '-std=c11', *flags, f'-I{d}', '-I.', '-Iinclude', '-Isrc',
                                    '-Isrc/platform/common', '-Isrc/platform/z63_c201', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                                    str(d / 'case.c'), 'src/memory.c', 'src/card_payload.c', '-o', str(exe)],
                                   cwd=ROOT, check=True, timeout=60)
                    subprocess.run([exe], check=True, timeout=10)
