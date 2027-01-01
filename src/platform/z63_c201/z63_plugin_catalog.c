/* The validated package supplies labels and positions. Only the Port assigns persistent gates. */
#include "z63_gate_record.h"
#include "module_services/camera_events.h"
#include "../common/port_bootpkg.h"
#include "../common/port_worker.h"
#include "module_services/opengate_glue.h"
#include "z63_debug_control.h"
#include "native_menus/menu2_projection.h"
#include "fenestra_memory.h"
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_Z63_SHUTDOWN_CLEANUP)
#include "z63_reclaim.h"
#endif
#pragma weak fx_z63_photo_tools_sdr_revoke
#pragma weak fx_z63_dev_profile_poll
extern void fx_z63_photo_tools_sdr_revoke(void);

/* The card names a switch, never its persistent bit. Keep the existing FXGT positions.
 * Bit 41 selects the debug WLM only. It does not authorize developer access. */
static int reserved_name(const char *name) {
    return id_eq(name, "dev_mode") || id_eq(name, "burstc40") || id_eq(name, "af_overlay") ||
           fx_z63_gate_lookup_code(0, name);
}

static int boot_bit(const uint8_t *row, FxZ63PortableKey *keys, uint32_t *used) {
    static const struct { char stem[9], id[21]; uint8_t bit; } map[] __asm__("fx_z63_boot_switches") = {
        {"batguard", "battery_guard", 0}, {"cfgmenu", "cfgmenu", 1}, {"compose", "compose", 2},
        {"gyroside", "gyro_sidecar", 4}, {"aimodels", "ai_model_switch", 6},
        {"nrawtier", "nraw_tier", Z63_GATE_NRAW_TIER_INDEX}, {"r3d_ne", "r3d_ne", 11}, {"videocol", "video_color_lut", 13},
        {"shutter", "shutter", 16}, {"afoverly", "af_subject_overlay", 22},
        {"pixshift", "pixel_shift", 23}, {"phottool", "photo_tools", 24},
        {"opengate", "opengate", Z63_GATE_NRAW_OPENGATE_INDEX}, {"photenh", "photo_enhance", 29},
        {"safefmt", "safe_format", 31}, {"rawprec", "raw_precapture", Z63_GATE_RAW_PRECAPTURE_INDEX},
        {"nlog_nr", "nlog_nr", Z63_GATE_NLOG_NR_INDEX},
        {"blklvl", "blacklevel", 40}, {"dbgbrdg", "debug_bridge", 41}, {"desq", "desqueeze", Z63_GATE_DESQ_INDEX},
        {"facereg", "facereg", 43}, {"fn3", "fn3", Z63_GATE_FN3_INDEX}, {"gridunlk", "grid_unlock", 45},
        {"guide", "guide", 46}, {"hlrange", "hlrange", 47}, {"langsw", "lang_switch", 48},
        {"photlook", "photo_look", 49}, {"recfx", "recfx", 50}, {"theme", "theme", 51},
        {"vidrate", "vidrate", Z63_GATE_VIDRATE_INDEX}, {"vorient", "vorient", 53},
    };
    const char *stem = (const char *)row, *feature = stem + 16u, *id = stem + 48u;
    for (uint32_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (!id_eq(stem, map[i].stem)) {
            if (id_eq(id, map[i].id) || id_eq(id, map[i].stem) || id_eq(stem, map[i].id)) return -1;
            continue;
        }
        if (map[i].bit != 22u) {
            if (memcmp(feature, "org.m6ga.", 9u)) return -1;
            feature += 9u;
        }
        return id_eq(feature, map[i].id) && id_eq(id, map[i].id) ? map[i].bit : -1;
    }
    if (*used >= Z63_PORTABLE_COUNT || memcmp(feature, "org.m6ga.", 9u) ||
        memcmp(feature + 9u, id, 23u) || !portable_name(stem, 16u) || !portable_name(id, 32u)) return -1;
    FxZ63PortableKey *key = &keys[*used];
    memcpy(key->stem, stem, sizeof(key->stem));
    memcpy(key->id, id, sizeof(key->id));
    if (!portable_key_ok(keys, *used) || reserved_name(id) || reserved_name(stem)) return -1;
    return (int)(Z63_PORTABLE_FIRST + (*used)++);
}

