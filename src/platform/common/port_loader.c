#include "port_state.h"
#include "port_card_dma.h"
#include "port_bootpkg.h"
#include "fenestra_memory.h"
#include "fenestra_nvm_guard.h"
#include "fenestra_platform_native.h"
#include "fenestra_native_scene.h"
#include "fenestra_resources.h"

typedef struct {
    FxPortCardDir *dir;
    const char *file;
    int32_t fd;
    FxCapacityClaim claim;
    uint8_t hdr[FX_MODULE_HEADER_MAX];
    uint32_t hdr_bytes;
} SingleOpenCtx;

/* R20-01: propagate native CARD_CLOSE failure (FX_CLOSE) instead of silently swallowing it. */
static FxResult single_open_close(SingleOpenCtx *sc) {
    if (sc->fd >= 0) {
        uint32_t closed = FX_PORT_CLOSE_FILE(sc->fd);
        fx_file_observe_close(sc->dir->observer, &sc->claim, closed);
        sc->fd = -1;
        if (closed) return FX_CLOSE;
    }
    return FX_OK;
}

static FxResult single_open_preflight(SingleOpenCtx *sc, FxPortCardDir *dir, FxDiscoveredModule *entry,
                                      const uint8_t firmware[32], uint64_t capabilities) {
    memset(sc, 0, sizeof(*sc));
    sc->dir = dir; sc->file = entry->file; sc->fd = -1;
    if (!fx_service_name(entry->file, FX_MODULE_FILE_BYTES, 1) ||
        entry->bytes <= FX_MODULE_HEADER || entry->bytes > FX_NATIVE_MODULE_PACKAGE_LIMIT)
        return FX_ARGUMENT;
    char path[96];
    fx_port_module_file_path(path, (uint32_t)sizeof(path), entry->file);
    sc->fd = fx_port_card_open(path, 0, 0);
    sc->claim = fx_file_observe_open(dir->observer, sc->fd);
    if (sc->fd < 0) return FX_IO;
    uint32_t want = entry->bytes < FX_MODULE_HEADER_MAX ? entry->bytes : FX_MODULE_HEADER_MAX;
    if (fx_port_card_read_loop(sc->fd, sc->hdr, want, &sc->hdr_bytes, FX_READ_CALL_LIMIT, dir->bounce, dir->bounce_cap)) {
        FxResult cr = single_open_close(sc);
        return cr != FX_OK ? cr : FX_IO;
    }
    if (sc->hdr_bytes < FX_MODULE_HEADER) {
        FxResult cr = single_open_close(sc);
        return cr != FX_OK ? cr : FX_BOUNDS;
    }
    FxResult chk = fx_port_preflight_header(sc->hdr, sc->hdr_bytes, entry->bytes, firmware, capabilities, entry);
    if (chk != FX_OK) {
        FxResult cr = single_open_close(sc);
        return cr != FX_OK ? cr : chk;
    }
    entry->preflight_only = 1u;
    return FX_OK;
}

static FxResult single_open_read(void *context, const char *file, uint8_t *out,
                                 uint32_t capacity, uint32_t *bytes) {
    SingleOpenCtx *sc = context;
    *bytes = 0u;
    if (sc->fd < 0 || !fx_port_same_file_name(file, sc->file) || capacity < sc->hdr_bytes)
        return fx_port_card_module_read(sc->dir, file, out, capacity, bytes);
    memcpy(out, sc->hdr, sc->hdr_bytes);
    *bytes = sc->hdr_bytes;
    uint32_t error = fx_port_card_read_loop(sc->fd, out, capacity, bytes, FX_READ_CALL_LIMIT * 64u,
                                            sc->dir->bounce, sc->dir->bounce_cap);
    FxResult cr = single_open_close(sc);
    return cr != FX_OK ? cr : (error ? FX_IO : FX_OK);
}

typedef struct {
    FxPortState *state;
    FxPortModuleWorker *worker;
    FxPlatformOwner *owner;
    uint64_t ticket;
} LoadWait;

static int load_cancelled(void *context) {
    LoadWait *wait = context;
    return fx_startup_service_shutting_down(fx_port_core_startup(wait->state));
}

