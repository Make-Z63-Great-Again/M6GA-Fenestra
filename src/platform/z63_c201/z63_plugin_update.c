/* Only the loader reads update files and selects replacement images. */
#include "z63_features.h"
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_Z63_SHUTDOWN_CLEANUP)
#include "../common/port_bootpkg.h"
#include "fenestra_memory.h"
#include "module_services/recording_state.h"
#include "z63_debug_control.h"

extern int fx_z63_app_ready(void);
extern uint32_t fxi_pc_plan_release(void);
/* The intermediate native link has no camera services. */
#pragma weak fx_z63_recording_phase
#pragma weak fxi_pc_plan_release

int fx_z63_plugins_ready(FxPortState *s, FxZ63FeatureState *fs, uint32_t epoch) {
    FxStartupService *st = fx_port_core_startup(s);
    return s->static_gates && s->boot_settled && s->phase == 2u && fs->gate.booted &&
        fs->gate.master_on && fx_z63_app_ready() && !fx_port_media_removed() && !fx_port_format_busy() &&
        st->phase == FX_STARTUP_RUNNING && !st->abnormal_flag && !st->command &&
        st->shutdown_epoch == epoch && !fx_startup_service_shutting_down(st) &&
        fx_z63_recording_phase && fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE &&
        fxi_pc_plan_release && !fxi_pc_plan_release() && fx_card_port_card_mounted();
}

static int update_ready(FxPortState *s, FxZ63FeatureState *fs, uint32_t epoch) {
    return !s->pending_bootpkg && !fs->gate.dirty && !fs->gate.saving && !fs->gate.save_error &&
        fx_z63_plugins_ready(s, fs, epoch);
}

/* A different directory cannot transfer a boot permission to a new identity. */
static FxResult changed_slot(const FxBootPkg *base, const FxBootPkg *next, uint32_t *index) {
    if (base->count != next->count || base->directory_bytes != next->directory_bytes ||
        base->asset_bytes != next->asset_bytes ||
        memcmp(base->directory + base->menu_offset, next->directory + next->menu_offset,
               base->directory_bytes - base->menu_offset)) return FX_INTEGRITY;
    uint32_t changed = UINT32_MAX;
    for (uint32_t i = 0; i < base->count; ++i) {
        const FxBootPkgEntry *a = &base->entries[i], *b = &next->entries[i];
        if (memcmp(a->stem, b->stem, sizeof(a->stem))) return FX_INTEGRITY;
        if (a->size == b->size && !memcmp(a->sha256, b->sha256, 32u)) continue;
        if (changed != UINT32_MAX) return FX_CAPABILITY;
        changed = i;
    }
    *index = changed;
    return FX_OK;
}

static FxResult inspect_entry(FxBootPkg *pkg, uint32_t i, FxDiscoveredModule *e) {
    const uint8_t *identity = fx_port_platform()->module_identity;
    FxResult r = fx_port_bootpkg_advance(pkg, i);
    if (r == FX_OK) r = fx_port_bootpkg_preflight(pkg, i, identity, FX_SDK_CAPS, e);
    if (r != FX_OK) return r;
    if (e->entry_abi != FX_MODULE_ENTRY_SERVICES) return FX_CAPABILITY;
    FxModule meta;
    return fx_module_inspect(fx_port_bootpkg_entry_data(pkg, i, 0), e->bytes, identity,
                             FX_SDK_CAPS, e->image_bytes, &meta);
}

static int eligible(FxPortState *s, FxZ63FeatureState *fs, uint32_t i) {
    uint64_t mask = UINT64_C(1) << i;
    uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[i];
    if (!(fs->gate.next_mask & fs->gate.catalog_mask & bit) || ((fs->isolated_slots | fs->switch_pending) & mask) ||
        s->residents[i] || (s->owners[i] && !s->workers[i])) return 0;
    if (fs->debug_slot == i + 1u && (fx_z63_debug_session() || !fx_z63_debug_ctrl_quiesced(s))) return 0;
    uint32_t phase = fx_port_worker_phase(s->workers[i]);
    if (s->deferred_slots & mask) return !s->workers[i] || phase == FX_PORT_WORKER_QUIESCED;
    return phase == FX_PORT_WORKER_ACTIVE;
}

