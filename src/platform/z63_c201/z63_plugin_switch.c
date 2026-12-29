/* Explicit switch requests run on the card loader, never on the GUI thread. */
#include "z63_menu_registry.h"
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_Z63_SHUTDOWN_CLEANUP)
#include "fenestra_nvm_guard.h"
#include "native_menus/menu2_projection.h"
#include "z63_debug_control.h"

static int still_on(FxPortState *s, uint32_t i, uint32_t epoch) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[i];
    return (fs->gate.next_mask & fs->gate.catalog_mask & bit) && fx_z63_plugins_ready(s, fs, epoch);
}

static FxResult load(FxPortState *s, FxZ63FeatureState *fs, uint32_t i, uint32_t epoch) {
    uint64_t mask = UINT64_C(1) << i;
    if (s->nvm_guard_latched != 1u && fx_port_nvm_guard_latch() != FX_OK) return FX_STATE;
    if (!still_on(s, i, epoch)) return FX_INTERRUPTED;
    if (fs->catalog_pixel == i + 1u) fs->pixel_slot = i + 1u;
    if (fs->catalog_debug == i + 1u) fs->debug_slot = i + 1u;
    s->reclaim_slots |= fs->catalog_reclaim & mask;
    s->deferred_slots |= mask;
    atomic_fetch_or(&fs->switch_enable, mask);
    /* Arm Retouch just as at boot. Explicit updates still have to start the selected image. */
    if (i + 1u == fs->pixel_slot && !(fs->scan_wait & mask) && !s->boot_rows[i].staged &&
        s->update_slot != i + 1u) return FX_OK;
    FxResult r = fx_port_start_deferred(s, i, epoch, still_on);
    if (r != FX_OK) {
        atomic_fetch_and(&fs->switch_enable, ~mask);
        if (s->workers[i]) s->deferred_slots |= mask;
        else s->deferred_slots &= ~mask;
        return r;
    }
    fs->switch_since[i] = fx_load_ticks_now();
    if (i + 1u == fs->pixel_slot || i + 1u == fs->debug_slot)
        atomic_fetch_or(&fs->gate.enabled_mask, UINT64_C(1) << fs->menu2.boot_bits[i]);
    if (i + 1u == fs->pixel_slot) {
        fs->pixel_timeout = 0u;
        fs->pixel_ticket = (fs->pixel_ticket & ~3u) | PX_STARTED;
    }
    return FX_BUSY;
}

/* Give the running plugin its normal OFF event before asking it to release its leases. */
static int switch_consumed(FxZ63FeatureState *fs, uint32_t i) {
    FxZ63Menu2State *m = &fs->menu2;
    if (!menu2_lock(m, 1u)) return 0;
    int consumed = 1;
    for (uint32_t j = m->catalog_count; j < Z63_MENU2_SLOTS; ++j) {
        FxZ63Menu2Slot *sl = &m->slots[j];
        if (sl->in_use && sl->event_count && fx_z63_switch_index(m, j) == i) consumed = 0;
    }
    menu2_unlock(m);
    return consumed;
}

static FxResult retire(FxPortState *s, FxZ63FeatureState *fs, uint32_t i, uint64_t now, uint64_t hz) {
    uint64_t mask = UINT64_C(1) << i;
    FxPortModuleWorker *w = s->workers[i];
    uint32_t bytes = 0;
    FxResult r = fx_port_worker_phase(w) == FX_PORT_WORKER_QUIESCED ? fx_port_worker_reclaim(w, &bytes) : FX_BUSY;
    if (r == FX_BUSY && now - fs->switch_since[i] < 3u * hz) return FX_BUSY;
    fs->switch_stopping &= ~mask;
    if (i + 1u == fs->pixel_slot) { fs->pixel_stopping = 0u; fs->idle_since[0] = 0u; }
    if (i + 1u == fs->debug_slot) fs->idle_since[1] = 0u;
    if (r != FX_OK) {
        fs->isolated_slots |= mask;
        return FX_STATE;
    }
    fs->reclaimed_bytes += bytes;
    ++fs->reclaim_count;
    s->deferred_slots |= mask;
    fs->scene_attempted &= ~mask;
    if (i + 1u == fs->pixel_slot) {
        fs->pixel_ticket = (fs->pixel_ticket & ~3u) + 4u;
        fs->pixel_timeout = 0u;
    }
    if (i + 1u == fs->debug_slot) { fs->debug_session = 0; fs->debug_attempt = 0; }
    return FX_OK;
}