#include "z63_scene_policy.h"

/* Only reviewed identities may opt in. An unavailable signal means prepare early. */
static int scene_bit(int bit) {
    switch (bit) {
    case 2: case 4: case 6: case 7: case 11: case 13: case 16: case 22: case 24: case 29:
    case Z63_GATE_NRAW_OPENGATE_INDEX: case Z63_GATE_RAW_PRECAPTURE_INDEX: case Z63_GATE_NLOG_NR_INDEX:
    case 42: case 43: case 46: case 49: case 50: case 52: case 53: return 1;
    default: return 0;
    }
}

static int parse_catalog_rows(const uint8_t *rows, uint32_t count, uint8_t *bits, FxZ63PortableKey *keys,
                              uint64_t *mask, uint32_t *pixel, uint32_t *debug,
                              uint64_t *reclaim, uint64_t *scenes) {
    uint32_t used = 0u;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *row = rows + i * FX_BOOTPKG_MENU_ROW_BYTES;
        int bit = boot_bit(row, keys, &used);
        uint32_t place, trigger;
        memcpy(&place, row + 80u, sizeof(place));
        if (bit < 0 || !category(place) || (*mask & (UINT64_C(1) << bit))) return 0;
        memcpy(&trigger, row + FX_BOOTPKG_TRIGGER_OFFSET, sizeof(trigger));
        if ((uint32_t)bit >= Z63_PORTABLE_FIRST) {
            uint32_t flags;
            memcpy(&flags, row + 88u, sizeof(flags));
            if (flags != 1u || trigger || place == FX_Z63_MENU_PLACE_CAT_DEBUG) return 0;
        }
        if ((trigger == FX_BOOTPKG_NATIVE_MENU || trigger == FX_BOOTPKG_PIXEL_IDLE) &&
            bit == 23 && place == FX_Z63_MENU_PLACE_CAT_PHOTO)
            *pixel = i + 1u;
        else if ((trigger == FX_BOOTPKG_DEV_USB || trigger == FX_BOOTPKG_USB_IDLE) &&
                 bit == 41 && place == FX_Z63_MENU_PLACE_CAT_DEBUG)
            *debug = i + 1u;
        else if (trigger == FX_BOOTPKG_SCENE && scene_bit(bit)) *scenes |= UINT64_C(1) << i;
        else if (trigger) return 0;
        if (trigger == FX_BOOTPKG_PIXEL_IDLE || trigger == FX_BOOTPKG_USB_IDLE)
            *reclaim |= UINT64_C(1) << i;
        *mask |= UINT64_C(1) << bit;
        bits[i] = (uint8_t)bit;
    }
    return 1;
}

static void init_catalog_slot(FxZ63Menu2State *m, uint32_t i, const uint8_t *row,
                              uint8_t bit, uint64_t next, uint64_t eligible, uint64_t *launch) {
    FxZ63Menu2Slot *sl = &m->slots[i];
    uint32_t visible = m->catalog_count && bit >= Z63_PORTABLE_FIRST ? sl->visible : 1u;
    memset(sl, 0, sizeof(*sl));
    m->boot_bits[i] = bit;
    sl->in_use = sl->enabled = 1u;
    sl->visible = visible;
    sl->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    sl->value = (uint32_t)((next >> bit) & 1u);
    memcpy(&sl->place, row + 80u, sizeof(sl->place));
    memcpy(&sl->order, row + 84u, sizeof(sl->order));
    memcpy(sl->title, row + 92u, sizeof(sl->title));
    memcpy(sl->help, row + 188u, sizeof(sl->help));
    for (uint32_t lang = 0; lang < 2u; ++lang) {
        sl->title[lang][FX_Z63_MENU2_TEXT_UTF16 - 1u] = 0;
        sl->help[lang][FX_Z63_MENU2_HELP_UTF16 - 1u] = 0;
    }
    if (bit == 31u) {
#ifdef FX_CARD_PORT_INPUTS
        sl->visible = 0u; /* The permanent Safe Format row owns this switch. */
#endif
        return;
    }
    if (bit != 1u && sl->value && (eligible & (UINT64_C(1) << bit))) *launch |= UINT64_C(1) << i;
}