static FxResult load_yield(void *context) {
    LoadWait *wait = context;
    FxWorkerWait *lw = fx_port_core_loader_wait(wait->state);
    if (lw->initialized) {
        uint32_t expired = 0u;
        if (fx_worker_wait_step(lw, wait->ticket, 2u, &expired) == FX_OK) return FX_OK;
    }
    return fx_port_task_delay_ticks(1u);
}

static FxResult load_poll(void *context) {
    LoadWait *wait = context;
    FxWorkerWait *lw = fx_port_core_loader_wait(wait->state);
    if (lw->initialized) wait->ticket = fx_worker_wait_ticket(lw);
    uint32_t phase = fx_port_worker_phase(wait->worker);
    if (phase == FX_PORT_WORKER_LOADING) return FX_BUSY;
    if (phase == FX_PORT_WORKER_FAULT) {
        FxResult error = (FxResult)fx_port_worker_error(wait->worker);
        if (error == FX_OK) error = FX_INTEGRITY;
        fx_native_module_fault(wait->owner, error);
        return error;
    }
    return phase == FX_PORT_WORKER_ACTIVE || phase == FX_PORT_WORKER_FINISHED ? FX_OK : FX_STATE;
}

static void resident_wake(void *context) { fx_worker_wait_signal(context); }

static FxResult resident_owner_ready(void *context, FxPlatformOwner *owner) {
    FxPortState *s = context;
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    owner->capacity = fx_port_core_capacity(s);
    if (lw->initialized) {
        owner->wake_context = lw;
        atomic_store_explicit(&owner->wake_callback, (uintptr_t)resident_wake, memory_order_release);
    }
    return fx_ui_dispatch_register(fx_port_core_ui_dispatch(s), owner);
}

static int wait_workers_ready(FxPortState *s, uint32_t count);

static int latch_guard(FxPortState *s) {
    uint64_t start = fx_load_ticks_now();
    int rc = fx_port_nvm_guard_latch();
    s->guard_ticks += fx_load_ticks_now() - start;
    return rc;
}

static void record_load(FxPortState *s, uint32_t i, const char *id, FxResult result) {
    if (i >= FX_PORT_BOOT_ROWS) return;
    /* The worker may already be reading its config key after start. */
    if (id) memcpy(s->boot_rows[i].id, id, FX_MODULE_ID_BYTES);
    s->boot_rows[i].result = result;
}

static void publish_slot(FxPortState *s, uint32_t i) {
    /* The loader is the only writer. Never hide higher active slots during a late start. */
    if (i >= atomic_load(&s->modules)) atomic_store_explicit(&s->modules, i + 1u, memory_order_release);
}

static FxResult start_worker_module(FxPortState *s, uint32_t i, FxDiscoveredModule *entry,
                                const uint8_t *pkg_data, uint32_t pkg_bytes) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    /* Staging buffers share Heap with retained sessions. Bound concurrent copies. */
    if (!pkg_data && i && !(i % 4u)) (void)wait_workers_ready(s, i);
    if (fx_startup_service_shutting_down(fx_port_core_startup(s))) return FX_INTERRUPTED;
