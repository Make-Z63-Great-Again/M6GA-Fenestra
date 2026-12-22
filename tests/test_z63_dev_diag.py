"""Host regression for release-mode FX_Z63_DEV_DIAG=0 minimal error record."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r"""
#define _CRT_SECURE_NO_WARNINGS
#include "port.h"
#include "task.h"
#include "card_boot_native.h"
#include "boot_timing.h"
#include "boot_package_cache.h"
#include "log_pipeline.h"
#include "h265_log3g10.h"
#include "r3d_ne.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState g_port;
static FxZ63StartupDiag g_sd;
static FxBootPcRecord g_pc;
static int g_has_pc = 1;
static int g_quiet = 1;
static int g_writes = 0;
static char g_written_path[128];
static char g_written_buf[1024];
static uint32_t g_written_len = 0u;

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
int fx_card_port_boot_aborted(void) { return 0; }
int fx_card_port_card_mounted(void) { return 1; }
int fx_card_port_attachment_ready(void) { return 1; }
int fx_z63_port_media_removed(void) { return 0; }
int fx_z63_port_card_quiet(const FxZ63PortState *s) { (void)s; return g_quiet; }
int fx_card_port_pc_record_get(FxBootPcRecord *out) {
    if (!g_has_pc || !out) return 0;
    *out = g_pc;
    return 1;
}
void fx_z63_startup_diag(FxZ63StartupDiag *out) { *out = g_sd; }
void fx_z63_startup_poll_workers(FxZ63PortState *s) { (void)s; }
void fx_z63_startup_poll_deferred(FxZ63PortState *s) { (void)s; }
uint32_t fx_z63_plugin_result_count(const FxZ63PortState *s) {
    return atomic_load_explicit(&s->plugin_result_count, memory_order_acquire);
}
int fx_z63_plugin_result_get(const FxZ63PortState *s, uint32_t i, FxZ63PluginResult *out) {
    if (!s->plugin_results || i >= fx_z63_plugin_result_count(s)) return 0;
    *out = s->plugin_results[i];
    return 1;
}
void fx_z63_gyro_finish(FxZ63PortState *s) { (void)s; }
FxResult fx_z63_task_create(FxZ63TaskScope *t, void (*fn)(void *), void *ctx,
                            void *stack, uint32_t stack_bytes, uint32_t prio,
                            uint32_t core, uint32_t flags) {
    (void)t; (void)fn; (void)ctx; (void)stack; (void)stack_bytes; (void)prio; (void)core; (void)flags;
    return FX_STATE;
}
FxResult fx_z63_task_resume(FxZ63TaskScope *t) { (void)t; return FX_STATE; }
void fx_z63_movie_trace_tick(FxZ63PortState *s) { (void)s; }
void fx_z63_font_boot_if_attached(FxZ63PortState *s) { (void)s; }
int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *s) { (void)s; return 0; }
int fx_z63_fenestra_gate_persist_pending(FxZ63PortState *s) { (void)s; return 0; }
uint64_t fx_card_boot_clock_ms(void *c) { (void)c; return 20000u; }
FxResult fx_card_boot_wait_ms(void *c, uint32_t ms) { (void)c; (void)ms; return FX_OK; }
void *fx_card_boot_allocate(void *c, uint32_t n) { (void)c; return calloc(1u, n); }
void fx_card_boot_release(void *c, void *p) { (void)c; free(p); }
int32_t fx_card_boot_open(void *c, const char *p, uint32_t m) { (void)c; (void)p; (void)m; return -1; }
uint32_t fx_card_boot_read_native(void *c, int32_t fd, void *b, uint32_t n, uint32_t *a) {
    (void)c; (void)fd; (void)b; (void)n; if (a) *a = 0u; return 0u;
}
uint32_t fx_card_boot_close(void *c, int32_t fd) { (void)c; (void)fd; return 0u; }
int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attr) {
    (void)flags; (void)attr;
    strncpy(g_written_path, path, sizeof(g_written_path) - 1u);
    g_written_len = 0u;
    return 7;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t n, uint32_t *done, void *arg) {
    (void)fd; (void)arg;
    assert(n < sizeof(g_written_buf));
    memcpy(g_written_buf, data, n);
    g_written_buf[n] = '\0';
    g_written_len = n;
    if (done) *done = n;
    ++g_writes;
    return 0u;
}
uint32_t fx_z63_journal_native_remove(const char *path) { (void)path; return 0u; }