static FxResult reconcile(FxPortState *s, FxZ63FeatureState *fs, uint32_t i, int on,
                          uint32_t epoch, uint64_t now, uint64_t hz) {
    uint64_t mask = UINT64_C(1) << i;
    FxPortModuleWorker *w = s->workers[i];
    uint32_t phase = fx_port_worker_phase(w);
    if (fs->switch_stopping & mask) {
        FxResult r = retire(s, fs, i, now, hz);
        if (r == FX_OK) fs->reload_slots &= ~mask;
        return r == FX_OK && on ? FX_BUSY : r;
    }
    if ((fs->isolated_slots & mask) || s->residents[i] || phase == FX_PORT_WORKER_FAULT) return FX_STATE;
    if (fs->stopping_slots & mask) return FX_BUSY;
    if (!w || (phase == FX_PORT_WORKER_QUIESCED && (s->deferred_slots & mask))) {
        fs->reload_slots &= ~mask;
        return on ? load(s, fs, i, epoch) : FX_OK;
    }
    if (phase == FX_PORT_WORKER_LOADING) return FX_BUSY;
    if (phase != FX_PORT_WORKER_ACTIVE) return FX_STATE;
    if (on && !(fs->reload_slots & mask)) {
        if (!(fs->scan_wait & mask) || fx_port_worker_responded(w)) return FX_OK;
        return now - fs->switch_since[i] < 5u * hz ? FX_BUSY : FX_TIMEOUT;
    }
    if (i + 1u == fs->debug_slot) {
        if (fx_z63_debug_session() || !fx_z63_debug_ctrl_quiesced(s)) return FX_BUSY;
    } else if (!switch_consumed(fs, i)) return FX_BUSY;
    if (!fs->switch_since[i]) fs->switch_since[i] = now;
    if (now - fs->switch_since[i] < hz / 4u) return FX_BUSY;
    if (i + 1u == fs->pixel_slot) {
        fs->pixel_stopping = 1u;
        if (!fx_z63_pixel_idle(s)) { fs->pixel_stopping = 0u; return FX_BUSY; }
    }
    if (!(fs->reload_slots & mask) && (fs->gate.next_mask & (UINT64_C(1) << fs->menu2.boot_bits[i]))) {
        if (i + 1u == fs->pixel_slot) fs->pixel_stopping = 0u;
        return FX_BUSY;
    }
    fs->switch_since[i] = now;
    fs->switch_stopping |= mask;
    fx_port_worker_unload(w);
    return FX_BUSY;
}

void fx_z63_switch_tick(FxPortState *s, FxZ63FeatureState *fs) {
    uint32_t epoch = fx_port_core_startup(s)->shutdown_epoch;
    uint64_t now = fx_load_ticks_now(), hz = fx_load_frq_hz();
    if (!hz || !now || !fx_z63_plugins_ready(s, fs, epoch) || s->capacity != fs->menu2.catalog_count ||
        s->capacity > FX_PORT_BOOT_ROWS || (s->pending_bootpkg && fx_port_startup_health(s) != FX_OK)) return;
    uint64_t pending = fs->switch_pending;
    for (uint32_t i = 0; i < s->capacity; ++i) {
        uint64_t mask = UINT64_C(1) << i;
        if (!(pending & mask)) continue;
        uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[i];
        int on = !!(fs->gate.next_mask & bit);
        FxResult r = reconcile(s, fs, i, on, epoch, now, hz);
        if (r == FX_BUSY || r == FX_INTERRUPTED) {
            if (s->pending_bootpkg) break;
            continue;
        }
        if (s->boot_rows[i].staged) {
            fx_port_release(s->boot_rows[i].staged);
            s->boot_rows[i].staged = 0;
        }
        if (!menu2_lock(&fs->menu2, 1u)) continue;
        /* A newer edge may have arrived while the package was open or STOP was in flight. */
        if (on == !!(fs->gate.next_mask & bit)) {
            if (r != FX_OK) atomic_fetch_or(&fs->switch_failed, mask);
            else if (on) {
                atomic_fetch_or(&fs->menu2.boot_mask, bit);
                if (i + 1u == fs->pixel_slot) atomic_fetch_or(&fs->gate.enabled_mask, bit);
            }
            else {
                atomic_fetch_and(&fs->menu2.boot_mask, ~bit);
                atomic_fetch_and(&fs->gate.enabled_mask, ~bit);
                atomic_fetch_and(&fs->switch_enable, ~mask);
            }
            atomic_fetch_and(&fs->switch_pending, ~mask);
            fs->reload_slots &= ~mask;
            fs->switch_since[i] = 0u;
            fs->menu2.dirty = 1u;
        }
        menu2_unlock(&fs->menu2);
        fx_port_refresh_core(s);
    }
}
#endif