static uint64_t portable_grants(const FxZ63GateState *gate, const FxZ63PortableKey *keys) {
    uint32_t state = atomic_load(&gate->saved_valid);
    if (!(state & Z63_GRANTS_SAVED)) return 0u;
    uint64_t matched = 0u;
    for (uint32_t i = 0; i < Z63_PORTABLE_COUNT && keys[i].stem[0]; ++i)
        for (uint32_t j = 0; j < Z63_PORTABLE_COUNT && gate->saved[j].stem[0]; ++j)
            if (!memcmp(&keys[i], &gate->saved[j], sizeof(keys[i])))
                matched |= UINT64_C(1) << (Z63_PORTABLE_FIRST + i);
    return state & Z63_GRANTS_RETRY ? matched & atomic_load(&gate->next_mask) : matched;
}

/* A split legacy preference cannot authorize the missing half of a pair. */
static void rate_consent(FxZ63GateState *gate, const uint8_t *rows, const uint8_t *bits, uint32_t count) {
    uint64_t selected = atomic_load(&gate->enabled_mask) & Z63_RATE_BITS;
    if (!selected || selected == Z63_RATE_BITS) return;
    uint64_t found = 0u;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t place;
        memcpy(&place, rows + i * FX_BOOTPKG_MENU_ROW_BYTES + 80u, sizeof(place));
        if (place == FX_Z63_MENU_PLACE_CAT_VIDEO) found |= UINT64_C(1) << bits[i];
    }
    if ((found & Z63_RATE_BITS) == Z63_RATE_BITS) {
        atomic_fetch_and(&gate->enabled_mask, ~Z63_RATE_BITS);
        gate->restore_mask &= ~Z63_RATE_BITS;
    }
}

