/* The request state machine of hot_load.c against a small model of the worker,
 * the card and the boot package. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hot_load.h"
#include "catalog.h"
#include "boot_package_cache.h"
#include "boot_package_sync.h"
#include "fenestra_gate.h"
#include "module_worker.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

enum { GOOD, FAULTS, NEVER_ENTERS, NO_MEMORY, DAMAGED };
struct FxZ63ModuleWorker { FxDiscoveredModule entry; uint32_t phase, entered, stop, stuck, generation; };

static FxZ63PortState *port;
static struct { char id[16]; uint8_t version, kind, present, stuck; } card[4];
static FxZ63ModuleWorker *places[12];
static uint64_t now = 1000u;
static uint32_t mask = 7u, mounted, aborted, recording, quiet, media_out, may_start, bg_done;
static uint32_t live_holders, live_blocks, refreshed, waiting, gate_calls, last_present, kept_gone, prunes;

extern _Atomic uint32_t fx_z63_cfg_busy;
_Atomic uint32_t fx_z63_cfg_busy;
int fx_card_port_boot_aborted(void) { return (int)aborted; }
int fx_card_port_card_mounted(void) { return (int)mounted; }
int fx_z63_item51_record_busy(void) { return (int)recording; }
int fx_z63_port_card_quiet(const FxZ63PortState *s) { (void)s; return (int)quiet; }
int fx_z63_port_media_removed(void) { return (int)media_out; }
int fx_z63_port_admits_modules(void) { return 1; }
int fx_z63_port_can_start_workers(void) { return (int)may_start; }
void fx_z63_startup_diag(FxZ63StartupDiag *d) { memset(d, 0, sizeof(*d)); d->bg_done = bg_done; }
uint64_t fx_card_boot_clock_ms(void *c) { (void)c; return now; }
void *fx_card_boot_allocate(void *c, uint32_t n) { (void)c; if (n > 300000u) return 0; ++live_blocks; return malloc(n); }
void fx_card_boot_release(void *c, void *p) { (void)c; --live_blocks; free(p); }
uint32_t fx_z63_startup_worker_capacity(void) { return 4u; }
void fx_z63_startup_record(FxZ63PortState *s, uint32_t i, const char *n, uint32_t st, FxResult r, uint32_t p,
                           uint64_t b, const FxZ63PluginFail *f) {
    (void)s; (void)n; (void)st; (void)r; (void)p; (void)b; (void)f; assert(i < 4u);
}
void fx_z63_fenestra_gate_module(FxZ63PortState *p, uint32_t code, int present) {
    (void)p; (void)code; ++gate_calls; last_present = (uint32_t)present;
}
uint32_t z63_feature_code_for_manifest_id(const char *f) { (void)f; return 0u; }
const uint8_t *fx_z63_boot_pkg_menu_cache_get(uint32_t *n) { *n = 0u; return 0; }
int fx_boot_menu_cache_lookup_mod(const uint8_t *r, uint32_t b, const char *m, char f[FX_BPKG_MENU_FID_BYTES],
                                  uint32_t *g) { (void)r; (void)b; (void)m; (void)f; (void)g; return 0; }
FxResult z63_menu2_load_cache(FxZ63PortState *s, const uint8_t *r, uint32_t b,
                              const char (*p)[FX_BPKG_MENU_MOD_BYTES], uint32_t n) {
    (void)s; (void)r; (void)b; (void)p; (void)n; return FX_OK;
}
/* One row of the menu that was switched on without a running plugin. */
static const char *row_id;
static int row_state; /* 0 nothing to do, 1 wanted, 2 after a restart */
int z63_menu2_next_load(FxZ63PortState *s, char id[FX_BPKG_MENU_MOD_BYTES]) {
    (void)s;
    if (row_state != 1) return 0;
    strcpy(id, row_id);
    return 1;
}
void z63_menu2_load_result(FxZ63PortState *s, const char *id, int loaded) {
    (void)s;
    assert(!strcmp(id, row_id));
    if (row_state == 1) row_state = loaded ? 0 : 2;
}
void z63_menu2_prune_missing(FxZ63PortState *s, const char (*p)[FX_BPKG_MENU_MOD_BYTES], uint32_t n) {
    (void)s; (void)p; (void)n; ++prunes;
}
void fx_z63_boot_pkg_sync_refresh(const FxZ63PortState *s) { (void)s; ++refreshed; waiting = 3u; }
int fx_z63_boot_pkg_sync_waiting(void) { return waiting ? (--waiting, 1) : 0; }

