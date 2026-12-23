/* Runtime plugin replacement. The idea and the lifecycle tests come from
 * J-X-C-Z's hot-load branch; this version keeps the running copy until the new
 * file has been read and checked, and brings it back if the new one fails. */
#include "hot_load.h"
#include "catalog.h"
#include "boot_package_cache.h"
#include "boot_package_sync.h"
#include "fenestra_gate.h"
#include "module_worker.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

extern _Atomic uint32_t fx_z63_cfg_busy; /* save_diag.h: a settings file is being saved */
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_z63_item51_record_busy(void);
extern int fx_z63_port_card_quiet(const FxZ63PortState *);
extern FxResult z63_menu2_load_cache(FxZ63PortState *, const uint8_t *, uint32_t,
                                     const char (*)[FX_BPKG_MENU_MOD_BYTES], uint32_t);
extern int z63_menu2_next_load(FxZ63PortState *, char [FX_BPKG_MENU_MOD_BYTES]);
extern void z63_menu2_load_result(FxZ63PortState *, const char *, int);
extern void z63_menu2_prune_missing(FxZ63PortState *, const char (*)[FX_BPKG_MENU_MOD_BYTES], uint32_t);

enum {
    STOP_LIMIT_MS = 5000u,   /* the worker's own finish gives up after 2 s */
    ENTER_LIMIT_MS = 10000u,
    PROBATION_MS = 1000u,    /* a new version must run this long to count */
    FILE_LIMIT = FX_BPKG_MAX_ENTRIES,
    SETTLE_LIMIT_MS = 15000u,
    PROBE_LIMIT = 8u * 1024u * 1024u,
};
#define NO_SLOT UINT32_MAX
enum { STEP_IDLE, STEP_STOPS, STEP_FILES, STEP_STOPPING, STEP_START, STEP_WATCH, STEP_SETTLE };
enum { IMAGE_NONE, IMAGE_NEW, IMAGE_OLD };

/* 0, 1 while being filled, or op << 1. */
static _Atomic uint32_t s_request;
static char s_request_id[FX_MODULE_ID_BYTES];
static _Atomic uint32_t s_ui;
static FxZ63HotSnapshot s_count;
static uint32_t s_auto, s_auto_ui; /* the request in hand was made here, not by a person */
static uint32_t s_generation = 1u; /* every plugin of the start has 1 */

static struct {
    uint32_t step, resume, op, cursor;
    char id[FX_MODULE_ID_BYTES];
    FxZ63CatalogFile *files;
    uint32_t file_count, changed, seen;
    uint32_t failed_before;
    /* The plugin in hand. */
    char file[FX_MODULE_FILE_BYTES];
    uint32_t slot, image, replacing;
    uint64_t since, entered;
    FxZ63BootPkgHolder *fresh, *kept;
    FxDiscoveredModule fresh_entry, kept_entry;
} job;

static int same(const char *a, const char *b, uint32_t limit) {
    for (uint32_t i = 0u; i < limit; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}

static void id_of(const char *file, char id[FX_MODULE_ID_BYTES]) {
    memset(id, 0, FX_MODULE_ID_BYTES);
    for (uint32_t i = 0u; i + 1u < FX_MODULE_ID_BYTES && file[i] && file[i] != '.'; ++i) id[i] = file[i];
}

static uint32_t feature_of(const char *file) {
    uint32_t bytes = 0u, flags = 0u;
    char id[FX_MODULE_ID_BYTES], feature[FX_BPKG_MENU_FID_BYTES] = {0};
    id_of(file, id);
    const uint8_t *raw = fx_z63_boot_pkg_menu_cache_get(&bytes);
    if (!raw || !bytes || !fx_boot_menu_cache_lookup_mod(raw, bytes, id, feature, &flags) || !feature[0]) return 0u;
    return z63_feature_code_for_manifest_id(feature);
}

static int wanted(const FxZ63PortState *state, const char *id) {
    return fx_z63_boot_pkg_should_include(id,
        atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) != 0u,
        state->fenestra_adapter.gate.enabled_mask);
}