static FxResult inspect_pair(FxPortState *s, FxZ63FeatureState *fs, uint32_t epoch, uint32_t i,
                             FxBootPkg *base, FxBootPkg *next, FxDiscoveredModule *after) {
    FxDiscoveredModule before;
    if (!update_ready(s, fs, epoch)) return FX_INTERRUPTED;
    FxResult r = inspect_entry(base, i, &before);
    if (r != FX_OK) return r;
    if (!update_ready(s, fs, epoch)) return FX_INTERRUPTED;
    r = inspect_entry(next, i, after);
    if (r != FX_OK) return r;
    if (before.required != after->required || before.optional != after->optional ||
        memcmp(&before.stacks, &after->stacks, sizeof(after->stacks))) return FX_CAPABILITY;
    return FX_OK;
}

static uint32_t progress(FxPortState *s, FxZ63FeatureState *fs) {
    uint32_t i = s->update_slot - 1u;
    uint64_t mask = UINT64_C(1) << i;
    FxPortModuleWorker *w = s->workers[i];
    if (fx_port_worker_phase(w) == FX_PORT_WORKER_FAULT || (fs->isolated_slots & mask)) return Z63_UPDATE_FAILED;
    if (s->deferred_slots & mask) return Z63_UPDATE_STAGED;
    if (!s->update_started) return Z63_UPDATE_WAIT;
    if (s->boot_rows[i].result != FX_OK) return Z63_UPDATE_FAILED;
    if (fx_port_worker_responded(w)) return Z63_UPDATE_LOADED;
    /* Stop waiting on the UI without cancelling a live task or freeing its buffer. */
    uint64_t hz = fx_load_frq_hz();
    return hz && fx_load_ticks_now() - s->update_started >= 5u * hz ? Z63_UPDATE_FAILED : Z63_UPDATE_LOADING;
}

/* The names come from the verified boot directory, never from an arbitrary path on the card. */
static FxResult scan_sizes(FxBootPkg *base, uint32_t *sizes) {
    FxPortCardDir dir = {-1, base->observer, 0, 0};
    FxModuleDirectory io;
    fx_port_card_dir_io(&dir, &io);
    FxResult r = io.open(&dir);
    if (r != FX_OK) return r;
    FxModuleDirectoryEntry file;
    while ((r = io.next(&dir, &file)) == FX_OK) {
        for (uint32_t i = 0; i < base->count; ++i) {
            if (!fx_port_same_file_name(file.name, base->entries[i].file)) continue;
            sizes[i] = sizes[i] || !file.bytes || file.bytes > FX_NATIVE_MODULE_PACKAGE_LIMIT
                ? UINT32_MAX : (uint32_t)file.bytes;
            break;
        }
    }
    if (io.close(&dir) != FX_OK) return FX_CLOSE;
    return r == FX_EMPTY ? FX_OK : r;
}

static FxResult select_file(FxPortState *s, FxZ63FeatureState *fs, FxBootPkg *base,
                            uint32_t i, uint32_t bytes, uint32_t epoch) {
    FxPortBootRow *row = &s->boot_rows[i];
    const FxBootPkgEntry *e = &base->entries[i];
    uint64_t mask = UINT64_C(1) << i;
    uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[i];
    if (!(fs->gate.catalog_mask & bit)) return FX_EMPTY;
    if (memcmp(row->id, e->stem, sizeof(row->id))) return FX_STALE;
    if (s->update_slot == i + 1u || s->residents[i] || (fs->isolated_slots & mask) ||
        (fs->switch_pending & mask) || (i + 1u == fs->debug_slot &&
        (fx_z63_debug_session() || !fx_z63_debug_ctrl_quiesced(s)))) return FX_BUSY;
    uint8_t *data = 0;
    FxResult r = fx_port_read_plugin(base->observer, e->file, bytes, &data);
    if (r != FX_OK) return r;
    uint8_t digest[32];
    fx_sha256(data, bytes, digest);
    if (!memcmp(digest, row->loose.bytes ? row->loose.digest : e->sha256, sizeof(digest))) {
        fx_port_release(data);
        return FX_EMPTY;
    }
    FxDiscoveredModule before;
    r = update_ready(s, fs, epoch) ? inspect_entry(base, i, &before) : FX_INTERRUPTED;
    if (r == FX_OK) {
        FxDiscoveredModule after = before;
        const uint8_t *id = fx_port_platform()->module_identity;
        r = fx_port_preflight_header(data, bytes, bytes, id, FX_SDK_CAPS, &after);
        FxModule meta;
        if (r == FX_OK) r = fx_module_inspect(data, bytes, id, FX_SDK_CAPS, after.image_bytes, &meta);
        if (r == FX_OK && (after.entry_abi != before.entry_abi || after.required != before.required ||
            after.optional != before.optional || memcmp(&after.stacks, &before.stacks, sizeof(after.stacks))))
            r = FX_CAPABILITY;
        if (r == FX_OK && (!update_ready(s, fs, epoch) || (fs->switch_pending & mask))) r = FX_INTERRUPTED;
        if (r == FX_OK) {
            memcpy(after.digest, digest, sizeof(digest));
            row->loose = after;
            if (!memcmp(digest, e->sha256, sizeof(digest))) row->loose.bytes = 0;
            if (fs->gate.next_mask & bit) {
                if (row->loose.bytes) { row->staged = data; data = 0; }
                fs->reload_slots |= mask;
                fs->scan_wait |= mask;
                atomic_fetch_and(&fs->switch_failed, ~mask);
                atomic_fetch_or(&fs->switch_pending, mask);
            }
        }
    }
    if (data) fx_port_release(data);
    return r;
}

