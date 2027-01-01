"""Check the real selector trace and deferred reports with an in-memory sink."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / 'src/platform/z63_c201'
MS = PORT / 'module_services'
DRIVER = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { unsigned warm_count, loader_start; } FxPortState;
typedef struct { unsigned n; char data[8192]; } Text;
static unsigned now_ms, recording, blocked, ready = 1, failed, writes, race;
static char written[8192], path[32];
static void put(Text *t, const char *v) { t->n += sprintf(t->data+t->n,"%s",v); }
static void field(Text *t, const char *k, unsigned n) { t->n += sprintf(t->data+t->n,"%s%u",k,n); }
static int save(FxPortState *s, const char *n, Text *t) {
    assert(s && ready && !recording && !blocked);
    ++writes; strcpy(path,n); strcpy(written,t->data); return !failed;
}
#define fx_load_ticks_now() now_ms
#define fx_load_frq_hz() 1000
#define ms(x,y) (x)
#define power_status_refuses(f) blocked
#define live(s) ready
extern uint32_t fx_z63_recording_phase(void);
#pragma weak fx_z63_recording_phase
#include "burst_report.h"
uint32_t fx_z63_recording_phase(void) {
    if (race && ++race == 3) fx_z63_burst_diag(97, 1, 0, 0);
    return recording;
}
static void tick(unsigned now) {
    FxPortState s = {1, 1500}; now_ms = now; fx_z63_burst_log_tick(&s);
}
int main(void) {
    tick(3000);
    for (unsigned i=0;i<400;i++) {
        fx_z63_burst_diag(50, 3, i >= 380, 0); tick(3100+i*10);
    }
    fx_z63_burst_diag(2, 2, 0, 1);
    fx_z63_burst_diag(42, 1, 0, 2);
    tick(7100); tick(9599);
    recording = 1; tick(9600); recording = 0;
    ready = 0; tick(9700); ready = 1;
    blocked = 1; tick(9800); blocked = 0;
    assert(writes == 0);
    tick(9900); tick(13000);
    assert(writes == 1 && !strcmp(path,"BURSTA.TXT"));
    assert(strstr(written,"candidates=400 throttles=20 stop_events=2 min_available=2"));
    assert(strstr(written,"first_reason=1 first_at=400 first_available=2 first_inflight=2"));
    assert(strstr(written,"last_available=42 last_inflight=1\r\nEND\r\n"));
    fx_z63_burst_diag(96, 1, 0, 0); tick(14000); race=1; tick(17000); race=0;
    assert(writes == 1);
    tick(18000); failed=1;
    tick(21000); tick(21100); tick(24000); tick(27000); tick(30000);
    assert(writes == 4);
    failed=0; fx_z63_burst_diag(83, 2, 1, 0); tick(31000); tick(34000);
    assert(writes == 5 && !strcmp(path,"BURSTB.TXT"));
    assert(strstr(written,"candidates=403 throttles=21 stop_events=2 min_available=2"));
    return 0;
}
'''

class BurstReport(unittest.TestCase):
    def test_idle_snapshot(self):
        with tempfile.TemporaryDirectory() as tmp:
            c, exe = Path(tmp)/'report.c', Path(tmp)/'report'
            c.write_text(DRIVER, encoding='utf-8')
            gc = '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections'
            subprocess.run([shutil.which('clang') or 'clang', '-std=c11', '-O2',
                            '-ffunction-sections', gc, '-I', ROOT/'include', '-I', PORT,
                            '-I', MS, '-I', MS/'port_abi', c, MS/'raw_precapture_ops.c',
                            '-o', exe], check=True)
            subprocess.run([exe], check=True, timeout=10)