uint32_t fx_z63_hot_refusal(const FxZ63PortState *state) {
    FxZ63StartupDiag start;
    if (!state || !state->workers || !atomic_load_explicit(&state->app_ready, memory_order_acquire) ||
        !fx_card_port_card_mounted() || fx_z63_port_media_removed() || fx_card_port_boot_aborted() ||
        (atomic_load_explicit(&state->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP) ||
        atomic_load_explicit(&state->cleanup_claimed, memory_order_acquire) ||
        !fx_z63_port_admits_modules() || !fx_z63_port_can_start_workers() || fx_z63_port_card_quiet(state))
        return FX_Z63_HOT_ERR_NOT_READY;
    fx_z63_startup_diag(&start);
    if (!start.bg_done) return FX_Z63_HOT_ERR_NOT_READY;
    if (fx_z63_item51_record_busy() ||
        atomic_load_explicit(&state->record.requested, memory_order_acquire) ||
        atomic_load_explicit(&state->record.bound, memory_order_acquire) ||
        atomic_load_explicit(&state->photo.routeb_buffer, memory_order_acquire) ||
        state->precapture.used)
        return FX_Z63_HOT_ERR_BUSY;
    return FX_Z63_HOT_OK;
}

/* Short jobs that end by themselves: wait for them instead of refusing. */
static int must_wait(const FxZ63PortState *state) {
    return atomic_load_explicit(&fx_z63_cfg_busy, memory_order_acquire) ||
        atomic_load_explicit(&state->catalog_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->debug_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->debug_card_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->fn3_cfg_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->raw_quality_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->video_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->color_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->assets_lock, memory_order_acquire) ||
        atomic_load_explicit(&state->photo.lock, memory_order_acquire) ||
        atomic_load_explicit(&state->photo_enhance.lock, memory_order_acquire) ||
        /* BOOTPKG is where the running copy is found again: let it settle. */
        fx_z63_boot_pkg_sync_waiting();
}

uint32_t fx_z63_hot_request(FxZ63PortState *state, uint32_t op, const char *id) {
    const int all = op == FX_Z63_HOT_APPLY || op == FX_Z63_HOT_PROBE;
    if (!op || op > FX_Z63_HOT_PROBE || (!all && (!id || !id[0]))) return FX_Z63_HOT_ERR_ARGUMENT;
    uint32_t rc = fx_z63_hot_refusal(state), empty = 0u;
    if (rc == FX_Z63_HOT_OK && !atomic_compare_exchange_strong_explicit(&s_request, &empty, 1u,
            memory_order_acq_rel, memory_order_acquire))
        return FX_Z63_HOT_ERR_BUSY;
    if (rc != FX_Z63_HOT_OK) {
        if (!atomic_load_explicit(&s_request, memory_order_acquire))
            atomic_store_explicit(&s_ui, FX_Z63_HOT_UI_REFUSED, memory_order_release);
        return rc;
    }
    memset(s_request_id, 0, sizeof(s_request_id));
    if (!all)
        for (uint32_t i = 0u; i + 1u < sizeof(s_request_id) && id[i]; ++i) s_request_id[i] = id[i];
    atomic_store_explicit(&s_ui, FX_Z63_HOT_UI_WORKING, memory_order_release);
    atomic_store_explicit(&s_request, op << 1, memory_order_release);
    return FX_Z63_HOT_OK;
}

static void drop(FxZ63BootPkgHolder **holder) {
    if (*holder) fx_z63_boot_pkg_release(*holder);
    *holder = 0;
}

static void fail(uint32_t error, FxResult detail) {
    ++s_count.failed;
    s_count.last_error = error;
    s_count.detail = (uint32_t)detail;
}

static void next_plugin(void) {
    drop(&job.fresh);
    drop(&job.kept);
    job.image = IMAGE_NONE;
    job.replacing = 0u;
    job.slot = NO_SLOT;
    job.step = job.resume;
}

static int alive(const FxZ63ModuleWorker *worker) {
    const uint32_t phase = fx_z63_worker_phase(worker);
    return phase != FX_Z63_WORKER_FAULT && phase != FX_Z63_WORKER_STOPPED;
}

static uint32_t slot_of(const FxZ63PortState *state, const char *file) {
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    for (uint32_t i = 0u; i < count; ++i)
        if (state->workers[i] && same(fx_z63_worker_name(state->workers[i]), file, FX_MODULE_FILE_BYTES)) return i;
    return NO_SLOT;
}

static uint32_t free_slot(const FxZ63PortState *state) {
    for (uint32_t i = 0u; i < fx_z63_startup_worker_capacity(); ++i)
        if (!state->workers[i]) return i;
    return NO_SLOT;
}

static void begin_stop(FxZ63PortState *state) {
    fx_z63_worker_request_stop(state->workers[job.slot]);
    job.since = fx_card_boot_clock_ms(0);
    job.step = STEP_STOPPING;
}

/* A running plugin that is switched off, or whose file is gone. */
static void next_stop(FxZ63PortState *state) {
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    while (job.cursor < count) {
        const uint32_t slot = job.cursor++;
        FxZ63ModuleWorker *worker = state->workers[slot];
        if (!worker) continue;
        const char *file = fx_z63_worker_name(worker);
        char id[FX_MODULE_ID_BYTES];
        id_of(file, id);
        int stop;
        if (job.op == FX_Z63_HOT_APPLY) {
            int present = 0;
            for (uint32_t i = 0u; i < job.file_count && !present; ++i)
                present = same(job.files[i].file, file, FX_MODULE_FILE_BYTES);
            stop = !present || !wanted(state, id);
        } else {
            stop = same(job.id, id, sizeof(id));
        }
        if (!stop) continue;
        job.seen = 1u;
        memcpy(job.file, file, sizeof(job.file));
        job.slot = slot;
        const FxResult ready = fx_z63_worker_unload_prepare(worker);
        if (ready != FX_OK) {
            fail(ready == FX_BUDGET ? FX_Z63_HOT_ERR_MEMORY : FX_Z63_HOT_ERR_RESTART, ready);
            next_plugin();
            return;
        }
        begin_stop(state);
        return;
    }
    job.cursor = 0u;
    job.step = job.resume = job.op == FX_Z63_HOT_STOP ? STEP_IDLE : STEP_FILES;
}

/* Reads and checks the next file. The running copy is only stopped once the
 * new bytes are known to be good and its own bytes are in RAM as well. */
static void next_file(FxZ63PortState *state) {
    while (job.cursor < job.file_count) {
        const FxZ63CatalogFile *file = &job.files[job.cursor++];
        if (job.op == FX_Z63_HOT_APPLY ? !wanted(state, file->id) : !same(job.id, file->id, sizeof(job.id)))
            continue;
        job.seen = 1u;
        memcpy(job.file, file->file, sizeof(job.file));
        FxResult r = fx_z63_catalog_read(file, &job.fresh_entry, &job.fresh);
        if (r != FX_OK) {
            fail(r == FX_BUDGET ? FX_Z63_HOT_ERR_MEMORY : FX_Z63_HOT_ERR_FILE, r);
            return;
        }
        job.slot = slot_of(state, file->file);
        if (job.slot == NO_SLOT) {
            job.slot = free_slot(state);
            if (job.slot == NO_SLOT) {
                fail(FX_Z63_HOT_ERR_MEMORY, FX_BUDGET);
                next_plugin();
                return;
            }
            job.image = IMAGE_NEW;
            job.step = STEP_START;
            return;
        }
        FxZ63ModuleWorker *worker = state->workers[job.slot];
        const FxDiscoveredModule *running = fx_z63_worker_entry(worker);
        const int unchanged = running->bytes == file->bytes &&
            !memcmp(running->digest, job.fresh_entry.digest, 32u);
        if (alive(worker) && unchanged && job.op != FX_Z63_HOT_RELOAD) {
            /* One file per tick: this thread also serves the rest of the Port. */
            next_plugin();
            return;
        }
        r = fx_z63_worker_unload_prepare(worker);
        if (r == FX_OK && alive(worker)) {
            job.replacing = 1u;
            job.kept_entry = *running;
            if (unchanged) {
                fx_z63_boot_pkg_retain(job.fresh);
                job.kept = job.fresh;
            } else {
                r = fx_z63_catalog_read_kept(file->id, running->digest, running->bytes, &job.kept);
            }
        }
        if (r != FX_OK) {
            fail(r == FX_BUDGET ? FX_Z63_HOT_ERR_MEMORY : FX_Z63_HOT_ERR_NO_COPY, r);
            next_plugin();
            return;
        }
        job.image = IMAGE_NEW;
        begin_stop(state);
        return;
    }
    job.step = STEP_IDLE;
}

static void stopping(FxZ63PortState *state) {
    const FxResult r = fx_z63_worker_unload(state->workers[job.slot]);
    if (r == FX_BUSY && fx_card_boot_clock_ms(0) - job.since < STOP_LIMIT_MS) return;
    if (r != FX_OK) {
        ++s_count.needs_restart;
        fail(FX_Z63_HOT_ERR_RESTART, r);
        next_plugin();
        return;
    }
    state->workers[job.slot] = 0;
    if (job.image != IMAGE_NONE) {
        job.step = STEP_START;
        return;
    }
    /* A switch turned off has already undone its feature. If the plugin goes
     * while the switch stays on, the native part is undone here. */
    fx_z63_fenestra_gate_module(state, feature_of(job.file), 0);
    fx_z63_startup_record(state, job.slot, job.file, FX_Z63_PLUGIN_ISOLATED, FX_OK, FX_Z63_WORKER_STOPPED,
                          job.since, 0);
    ++s_count.unloads;
    next_plugin();
}

/* The image just tried does not run: back to the old one, if there is one. */
static void start_failed(FxZ63PortState *state, FxResult why) {
    fail(FX_Z63_HOT_ERR_START, why);
    job.image = job.image == IMAGE_NEW && job.kept ? IMAGE_OLD : IMAGE_NONE;
    if (state->workers[job.slot]) begin_stop(state);
    else if (job.image != IMAGE_NONE) job.step = STEP_START;
    else next_plugin();
}

static void start(FxZ63PortState *state) {
    FxZ63BootPkgHolder *holder = job.image == IMAGE_NEW ? job.fresh : job.kept;
    const FxDiscoveredModule *entry = job.image == IMAGE_NEW ? &job.fresh_entry : &job.kept_entry;
    FxZ63PluginFail reason = {0};
    job.since = fx_card_boot_clock_ms(0);
    job.entered = 0u;
    if (!++s_generation) s_generation = 2u;
    const FxResult r = fx_z63_worker_start_pkg(entry, job.slot + 1u, s_generation, holder, holder->buffer,
                                               holder->bytes, entry->digest, &state->workers[job.slot], &reason);
    if (state->workers[job.slot] &&
        atomic_load_explicit(&state->worker_count, memory_order_acquire) <= job.slot)
        atomic_store_explicit(&state->worker_count, job.slot + 1u, memory_order_release);
    if (r != FX_OK) {
        fx_z63_startup_record(state, job.slot, job.file, FX_Z63_PLUGIN_CREATE_FAILED, r,
                              fx_z63_worker_phase(state->workers[job.slot]), job.since, &reason);
        start_failed(state, r);
        return;
    }
    job.step = STEP_WATCH;
}

static void watch(FxZ63PortState *state) {
    FxZ63ModuleWorker *worker = state->workers[job.slot];
    const uint64_t now = fx_card_boot_clock_ms(0);
    const int up = alive(worker);
    if (!up || (!job.entered && now - job.since >= ENTER_LIMIT_MS)) {
        const FxResult why = up ? FX_TIMEOUT : fx_z63_worker_result(worker);
        fx_z63_startup_record(state, job.slot, job.file, FX_Z63_PLUGIN_ISOLATED, why,
                              fx_z63_worker_phase(worker), job.since, 0);
        start_failed(state, why);
        return;
    }
    if (!job.entered) {
        if (fx_z63_worker_entered(worker)) job.entered = now ? now : 1u;
        return;
    }
    if (now - job.entered < PROBATION_MS) return;
    fx_z63_startup_record(state, job.slot, job.file, FX_Z63_PLUGIN_ENTERED, FX_OK,
                          fx_z63_worker_phase(worker), job.since, 0);
    if (job.image == IMAGE_OLD) {
        ++s_count.rolled_back;
    } else {
        ++s_count.loads;
        s_count.replaced += job.replacing;
        job.changed = 1u;
        fx_z63_fenestra_gate_module(state, feature_of(job.file), 1);
    }
    next_plugin();
}

static uint32_t max_free(void) {
    uint32_t low = 0u, high = PROBE_LIMIT;
    while (high - low > 4096u) {
        const uint32_t middle = low + (high - low) / 2u;
        void *block = fx_card_boot_allocate(0, middle);
        if (block) {
            fx_card_boot_release(0, block);
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

/* The switch rows of plugins that are not loaded come from the menu cache, as
 * after a start. */
static void refresh_rows(FxZ63PortState *state) {
    typedef char Id[FX_BPKG_MENU_MOD_BYTES];
    Id *present = fx_card_boot_allocate(0, FILE_LIMIT * (uint32_t)sizeof(Id));
    if (!present) return;
    memset(present, 0, FILE_LIMIT * sizeof(Id));
    for (uint32_t f = 0u; f < job.file_count; ++f)
        for (uint32_t i = 0u; i + 1u < sizeof(Id) && job.files[f].id[i]; ++i) present[f][i] = job.files[f].id[i];
    uint32_t bytes = 0u;
    const uint8_t *raw = fx_z63_boot_pkg_menu_cache_get(&bytes);
    z63_menu2_prune_missing(state, (const Id *)present, job.file_count);
    if (raw && bytes) (void)z63_menu2_load_cache(state, raw, bytes, (const Id *)present, job.file_count);
    fx_card_boot_release(0, present);
}

static void finish(FxZ63PortState *state) {
    if (job.files) {
        refresh_rows(state);
        fx_card_boot_release(0, job.files);
        job.files = 0;
    }
    if (job.op != FX_Z63_HOT_PROBE)
        atomic_fetch_or_explicit(&state->boot_files_pending, 2u, memory_order_release);
    if (job.changed) {
        fx_z63_boot_pkg_sync_refresh(state);
        job.changed = 0u;
        job.since = fx_card_boot_clock_ms(0);
        job.step = STEP_SETTLE;
        return;
    }
    job.op = 0u;
    job.step = STEP_IDLE;
    ++s_count.requests;
    if (s_auto) {
        /* The menu line belongs to the person. A load that a recording or a
         * card change got in the way of is simply tried again. */
        const uint32_t failed = s_count.failed != job.failed_before;
        if (!failed || (s_count.last_error != FX_Z63_HOT_ERR_BUSY && s_count.last_error != FX_Z63_HOT_ERR_NOT_READY))
            z63_menu2_load_result(state, s_request_id, !failed);
        s_auto = 0u;
        atomic_store_explicit(&s_ui, s_auto_ui, memory_order_release);
        atomic_store_explicit(&s_request, 0u, memory_order_release);
        return;
    }
    atomic_store_explicit(&s_ui,
        s_count.needs_restart ? FX_Z63_HOT_UI_RESTART :
        s_count.failed != job.failed_before ? FX_Z63_HOT_UI_FAILED : FX_Z63_HOT_UI_DONE, memory_order_release);
    atomic_store_explicit(&s_request, 0u, memory_order_release);
}

static void begin(FxZ63PortState *state, uint32_t op) {
    s_count.last_error = s_count.detail = 0u;
    job.op = op;
    job.failed_before = s_count.failed;
    job.changed = job.seen = job.file_count = job.cursor = 0u;
    job.slot = NO_SLOT;
    job.image = IMAGE_NONE;
    memcpy(job.id, s_request_id, sizeof(job.id));
    if (op == FX_Z63_HOT_PROBE) {
        s_count.max_free = max_free();
        finish(state);
        return;
    }
    if ((op == FX_Z63_HOT_LOAD || op == FX_Z63_HOT_RELOAD) && !wanted(state, job.id)) {
        fail(FX_Z63_HOT_ERR_ARGUMENT, FX_CAPABILITY);
        finish(state);
        return;
    }
    job.files = fx_card_boot_allocate(0, FILE_LIMIT * (uint32_t)sizeof(*job.files));
    const FxResult r = job.files ? fx_z63_catalog_list(job.files, FILE_LIMIT, &job.file_count) : FX_BUDGET;
    if (r != FX_OK) {
        if (job.files) fx_card_boot_release(0, job.files);
        job.files = 0;
        fail(r == FX_BUDGET ? FX_Z63_HOT_ERR_MEMORY : FX_Z63_HOT_ERR_CARD, r);
        finish(state);
        return;
    }
    job.step = job.resume = op == FX_Z63_HOT_APPLY || op == FX_Z63_HOT_STOP ? STEP_STOPS : STEP_FILES;
}

/* A switch turned on in the menu whose plugin is not running: load it now, so
 * that "on" means on. One at a time; the running plugins are not touched. */
static void load_switched_on(FxZ63PortState *state) {
    char id[FX_BPKG_MENU_MOD_BYTES];
    FxZ63StartupDiag start;
    if (!z63_menu2_next_load(state, id)) return;
    if (fx_z63_hot_refusal(state) != FX_Z63_HOT_OK) {
        /* No plugin ran at the start: nothing can be started before the next one. */
        fx_z63_startup_diag(&start);
        if (start.bg_done && !fx_z63_port_can_start_workers()) z63_menu2_load_result(state, id, 0);
        return;
    }
    const uint32_t ui = fx_z63_hot_ui();
    if (fx_z63_hot_request(state, FX_Z63_HOT_LOAD, id) != FX_Z63_HOT_OK) return;
    s_auto = 1u;
    s_auto_ui = ui;
    atomic_store_explicit(&s_ui, ui, memory_order_release);
}

void fx_z63_hot_tick(FxZ63PortState *state) {
    if (state && !atomic_load_explicit(&s_request, memory_order_acquire)) load_switched_on(state);
    const uint32_t request = atomic_load_explicit(&s_request, memory_order_acquire);
    if (request < 2u) return;
    if (job.step == STEP_IDLE || job.step == STEP_STOPS || job.step == STEP_FILES) {
        /* A plugin in hand is always brought to an end, from RAM; the next one
         * only starts when the camera is idle. */
        const uint32_t refused = fx_z63_hot_refusal(state);
        if (refused != FX_Z63_HOT_OK) {
            if (!job.op) job.failed_before = s_count.failed;
            fail(refused, FX_INTERRUPTED);
            finish(state);
            return;
        }
        if (must_wait(state)) return;
    }
    switch (job.step) {
    case STEP_IDLE:
        if (!job.op) {
            begin(state, request >> 1);
            break;
        }
        if (job.op != FX_Z63_HOT_APPLY && !job.seen) fail(FX_Z63_HOT_ERR_ARGUMENT, FX_EMPTY);
        finish(state);
        break;
    case STEP_STOPS: next_stop(state); break;
    case STEP_FILES: next_file(state); break;
    case STEP_STOPPING: stopping(state); break;
    case STEP_START: start(state); break;
    case STEP_SETTLE:
        /* Done means that the new version is also in the boot package, where the
         * next start and the next replacement look for it. */
        if (!fx_z63_boot_pkg_sync_waiting() || fx_card_boot_clock_ms(0) - job.since >= SETTLE_LIMIT_MS ||
            fx_z63_hot_refusal(state) != FX_Z63_HOT_OK)
            finish(state);
        break;
    default: watch(state); break;
    }
}

uint32_t fx_z63_hot_ui(void) { return atomic_load_explicit(&s_ui, memory_order_acquire); }

void fx_z63_hot_snapshot(const FxZ63PortState *state, FxZ63HotSnapshot *out) {
    if (!out) return;
    *out = s_count;
    out->ui = fx_z63_hot_ui();
    out->active = atomic_load_explicit(&s_request, memory_order_acquire) != 0u;
    out->heap_reserved = fx_z63_worker_heap_reserved();
    const uint32_t count = state && state->workers ?
        atomic_load_explicit(&state->worker_count, memory_order_acquire) : 0u;
    for (uint32_t i = 0u; i < count; ++i) out->workers += state->workers[i] != 0;
}