static uint32_t scan_plugins(FxPortState *s, FxZ63FeatureState *fs, uint32_t epoch) {
    FxBootPkg base;
    FxResult r = fx_port_bootpkg_reopen(&base, fx_port_platform()->identity,
        fx_capacity_file_observer(fx_port_core_capacity(s)), s->retained_header);
    if (r != FX_OK) return Z63_UPDATE_INVALID;
    uint32_t sizes[FX_PORT_BOOT_ROWS] = {0};
    r = base.count == s->capacity && base.count == fs->menu2.catalog_count
        ? scan_sizes(&base, sizes) : FX_STALE;
    uint32_t status = Z63_UPDATE_MISSING;
    for (uint32_t i = 0; r == FX_OK && i < base.count; ++i) {
        if (!sizes[i]) continue;
        if (!update_ready(s, fs, epoch)) { status = Z63_UPDATE_BUSY; break; }
        FxResult selected = select_file(s, fs, &base, i, sizes[i], epoch);
        if (selected == FX_EMPTY) {
            if (status == Z63_UPDATE_MISSING) status = Z63_UPDATE_SAME;
        } else if (selected == FX_OK) {
            if (status == Z63_UPDATE_MISSING || status == Z63_UPDATE_SAME) status = Z63_UPDATE_STAGED;
        } else if (selected == FX_INTERRUPTED || selected == FX_BUSY) status = Z63_UPDATE_BUSY;
        else status = Z63_UPDATE_INVALID;
    }
    if (fx_port_bootpkg_finish(&base) != FX_OK || (r != FX_OK && r != FX_EMPTY)) status = Z63_UPDATE_INVALID;
    fx_port_bootpkg_release(&base);
    fs->scan_result = status == Z63_UPDATE_STAGED ? Z63_UPDATE_LOADED : status;
    return fs->scan_wait ? Z63_UPDATE_LOADING : status;
}

