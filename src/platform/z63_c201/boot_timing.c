#include "boot_timing.h"
#if FX_Z63_DEV_DIAG
#include "boot_package_cache.h"
#include "save_diag.h"
#include "../../card_boot_native.h"

#if !defined(__aarch64__)
__attribute__((weak)) uint64_t fx_card_boot_clock_ms(void *context)
{
    (void)context;
    return 0u;
}
__attribute__((weak)) uint32_t fx_card_boot_close(void *context, int32_t fd)
{
    (void)context;
    (void)fd;
    return 0u;
}
__attribute__((weak)) uint32_t fx_z63_boot_pkg_status(void) { return 0u; }
__attribute__((weak)) uint32_t fx_z63_boot_pkg_bytes(void) { return 0u; }
__attribute__((weak)) uint32_t fx_z63_boot_pkg_peak_bytes(void) { return 0u; }
__attribute__((weak)) void fx_z63_card_io_stats(FxZ63CardIoStats *out)
{
    if (out) { out->file_ops = 0u; out->open_ops = 0u; out->read_ops = 0u; out->close_ops = 0u;
               out->read_bytes = 0u; out->dir_ops = 0u;
               out->open_ms = 0u; out->read_ms = 0u; out->close_ms = 0u; out->dir_ms = 0u; }
}
__attribute__((weak)) int fx_z63_card_io_phase_stats(uint32_t phase, FxZ63CardIoStats *out)
{
    (void)phase;
    if (out) { out->file_ops = 0u; out->open_ops = 0u; out->read_ops = 0u; out->close_ops = 0u;
               out->read_bytes = 0u; out->dir_ops = 0u;
               out->open_ms = 0u; out->read_ms = 0u; out->close_ms = 0u; out->dir_ms = 0u; }
    return 0;
}
__attribute__((weak)) void fx_z63_card_raw_probe_get(uint32_t slot, FxZ63RawProbe *out)
{
    (void)slot;
    if (out) { out->valid = 0u; out->open_ms = 0u; out->read_ms = 0u; out->close_ms = 0u; out->rc = 4u; }
}
__attribute__((weak)) void fx_z63_wt_stats(FxZ63WorkerTimingStats *out)
{
    if (out) {
        out->first_create_ms = 0u; out->last_create_ms = 0u;
        out->first_run_ms = 0u; out->run_delay_max_ms = 0u;
        out->first_load_done_ms = 0u; out->last_load_done_ms = 0u;
        out->first_enter_ms = 0u; out->last_enter_ms = 0u;
        out->open_max_ms = 0u; out->read_max_ms = 0u;
        out->close_max_ms = 0u; out->admit_max_ms = 0u;
    }
}
__attribute__((weak)) void fx_z63_boot_pkg_sync_stats(FxZ63BootPkgSyncStats *out)
{
    if (out) { out->status = 0u; out->writes = 0u; out->bytes = 0u; out->peak_bytes = 0u; }
}
__attribute__((weak)) void fx_z63_card_io_dist(FxZ63CardIoDist *out)
{
    if (out) {
        for (uint32_t i = 0u; i < FX_Z63_IO_HIST_BUCKETS; ++i) out->hist[i] = 0u;
        out->min_ms = 0u; out->max_ms = 0u; out->max_kind = 0u;
        out->first_ms = 0u; out->trace_count = 0u;
    }
}
#endif

static uint32_t s_ms[FX_T_SLOTS];
static uint64_t s_began;
static const char *const k_names[FX_T_SLOTS] = {
    "gate_boot", "font_boot", "journal_activate", "wait_window", "catalog", "workers",
    "settings", "attach_total", "app_gate", "menu_install", "app_total",
    "lut_cfg", "lut_cube", "lut_scan",
    "t_precap", "t_menu", "workers_bg_done",
    "pkg_status", "pkg_bytes", "pkg_peak",
    "card_ops", "card_open_ops", "card_read_ops", "card_close_ops", "card_bytes", "card_dir_ops",
    "card_open_ms", "card_read_ms", "card_close_ms", "card_dir_ms",
    "w_create_span", "w_run_delay", "w_first_run", "w_first_done", "w_last_done",
    "w_first_enter", "w_last_enter", "w_open_max", "w_read_max", "w_close_max",
    "w_admit_max",
    "sync_status", "sync_writes", "sync_bytes", "sync_peak",
};
static volatile int s_bootdiag_enabled;
static uint32_t s_bd_ar;
static uint32_t s_bd_src;
static uint32_t s_bd_tms;
static uint32_t s_bd_diag_step;
static uint32_t s_bd_diag_valid;
__attribute__((weak)) uint64_t fx_z63_worker_load_ms(uint32_t index)
{
    (void)index;
    return 0u;
}
void fx_z63_bootdiag_enable(void) { s_bootdiag_enabled = 1; }
void fx_z63_bootdiag_set_app_ready(uint32_t app_ready, uint32_t ar_src,
                                   uint32_t t_ms, uint32_t diag_step)
{
    s_bd_ar = app_ready;
    s_bd_src = ar_src;
    s_bd_tms = t_ms;
    s_bd_diag_step = diag_step;
    s_bd_diag_valid = 1u;
}