static uint32_t index_of(const char *id) {
    for (uint32_t i = 0u; i < 4u; ++i)
        if (!strncmp(card[i].id, id, strlen(card[i].id)) && card[i].id[0]) return i;
    assert(0 && "unknown plugin");
    return 0u;
}
int fx_z63_boot_pkg_should_include(const char *id, int master, uint64_t enabled) {
    return master && (enabled >> index_of(id) & 1u) != 0u;
}
FxResult fx_z63_catalog_list(FxZ63CatalogFile *out, uint32_t cap, uint32_t *count) {
    *count = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        if (!card[i].present) continue;
        assert(*count < cap);
        FxZ63CatalogFile *f = &out[(*count)++];
        memset(f, 0, sizeof(*f));
        strcpy(f->id, card[i].id);
        snprintf(f->file, sizeof(f->file), "%s.wlm", card[i].id);
        f->bytes = 512u;
    }
    return FX_OK;
}
static FxZ63BootPkgHolder *hold(void) {
    FxZ63BootPkgHolder *h = calloc(1u, sizeof(*h));
    h->buffer = malloc(512u); h->bytes = 512u; atomic_init(&h->refs, 1u); ++live_holders;
    return h;
}
void fx_z63_boot_pkg_retain(FxZ63BootPkgHolder *h) { atomic_fetch_add(&h->refs, 1u); }
void fx_z63_boot_pkg_release(FxZ63BootPkgHolder *h) {
    if (atomic_fetch_sub(&h->refs, 1u) != 1u) return;
    --live_holders; free(h->buffer); free(h);
}
static void describe(FxDiscoveredModule *e, uint32_t i, uint8_t version, uint8_t kind) {
    memset(e, 0, sizeof(*e));
    snprintf(e->file, sizeof(e->file), "%s.wlm", card[i].id);
    e->bytes = 512u; e->digest[0] = version; e->digest[1] = kind;
}
FxResult fx_z63_catalog_read(const FxZ63CatalogFile *f, FxDiscoveredModule *e, FxZ63BootPkgHolder **h) {
    const uint32_t i = index_of(f->id);
    if (card[i].kind == DAMAGED) return FX_INTEGRITY;
    describe(e, i, card[i].version, card[i].kind);
    *h = hold();
    return FX_OK;
}
FxResult fx_z63_catalog_read_kept(const char *id, const uint8_t digest[32], uint32_t bytes, FxZ63BootPkgHolder **h) {
    (void)id; (void)digest; assert(bytes == 512u);
    if (kept_gone) return FX_EMPTY;
    *h = hold();
    return FX_OK;
}
FxResult fx_z63_worker_start_pkg(const FxDiscoveredModule *e, uint32_t owner, uint32_t generation,
                                 FxZ63BootPkgHolder *h, const uint8_t *data, uint32_t bytes,
                                 const uint8_t digest[32], FxZ63ModuleWorker **out, FxZ63PluginFail *fail) {
    (void)fail; (void)digest;
    assert(!*out && owner && generation && h && data == h->buffer && bytes == 512u);
    if (e->digest[1] == NO_MEMORY) return FX_BUDGET;
    FxZ63ModuleWorker *w = calloc(1u, sizeof(*w));
    w->entry = *e; w->generation = generation;
    w->phase = FX_Z63_WORKER_LOADING;
    *out = w;
    return FX_OK;
}
void fx_z63_worker_request_stop(FxZ63ModuleWorker *w) { w->stop = 1u; }
uint32_t fx_z63_worker_phase(const FxZ63ModuleWorker *w) { return w ? w->phase : FX_Z63_WORKER_STOPPED; }
FxResult fx_z63_worker_result(const FxZ63ModuleWorker *w) { (void)w; return FX_IO; }
const char *fx_z63_worker_name(const FxZ63ModuleWorker *w) { return w->entry.file; }
int fx_z63_worker_entered(const FxZ63ModuleWorker *w) { return (int)w->entered; }
const FxDiscoveredModule *fx_z63_worker_entry(const FxZ63ModuleWorker *w) { return &w->entry; }
uint32_t fx_z63_worker_heap_reserved(void) { return 0u; }
FxResult fx_z63_worker_unload_prepare(FxZ63ModuleWorker *w) { assert(!w->stop); return FX_OK; }
FxResult fx_z63_worker_unload(FxZ63ModuleWorker *w) {
    if (w->phase != FX_Z63_WORKER_STOPPED && w->phase != FX_Z63_WORKER_FAULT) return FX_BUSY;
    if (w->stuck) return FX_STATE;
    free(w);
    return FX_OK;
}

