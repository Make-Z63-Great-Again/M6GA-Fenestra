/* Published by the loader task after activation, never by Sysc or a menu callback. */
#include "z63_features.h"
#include "port_card_dma.h"
#include "fenestra_memory.h"
#include "fenestra_boot_control.h"
#include "fenestra_core_port.h"
#include "fenestra_exec.h"
#include "../../native_translation_impl.h"

extern int fx_z63_app_ready(void);
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);

typedef struct { uint32_t n; char data[8192]; } Text;

static void put(Text *t, const char *s) {
    while (*s && t->n + 1u < sizeof(t->data)) t->data[t->n++] = *s++;
}
static void field(Text *t, const char *key, uint32_t value) {
    put(t, key);
    t->n = fx_port_version_u32_put(t->data, sizeof(t->data), t->n, value);
}
static void reason(Text *t, const char *key, uint32_t code) {
    static const char *const names[] = {"ok", "argument", "state", "capability", "budget", "busy", "stale",
        "timeout", "io", "bounds", "integrity", "close", "empty", "interrupted"};
    field(t, key, code);
    if (code < sizeof(names) / sizeof(names[0])) { put(t, "/"); put(t, names[code]); }
}
static uint32_t ms(uint64_t ticks, uint64_t hz) {
    return hz ? (uint32_t)(ticks / hz * 1000u + ticks % hz * 1000u / hz) : 0u;
}
/* Several different Loader binaries advertise the same version. Only read
 * the two code pages after settlement, excluding the mutable control page. */