static uint32_t stage(FxPortState *s, FxZ63FeatureState *fs, uint32_t epoch) {
    FxBootPkg base, next;
    const FxPlatform *platform = fx_port_platform();
    FxFileObserver observer = fx_capacity_file_observer(fx_port_core_capacity(s));
    FxResult r = fx_port_bootpkg_update(&next, platform->identity, observer);
    if (r == FX_INTERRUPTED || r == FX_BUDGET) return Z63_UPDATE_BUSY;
    if (r == FX_EMPTY) {
        if (!update_ready(s, fs, epoch)) return Z63_UPDATE_BUSY;
        if (!s->update_data) s->update_slot = 0u;
        return scan_plugins(s, fs, epoch);
    }
    if (r != FX_OK) return Z63_UPDATE_INVALID;
    if (!update_ready(s, fs, epoch)) { fx_port_bootpkg_release(&next); return Z63_UPDATE_BUSY; }
    r = fx_port_bootpkg_reopen(&base, platform->identity, observer, s->retained_header);
    uint32_t i = UINT32_MAX;
    if (r == FX_OK && base.count != s->capacity) r = FX_STALE;
    if (r == FX_OK) r = changed_slot(&base, &next, &i);
    int restore = i == UINT32_MAX;
    if (restore && s->update_data) i = s->update_slot - 1u;
    if (r == FX_OK && i != UINT32_MAX) {
        if ((s->update_data && s->update_slot != i + 1u) || !eligible(s, fs, i)) r = FX_STATE;
        else if (!restore && s->update_data && !memcmp(s->update_entry.digest, next.entries[i].sha256, 32u))
            i = UINT32_MAX;
    }
    FxDiscoveredModule after;
    if (r == FX_OK && i != UINT32_MAX) r = inspect_pair(s, fs, epoch, i, &base, &next, &after);
    if (fx_port_bootpkg_finish(&base) != FX_OK) r = FX_CLOSE;
    if (fx_port_bootpkg_finish(&next) != FX_OK) r = FX_CLOSE;
    fx_port_bootpkg_release(&base);
    uint32_t status = Z63_UPDATE_INVALID;
    if (r == FX_STATE || r == FX_CAPABILITY) status = Z63_UPDATE_RESTART;
    else if (r == FX_INTERRUPTED || r == FX_BUDGET) status = Z63_UPDATE_BUSY;
    else if (r == FX_OK && i == UINT32_MAX) status = s->update_slot ? progress(s, fs) : Z63_UPDATE_SAME;
    else if (r == FX_OK) {
        if (!update_ready(s, fs, epoch) || !eligible(s, fs, i)) status = Z63_UPDATE_BUSY;
        else {
            /* With launch == 0 the v2 reader owns exactly one unpadded payload. */
            if (s->update_data) fx_port_release(s->update_data);
            s->update_data = restore ? 0 : next.raw;
            if (!restore) next.raw = 0;
            s->update_slot = i + 1u;
            s->update_started = 0u;
            s->update_entry = after;
            s->boot_rows[i].loose.bytes = 0u;
            memcpy(s->update_entry.digest, next.entries[i].sha256, 32u);
            uint64_t mask = UINT64_C(1) << i;
            fs->scene_attempted &= ~mask;
            if (s->deferred_slots & mask) status = Z63_UPDATE_STAGED;
            else if (s->reclaim_slots & mask) status = Z63_UPDATE_WAIT;
            else {
                fs->reload_slots |= mask;
                atomic_fetch_or(&fs->switch_pending, mask);
                status = Z63_UPDATE_LOADING;
            }
        }
    }
    fx_port_bootpkg_release(&next);
    return status;
}

/* A manual pixel update may register the idle menu, never dispatch a merge action. */
static int preload_valid(FxPortState *s, uint32_t i, uint32_t ticket) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return i + 1u == fs->pixel_slot && fs->pixel_ticket == ticket && (ticket & 3u) == PX_IDLE &&
        fx_z63_demand_allowed(fs, i + 1u) && !fs->pixel_stopping &&
        fx_port_hal()->ui.current_page() == &fx_port_core_menu(s)->page &&
        update_ready(s, fs, atomic_load(&fx_port_core_startup(s)->shutdown_epoch));
}

void fx_z63_update_tick(FxPortState *s, FxZ63FeatureState *fs) {
    uint32_t old = atomic_load(&fs->update_status), status = old;
    if (old == Z63_UPDATE_REQUEST) {
        uint32_t epoch = atomic_load(&fx_port_core_startup(s)->shutdown_epoch);
        status = update_ready(s, fs, epoch) ? stage(s, fs, epoch) : Z63_UPDATE_BUSY;
        if (status == Z63_UPDATE_STAGED && s->update_slot && s->update_slot == fs->pixel_slot) {
            uint32_t ticket = atomic_load(&fs->pixel_ticket);
            FxResult r = fx_port_start_deferred(s, s->update_slot - 1u, ticket, preload_valid);
            if (r == FX_OK) {
                atomic_store(&fs->pixel_ticket, (ticket & ~3u) | PX_STARTED);
                status = Z63_UPDATE_LOADING;
            } else if (r != FX_INTERRUPTED) status = Z63_UPDATE_FAILED;
        }
    } else if (fs->scan_wait) {
        if (!(fs->switch_pending & fs->scan_wait)) {
            status = (fs->switch_failed & fs->scan_wait) ? Z63_UPDATE_FAILED : fs->scan_result;
            fs->scan_wait = 0u;
        }
    } else if (s->update_slot && old >= Z63_UPDATE_WAIT && old <= Z63_UPDATE_LOADED) {
        uint64_t mask = UINT64_C(1) << (s->update_slot - 1u);
        if (fs->switch_failed & mask) status = Z63_UPDATE_FAILED;
        else if (!(fs->switch_pending & mask)) status = progress(s, fs);
    }
    if (status != old && atomic_compare_exchange_strong(&fs->update_status, &old, status))
        fx_port_refresh_core(s);
}
#endif