static void step(void) {
    now += 33u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        FxZ63ModuleWorker *w = places[i];
        if (!w || w->phase >= FX_Z63_WORKER_STOPPED) continue;
        if (w->stop) { w->phase = FX_Z63_WORKER_STOPPED; continue; }
        if (w->entry.digest[1] == NEVER_ENTERS) continue;
        if (w->phase == FX_Z63_WORKER_LOADING) { w->phase = FX_Z63_WORKER_ACTIVE; w->entered = 1u; }
        else if (w->entry.digest[1] == FAULTS) w->phase = FX_Z63_WORKER_FAULT;
    }
    fx_z63_hot_tick(port);
}
static FxZ63HotSnapshot run(uint32_t op, const char *id) {
    FxZ63HotSnapshot s;
    assert(fx_z63_hot_request(port, op, id) == FX_Z63_HOT_OK);
    assert(fx_z63_hot_ui() == FX_Z63_HOT_UI_WORKING);
    assert(fx_z63_hot_request(port, FX_Z63_HOT_APPLY, 0) == FX_Z63_HOT_ERR_BUSY);
    assert(fx_z63_hot_ui() == FX_Z63_HOT_UI_WORKING);
    for (uint32_t i = 0u; i < 3000u; ++i) {
        step();
        fx_z63_hot_snapshot(port, &s);
        if (!s.active) {
            assert(!live_holders && !live_blocks); /* files and lists are given back */
            return s;
        }
    }
    assert(0 && "request never ended");
    return s;
}
static uint32_t version_of(uint32_t place) { return places[place] ? places[place]->entry.digest[0] : 0u; }

static void refusals(void) {
    struct { uint32_t *word, bad, good, expect; } plain[] = {
        {&mounted, 0u, 1u, FX_Z63_HOT_ERR_NOT_READY}, {&media_out, 1u, 0u, FX_Z63_HOT_ERR_NOT_READY},
        {&aborted, 1u, 0u, FX_Z63_HOT_ERR_NOT_READY}, {&quiet, 1u, 0u, FX_Z63_HOT_ERR_NOT_READY},
        {&may_start, 0u, 1u, FX_Z63_HOT_ERR_NOT_READY}, {&bg_done, 0u, 1u, FX_Z63_HOT_ERR_NOT_READY},
        {&recording, 1u, 0u, FX_Z63_HOT_ERR_BUSY}};
    for (uint32_t i = 0u; i < sizeof(plain) / sizeof(*plain); ++i) {
        *plain[i].word = plain[i].bad;
        assert(fx_z63_hot_request(port, FX_Z63_HOT_APPLY, 0) == plain[i].expect);
        assert(fx_z63_hot_ui() == FX_Z63_HOT_UI_REFUSED);
        *plain[i].word = plain[i].good;
    }
    struct { _Atomic uint32_t *word; uint32_t bad, good, expect; } state[] = {
        {&port->app_ready, 0u, 1u, FX_Z63_HOT_ERR_NOT_READY},
        {&port->settings, FX_Z63_SETTINGS_STOP, 0u, FX_Z63_HOT_ERR_NOT_READY},
        {&port->cleanup_claimed, 1u, 0u, FX_Z63_HOT_ERR_NOT_READY},
        {&port->record.requested, 1u, 0u, FX_Z63_HOT_ERR_BUSY}, {&port->record.bound, 1u, 0u, FX_Z63_HOT_ERR_BUSY}};
    for (uint32_t i = 0u; i < sizeof(state) / sizeof(*state); ++i) {
        atomic_store(state[i].word, state[i].bad);
        assert(fx_z63_hot_request(port, FX_Z63_HOT_APPLY, 0) == state[i].expect);
        atomic_store(state[i].word, state[i].good);
    }
    port->precapture.used = 1u;
    assert(fx_z63_hot_request(port, FX_Z63_HOT_APPLY, 0) == FX_Z63_HOT_ERR_BUSY);
    port->precapture.used = 0u;
    assert(fx_z63_hot_request(port, 0u, 0) == FX_Z63_HOT_ERR_ARGUMENT);
    assert(fx_z63_hot_request(port, FX_Z63_HOT_LOAD, "") == FX_Z63_HOT_ERR_ARGUMENT);
    assert(fx_z63_hot_request(0, FX_Z63_HOT_APPLY, 0) == FX_Z63_HOT_ERR_NOT_READY);
}