#endif
    const int late = atomic_load(&s->phase) == 2u;
    uint32_t gen = s->warm_count + 1u;
    if (s->workers[i]) {
        FxResult r = fx_port_worker_restart(s->workers[i], entry, gen, pkg_data);
        if (!late && r != FX_OK) atomic_store(&s->error, (uint32_t)r);
        publish_slot(s, i);
        return r;
    }
    FxExecLayout layout;
    int split = pkg_data && i < 64u && (s->reclaim_slots & (UINT64_C(1) << i));
    FxResult mod_r = split ? fx_port_split_layout(entry->bytes, entry->image_bytes, entry->stacks, &layout)
                            : fx_port_session_layout_stacks(entry->bytes, entry->image_bytes, entry->stacks, &layout);
    if (mod_r != FX_OK) {
        if (!late) atomic_store(&s->error, (uint32_t)mod_r);
        publish_slot(s, i);
        return mod_r;
    }
    uint32_t bytes = fx_port_worker_bytes(), session_bytes = layout.bytes + 4096u;
    if (split) bytes += entry->stacks.native_bytes + 8192u;
    void *w = fx_port_allocate(bytes);
    FxPortServices *services = w ? fx_port_allocate((uint32_t)sizeof(*services)) : 0;
    /* Refillable blocks use the ordinary heap, never drain the boot-only priority allowance. */
    void *session = services ? (split ? fx_port_allocate(session_bytes) : fx_port_allocate_session(s, session_bytes)) : 0;
    if (!w || !session || !services) {
        if (w) fx_port_release(w);
        if (services) fx_port_release(services);
        if (!late) atomic_store(&s->error, FX_BUDGET);
        publish_slot(s, i);
        return FX_BUDGET;
    }
    memset(w, 0, bytes);
    void *stack = split ? (void *)(((uintptr_t)w + fx_port_worker_bytes() + 8191u) & ~(uintptr_t)4095u) : 0;
    uintptr_t sbase = ((uintptr_t)session + 4095u) & ~(uintptr_t)4095u;
    if (!split) memset(session, 0, (size_t)(sbase - (uintptr_t)session) + (size_t)layout.image);
    memset(services, 0, sizeof(*services));
    uint32_t caps = (entry->required | entry->optional) & FX_SDK_CAPS;
    s->services[i] = services;
    FxIndexMemory mem = {0, fx_port_map_allocate, fx_port_map_release};
    mod_r = fx_runtime_accounts_init(&services->accounting, i + 1u, gen, mem);
    if (mod_r == FX_OK) services->accounting.state.shared = &fx_port_core_accounts(s)->state;
    if (mod_r == FX_OK) (void)fx_account_acquire(&services->accounting.allocation,
        (uint64_t)bytes + session_bytes + sizeof(*services), 3u, 1u);
    if (mod_r == FX_OK) mod_r = fx_port_services_init(services, i + 1u, gen, caps);
    if (mod_r == FX_OK) services->platform.accounting = &services->accounting.state;
    if (mod_r == FX_OK) services->platform.capacity = fx_port_core_capacity(s);
    if (mod_r == FX_OK) fx_account_owner_bind(&services->platform);
    if (mod_r == FX_OK) mod_r = fx_ui_dispatch_register(fx_port_core_ui_dispatch(s), &services->platform);
    s->owners[i] = &services->platform;
    if (mod_r != FX_OK) {
        publish_slot(s, i);
        fx_native_module_fault(&services->platform, mod_r);
        return mod_r;
    }
    FxLoadTiming *lt = fx_port_core_load_timing(s);
    FxServiceBackend be = {services, fx_port_service_call, fx_port_service_stop};
    uint64_t t_st = fx_load_ticks_now();
    FxPortModuleWorker *worker = 0;
    mod_r = pkg_data
        ? fx_port_worker_start_wait_mem(w, bytes, session, session_bytes, entry, i + 1u, gen, caps,
                                        be, fx_port_core_loader_wait(s), pkg_data, pkg_bytes, stack, &worker)
        : fx_port_worker_start_wait(w, bytes, session, session_bytes, entry, i + 1u, gen, caps,
                                    be, fx_port_core_loader_wait(s), &worker);
    s->workers[i] = worker;
    if (!late) lt->start_ticks += fx_load_ticks_now() - t_st;
    publish_slot(s, i);
    if (mod_r != FX_OK) fx_native_module_fault(&services->platform, mod_r);
    return mod_r;
}

static int wait_workers_ready(FxPortState *s, uint32_t count) {
    FxLoadTiming *lt = fx_port_core_load_timing(s);
    uint64_t t_wt = fx_load_ticks_now();
    for (uint32_t i = 0u; i < count; ++i) {
        if (fx_startup_service_shutting_down(fx_port_core_startup(s))) break;
        if (!s->workers[i]) continue;
        LoadWait wait = {s, s->workers[i], s->owners[i], 0u};
        (void)fx_load_sequence_wait((FxLoadSequence){&wait, load_poll, load_yield, load_cancelled});
    }
    lt->wait_ticks += fx_load_ticks_now() - t_wt;
    for (uint32_t i = 0u; i < count; ++i)
        if (s->workers[i] && fx_port_worker_phase(s->workers[i]) == FX_PORT_WORKER_LOADING) return 1;
    return 0;
}

