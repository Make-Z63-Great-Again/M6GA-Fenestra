"""Exercise shutdown handoff and successive warm cancels in host memory only."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ResumeChainTests(unittest.TestCase):
    def test_drain_and_resume(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        # Isolate the actual C paths from native page-table and task assembly.
        undo = (ROOT / 'src/platform/z63_c201/z63_page_undo.c').read_text(encoding='utf-8')
        install = (ROOT / 'src/card_port_install.c').read_text(encoding='utf-8')
        lifecycle = (ROOT / 'src/platform/common/port_lifecycle.c').read_text(encoding='utf-8')

        def section(source, first, last=None):
            start = source.index(first)
            end = source.index(last, start) if last else start
            return source[start:source.index('\n}', end) + 2]

        parts = [
            section(undo, 'int fx_z63_app_ready(', 'uint32_t fx_z63_loader_exited('),
            section(undo, 'static void z63_keep_loader_out('),
            section(undo, 'void fx_card_port_quiesce('),
            section(install, 'static _Atomic uint32_t g_shutdown_aborted', 'void fx_card_port_cancel_shutdown('),
            section(lifecycle, 'static int shutdown_clean('),
            section(lifecycle, 'static int loader_drain('),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'chain.c'
            exe = src.with_suffix('.exe')
            src.write_text(CASE.replace('/* production */', '\n'.join(parts)), encoding='utf-8')
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc', '-Isrc/platform/z63_c201',
                            str(src), '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            for case in ('forward', 'stuck', 'late', 'failed', 'attach-busy', 'stop-busy', 'not-ready', 'loss'):
                with self.subTest(case=case):
                    subprocess.run([exe, case], check=True, timeout=10)


CASE = r'''
#include <assert.h>
#include <string.h>
#define FX_Z63_SHUTDOWN_CLEANUP 1
#include "platform/common/port_media.h"
static _Atomic uint32_t ctrl[32], s_loader_exited, fx_card_port_phase;
_Atomic uint32_t fx_port_media_lost, fx_port_format_state;
char fx_port_media_drive = 'B';
#define FX_BOOT_CONTROL_ADDRESS ((uintptr_t)ctrl)
#include "card_boot_native.h"
#define PHASE_R ctrl
#define GATE_W(alias) ((_Atomic uint32_t *)((alias) + 4u))
#define FX_ACTIVE_ALIAS() fx_card_boot_active_alias()
#define FX_TRANSLATE_EL1_READ 0
#define ROUTE_COUNT 1u
static uint32_t sysc[16], veneers[6];
#define Z63_C201_SYSC_STATE ((uintptr_t)sysc)
static uintptr_t s_veneer_base;
static struct { uintptr_t ctrl_alias; int armed; } k_undo;
static FxStartupService startup;
static uint32_t epoch, polls, ready_at, installs, resets, mounted, forwarded;
static int error, idle, eject, stop_busy;
static unsigned drain_steps, late_steps;
typedef struct { int workers_stopped; } FxPortState;
typedef struct { void (*on_shutdown_begin)(FxPortState *, uint32_t); } Hooks;
typedef struct { const Hooks *features; } FxPortHal;
static int fx_card_port_wait_attach_idle(uint32_t ms) { return idle; }
static int fx_port_menu_uninstall(FxPortState *s) { return 1; }
static FxResult fx_port_task_delay_ticks(uint32_t ticks) {
    assert(stop_busy && !s_loader_exited);
    if (fx_sd_cleanup_open(&startup.shutdown_epoch, epoch)) {
        assert(ticks == 5);
        ++drain_steps;
    } else assert(ticks == 50);
    return FX_OK;
}
static FxResult busy_stop(void *ctx, uint32_t ep) {
    assert(stop_busy && ep == epoch && !fx_sd_cleanup_open(&startup.shutdown_epoch, ep));
    ++late_steps;
    return FX_BUSY;
}
uintptr_t fx_card_boot_active_alias(void) { return (uintptr_t)ctrl; }
int fx_card_boot_alias_live(uintptr_t p, uintptr_t a) { return p == a; }
FxResult fx_card_boot_ensure_alias(uintptr_t p, uintptr_t a) { return p == a ? FX_OK : FX_IO; }
static uint64_t z63_probe(uintptr_t p, unsigned f) { return 0; }
static void fx_card_port_uninstall(int safe);
int fx_z63_wait_resume(void);
/* production */
#include "z63_hot_resume.h"

static uint32_t msg[11], expected_sync;
static uint64_t original(void *ptr, uint32_t sync) {
    assert(ptr == msg && sync == expected_sync);
    ++forwarded;
    return UINT64_C(0x1234567800000000) | msg[8];
}
static void send_event(uint32_t event, uint32_t sync) {
    uint32_t before = forwarded, step = polls;
    msg[8] = event;
    expected_sync = sync;
    assert(fx_z63_off_dispatch(msg, sync, original) == (UINT64_C(0x1234567800000000) | event));
    assert(forwarded == before + 1 && polls == step && startup.shutdown_epoch == epoch);
    assert(ctrl[1] & FX_BOOT_GATE_ABORT);
}
void fx_startup_service_tick(FxStartupService *s) {
    assert(s == &startup && fx_sd_cleanup_open(&s->shutdown_epoch, epoch));
    assert(!fx_card_port_phase && ctrl[0] == 3 && !fx_z63_loader_exited());
    if (!forwarded) {
        send_event(12, 1);
        send_event(9, 0);
    }
    if (stop_busy) return;
    if (eject) {
        msg[10] = 1;
        send_event(24, 0);
    }
    s->error = error;
    s->shutdown_done_epoch = fx_sd_gen(epoch);
}
static void fx_card_port_uninstall(int safe) {
    assert(!fx_sd_cleanup_open(&startup.shutdown_epoch, epoch));
    assert(safe == (idle && !error && !stop_busy));
    if (safe) { k_undo.armed = 0; ctrl[1] &= ~FX_BOOT_GATE_COMMITTED; }
}
uint64_t fx_card_boot_clock_ms(void *ctx) { return 50u * polls; }
FxResult fx_card_boot_wait_ms(void *ctx, uint32_t ms) {
    assert(ms == 50 && fx_z63_app_ready() && fx_z63_loader_exited());
    assert(!k_undo.armed && !fx_card_port_phase && fx_sd_same_active(&startup.shutdown_epoch, epoch));
    ++polls;
    sysc[0] = polls < ready_at ? 2u : polls == ready_at ? 3u : 1u;
    return FX_OK;
}
int fx_card_port_card_mounted(void) {
    assert(fx_z63_app_ready() && sysc[0] == 1u);
    ++mounted;
    return 1;
}
int fx_z63_resume(void) {
    /* Retain the real epoch and abort handoff. Feature reinitialization is stubbed. */
    assert(polls == ready_at + 3 && resets == 0);
    ++resets;
    assert(fx_startup_service_cancel_shutdown(&startup));
    fx_z63_set_loader_exited(0);
    fx_card_port_cancel_shutdown();
    return 1;
}
FxResult fx_card_port_install(const FxCardPayloadBoot *b) {
    assert(!fx_startup_service_shutting_down(&startup) && !fx_z63_loader_exited());
    assert(!(ctrl[1] & FX_BOOT_GATE_ABORT) && ctrl[0] == 3 && installs == 0);
    ++installs;
    assert(b->copy(0, veneers, sizeof(veneers)) == FX_OK);
    ctrl[1] |= FX_BOOT_GATE_COMMITTED;
    k_undo.armed = 1;
    fx_card_port_phase = 1;
    return FX_OK;
}
static int cycle(uint32_t transition) {
    FxPortState port = {0};
    const Hooks hooks = {0};
    const FxPortHal hal = {&hooks};
    ready_at = transition;
    polls = installs = resets = mounted = forwarded = 0;
    epoch = fx_startup_service_begin_shutdown(&startup);
    fx_card_port_notify_shutdown();
    fx_card_port_quiesce();
    int ok = loader_drain(&port, &startup, &hal);
    assert(forwarded == 2u + eject && fx_z63_loader_exited() == !ok);
    assert(installs == ok && resets == ok && fx_card_port_phase == ok);
    assert(ctrl[0] == (ok ? 4 : 3) && fx_startup_service_shutting_down(&startup) == !ok);
    if (!ok) assert(ctrl[1] & FX_BOOT_GATE_ABORT);
    return ok;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    s_veneer_base = (uintptr_t)veneers;
    k_undo.ctrl_alias = (uintptr_t)ctrl;
    k_undo.armed = fx_card_port_phase = idle = 1;
    ctrl[0] = 4;
    ctrl[1] = (1u << 13) | FX_BOOT_GATE_COMMITTED;
    if (!strcmp(argv[1], "forward")) {
        /* Test each callback in isolation. The host does not schedule stock events. */
        epoch = fx_startup_service_begin_shutdown(&startup);
        fx_card_port_notify_shutdown();
        fx_card_port_quiesce();
        send_event(12, 1);
        send_event(9, 0);
        send_event(13, 1);
        send_event(16, 0);
        send_event(64, 1);
        assert(forwarded == 5 && !resets && !installs && !mounted);
        return 0;
    }
    assert(cycle(2) && polls == 5);
    uint32_t first = epoch;
    assert(cycle(1196) && polls == 1199 && epoch != first);
    if (!strcmp(argv[1], "stuck")) assert(!cycle(1201) && polls == 1200 && !mounted);
    else if (!strcmp(argv[1], "late")) assert(!cycle(1197) && polls == 1200 && mounted == 2);
    else {
        error = !strcmp(argv[1], "failed") ? FX_TIMEOUT : FX_OK;
        idle = strcmp(argv[1], "attach-busy") != 0;
        stop_busy = !strcmp(argv[1], "stop-busy");
        startup.backend.stop = busy_stop;
        eject = !strcmp(argv[1], "loss");
        if (!strcmp(argv[1], "not-ready")) ctrl[1] &= ~(1u << 13);
        assert(!cycle(2) && !polls && !mounted);
        if (stop_busy) assert(drain_steps == 280 && late_steps == 1200);
    }
    return 0;
}
'''