static FxZ63HotSnapshot settle(uint32_t steps) {
    FxZ63HotSnapshot s;
    while (steps--) step();
    fx_z63_hot_snapshot(port, &s);
    return s;
}

/* A switch turned on in the menu loads its plugin without another key press. */
static void switched_on(void) {
    const uint64_t kept_mask = port->fenestra_adapter.gate.enabled_mask;
    FxZ63HotSnapshot s = run(FX_Z63_HOT_STOP, "beta");
    FxZ63ModuleWorker *const alpha = places[0];
    const uint32_t ui = s.ui, loads = s.loads;
    assert(!places[1]);
    row_id = "beta";
    card[1].kind = GOOD;

    /* A recording holds it back and does not use up the wish. */
    recording = 1u; row_state = 1;
    s = settle(100u);
    assert(!places[1] && !s.active && row_state == 1 && s.loads == loads);
    recording = 0u;
    s = settle(400u);
    assert(places[1] && places[1]->phase == FX_Z63_WORKER_ACTIVE && row_state == 0);
    assert(s.loads == loads + 1u && places[0] == alpha && !alpha->stop && s.ui == ui && !live_blocks && !live_holders);

    /* It does not run: said once, not tried again and again. */
    s = run(FX_Z63_HOT_STOP, "beta");
    card[1].kind = NO_MEMORY; row_state = 1;
    s = settle(400u);
    assert(!places[1] && row_state == 2 && !s.active && s.failed);
    const uint32_t failed = s.failed;
    s = settle(400u);
    assert(s.failed == failed && row_state == 2);
    card[1].kind = GOOD;

    /* Nothing can be started any more before the next power-on. */
    may_start = 0u; row_state = 1;
    s = settle(5u);
    assert(row_state == 2 && !places[1] && s.failed == failed);
    may_start = 1u;

    /* Off again before the load began: the switch wins. */
    port->fenestra_adapter.gate.enabled_mask = kept_mask & ~UINT64_C(2);
    row_state = 1;
    s = settle(5u);
    assert(!places[1] && !s.active);
    row_state = 0;
    port->fenestra_adapter.gate.enabled_mask = kept_mask;
    s = run(FX_Z63_HOT_LOAD, "beta");
    assert(places[1]);
}