static FxResult start_resident_module(FxPortState *s, const FxPlatform *platform, uint32_t i,
                                      FxDiscoveredModule *entry, FxModuleDirectory *io) {
    FxResidentHost host = fx_native_resident_host(platform);
    host.context = s;
    host.prepare_owner = resident_owner_ready;
    FxLoadTiming *lt = fx_port_core_load_timing(s);
    uint64_t t_res = fx_load_ticks_now();
    FxResult mod_r = fx_resident_start(&s->residents[i], platform, entry, i + 1u, 1u, io, host);
    lt->start_ticks += fx_load_ticks_now() - t_res;
    if (s->residents[i]) s->owners[i] = fx_resident_owner(s->residents[i]);
    atomic_store_explicit(&s->modules, i + 1u, memory_order_release);
    if (s->residents[i] && (mod_r != FX_OK ||
        atomic_load_explicit(&s->owners[i]->phase, memory_order_acquire) == FX_OWNER_FAULT)) {
        fx_resident_request_stop(s->residents[i], 1u);
        FxWorkerWait *lw = fx_port_core_loader_wait(s);
        if (lw->initialized) fx_worker_wait_signal(lw);
    }
    return mod_r;
}

static int set_load_error(FxPortState *s, FxResult err) {
    atomic_store(&s->error, (uint32_t)err);
    atomic_store(&s->phase, 3u);
    return 1;
}

static int load_one_entry(FxPortState *s, FxPortCardDir *dir, const FxModuleDirectory *dir_io,
                          const FxPlatform *platform, uint32_t i, FxDiscoveredModule *entry) {
    FxLoadTiming *lt = fx_port_core_load_timing(s);
    if (!entry->enabled) {
        record_load(s, i, entry->id, FX_EMPTY);
        atomic_store_explicit(&s->modules, i + 1u, memory_order_release);
        return 0;
    }
    SingleOpenCtx sc;
    uint64_t t_pre = fx_load_ticks_now();
    FxResult pre_r = single_open_preflight(&sc, dir, entry, platform->module_identity, FX_SDK_CAPS);
    record_load(s, i, entry->id, pre_r);
    lt->preflight_ticks += fx_load_ticks_now() - t_pre;
    if (pre_r == FX_CLOSE) return set_load_error(s, pre_r);
    if (pre_r != FX_OK) {
        atomic_store_explicit(&s->modules, i + 1u, memory_order_release);
        return 0;
    }
    int nvm_rc = latch_guard(s);
    if (nvm_rc != FX_OK) {
        FxResult cr = single_open_close(&sc);
        return set_load_error(s, cr != FX_OK ? cr : (FxResult)nvm_rc);
    }
    ++lt->modules_accepted;
    if (entry->entry_abi == FX_MODULE_ENTRY_NATIVE) {
        FxModuleDirectory single_io = {&sc, dir_io->open, dir_io->next, dir_io->close, single_open_read};
        FxResult mod_r = start_resident_module(s, platform, i, entry, &single_io);
        record_load(s, i, 0, mod_r);
        FxResult cr = single_open_close(&sc);
        if (mod_r == FX_OK && cr == FX_OK) ++lt->single_open_hits;
        if (cr != FX_OK && s->residents[i]) {
            fx_resident_request_stop(s->residents[i], 1u);
            FxWorkerWait *lw = fx_port_core_loader_wait(s);
            if (lw->initialized) fx_worker_wait_signal(lw);
        }
        if (cr == FX_CLOSE || mod_r == FX_CLOSE) return set_load_error(s, FX_CLOSE);
        return 0;
    }
    FxResult cr = single_open_close(&sc);
    if (cr != FX_OK) return set_load_error(s, cr);
    record_load(s, i, 0, start_worker_module(s, i, entry, 0, 0u));
    return 0;
}