FxResult fx_z63_install_switches(FxPortState *s, const uint8_t *rows, uint32_t count, uint64_t *launch) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !rows || !launch || !count || count > FX_PORT_BOOT_ROWS || count > 64u) return FX_ARGUMENT;
    if (!atomic_load(&fs->gate.booted)) return FX_STATE;
    FxZ63Menu2State *m = &fs->menu2;
    uint8_t bits[FX_PORT_BOOT_ROWS];
    FxZ63PortableKey keys[Z63_PORTABLE_COUNT] = {0};
    uint64_t mask = 0u, reclaim = 0u, scenes = 0u;
    uint32_t pixel = 0u, debug = 0u;
    if (!parse_catalog_rows(rows, count, bits, keys, &mask, &pixel, &debug, &reclaim, &scenes))
        return FX_INTEGRITY;
    uint64_t prepare = scenes ? fx_z63_scene_mask(s) : UINT64_MAX;
    if (!menu2_lock(m, 200u)) return FX_BUSY;
    uint64_t retained = atomic_load(&fs->gate.catalog_mask) & Z63_PORTABLE_MASK;
    int retry = (atomic_load(&fs->gate.saved_valid) & Z63_GRANTS_RETRY) != 0u;
    if ((m->catalog_count || retained || retry) &&
        (m->catalog_count != count || memcmp(m->portable, keys, sizeof(keys)))) {
        menu2_unlock(m);
        return FX_STALE;
    }
    for (uint32_t i = 0; i < count; ++i) {
        if ((m->catalog_count && m->boot_bits[i] != bits[i]) || m->slots[i].owner) {
            menu2_unlock(m);
            return FX_STALE;
        }
    }
    /* FXGT1 has only a master switch. Its legacy defaults are not per-plugin consent. */
    if (fs->gate.master_only) fs->gate.enabled_mask = Z63_GATE_DEFAULT_MASK;
    if (!m->catalog_count) memcpy(m->portable, keys, sizeof(keys));
    if ((mask & Z63_PORTABLE_MASK) && !retained) {
        atomic_fetch_and(&fs->gate.enabled_mask, ~Z63_PORTABLE_MASK);
        atomic_fetch_or(&fs->gate.enabled_mask, portable_grants(&fs->gate, keys));
    }
    rate_consent(&fs->gate, rows, bits, count);
    uint64_t enabled = atomic_load(&fs->gate.enabled_mask);
    uint32_t master = atomic_load(&fs->gate.master_on);
    /* Same-boot retries must keep pending choices without granting an early launch. */
    uint64_t keep = retry ? mask & Z63_PORTABLE_MASK : retained;
    uint64_t next = (enabled & ~keep) | (atomic_load(&fs->gate.next_mask) & keep);
    uint64_t boot_mask = (atomic_load(&m->boot_mask) & retained) | (master ? enabled & ~retained : 0u);
    atomic_store(&m->boot_mask, boot_mask);
    uint64_t eligible = master ? boot_mask & enabled : 0u;
    *launch = 0u;
    for (uint32_t i = 0; i < count; ++i)
        init_catalog_slot(m, i, rows + i * FX_BOOTPKG_MENU_ROW_BYTES, bits[i], next, eligible, launch);
    fs->catalog_pixel = pixel;
    fs->catalog_debug = debug;
    fs->catalog_reclaim = reclaim;
    fs->switch_pending = fs->switch_failed = fs->switch_enable = fs->switch_stopping = 0u;
    fs->reload_slots = fs->scan_wait = 0u;
    memset(fs->switch_since, 0, sizeof(fs->switch_since));
    if (pixel && !(*launch & (UINT64_C(1) << (pixel - 1u)))) pixel = 0u;
    if (debug && !(*launch & (UINT64_C(1) << (debug - 1u)))) debug = 0u;
    s->deferred_slots = (pixel ? UINT64_C(1) << (pixel - 1u) : 0u) |
                        (debug ? UINT64_C(1) << (debug - 1u) : 0u);
    s->reclaim_slots = reclaim & *launch;
    fs->scene_slots = scenes & *launch;
    fs->scene_attempted = fs->stopping_slots = fs->isolated_slots = 0u;
    fs->idle_since[0] = fs->idle_since[1] = 0u;
    atomic_store(&fs->pixel_stopping, 0u);
    for (uint32_t i = 0; i < count; ++i)
        if ((fs->scene_slots & (UINT64_C(1) << i)) && !(prepare & (UINT64_C(1) << bits[i])))
            s->deferred_slots |= UINT64_C(1) << i;
    *launch &= ~s->deferred_slots;
    atomic_store(&fs->gate.next_mask, next);
    atomic_store(&fs->gate.catalog_mask, mask & ~(Z63_GATE_BIT_SAFE_FORMAT | UINT64_C(2)));
    atomic_store(&fs->gate.saved_valid, 0u);
    m->indexed = 0u;
    atomic_store(&m->catalog_count, count);
    atomic_store(&fs->pixel_timeout, 0u);
    atomic_store(&fs->pixel_ticket, 0u);
    atomic_store(&fs->debug_ticket, 1u);
    fs->debug_attempt = 0u;
    fs->debug_session = 0u;
    atomic_store(&fs->pixel_slot, pixel);
    atomic_store(&fs->debug_slot, debug);
    atomic_store(&m->dirty, 1u);
    menu2_unlock(m);
    return FX_OK;
}

/* The low two bits describe the pixel request. Each edge invalidates old I/O. */

#pragma weak fx_z63_debug_session

int fx_z63_demand_allowed(FxZ63FeatureState *fs, uint32_t slot) {
    if (!slot || slot > atomic_load(&fs->menu2.catalog_count) || !atomic_load(&fs->gate.master_on) ||
        !atomic_load(&fs->gate.booted) || fx_port_media_removed()) return 0;
    uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[slot - 1u];
    return (atomic_load(&fs->gate.next_mask) & atomic_load(&fs->gate.enabled_mask) & bit) != 0u;
}

