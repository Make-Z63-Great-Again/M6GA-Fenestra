/* Published by the loader task after activation, never by Sysc or a menu callback. */
#include "z63_features.h"
#include "fenestra_memory.h"
#include "fenestra_card_payload.h"
#include "fenestra_version.h"

#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
extern uint32_t fx_core_loader_version(void);
#endif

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
static void versions(Text *t) {
    put(t, "versions port=");
#ifdef FX_PORT_VERSION_STR
    put(t, FX_PORT_VERSION_STR);
#else
    put(t, "unknown");
#endif
    put(t, " loader=");
#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
    uint32_t v = fx_core_loader_version();
    if (v) {
        put(t, "v"); field(t, "", FX_LOADER_VERSION_MAJOR(v));
        field(t, ".", FX_LOADER_VERSION_MINOR(v));
        field(t, ".", FX_LOADER_VERSION_PATCH(v));
        uint32_t pre = FX_LOADER_VERSION_PRE(v);
        if (pre >= 1u && pre <= 63u) field(t, "-alpha.", pre);
        else if (pre >= 64u && pre <= 127u) field(t, "-beta.", pre - 63u);
        else if (pre >= 128u && pre <= 191u) field(t, "-rc.", pre - 127u);
        else if (pre >= 192u) field(t, "-unknown.", pre);
    } else put(t, "unknown");
#else
    put(t, "unknown");
#endif
    put(t, " core=unknown core_headers=" FX_VERSION_STRING);
    field(t, " core_port_abi_required=", FX_CORE_PORT_ABI_VER);
    put(t, "\r\n");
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
#ifdef FX_Z63_SHUTDOWN_CLEANUP
static void pre_load_timings(Text *t, const FxPortState *s, uint64_t gate, uint64_t hz) {
    uint64_t queued = 0u, card = 0u;
    if (s->loader_start <= s->loader_enter && s->loader_enter <= s->loader_card_ready &&
        s->loader_card_ready <= s->load_start) {
        queued = s->loader_enter - s->loader_start;
        card = s->loader_card_ready - s->loader_enter;
    }
    uint64_t total = s->load_start - s->loader_start;
    uint64_t measured = queued + card + gate + s->startup_slot_ticks[0] + s->startup_slot_ticks[1];
    field(t, "\r\npre_task_ms=", ms(queued, hz));
    field(t, " pre_card_ready_ms=", ms(card, hz));
    field(t, " pre_gate_ms=", ms(gate, hz));
    field(t, " pre_slot0_ms=", ms(s->startup_slot_ticks[0], hz));
    field(t, " pre_slot0_attempts=", s->startup_slot_reads[0]);
    field(t, " pre_slot1_ms=", ms(s->startup_slot_ticks[1], hz));
    field(t, " pre_slot1_attempts=", s->startup_slot_reads[1]);
    field(t, " pre_other_ms=", ms(total > measured ? total - measured : 0u, hz));
}

static void load_details(Text *t, const FxPortState *s, const FxLoadTiming *l, uint64_t hz) {
    field(t, "\r\npkg_open_ms=", ms(s->package_timing.open, hz));
    field(t, " pkg_open_calls=", s->package_timing.open_calls);
    field(t, " pkg_card_read_ms=", ms(s->package_timing.read, hz));
    field(t, " pkg_read_calls=", s->package_timing.read_calls);
    field(t, " pkg_close_ms=", ms(s->package_timing.close, hz));
    field(t, " pkg_close_calls=", s->package_timing.close_calls);
    uint64_t scan = s->package_timing.nvm_scan;
    field(t, "\r\nnvm_dir_scan_ms=", ms(scan, hz));
    field(t, " nvm_other_ms=", ms(s->guard_ticks > scan ? s->guard_ticks - scan : 0u, hz));
    if (s->bootpkg_result != FX_OK || s->load_finish < s->load_start) return;
    field(t, "\r\npkg_dispatch_ms=", ms(s->package_timing.dispatch, hz));
    field(t, " pkg_asset_stage_ms=", ms(s->package_timing.asset, hz));
    field(t, " pkg_finish_ms=", ms(s->package_timing.finish, hz));
    /* Raw package I/O is already included in discovery, advance, asset or finish.
     * Worker creation time is already included in package dispatch. */
    uint64_t measured = l->discover_ticks + l->io_ticks + l->preflight_ticks + l->wait_ticks +
        s->guard_ticks + s->finish_ticks + s->package_timing.dispatch +
        s->package_timing.asset + s->package_timing.finish;
    uint64_t total = s->load_finish - s->load_start;
    field(t, " pkg_load_other_ms=", ms(total > measured ? total - measured : 0u, hz));
}
#endif
static void timings(Text *t, FxPortState *s, FxZ63FeatureState *fs, uint64_t hz) {
#include "z63_install_log.h"
    const FxLoadTiming *l = fx_port_core_load_timing(s);
    field(t, "report_after_loader_ms=", ms(fx_load_ticks_now() - s->loader_start, hz));
    if (s->load_start) {
        field(t, " pre_load_ms=", ms(s->load_start - s->loader_start, hz));
        field(t, " load_ms=", ms(s->load_finish - s->load_start, hz));
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        pre_load_timings(t, s, fs->boot_log.gate_ticks, hz);
#endif
        field(t, "\r\ndiscover_ms=", ms(l->discover_ticks, hz));
        field(t, " read_ms=", ms(l->io_ticks, hz));
        field(t, " preflight_ms=", ms(l->preflight_ticks, hz));
        field(t, " worker_start_ms=", ms(l->start_ticks, hz));
        field(t, " wait_ms=", ms(l->wait_ticks, hz));
        field(t, "\r\nnvm_guard_ms=", ms(s->guard_ticks, hz));
        field(t, " replay_pairs=", s->replay_pairs);
        field(t, " finish_ms=", ms(s->finish_ticks, hz));
        field(t, "\r\nbootpkg_bytes=", l->bootpkg_bytes);
        field(t, " enumerated=", l->modules_enumerated);
        field(t, " accepted=", l->modules_accepted);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        load_details(t, s, l, hz);
#endif
    }
    field(t, "\r\ngate_ms=", ms(fs->boot_log.gate_ticks, hz));
    field(t, " native_menu_ms=", ms(fs->boot_log.menu_ticks, hz));
    field(t, " font_ms=", ms(fs->boot_log.font_ticks, hz));
    const FxZ63BootLog *log = &fs->boot_log;
    field(t, "\r\ngate_open_ms=", ms(log->gate_open, hz));
    field(t, " gate_read_ms=", ms(log->gate_read, hz));
    field(t, " gate_close_ms=", ms(log->gate_close, hz));
    field(t, "\r\nfont_opens=", log->font_opens);
    field(t, " reads=", log->font_reads);
    field(t, " bytes=", log->font_bytes);
    field(t, " cached=", log->font_cached);
    field(t, " open_ms=", ms(log->font_open, hz));
    field(t, " seek_ms=", ms(log->font_seek, hz));
    field(t, " read_ms=", ms(log->font_read, hz));
    field(t, " close_ms=", ms(log->font_close, hz));
    field(t, " prepare_ms=", ms(log->font_prepare, hz));
    field(t, " publish_ms=", ms(log->font_publish, hz));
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
static void records(Text *t, FxPortState *s, FxZ63FeatureState *fs, uint64_t hz) {
    uint32_t n = atomic_load(&s->modules);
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
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        if (s->bootpkg_result == FX_OK)
            field(t, " dispatch_ms=", ms(s->package_timing.module_dispatch[i], hz));
#else
        (void)hz;
#endif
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
            else if (s->bootpkg_result == FX_CLOSE || s->bootpkg_result == FX_INTERRUPTED)
                put(&t, " source=aborted");
            else put(&t, " source=directory");
            reason(&t, " package_rc=", s->bootpkg_result);
        }
        put(&t, "\r\n");
        versions(&t);
        if (i == 0u) timings(&t, s, fs, hz);
        if (i == 1u) records(&t, s, fs, hz);
        if (i == 2u) diagnostics(&t, s, fs);
        put(&t, "\r\n");
        if (save(s, names[i], &t)) log->written |= 1u << i;
        if (i < 2u) { log->ticks = 30u + i; return; }
    }
    log->ticks = 0u;
    ++log->retries;
}