static void load_from_bootpkg(FxPortState *s, const FxPlatform *platform, FxBootPkg *pkg) {
    FxLoadTiming *lt = fx_port_core_load_timing(s);
    FxStartupService *startup = fx_port_core_startup(s);
    FxModuleDirectory mem_io;
    fx_port_bootpkg_mem_io(pkg, &mem_io);
    lt->modules_enumerated = pkg->count;
    lt->bootpkg_bytes = pkg->raw_bytes ? pkg->raw_bytes : pkg->position;
    FxResult r = fx_port_alloc_module_slots(s, fx_port_core_accounts(s), pkg->count);
    if (r == FX_OK) r = fx_port_match_retained(s, pkg, 0);
    uint64_t launch = UINT64_MAX;
    if (r == FX_OK && pkg->static_gates) {
        const FxPortFeatureHooks *hooks = fx_port_hal()->features;
        launch = 0u;
        r = hooks && hooks->install_switches && pkg->count <= 64u
            ? hooks->install_switches(s, pkg->menu_rows, pkg->count, &launch) : FX_CAPABILITY;
    }
    /* Establish the same protections during normal startup even with zero eager workers. */
    if (r == FX_OK && s->deferred_slots) r = (FxResult)latch_guard(s);
    if (r != FX_OK) { set_load_error(s, r); fx_port_bootpkg_release(pkg); return; }
    uint32_t started = 0u;
    for (uint32_t i = 0u; i < pkg->count && !fx_startup_service_shutting_down(startup); ++i) {
        if (pkg->static_gates && !(launch & (UINT64_C(1) << i))) {
            record_load(s, i, pkg->entries[i].stem, FX_EMPTY);
            continue;
        }
        if (!fx_port_bootpkg_entry_data(pkg, i, 0)) {
            if (wait_workers_ready(s, started)) {
                if (!fx_startup_service_shutting_down(startup)) set_load_error(s, FX_BUSY);
                break;
            }
            uint64_t read_start = fx_load_ticks_now();
            r = fx_port_bootpkg_advance(pkg, i);
            lt->io_ticks += fx_load_ticks_now() - read_start;
            lt->bootpkg_bytes = pkg->position;
            if (r != FX_OK) {
                if (r != FX_INTERRUPTED || !fx_startup_service_shutting_down(startup)) set_load_error(s, r);
                break;
            }
        }
        FxDiscoveredModule entry;
        uint64_t t_pre = fx_load_ticks_now();
        FxResult pre_r = fx_port_bootpkg_preflight(pkg, i, platform->module_identity, FX_SDK_CAPS, &entry);
        record_load(s, i, pkg->entries[i].stem, pre_r);
        lt->preflight_ticks += fx_load_ticks_now() - t_pre;
        started = i + 1u;
        if (pre_r != FX_OK) { atomic_store_explicit(&s->modules, started, memory_order_release); continue; }
        int nvm_rc = latch_guard(s);
        if (nvm_rc != FX_OK) { set_load_error(s, (FxResult)nvm_rc); break; }
        ++lt->modules_accepted;
        if (entry.entry_abi == FX_MODULE_ENTRY_NATIVE) {
            r = start_resident_module(s, platform, i, &entry, &mem_io);
            record_load(s, i, 0, r);
            if (r == FX_CLOSE) { set_load_error(s, FX_CLOSE); break; }
            continue;
        }
        uint32_t data_sz = 0u;
        const uint8_t *data = fx_port_bootpkg_entry_data(pkg, i, &data_sz);
        record_load(s, i, 0, start_worker_module(s, i, &entry, data, data_sz));
    }
    if (fx_port_bootpkg_finish(pkg) != FX_OK) set_load_error(s, FX_CLOSE);
    int still_loading = wait_workers_ready(s, started);
    uint32_t loading = 1u;
    (void)atomic_compare_exchange_strong(&s->phase, &loading, 2u);
    if (still_loading) { s->pending_bootpkg = pkg->raw; pkg->raw = 0; }
    fx_port_bootpkg_release(pkg);
}