int main(void) {
    assert(FX_Z63_DEV_DIAG == 0);
    assert(fx_z63_log_curve_hits(1u) == 0u);
    assert(fx_z63_log_curve_copies(1u) == 0u);
    assert(fx_z63_log_colr_len_hits(1u) == 0u);
    assert(fx_z63_log_colr_payload_writes(1u) == 0u);
    assert(fx_z63_log_pipeline_trace_seq() == 0u);

    FxZ63PluginResult results[2];
    memset(results, 0, sizeof(results));
    strcpy(results[0].name, "rawprec.wlm");
    atomic_init(&results[0].stage, FX_Z63_PLUGIN_ENTERED);
    results[0].result = FX_OK;
    strcpy(results[1].name, "badplug.wlm");
    atomic_init(&results[1].stage, FX_Z63_PLUGIN_CREATE_FAILED);
    results[1].result = FX_BUDGET;

    g_port.plugin_results = results;
    atomic_init(&g_port.plugin_result_count, 2u);
    atomic_init(&g_port.app_ready, 1u);
    atomic_init(&g_port.boot_files_pending, 10u);

    g_pc = (FxBootPcRecord){
        .boot_seq = 5u, .verdict = 2u, .prev_phase = 4u, .prev_stage = 9u, .prev_result = 3u,
        .sd_flags = 1u, .sd_not_restored = 7u,
    };
    g_sd = (FxZ63StartupDiag){
        .window_rc = 0u, .catalog_rc = 0u, .arm_rc = 0u, .start_rc = 0u,
        .entered_count = 1u, .failed_count = 1u, .timed_out = 0u,
        .finished = 1u, .bg_done = 0u,
    };

    /* Must NOT write before bg_done. */
    fx_z63_startup_maintenance(&g_port);
    assert(g_writes == 0);

    /* Must NOT write while card is quiet. */
    g_sd.bg_done = 1u;
    g_quiet = 1;
    fx_z63_startup_maintenance(&g_port);
    assert(g_writes == 0);

    /* Once bg_done && !quiet, writes minimal error record only. */
    g_quiet = 0;
    fx_z63_startup_maintenance(&g_port);
    assert(g_writes == 1 && g_written_len > 0u && g_written_len < 128u);
    assert(strstr(g_written_path, "BOOTREC.TXT") != NULL);
    assert(strstr(g_written_buf, "prev=5:2:4:9:3\r\noff=1:7\r\n") != NULL);
    assert(strstr(g_written_buf, "rc=0:0:0:0 failed=1 to=0\r\n") != NULL);
    assert(strstr(g_written_buf, "badplug.wlm st=1 rc=") != NULL);
    assert(strstr(g_written_buf, "rawprec.wlm") == NULL);
    assert(strstr(g_written_buf, "FENESTRA boot record") == NULL);
    assert(strstr(g_written_buf, "hot_parts=") == NULL);
    assert(atomic_load(&g_port.boot_files_pending) == 0u);
    return 0;
}
"""


class Z63DevDiagTests(unittest.TestCase):
    def test_release_minimal_error_record_and_gating(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(cc, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-devdiag-", dir=build) as tmp:
            folder = Path(tmp)
            (folder / "card_boot_profile.h").write_text(
                '#define FX_BOOT_FIRMWARE_TAG "236BBD"\n'
                '#define FX_BOOT_APP_READY 20u\n'
                '#define FX_BOOT_SHUTDOWN 8u\n',
                encoding="ascii",
            )
            harness = folder / "harness.c"
            harness.write_text(HARNESS, encoding="ascii")
            exe = folder / "harness.exe"
            built = subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-DFX_Z63_DEV_DIAG=0",
                "-I", "include", "-I", "src", "-I", "core/extension_gate",
                "-I", "src/platform/z63_c201", "-I", str(folder),
                "src/platform/z63_c201/startup.c",
                "src/startup_files.c",
                "src/startup.c",
                "src/memory.c",
                str(harness),
                "-o", str(exe),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    unittest.main()