int fx_z63_pixel_pending(void) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs || !fx_z63_demand_allowed(fs, atomic_load(&fs->pixel_slot))) return 0;
    uint32_t phase = atomic_load(&fs->pixel_ticket) & 3u;
    if (fs->pixel_stopping) return 0;
    if (phase == PX_STARTED && fs->pixel_timeout) return 4;
    return phase == PX_IDLE ? 1 : phase == PX_FAILED ? 3 : 2;
}

void fx_z63_pixel_request(int open) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs || !atomic_load(&fs->pixel_slot)) return;
    if (!open) { fx_z63_cancel_pixel(fs); return; }
    uint32_t old = atomic_load(&fs->pixel_ticket);
    if ((old & 3u) == PX_STARTED || (old & 3u) == PX_REQUEST || !fx_z63_pixel_pending()) return;
    fs->pixel_origin = (uintptr_t)fx_port_hal()->ui.current_page();
    uint32_t next = ((old & ~3u) + 4u) | PX_REQUEST;
    (void)atomic_compare_exchange_strong(&fs->pixel_ticket, &old, next);
}

static int current_request(FxPortState *s, uint32_t i, uint32_t ticket) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fx_z63_demand_allowed(fs, i + 1u)) return 0;
    if (i + 1u == fs->pixel_slot) return ticket == fs->pixel_ticket && (ticket & 3u) == PX_REQUEST &&
        fs->pixel_origin == (uintptr_t)fx_port_hal()->ui.current_page();
    if (fs->scene_slots & (UINT64_C(1) << i))
        return (fx_z63_scene_mask(s) & (UINT64_C(1) << fs->menu2.boot_bits[i])) != 0u;
    return i + 1u == fs->debug_slot && ticket == fs->debug_ticket &&
        fx_z63_debug_session && fs->debug_session && fs->debug_session == fx_z63_debug_session();
}

void fx_z63_demand_tick(FxPortState *s, FxZ63DemandStart start) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    uint32_t slot = atomic_load(&fs->pixel_slot), ticket = atomic_load(&fs->pixel_ticket);
    if (slot && (ticket & 3u) == PX_REQUEST && current_request(s, slot - 1u, ticket)) {
        FxResult r = start(s, slot - 1u, ticket, current_request);
        uint32_t state = (ticket & ~3u) | (r == FX_OK ? PX_STARTED : PX_FAILED);
        if (r == FX_OK) atomic_store(&fs->pixel_ticket, state);
        else (void)atomic_compare_exchange_strong(&fs->pixel_ticket, &ticket, state);
        atomic_store(&fs->menu2.dirty, 1u);
        return;
    }
    uint64_t waiting = fs->scene_slots & s->deferred_slots & ~fs->switch_pending & ~fs->isolated_slots;
    if (waiting) {
        uint64_t prepare = fx_z63_scene_mask(s);
        for (uint32_t i = 0; i < fs->menu2.catalog_count; ++i) {
            uint64_t mask = UINT64_C(1) << i;
            if (!(waiting & mask)) continue;
            if (!(prepare & (UINT64_C(1) << fs->menu2.boot_bits[i])) || !fx_z63_demand_allowed(fs, i + 1u)) {
                fs->scene_attempted &= ~mask;
            } else if (!(fs->scene_attempted & mask)) {
                fs->scene_attempted |= mask;
                (void)start(s, i, 0u, current_request);
                return;
            }
        }
    }
    slot = atomic_load(&fs->debug_slot);
    if (!slot || !(s->deferred_slots & ~fs->switch_pending & ~fs->isolated_slots & (UINT64_C(1) << (slot - 1u))) ||
        !fx_z63_debug_session) return;
    uint64_t session = fx_z63_demand_allowed(fs, slot) ? fx_z63_debug_session() : 0u;
    ticket = atomic_load(&fs->debug_ticket);
    if (!session || (fs->debug_session == session && fs->debug_attempt == ticket)) return;
    fs->debug_session = session;
    fs->debug_attempt = ticket;
    (void)start(s, slot - 1u, ticket, current_request);
}