#ifdef FX_Z63_SHUTDOWN_CLEANUP
static int demand_live(FxPortState *s, uint32_t epoch) {
    FxStartupService *st = fx_port_core_startup(s);
    return atomic_load(&s->phase) == 2u && atomic_load(&s->boot_settled) &&
        atomic_load(&st->phase) == FX_STARTUP_RUNNING && !atomic_load(&st->abnormal_flag) &&
        atomic_load(&st->shutdown_epoch) == epoch && !fx_startup_service_shutting_down(st) &&
        atomic_load(&s->nvm_guard_latched) == 1u && !fx_port_media_removed() && fx_card_port_card_mounted();
}

/* Loader task only. A delayed start never runs the startup backend a second time. */
FxResult fx_port_start_deferred(FxPortState *s, uint32_t i, uint32_t ticket, FxDemandCheck valid) {
    if (!s->static_gates || i >= s->capacity || i >= 64u || !(s->deferred_slots & (UINT64_C(1) << i)) ||
        !valid || s->pending_bootpkg || s->residents[i] || (s->owners[i] && !s->workers[i])) return FX_STATE;
    if (s->workers[i] && fx_port_worker_phase(s->workers[i]) != FX_PORT_WORKER_QUIESCED) return FX_STATE;
    uint32_t epoch = atomic_load(&fx_port_core_startup(s)->shutdown_epoch);
    if (!demand_live(s, epoch) || !valid(s, i, ticket)) return FX_INTERRUPTED;
    const FxPlatform *platform = fx_port_platform();
    FxBootPkg pkg;
    FxResult r = fx_port_bootpkg_reopen(&pkg, platform->identity,
        fx_capacity_file_observer(fx_port_core_capacity(s)), s->retained_header);
    if (r != FX_OK) return r;
    if (pkg.count != s->capacity || memcmp(pkg.entries[i].stem, s->boot_rows[i].id, FX_MODULE_ID_BYTES))
        r = FX_STALE;
    if (r == FX_OK && (!demand_live(s, epoch) || !valid(s, i, ticket))) r = FX_INTERRUPTED;
    if (r == FX_OK) r = fx_port_bootpkg_advance(&pkg, i);
    if (fx_port_bootpkg_finish(&pkg) != FX_OK) r = FX_CLOSE;
    FxDiscoveredModule entry;
    if (r == FX_OK) r = fx_port_bootpkg_preflight(&pkg, i, platform->module_identity, FX_SDK_CAPS, &entry);
    if (r == FX_OK && entry.entry_abi != FX_MODULE_ENTRY_SERVICES) r = FX_CAPABILITY;
    if (r == FX_OK && (!demand_live(s, epoch) || !valid(s, i, ticket))) r = FX_INTERRUPTED;
    if (r == FX_OK) {
        /* No replay after committing a task. health/stop owns the staging buffer until it is safe. */
        s->deferred_slots &= ~(UINT64_C(1) << i);
        r = start_worker_module(s, i, &entry, pkg.raw, pkg.raw_bytes);
        record_load(s, i, 0, r);
        if (r == FX_OK) { s->pending_bootpkg = pkg.raw; pkg.raw = 0; }
    }
    fx_port_bootpkg_release(&pkg);
    return r;
}
#endif

