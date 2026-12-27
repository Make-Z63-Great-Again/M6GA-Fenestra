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
_Atomic uint32_t fx_port_media_lost;
static FxZ63InstallTiming early = {2000, 2020, 2100, 2160, 2200};
static unsigned reads, unavailable;
static uint32_t loader_version;
uint32_t fx_core_loader_version(void) { return loader_version; }
char fx_core_boot_drive(void) { return 'A'; }
const FxZ63InstallTiming *fx_z63_install_timing(uint64_t start) {
    assert(start == 2400); ++reads; return unavailable ? 0 : &early;
}
#define fx_load_frq_hz() 2000u
#define fx_load_ticks_now() 3000u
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
    FxPortModuleWorker *workers[] = {(void *)1}; FxResident *residents[] = {0};
    state.workers=workers; state.residents=residents; state.modules=1;
    state.loader_start=2400; state.load_start=2600; state.load_finish=2800;
    state.loader_enter=2420; state.loader_card_ready=2450;
    fs.boot_log.gate_ticks=50;
    state.startup_slot_ticks[0]=20; state.startup_slot_reads[0]=1;
    state.startup_slot_ticks[1]=40; state.startup_slot_reads[1]=2;
    timing.discover_ticks=20;
    state.guard_ticks=24; state.package_timing.nvm_scan=18;
    state.package_timing.open=10; state.package_timing.open_calls=1;
    state.package_timing.read=30; state.package_timing.read_calls=3;
    state.package_timing.close=14; state.package_timing.close_calls=1;
    state.package_timing.dispatch=40; state.package_timing.module_dispatch[0]=40;
    state.package_timing.asset=50; state.package_timing.finish=16;
    fs.boot_log.gate_open=18; fs.boot_log.gate_read=20; fs.boot_log.gate_close=10;
    strcpy(state.boot_rows[0].id,"fixture"); fs.boot_log.register_error[0]=FX_STATE;
    loader_version = (1u << 24) | (2u << 16) | (3u << 8) | 65u;
    tick(); state.boot_settled=1; tick(); ready=1; aborting=1; tick(); assert(!closes);
    aborting=0; tick(); assert(closes==3 && fs.boot_log.written==5);
    tick(); tick(); assert(closes==4 && fs.boot_log.written==7);
    for (int i=0; i<3; ++i) assert(strstr(logs[i], "versions port=v-test loader=v1.2.3-beta.2 core=unknown core_headers=1.0.0 core_port_abi_required=3"));
    assert(strstr(logs[0],"source=BOOTPKG.BIN") && strstr(logs[0],"bootpkg_bytes=146748"));
    assert(strstr(logs[0],"loader_start_uptime_ms=") && strstr(logs[0]," worker_start_ms="));
    assert(strstr(logs[0],"\r\npre_task_ms=10 pre_card_ready_ms=15 pre_gate_ms=25 "
                         "pre_slot0_ms=10 pre_slot0_attempts=1 pre_slot1_ms=20 "
                         "pre_slot1_attempts=2 pre_other_ms=20\r\n"));
    assert(strstr(logs[0],"font_opens=0 reads=0 bytes=0 cached=0") && strstr(logs[0]," publish_ms="));
    assert(strstr(logs[0],"pkg_open_ms=5 pkg_open_calls=1 pkg_card_read_ms=15 pkg_read_calls=3 "
                         "pkg_close_ms=7 pkg_close_calls=1"));
    assert(strstr(logs[0],"nvm_dir_scan_ms=9 nvm_other_ms=3"));
    assert(strstr(logs[0],"pkg_dispatch_ms=20 pkg_asset_stage_ms=25 pkg_finish_ms=8 pkg_load_other_ms=25"));
    assert(strstr(logs[0],"gate_open_ms=9 gate_read_ms=10 gate_close_ms=5"));
    assert(strstr(logs[0],"\r\ninstall_uptime_ms=1000 pre_claim_ms=10 claim_ms=40 routes_ms=30 "
                         "attach_uptime_ms=1100 attach_to_loader_ms=100\r\nreport_after_loader_ms=300"));
    assert(reads==1 && !strstr(logs[1],"install_uptime") && !strstr(logs[2],"install_uptime"));
    assert(strstr(logs[1],"fixture") && strstr(logs[1],"rc=4/budget") && strstr(logs[1],"menu=2/state"));
    assert(strstr(logs[1],"dispatch_ms=20"));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.warm_count=1; state.bootpkg_result=FX_EMPTY;
    tick(); assert(closes==7 && strstr(logs[2],"warm cycle=1") && strstr(logs[2],"source=directory"));
    assert(!strstr(logs[0],"pkg_load_other_ms=") && !strstr(logs[1],"dispatch_ms="));
    assert(reads==1 && strstr(logs[0],"\r\nearly=warm\r\n") && !strstr(logs[0],"claim_ms="));
    loader_version=0; state.warm_count=0; unavailable=1;
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.bootpkg_result=FX_CLOSE;
    tick(); assert(strstr(logs[0],"source=aborted package_rc=11/close"));
    assert(strstr(logs[0],"loader=unknown"));
    assert(strstr(logs[0],"\r\nearly=unavailable\r\n") && !strstr(logs[0],"attach_to_loader_ms="));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); state.load_start=0; startup.config_error=FX_INTEGRITY;
    tick(); assert(strstr(logs[2],"source=not_started") && strstr(logs[2],"config_rc=10/integrity"));
    memset(&fs.boot_log,0,sizeof(fs.boot_log)); startup.config_error=0;
    tick(); assert(strstr(logs[2],"source=disabled"));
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
            subprocess.run([cc, '-std=c11', f'-I{d}', '-I.', '-Iinclude', '-Isrc', '-Isrc/platform/common',
                            '-Isrc/platform/z63_c201', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                            '-DFX_CORE_PORT_DYNAMIC_DRIVE=1', '-DFX_PORT_VERSION_STR="v-test"', str(d / 'case.c'),
                            'src/memory.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=10)