void fx_z63_wake_gate_writer(FxPortState *s) {
#ifdef FX_CARD_PORT_INPUTS
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    if (lw && lw->initialized) fx_worker_wait_signal(lw);
#else
    (void)s;
#endif
}

static uint32_t toggle_rate_locked(FxZ63FeatureState *fs, uint32_t index, uint32_t peer, uint32_t next) {
    FxZ63Menu2State *m = &fs->menu2;
    if (m->boot_bits[index] != Z63_GATE_VIDRATE_INDEX ||
        (fs->gate.catalog_mask & Z63_RATE_BITS) != Z63_RATE_BITS) return 0u;
    uint64_t slots = (UINT64_C(1) << index) | (UINT64_C(1) << peer);
    fs->gate.restore_mask &= ~Z63_RATE_BITS;
    if (next) atomic_fetch_or(&fs->gate.next_mask, Z63_RATE_BITS);
    else {
        atomic_fetch_and(&fs->gate.next_mask, ~Z63_RATE_BITS);
        atomic_fetch_and(&fs->switch_enable, ~slots);
    }
    m->slots[index].value = m->slots[peer].value = next;
    /* Running workers must receive the same edge as a newly started worker.
     * A pending OFF must drain before a later ON, so N-RAW restores stock. */
    for (uint32_t i = m->catalog_count; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *row = &m->slots[i];
        if (!row->in_use) continue;
        uint32_t owner = fx_z63_switch_index(m, i);
        if (owner != index && owner != peer) continue;
        if (!next) row->event_head = row->event_count = 0u;
        row->value = next;
        fx_z63_menu2_push_event_locked(row, FX_Z63_MENU2_CONTROL_TOGGLE, next);
    }
    atomic_fetch_and(&fs->switch_failed, ~slots);
    atomic_fetch_or(&fs->switch_pending, slots);
    atomic_store(&fs->gate.dirty, 1u);
    FX_Z63_NOTIFY(FX_Z63_EV_SWITCH, 0u, index + 1u, next);
    FX_Z63_NOTIFY(FX_Z63_EV_SWITCH, 0u, peer + 1u, next);
    return 1u;
}