void fx_port_load_once(FxPortState *s) {
    s->deferred_slots = s->reclaim_slots = 0u;
    fx_port_seed_accounting(s);
    FxSharedAccounts *acc = fx_port_core_accounts(s);
    FxLoadTiming *lt = fx_port_core_load_timing(s);
    const FxPlatform *platform = fx_port_platform();
    *lt = (FxLoadTiming){.cntfrq_hz = fx_load_frq_hz()};
    FxBootPkg bootpkg = {0};
    uint64_t t_disc = fx_load_ticks_now();
    /* The container names the Port application. Each WLM targets the module ABI. */
    FxResult bp_r = fx_port_bootpkg_load(&bootpkg, platform->identity,
                                         fx_capacity_file_observer(fx_port_core_capacity(s)));
    s->bootpkg_result = bp_r;
    s->static_gates = bootpkg.static_gates;
    lt->discover_ticks = fx_load_ticks_now() - t_disc;
    if (bp_r == FX_CLOSE) {
        set_load_error(s, FX_CLOSE);
    } else if (bp_r == FX_INTERRUPTED || fx_startup_service_shutting_down(fx_port_core_startup(s))) {
        fx_port_bootpkg_release(&bootpkg);
        /* A clean power-off may still retire the startup flag without starting workers. */
        if (fx_startup_service_shutting_down(fx_port_core_startup(s))) atomic_store(&s->phase, 2u);
        else set_load_error(s, FX_INTERRUPTED);
        return;
    } else if (bp_r == FX_OK) {
        load_from_bootpkg(s, platform, &bootpkg);
    } else if (bootpkg.static_gates) {
        /* Loose files have no trusted mapping to the gated catalog. */
        fx_port_bootpkg_release(&bootpkg);
        set_load_error(s, bp_r);
    } else {
        FxModuleInventory inventory = {0};
        uint8_t *bounce_raw = fx_port_allocate(32768u + 511u);
        uint8_t *bounce_buf = bounce_raw ? (uint8_t *)(((uintptr_t)bounce_raw + 511u) & ~(uintptr_t)511u) : 0;
        FxPortCardDir directory = {-1, fx_capacity_file_observer(fx_port_core_capacity(s)), bounce_buf, bounce_buf ? 32768u : 0u};
        FxModuleDirectory io;
        fx_port_card_dir_io(&directory, &io);
        FxIndexMemory mem = {0, fx_port_map_allocate, fx_port_map_release};
        FxResult r = fx_modules_discover_accounted_ex(&io, platform->module_identity, FX_SDK_CAPS,
            s->scratch, sizeof(s->scratch), &inventory, mem,
            fx_account_observer(&acc->indexes), fx_account_observer(&acc->inspect), FX_DISCOVER_ENUMERATE_ONLY);
        lt->discover_ticks = fx_load_ticks_now() - t_disc;
        lt->modules_enumerated = inventory.count;
        if (r == FX_OK) r = fx_port_alloc_module_slots(s, acc, inventory.count);
        if (r == FX_OK) r = fx_port_match_retained(s, 0, inventory.entries);
        if (r != FX_OK && r != FX_EMPTY) { set_load_error(s, r); }
        else {
            FxStartupService *startup = fx_port_core_startup(s);
            uint32_t started = 0u;
            for (uint32_t i = 0u; i < inventory.count && !fx_startup_service_shutting_down(startup); ++i) {
                started = i + 1u;
                if (load_one_entry(s, &directory, &io, platform, i, &inventory.entries[i])) break;
            }
            (void)wait_workers_ready(s, started);
            uint32_t loading = 1u;
            (void)atomic_compare_exchange_strong(&s->phase, &loading, 2u);
        }
        fx_modules_destroy(&inventory);
        if (bounce_raw) fx_port_release(bounce_raw);
    }
    if (fx_startup_service_shutting_down(fx_port_core_startup(s))) return;
    uint64_t finish = fx_load_ticks_now();
    const FxPortHal *hal = fx_port_hal();
    if (hal->features && hal->features->on_modules_started) hal->features->on_modules_started(s);
    if (!fx_startup_service_shutting_down(fx_port_core_startup(s))) fx_port_refresh_core(s);
    s->finish_ticks = fx_load_ticks_now() - finish;
}

FxResult fx_port_start_modules(void *context) {
    FxPortState *s = context;
    if (fx_startup_service_shutting_down(fx_port_core_startup(s))) return FX_STATE;
    FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_acquire);
    if (m) {
        FxResult r = fx_module_manager_freeze(&m->manager);
        if (r != FX_OK) return r;
    }
    uint32_t zero = 0u;
    if (!atomic_compare_exchange_strong(&s->activation, &zero, 1u)) return FX_STATE;
    atomic_store(&s->phase, 1u);
    s->guard_ticks = s->finish_ticks = 0u;
    s->replay_pairs = 0u;
    s->load_start = fx_load_ticks_now();
    fx_port_load_once(s);
    s->load_finish = fx_load_ticks_now();
    return atomic_load(&s->phase) == 2u ? FX_OK : FX_IO;
}

static void release_pending(FxPortState *s) {
    if (s->pending_bootpkg) { fx_port_release(s->pending_bootpkg); s->pending_bootpkg = 0; }
}