int main(void) {
    FxZ63HotSnapshot s;
    port = calloc(1u, sizeof(*port));
    static const char *const ids[4] = {"alpha", "beta", "gamma", "delta"};
    for (uint32_t i = 0u; i < 4u; ++i) { strcpy(card[i].id, ids[i]); card[i].version = 1u; card[i].present = i < 3u; }
    port->workers = places;
    atomic_store(&port->app_ready, 1u);
    atomic_store(&port->fenestra_master_on, 1u);
    port->fenestra_adapter.gate.enabled_mask = mask;
    mounted = may_start = bg_done = 1u;

    /* Nothing asked: nothing done, not even a look at the card. */
    for (uint32_t i = 0u; i < 50u; ++i) step();
    fx_z63_hot_snapshot(port, &s);
    assert(!s.requests && !s.loads && s.ui == FX_Z63_HOT_UI_IDLE && !live_blocks);
    refusals();

    s = run(FX_Z63_HOT_APPLY, 0);
    assert(s.loads == 3u && s.workers == 3u && !s.failed && s.ui == FX_Z63_HOT_UI_DONE && refreshed == 1u);
    FxZ63ModuleWorker *const alpha = places[0], *const gamma = places[2];

    /* Same files again: the plugins stay as they are. */
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(s.loads == 3u && places[0] == alpha && refreshed == 1u);

    /* Switched off and on, twenty times. */
    for (uint32_t i = 0u; i < 20u; ++i) {
        port->fenestra_adapter.gate.enabled_mask = 5u;
        s = run(FX_Z63_HOT_APPLY, 0);
        assert(!places[1] && s.workers == 2u);
        port->fenestra_adapter.gate.enabled_mask = 7u;
        s = run(FX_Z63_HOT_APPLY, 0);
        assert(places[1] && s.workers == 3u);
    }
    assert(s.loads == 23u && s.unloads == 20u && !s.failed && places[0] == alpha && places[2] == gamma);

    /* A new version replaces only its own plugin. */
    card[1].version = 2u;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(version_of(1u) == 2u && s.replaced == 1u && places[0] == alpha && places[2] == gamma);

    /* Damaged file: the running one is not even stopped. */
    FxZ63ModuleWorker *beta = places[1];
    card[1].version = 3u; card[1].kind = DAMAGED;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(places[1] == beta && !beta->stop && s.last_error == FX_Z63_HOT_ERR_FILE && s.ui == FX_Z63_HOT_UI_FAILED);

    /* No copy of the running version can be found: it is left alone. */
    card[1].kind = GOOD; kept_gone = 1u;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(places[1] == beta && !beta->stop && s.last_error == FX_Z63_HOT_ERR_NO_COPY);
    kept_gone = 0u;

    /* New versions that do not run: the old one comes back, the package keeps it. */
    const uint32_t package = refreshed;
    for (uint8_t kind = FAULTS; kind <= NO_MEMORY; ++kind) {
        const uint32_t back = s.rolled_back;
        card[1].kind = kind;
        s = run(FX_Z63_HOT_APPLY, 0);
        assert(version_of(1u) == 2u && places[1]->phase == FX_Z63_WORKER_ACTIVE);
        assert(s.rolled_back == back + 1u && s.last_error == FX_Z63_HOT_ERR_START && refreshed == package);
        assert(places[0] == alpha && places[2] == gamma && !s.needs_restart);
    }
    card[1].kind = GOOD;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(version_of(1u) == 3u && !s.last_error && s.ui == FX_Z63_HOT_UI_DONE);

    /* One plugin by name. */
    s = run(FX_Z63_HOT_STOP, "beta");
    assert(!places[1] && s.workers == 2u && last_present == 0u);
    s = run(FX_Z63_HOT_LOAD, "beta");
    assert(places[1] && last_present == 1u);
    beta = places[1];
    const uint32_t generation = beta->generation;
    s = run(FX_Z63_HOT_LOAD, "beta");
    assert(places[1] == beta);
    s = run(FX_Z63_HOT_RELOAD, "beta");
    assert(places[1]->generation > generation && places[0] == alpha && !s.last_error);
    s = run(FX_Z63_HOT_LOAD, "delta"); /* its switch is off */
    assert(!places[3] && s.last_error == FX_Z63_HOT_ERR_ARGUMENT);

    switched_on();

    /* A plugin that faulted by itself is started again. */
    places[2]->phase = FX_Z63_WORKER_FAULT;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(places[2]->phase == FX_Z63_WORKER_ACTIVE && !s.last_error);

    /* The file is gone from the card. */
    card[2].present = 0u;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(!places[2] && s.workers == 2u);
    card[2].present = 1u;
    s = run(FX_Z63_HOT_APPLY, 0);

    /* Recording starts while a plugin is in hand: that one is finished, the next not begun. */
    card[0].version = card[1].version = 9u;
    assert(fx_z63_hot_request(port, FX_Z63_HOT_APPLY, 0) == FX_Z63_HOT_OK);
    while (!places[0] || !places[0]->stop) step();
    recording = 1u;
    do { step(); fx_z63_hot_snapshot(port, &s); } while (s.active);
    assert(version_of(0u) == 9u && version_of(1u) == 3u && places[0]->phase == FX_Z63_WORKER_ACTIVE);
    assert(s.last_error == FX_Z63_HOT_ERR_BUSY && s.ui == FX_Z63_HOT_UI_FAILED && !live_blocks && !live_holders);
    recording = 0u;

    /* Hooks that do not come off: the memory stays, and the user is told. */
    places[1]->stuck = 1u;
    s = run(FX_Z63_HOT_APPLY, 0);
    assert(s.needs_restart == 1u && s.last_error == FX_Z63_HOT_ERR_RESTART && s.ui == FX_Z63_HOT_UI_RESTART);
    assert(places[1] && places[0]->phase == FX_Z63_WORKER_ACTIVE);

    s = run(FX_Z63_HOT_PROBE, 0);
    assert(s.max_free > 290000u && s.max_free <= 300000u);
    assert(gate_calls && prunes);
    printf("hot-load: %u requests, %u loads, %u rolled back\n", (unsigned)s.requests, (unsigned)s.loads,
           (unsigned)s.rolled_back);
    return 0;
}