static uint32_t append_u32(char *out, uint32_t pos, uint32_t cap, uint32_t value);

/* Every stage of this boot, oldest first. Stages before APP_READY are only
 * recorded (no card I/O there); the first enabled call writes them all. */
#define BOOTDIAG_STAGES 24u
#define BOOTDIAG_NAME 23u
static char s_stages[BOOTDIAG_STAGES][BOOTDIAG_NAME + 1u];
static uint32_t s_stage_count;
static void stage_record(const char *stage) {
    if (!stage) stage = "unknown";
    if (s_stage_count == BOOTDIAG_STAGES) return;
    uint32_t n = 0u;
    for (; stage[n] && n < BOOTDIAG_NAME; ++n) s_stages[s_stage_count][n] = stage[n];
    /* Only a repeat of the stage just before it is dropped. */
    if (s_stage_count) {
        const char *last = s_stages[s_stage_count - 1u];
        uint32_t k = 0u;
        while (k < n && last[k] == stage[k]) ++k;
        if (k == n && !last[k]) return;
    }
    s_stages[s_stage_count][n] = 0;
    ++s_stage_count;
}

FxResult fx_z63_bootdiag_write(const char *stage) {
    stage_record(stage);
    if (!s_bootdiag_enabled) return FX_OK;
    char text[BOOTDIAG_STAGES * (BOOTDIAG_NAME + 8u) + 96u + 1u];
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < s_stage_count && n < sizeof(text) - 1u; ++i) {
        for (const char *p = "stage="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        for (const char *p = s_stages[i]; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        if (n < sizeof(text) - 1u) text[n++] = '\n';
    }
    if (s_bd_diag_valid) {
        for (const char *p = "app_ready="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_ar);
        for (const char *p = " ar_src="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_src);
        for (const char *p = " t_ms="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_tms);
        for (const char *p = " diag_step="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_diag_step);
        if (n < sizeof(text) - 1u) text[n++] = '\n';
    }
    text[n] = 0;
    if (!n) return FX_OK;
    /* Create a new entry every time: the camera keeps an in-place overwrite
     * of an existing file in the file-service cache only. */
    (void)fx_z63_journal_native_remove("A:\\FENESTRA\\BOOTDIAG.TXT");
    int32_t fd = fx_z63_journal_native_open("A:\\FENESTRA\\BOOTDIAG.TXT", 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, n, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    return rc == 0u && written == n && closed == 0u ? FX_OK : FX_IO;
}
_Static_assert(sizeof(k_names) / sizeof(k_names[0]) == FX_T_SLOTS, "timing names match slots");

void fx_z63_timing_begin(void) {
    s_began = fx_card_boot_clock_ms(0);
}

void fx_z63_timing_end(uint32_t slot) {
    uint64_t now = fx_card_boot_clock_ms(0);
    if (slot < FX_T_SLOTS && now >= s_began)
        s_ms[slot] = (uint32_t)(now - s_began);
}

void fx_z63_timing_set(uint32_t slot, uint32_t ms) {
    if (slot < FX_T_SLOTS) s_ms[slot] = ms;
}

uint32_t fx_z63_timing_get(uint32_t slot) {
    return slot < FX_T_SLOTS ? s_ms[slot] : 0u;
}

static uint32_t append_u32(char *out, uint32_t pos, uint32_t cap, uint32_t value) {
    char digits[10];
    uint32_t n = 0u;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n && pos < cap) out[pos++] = digits[--n];
    return pos;
}

FxResult fx_z63_timing_write(const uint32_t *worker_ms, uint32_t count) {
    /* Refresh live boot-package and card-IO counters right before writing. */
    s_ms[FX_T_PKG_STATUS] = fx_z63_boot_pkg_status();
    s_ms[FX_T_PKG_BYTES] = fx_z63_boot_pkg_bytes();
    s_ms[FX_T_PKG_PEAK] = fx_z63_boot_pkg_peak_bytes();
    FxZ63CardIoStats io = {0};
    fx_z63_card_io_stats(&io);
    s_ms[FX_T_CARD_OPS] = io.file_ops;
    s_ms[FX_T_CARD_OPEN_OPS] = io.open_ops;
    s_ms[FX_T_CARD_READ_OPS] = io.read_ops;
    s_ms[FX_T_CARD_CLOSE_OPS] = io.close_ops;
    s_ms[FX_T_CARD_BYTES] = io.read_bytes;
    s_ms[FX_T_CARD_DIR_OPS] = io.dir_ops;
    s_ms[FX_T_CARD_OPEN_MS] = io.open_ms;
    s_ms[FX_T_CARD_READ_MS] = io.read_ms;
    s_ms[FX_T_CARD_CLOSE_MS] = io.close_ms;
    s_ms[FX_T_CARD_DIR_MS] = io.dir_ms;
    FxZ63WorkerTimingStats wt = {0};
    fx_z63_wt_stats(&wt);
    s_ms[FX_T_W_CREATE_SPAN] = wt.last_create_ms >= wt.first_create_ms
        ? wt.last_create_ms - wt.first_create_ms : 0u;
    s_ms[FX_T_W_RUN_DELAY] = wt.run_delay_max_ms;
    s_ms[FX_T_W_FIRST_RUN] = wt.first_run_ms;
    s_ms[FX_T_W_FIRST_DONE] = wt.first_load_done_ms;
    s_ms[FX_T_W_LAST_DONE] = wt.last_load_done_ms;
    s_ms[FX_T_W_FIRST_ENTER] = wt.first_enter_ms;
    s_ms[FX_T_W_LAST_ENTER] = wt.last_enter_ms;
    s_ms[FX_T_W_OPEN_MAX] = wt.open_max_ms;
    s_ms[FX_T_W_READ_MAX] = wt.read_max_ms;
    s_ms[FX_T_W_CLOSE_MAX] = wt.close_max_ms;
    s_ms[FX_T_W_ADMIT_MAX] = wt.admit_max_ms;
    FxZ63BootPkgSyncStats sy = {0};
    fx_z63_boot_pkg_sync_stats(&sy);
    s_ms[FX_T_SYNC_STATUS] = sy.status;
    s_ms[FX_T_SYNC_WRITES] = sy.writes;
    s_ms[FX_T_SYNC_BYTES] = sy.bytes;
    s_ms[FX_T_SYNC_PEAK] = sy.peak_bytes;
    char text[FX_T_SLOTS * 32u + 16u * 12u + 640u];
    uint32_t len = 0u;
    for (uint32_t i = 0u; i < FX_T_SLOTS; ++i) {
        for (uint32_t k = 0u; k_names[i][k] && len < sizeof(text) - 1u; ++k)
            text[len++] = k_names[i][k];
        if (len < sizeof(text) - 1u) text[len++] = '=';
        len = append_u32(text, len, sizeof(text) - 1u, s_ms[i]);
        if (len < sizeof(text) - 1u) text[len++] = '\n';
    }
    FxZ63CardIoStats io_pc = {0}, io_mn = {0};
    int have_pc = fx_z63_card_io_phase_stats(FX_Z63_IOP_PRECAP, &io_pc);
    int have_mn = fx_z63_card_io_phase_stats(FX_Z63_IOP_MENU, &io_mn);
    const char *phase_names[3] = {"io_precap=", "io_menu=", "io_bg="};
    FxZ63CardIoStats phase_vals[3];
    phase_vals[0] = io_pc;
    phase_vals[1] = io_mn;
    if (have_mn) {
        phase_vals[2].file_ops = io.file_ops >= io_mn.file_ops ? io.file_ops - io_mn.file_ops : 0u;
        phase_vals[2].open_ops = io.open_ops >= io_mn.open_ops ? io.open_ops - io_mn.open_ops : 0u;
        phase_vals[2].read_ops = io.read_ops >= io_mn.read_ops ? io.read_ops - io_mn.read_ops : 0u;
        phase_vals[2].close_ops = io.close_ops >= io_mn.close_ops ? io.close_ops - io_mn.close_ops : 0u;
        phase_vals[2].dir_ops = io.dir_ops >= io_mn.dir_ops ? io.dir_ops - io_mn.dir_ops : 0u;
        phase_vals[2].read_bytes = io.read_bytes >= io_mn.read_bytes ? io.read_bytes - io_mn.read_bytes : 0u;
    } else {
        phase_vals[2] = io;
    }
    (void)have_pc;
    for (uint32_t p = 0u; p < 3u; ++p) {
        for (const char *s = phase_names[p]; *s && len < sizeof(text) - 1u; ++s) text[len++] = *s;
        len = append_u32(text, len, sizeof(text) - 1u, phase_vals[p].file_ops);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, phase_vals[p].open_ops);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, phase_vals[p].read_ops);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, phase_vals[p].close_ops);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, phase_vals[p].dir_ops);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, phase_vals[p].read_bytes);
        if (len < sizeof(text) - 1u) text[len++] = '\n';
    }
    if (count > 16u) count = 16u;
    {
        FxZ63CardIoDist dist = {0};
        fx_z63_card_io_dist(&dist);
        for (const char *s = "io_hist="; *s && len < sizeof(text) - 1u; ++s) text[len++] = *s;
        for (uint32_t b = 0u; b < FX_Z63_IO_HIST_BUCKETS; ++b) {
            if (b && len < sizeof(text) - 1u) text[len++] = ',';
            len = append_u32(text, len, sizeof(text) - 1u, dist.hist[b]);
        }
        if (len < sizeof(text) - 1u) text[len++] = '\n';
        for (const char *s = "io_minmax="; *s && len < sizeof(text) - 1u; ++s) text[len++] = *s;
        len = append_u32(text, len, sizeof(text) - 1u, dist.min_ms);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, dist.max_ms);
        if (len < sizeof(text) - 1u) text[len++] = ':';
        static const char k_io_ch[4] = {'o', 'r', 'c', 'd'};
        if (len < sizeof(text) - 1u) text[len++] = k_io_ch[dist.max_kind & 3u];
        if (len < sizeof(text) - 1u) text[len++] = ':';
        len = append_u32(text, len, sizeof(text) - 1u, dist.first_ms);
        if (len < sizeof(text) - 1u) text[len++] = '\n';
        for (const char *s = "io_first12="; *s && len < sizeof(text) - 1u; ++s) text[len++] = *s;
        for (uint32_t i = 0u; i < dist.trace_count && i < FX_Z63_IO_TRACE_SLOTS; ++i) {
            if (i && len < sizeof(text) - 1u) text[len++] = ',';
            if (len < sizeof(text) - 1u) text[len++] = k_io_ch[dist.trace[i].kind & 3u];
            len = append_u32(text, len, sizeof(text) - 1u, dist.trace[i].ms);
            if (len < sizeof(text) - 1u) text[len++] = ':';
            len = append_u32(text, len, sizeof(text) - 1u, dist.trace[i].bytes);
        }
        if (len < sizeof(text) - 1u) text[len++] = '\n';
        static const char *const k_raw_names[2] = {"io_raw_l=", "io_raw_w="};
        for (uint32_t s = 0u; s < 2u; ++s) {
            FxZ63RawProbe rp = {0};
            fx_z63_card_raw_probe_get(s, &rp);
            for (const char *p = k_raw_names[s]; *p && len < sizeof(text) - 1u; ++p) text[len++] = *p;
            len = append_u32(text, len, sizeof(text) - 1u, rp.open_ms);
            if (len < sizeof(text) - 1u) text[len++] = ':';
            len = append_u32(text, len, sizeof(text) - 1u, rp.read_ms);
            if (len < sizeof(text) - 1u) text[len++] = ':';
            len = append_u32(text, len, sizeof(text) - 1u, rp.close_ms);
            if (len < sizeof(text) - 1u) text[len++] = ':';
            len = append_u32(text, len, sizeof(text) - 1u, rp.rc);
            if (len < sizeof(text) - 1u) text[len++] = '\n';
        }
    }
    for (const char *p = "workers="; *p && len < sizeof(text) - 1u; ++p) text[len++] = *p;
    for (uint32_t i = 0u; i < count; ++i) {
        if (i && len < sizeof(text) - 1u) text[len++] = ',';
        len = append_u32(text, len, sizeof(text) - 1u, worker_ms[i]);
    }
    if (len < sizeof(text) - 1u) text[len++] = '\n';
    text[len] = '\0';
    (void)fx_z63_journal_native_remove("A:\\FENESTRA\\LOADTIME.TXT");
    int32_t fd = fx_z63_journal_native_open("A:\\FENESTRA\\LOADTIME.TXT", 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, len, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    return rc == 0u && written == len && closed == 0u ? FX_OK : FX_IO;
}
#endif