static void loader_identity(Text *t) {
    char drive[] = {fx_port_active_drive(), 0};
    put(t, "\r\nboot_drive="); put(t, drive);
    put(t, " loader=");
#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
    extern uint32_t fx_core_loader_version(void);
    uint32_t version = fx_core_loader_version();
    if (version) {
        char label[32];
        fx_port_version_format(version, label, sizeof(label));
        put(t, label);
    } else
#endif
    put(t, "unknown");
    put(t, " loader_crc32=");
    enum { base = FX_CARD_PAYLOAD_ADDRESS + FX_CARD_PAYLOAD_CAPACITY };
    _Static_assert(FX_BOOT_CONTROL_ADDRESS - base == 2 * FX_BOOT_PAGE, "C2.01 Loader window");
    for (uintptr_t va = base; va < FX_BOOT_CONTROL_ADDRESS; va += FX_BOOT_PAGE) {
        uint64_t par = fx_translation_probe(va, FX_TRANSLATE_EL1_READ);
        uint64_t pa = par & FX_EXEC_PA_MASK;
        if ((par & 1u) || (par >> 56) != 255u ||
            (pa != va && !(pa >= FX_PORT_DDR_MIN && pa < FX_PORT_DDR_MAX))) {
            put(t, "unavailable");
            return;
        }
    }
    field(t, "", ~fx_card_payload_crc32_step(UINT32_MAX, (const void *)base, FX_BOOT_CONTROL_ADDRESS - base));
}
static void core_timings(Text *t, const FxPortState *s, uint64_t hz) {
    if (s->warm_count) { put(t, "\r\ncore_port_timing=warm"); return; }
    loader_identity(t);
#ifdef FX_CORE_BOOT_TIMING
    FxCoreBootTiming c;
    if (hz && fx_core_boot_timing(&c) && c.entry && c.entry <= s->loader_start &&
        c.to_install <= s->loader_start - c.entry && c.file <= c.to_install) {
        field(t, "\r\ncore_entry_uptime_ms=", ms(c.entry, hz));
        field(t, " core_to_install_ms=", ms(c.to_install, hz));
        field(t, " core_image_bytes=", c.image_bytes);
        reason(t, " core_port_rc=", c.result);
        field(t, "\r\ncore_port_file_ms=", ms(c.file, hz));
        field(t, " core_port_before_open_ms=", ms(c.before_open, hz));
        field(t, " core_port_open_ms=", ms(c.open, hz));
        field(t, " core_port_read_ms=", ms(c.read, hz));
        field(t, " core_port_read_max_ms=", ms(c.read_max, hz));
        field(t, " core_port_close_ms=", ms(c.close, hz));
        uint64_t known = c.before_open + c.open + c.read + c.close;
        field(t, " core_port_file_other_ms=", ms(c.file > known ? c.file - known : 0u, hz));
        field(t, "\r\ncore_port_read_calls=", c.read_calls);
        field(t, " core_port_bytes=", c.file_bytes);
        field(t, " port_crc32=", c.port_crc32);
        field(t, "\r\ncore_port_validate_ms=", ms(c.validate, hz));
        field(t, " core_port_memory_ms=", ms(c.memory, hz));
        field(t, " core_port_relocate_ms=", ms(c.relocate, hz));
        field(t, " core_port_imports_ms=", ms(c.imports, hz));
        field(t, " core_port_protect_ms=", ms(c.protect, hz));
        field(t, " core_port_runtime_ms=", ms(c.runtime, hz));
        return;
    }
#endif
    (void)hz;
    put(t, "\r\ncore_port_timing=unavailable");
}
#ifdef FX_Z63_SHUTDOWN_CLEANUP
static void pre_load_timings(Text *t, const FxPortState *s, const FxZ63BootLog *log, uint64_t hz) {
    uint64_t gate = log->gate_ticks;
    uint64_t queued = 0u, card = 0u;
    uint64_t enter = s->boot_timing.loader_enter, ready = s->boot_timing.loader_card_ready;
    if (s->loader_start <= enter && enter <= ready && ready <= s->load_start) {
        queued = enter - s->loader_start;
        card = ready - enter;
    }
    uint64_t total = s->load_start - s->loader_start;
    uint64_t measured = queued + card + gate + s->boot_timing.slot_ticks[0] + s->boot_timing.slot_ticks[1];
    field(t, "\r\npre_task_ms=", ms(queued, hz));
    field(t, " pre_card_ready_ms=", ms(card, hz));
    field(t, " pre_gate_ms=", ms(gate, hz));
    field(t, " pre_slot0_ms=", ms(s->boot_timing.slot_ticks[0], hz));
    field(t, " pre_slot0_attempts=", s->boot_timing.slot_reads[0]);
    field(t, " pre_slot1_ms=", ms(s->boot_timing.slot_ticks[1], hz));
    field(t, " pre_slot1_attempts=", s->boot_timing.slot_reads[1]);
    field(t, " pre_other_ms=", ms(total > measured ? total - measured : 0u, hz));
    /* Subsets of the stage totals, including unsuccessful opens. */
    field(t, "\r\ngate_open_ms=", ms(log->gate_open, hz));
    field(t, " slot0_open_ms=", ms(s->boot_timing.slot_open[0], hz));
    field(t, " slot1_open_ms=", ms(s->boot_timing.slot_open[1], hz));
    field(t, " pkg_open_ms=", ms(s->boot_timing.package_open, hz));
    field(t, " nvm_dir_open_ms=", ms(s->boot_timing.nvm_open, hz));
    field(t, " parent_scans=", s->boot_timing.parent.lookups);
    field(t, " parent_hits=", s->boot_timing.parent.hits);
    field(t, " replay_opens=", s->boot_timing.parent.replay_opens);
    const FxZ63RootScan *scan = &log->root_scan;
    field(t, "\r\ngate_parent_ms=", ms(scan->ticks, hz));
    field(t, " gate_other_open_ms=", ms(log->gate_open > scan->ticks ? log->gate_open - scan->ticks : 0u, hz));
    field(t, " root_reads=", scan->reads);
    field(t, " root_sectors=", scan->sectors);
    field(t, " root_hits=", scan->hits);
    field(t, " root_window_sectors=", scan->capacity);
    field(t, " root_io_ms=", ms(scan->io_ticks, hz));
    field(t, " root_other_ms=", ms(scan->ticks > scan->io_ticks ? scan->ticks - scan->io_ticks : 0u, hz));
    field(t, " root_views=", scan->views);
}
#endif
static void timings(Text *t, FxPortState *s, FxZ63FeatureState *fs, uint64_t hz) {
#include "z63_install_log.h"
    const FxLoadTiming *l = fx_port_core_load_timing(s);
    uint64_t report = fx_load_ticks_now();
    field(t, "report_after_loader_ms=", ms(report - s->loader_start, hz));
    if (s->load_start) {
        field(t, " pre_load_ms=", ms(s->load_start - s->loader_start, hz));
        field(t, " load_ms=", ms(s->load_finish - s->load_start, hz));
        if (s->load_finish >= s->load_start && report >= s->load_finish) {
            field(t, " load_finish_after_loader_ms=", ms(s->load_finish - s->loader_start, hz));
            field(t, " report_after_load_ms=", ms(report - s->load_finish, hz));
        }
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        pre_load_timings(t, s, &fs->boot_log, hz);
#endif
        field(t, "\r\ndiscover_ms=", ms(l->discover_ticks, hz));
        field(t, " read_ms=", ms(l->io_ticks, hz));
        field(t, " preflight_ms=", ms(l->preflight_ticks, hz));
        field(t, " worker_start_ms=", ms(l->start_ticks, hz));
        field(t, " wait_ms=", ms(l->wait_ticks, hz));
        field(t, "\r\nnvm_guard_ms=", ms(s->guard_ticks, hz));
        field(t, " replay_pairs=", s->replay_pairs);
        field(t, " finish_ms=", ms(s->finish_ticks, hz));
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        uint64_t scan = s->boot_timing.nvm_scan_ticks;
        field(t, "\r\nnvm_dir_scan_ms=", ms(scan, hz));
        field(t, " nvm_other_ms=", ms(s->guard_ticks > scan ? s->guard_ticks - scan : 0u, hz));
#endif
        field(t, "\r\nbootpkg_bytes=", l->bootpkg_bytes);
        field(t, " enumerated=", l->modules_enumerated);
        field(t, " accepted=", l->modules_accepted);
        if (s->static_gates && s->bootpkg_result == FX_OK) {
            field(t, " wlm_reads=", s->wlm_reads);
            field(t, " wlm_seeks=", s->wlm_seeks);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
            field(t, "\r\npreload_bytes=", s->boot_timing.preload_bytes);
            field(t, " preload_seek_ms=", ms(s->boot_timing.preload_seek, hz));
            field(t, " preload_read_ms=", ms(s->boot_timing.preload_read, hz));
            field(t, " preload_close_ms=", ms(s->boot_timing.preload_close, hz));
#endif
        }
    }
    field(t, "\r\ngate_ms=", ms(fs->boot_log.gate_ticks, hz));
    field(t, " native_menu_ms=", ms(fs->boot_log.menu_ticks, hz));
    field(t, " font_ms=", ms(fs->boot_log.font_ticks, hz));
    const FxZ63BootLog *log = &fs->boot_log;
    field(t, "\r\nfont_opens=", log->font_opens);
    field(t, " reads=", log->font_reads);
    field(t, " bytes=", log->font_bytes);
    field(t, " cached=", log->font_cached);
    field(t, " open_ms=", ms(log->font_open, hz));
    field(t, " seek_ms=", ms(log->font_seek, hz));
    field(t, " font_read_ms=", ms(log->font_read, hz));
    field(t, " close_ms=", ms(log->font_close, hz));
    field(t, " prepare_ms=", ms(log->font_prepare, hz));
    field(t, " publish_ms=", ms(log->font_publish, hz));
    field(t, " font_verify_ms=", ms(log->font_verify, hz));
    field(t, " font_ready_after_loader_ms=", ms(log->font_ready, hz));
    core_timings(t, s, hz);
}
static void diagnostics(Text *t, FxPortState *s, FxZ63FeatureState *fs) {
    FxStartupService *st = fx_port_core_startup(s);
    field(t, "startup=", atomic_load(&st->phase));
    field(t, " auto=", atomic_load(&st->desired) & FX_STARTUP_AUTO);
    field(t, " inspections=", st->inspect_attempts);
    reason(t, " journal_rc=", atomic_load(&st->error));
    reason(t, " config_rc=", atomic_load(&st->config_error));
    field(t, "\r\nmaster=", atomic_load(&fs->gate.master_on));
    field(t, " setup=", atomic_load(&s->menu_attached));
    field(t, " font=", atomic_load(&fs->font.font_active));
    reason(t, " font_rc=", fs->font.last_error);
    field(t, "\r\nnative_ready_mask=", fs->native_ready);
    field(t, " pending_mask=", 31u & ~(uint32_t)fs->native_ready);
    put(t, " bits=1:video,2:i,4:photo,8:monitor,16:ai");
    field(t, "\r\nphase=", atomic_load(&s->phase));
    reason(t, " loader_rc=", atomic_load(&s->error));
}
static void records(Text *t, FxPortState *s, FxZ63FeatureState *fs) {
    uint32_t n = atomic_load(&fs->menu2.catalog_count);
    if (!n) n = atomic_load(&s->modules);
    field(t, "count=", n);
    put(t, " worker=0:none,1:loading,2:active,3:stopping,4:stopped,5:fault,6:finished");
    for (uint32_t i = 0; i < n && i < FX_PORT_BOOT_ROWS; ++i) {
        FxPortModuleWorker *w = s->workers[i];
        const FxPortBootRow *row = &s->boot_rows[i];
        field(t, "\r\n#", i + 1u); put(t, " "); put(t, row->id);
        reason(t, " load=", row->result);
        if (s->residents[i]) {
            field(t, " resident=", fx_resident_phase(s->residents[i]));
            reason(t, " rc=", fx_resident_error(s->residents[i]));
        } else {
            field(t, " worker=", w ? fx_port_worker_phase(w) : 0u);
            if (w) reason(t, " rc=", fx_port_worker_error(w));
        }
        field(t, " rows=", atomic_load(&fs->boot_log.registered[i]));
        reason(t, " menu=", atomic_load(&fs->boot_log.register_error[i]));
    }
    if (n > FX_PORT_BOOT_ROWS) field(t, "\r\nomitted=", n - FX_PORT_BOOT_ROWS);
    put(t, "\r\nmenu: 1=bad descriptor or control for place 2=duplicate id 4=slots full 5=lock busy");
}
static int live(FxPortState *s) {
    return fx_z63_app_ready() && !fx_card_port_boot_aborted() &&
        !fx_startup_service_shutting_down(fx_port_core_startup(s)) && fx_card_port_card_mounted();
}
static int save(FxPortState *s, const char *name, const Text *t) {
    char path[32] = "A:\\FENESTRA\\";
    path[0] = fx_port_active_drive();
    memcpy(path + sizeof("A:\\FENESTRA\\") - 1u, name, 13u);
    if (!live(s) || t->n + 1u >= sizeof(t->data)) return 0;
    /* In-place overwrites can stay in the stock file-service cache. */
    (void)fx_port_card_unlink(path);
    if (fx_port_media_removed()) return 0;
    int32_t fd = fx_port_card_open(path, 0x302u, 0x20u);
    if (fd < 0 || fx_port_media_removed()) return 0;
    uint32_t done = 0u;
    fx_port_dma_clean_buf(t->data, t->n);
    uint32_t rc = FX_PORT_FN(FX_PORT_CARD_WRITE,
        uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(fd, t->data, t->n, &done, 0);
    if (fx_port_media_removed()) return 0;
    uint32_t close_rc = FX_PORT_CLOSE_FILE(fd);
    return !rc && !close_rc && done == t->n;
}
void fx_z63_boot_log_tick(FxPortState *s, FxZ63FeatureState *fs) {
    static const char names[][13] = {"LOADTIME.TXT", "BOOTREC.TXT", "BOOTDIAG.TXT"};
    FxZ63BootLog *log = &fs->boot_log;
    if (log->written == 7u || (!atomic_load(&s->boot_settled) && atomic_load(&s->phase) != 3u)) return;
    /* Keep the three writes on separate loader ticks. Retry only missing files. */
    if (log->ticks < 29u) { ++log->ticks; return; }
    if (!live(s)) return;
    uint64_t hz = fx_load_frq_hz();
    Text t;
    for (uint32_t i = log->ticks - 29u; i < 3u; ++i) {
        if (log->written & (1u << i)) continue;
        t.n = 0u;
#ifdef FX_PORT_VERSION_STR
        put(&t, FX_PORT_VERSION_STR " ");
#endif
        put(&t, s->warm_count ? "warm" : "cold");
        field(&t, " cycle=", s->warm_count);
        field(&t, " loader_start_uptime_ms=", ms(s->loader_start, hz));
        if (!s->load_start) {
            FxStartupService *st = fx_port_core_startup(s);
            int disabled = !(atomic_load(&st->desired) & FX_STARTUP_AUTO) &&
                !atomic_load(&st->error) && !atomic_load(&st->config_error);
            put(&t, disabled ? " source=disabled" : " source=not_started");
        }
        else {
            if (s->bootpkg_result == FX_OK) put(&t, " source=BOOTPKG.BIN");
            else if (s->static_gates || s->bootpkg_result == FX_CLOSE || s->bootpkg_result == FX_INTERRUPTED)
                put(&t, " source=aborted");
            else put(&t, " source=directory");
            reason(&t, " package_rc=", s->bootpkg_result);
        }
        put(&t, "\r\n");
        if (i == 0u) timings(&t, s, fs, hz);
        if (i == 1u) records(&t, s, fs);
        if (i == 2u) diagnostics(&t, s, fs);
        put(&t, "\r\n");
        if (save(s, names[i], &t)) log->written |= 1u << i;
        if (i < 2u) { log->ticks = 30u + i; return; }
    }
    log->ticks = 0u;
    ++log->retries;
}

#if defined(FX_FREESTANDING) && defined(__aarch64__) && defined(FX_CARD_PORT_INPUTS)
#include "photo_playback_log.h"
#include "burst_report.h"
#include "color_report.h"
void fx_z63_color_report_tick(FxPortState *s) { color_tick(s); }
#endif