FxResult fx_port_startup_health(void *context) {
    FxPortState *s = context;
    uint32_t mphase = atomic_load_explicit(&s->phase, memory_order_acquire);
    if (mphase < 2u) return FX_BUSY;
    if (mphase > 2u) {
        uint32_t err = atomic_load_explicit(&s->error, memory_order_acquire);
        return err ? (FxResult)err : FX_IO;
    }
    int pending = 0;
    for (uint32_t i = 0u; i < atomic_load(&s->modules); ++i) {
        if (s->residents[i]) {
            if (fx_resident_phase(s->residents[i]) == FX_RESIDENT_LOADING) pending = 1;
            continue;
        }
        if (s->workers[i] && fx_port_worker_phase(s->workers[i]) == FX_PORT_WORKER_LOADING)
            pending = 1;
    }
    if (!pending) release_pending(s);
    return pending ? FX_BUSY : FX_OK;
}

FxResult fx_port_startup_stop(void *context, uint32_t ep) {
    FxPortState *s = context;
    FxStartupService *startup = fx_port_core_startup(s);
    if (!fx_sd_same_active(&startup->shutdown_epoch, ep)) return FX_BUSY;
    FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_acquire);
    if (m) fx_module_manager_shutdown(&m->manager);
    fx_ptp_enable(fx_port_core_ptp(s), 0);
    FxObservation *obs = fx_port_menu_observation(0);
    if (obs) fx_observation_cancel(obs, FX_OBS_LOCAL_REVOKE);
    const FxPortHal *hal = fx_port_hal();
    fx_linux_revoke();
    int pending = !fx_rtos_quiesced() || !fx_linux_quiesced() ||
                  (obs && !fx_observation_quiesced(obs));
    for (uint32_t i = 0u; i < atomic_load(&s->modules); ++i) {
        if (s->residents[i]) {
            FxResident *res = s->residents[i];
            fx_resident_request_stop(res, 0u);
            FxResult pr = fx_resident_poll(res);
            FxPlatformOwner *ro = fx_resident_owner(res);
            fx_native_scene_poll(ro);
            uint32_t rph = fx_resident_phase(res);
            if (pr == FX_BUSY || fx_native_scene_needs_poll(ro) ||
                (rph != FX_RESIDENT_STOPPED && rph != FX_RESIDENT_FAULT))
                pending = 1;
            continue;
        }
        if (!s->workers[i]) continue;
        fx_port_worker_shutdown(s->workers[i]);
        if (s->services && s->services[i] && fx_native_scene_needs_poll(&s->services[i]->platform))
            pending = 1;
        if (!fx_port_worker_quiesced(s->workers[i])) pending = 1;
    }
    if (pending) return FX_BUSY;
    /* STOP callbacks still own their service leases until the workers acknowledge. */
    if (hal->features && hal->features->on_shutdown_stop) hal->features->on_shutdown_stop(s);
    if (hal->features && hal->features->extra_quiesced && !hal->features->extra_quiesced(s)) return FX_BUSY;
    release_pending(s);
    s->workers_stopped = 1u;
#ifdef FX_CARD_PORT_INPUTS
    if (atomic_load_explicit(&s->nvm_guard_latched, memory_order_acquire) == 1u) {
        if (!fx_sd_cleanup_open(&startup->shutdown_epoch, ep)) return FX_TIMEOUT;
        int nvm_rc = FX_BUSY;
        for (uint32_t i = 0u; i < 250u && fx_sd_cleanup_open(&startup->shutdown_epoch, ep); ++i) {
            if (fx_port_media_removed()) return FX_OK;
            nvm_rc = fx_card_port_nvm_poll(0u, 1);
            if (nvm_rc != FX_BUSY) break;
            (void)fx_port_task_delay_ticks(2u);
        }
        if (nvm_rc == FX_BUSY) return FX_TIMEOUT;
        if (nvm_rc != FX_OK) return (FxResult)nvm_rc;
    }
#endif
    return FX_OK;
}

uint64_t fx_port_startup_token(void *context) {
    (void)context;
    uint64_t counter;
    __asm__ volatile("mrs %0,cntpct_el0" : "=r"(counter));
    return counter;
}