uint32_t fx_z63_toggle_locked(FxZ63FeatureState *fs, uint32_t slot) {
    FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
    uint32_t next = !sl->value;
    uint32_t index = fx_z63_switch_index(&fs->menu2, slot);
    if (index != UINT32_MAX || sl->preference_bit) {
        if (!atomic_load(&fs->gate.booted) || fx_port_media_removed()) return 0u;
        uint32_t peer = rate_peer(&fs->menu2, index);
        if (peer != UINT32_MAX) return toggle_rate_locked(fs, index, peer, next);
        uint32_t bit = index != UINT32_MAX ? fs->menu2.boot_bits[index] : sl->preference_bit;
        if (bit >= Z63_PORTABLE_FIRST && !(fs->gate.catalog_mask & (UINT64_C(1) << bit))) return 0u;
#ifdef FX_CARD_PORT_INPUTS
        if (bit == Z63_GATE_NRAW_OPENGATE_INDEX && !fx_z63_opengate_can_toggle()) return 0u;
#endif
        /* A queued RAW stop must not wait behind its own active plan. */
        if (bit == 1u || bit == 31u || bit == Z63_GATE_RAW_PRECAPTURE_INDEX) {
            uint32_t code = bit == 1u ? Z63_FEATURE_CFGMENU :
                            bit == 31u ? Z63_FEATURE_SAFE_FORMAT : Z63_FEATURE_RAW_PRECAPTURE;
            if (bit == Z63_GATE_RAW_PRECAPTURE_INDEX) fs->gate.restore_mask &= ~(UINT64_C(1) << bit);
            if (fx_z63_gate_set_feature(fx_port_state(), code, (int)next) != Z63_GATE_OK) return 0u;
        } else {
            uint64_t mask = UINT64_C(1) << bit;
            fs->gate.restore_mask &= ~mask;
            _Atomic uint64_t *target = index != UINT32_MAX ? &fs->gate.next_mask : &fs->gate.enabled_mask;
            if (next) atomic_fetch_or(target, mask);
            else atomic_fetch_and(target, ~mask);
            if (bit == 24u) { /* photo_tools feature id 21 / M3 FEATURE_GATE_ON read enabled_mask */
                if (next) atomic_fetch_or(&fs->gate.enabled_mask, mask);
                else {
                    atomic_fetch_and(&fs->gate.enabled_mask, ~mask);
                    if (fx_z63_photo_tools_sdr_revoke) fx_z63_photo_tools_sdr_revoke();
                }
            }
            atomic_store(&fs->gate.dirty, 1u);
        }
        if (index != UINT32_MAX) {
            if (!next && index + 1u == fs->pixel_slot) fx_z63_cancel_pixel(fs);
            if (!next && index + 1u == fs->debug_slot) atomic_fetch_add(&fs->debug_ticket, 1u);
            fs->menu2.slots[index].value = next;
            if (fs->gate.catalog_mask & (UINT64_C(1) << bit)) {
                uint64_t flag = UINT64_C(1) << index;
                if (!next) atomic_fetch_and(&fs->switch_enable, ~flag);
                atomic_fetch_and(&fs->switch_failed, ~flag);
                atomic_fetch_or(&fs->switch_pending, flag);
            }
            FX_Z63_NOTIFY(FX_Z63_EV_SWITCH, 0u, index + 1u, next);
        }
        if (slot == index) return 1u; /* The loader arms ON only for a newly started owner. */
    }
    sl->value = next;
    fx_z63_menu2_push_event_locked(sl, 1u, next);
    return 1u;
}

void fx_z63_demand_loader_tick(FxPortState *s, FxZ63FeatureState *fs) {
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_Z63_SHUTDOWN_CLEANUP)
    FxStartupService *startup = fx_port_core_startup(s);
    uint32_t debug = atomic_load(&fs->debug_slot);
    if (debug && debug <= s->capacity && s->workers[debug - 1u])
        fx_port_worker_park(s->workers[debug - 1u], !(fx_z63_debug_session && fx_z63_debug_session()));
    if (!s->pending_bootpkg && atomic_load(&s->boot_settled) && !startup->abnormal_flag &&
        atomic_load(&startup->phase) == FX_STARTUP_RUNNING && s->nvm_guard_latched == 1u) {
        /* Only after normal startup and catalog admission on the active card. */
        if (debug && atomic_load(&fs->gate.dev_checked) != Z63_DEV_CHECKED && fx_z63_dev_profile_poll)
            fx_z63_dev_profile_poll(s);
        if (s->reclaim_slots) fx_z63_reclaim_tick(s, fs, fx_load_ticks_now(), fx_load_frq_hz());
        if (s->deferred_slots) fx_z63_demand_tick(s, fx_port_start_deferred);
    }
#else
    (void)s; (void)fs;
#endif
}

void fx_z63_demand_shutdown(FxPortState *s, FxZ63FeatureState *fs) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    for (uint32_t i = 0; i < fs->menu2.catalog_count; ++i) {
        if (s->boot_rows[i].staged) fx_port_release(s->boot_rows[i].staged);
        s->boot_rows[i].staged = 0;
        s->boot_rows[i].loose.bytes = 0;
    }
    fs->reload_slots = fs->scan_wait = 0u;
    if (s->update_data) fx_port_release(s->update_data);
    s->update_data = 0;
    s->update_slot = 0u;
#endif
    fs->switch_pending = fs->switch_enable = fs->switch_failed = fs->switch_stopping = 0u;
    atomic_store(&fs->update_status, Z63_UPDATE_IDLE);
    atomic_store(&fs->pixel_slot, 0u);
    atomic_store(&fs->debug_slot, 0u);
    s->deferred_slots = s->reclaim_slots = 0u;
}
