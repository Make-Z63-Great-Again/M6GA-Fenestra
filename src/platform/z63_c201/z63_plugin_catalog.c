/* The validated package supplies labels and positions. Only the Port assigns persistent gates. */
#include "z63_menu_registry.h"
#include "../common/port_bootpkg.h"
#include "module_services/opengate_glue.h"
#include "fenestra_memory.h"

/* The card names a switch, never its persistent bit. Keep the existing FXGT positions.
 * Bit 41 selects the debug WLM only. Developer mode and write access remain volatile. */
static int boot_bit(const uint8_t *row) {
    static const struct { char stem[9], id[21]; uint8_t bit; } map[] = {
        {"batguard", "battery_guard", 0}, {"cfgmenu", "cfgmenu", 1}, {"compose", "compose", 2},
        {"gyroside", "gyro_sidecar", 4}, {"aimodels", "ai_model_switch", 6},
        {"nrawtier", "nraw_tier", 7}, {"r3d_ne", "r3d_ne", 11}, {"videocol", "video_color_lut", 13},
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
    const char *feature = (const char *)row + 16u;
    for (uint32_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (!id_eq((const char *)row, map[i].stem)) continue;
        if (map[i].bit != 22u) {
            if (memcmp(feature, "org.m6ga.", 9u)) return -1;
            feature += 9u;
        }
        if (id_eq(feature, map[i].id) && id_eq((const char *)row + 48u, map[i].id)) return map[i].bit;
        break;
    }
    return -1;
}

FxResult fx_z63_install_switches(FxPortState *s, const uint8_t *rows, uint32_t count, uint64_t *launch) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !rows || !launch || !count || count > FX_PORT_BOOT_ROWS || count > 64u) return FX_ARGUMENT;
    if (!atomic_load(&fs->gate.booted)) return FX_STATE;
    FxZ63Menu2State *m = &fs->menu2;
    uint8_t bits[FX_PORT_BOOT_ROWS];
    uint64_t mask = 0u;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *row = rows + i * FX_BOOTPKG_MENU_ROW_BYTES;
        int bit = boot_bit(row);
        uint32_t place;
        memcpy(&place, row + 80u, sizeof(place));
        if (bit < 0 || !category(place) || (mask & (UINT64_C(1) << bit))) return FX_INTEGRITY;
        mask |= UINT64_C(1) << bit;
        bits[i] = (uint8_t)bit;
    }
    if (!menu2_lock(m, 200u)) return FX_BUSY;
    if (m->catalog_count && m->catalog_count != count) { menu2_unlock(m); return FX_STALE; }
    for (uint32_t i = 0; i < count; ++i) {
        if ((m->catalog_count && m->boot_bits[i] != bits[i]) || m->slots[i].owner) {
            menu2_unlock(m);
            return FX_STALE;
        }
    }
    /* FXGT1 has only a master switch. Its legacy defaults are not per-plugin consent. */
    if (fs->gate.master_only) fs->gate.enabled_mask = Z63_GATE_DEFAULT_MASK;
    uint64_t enabled = atomic_load(&fs->gate.enabled_mask);
    uint32_t master = atomic_load(&fs->gate.master_on);
    *launch = 0u;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *row = rows + i * FX_BOOTPKG_MENU_ROW_BYTES;
        FxZ63Menu2Slot *sl = &m->slots[i];
        memset(sl, 0, sizeof(*sl));
        m->boot_bits[i] = bits[i];
        sl->in_use = sl->enabled = sl->visible = 1u;
        sl->control = FX_Z63_MENU2_CONTROL_TOGGLE;
        sl->value = (uint32_t)((enabled >> bits[i]) & 1u);
        memcpy(&sl->place, row + 80u, sizeof(sl->place));
        memcpy(&sl->order, row + 84u, sizeof(sl->order));
        memcpy(sl->title, row + 92u, sizeof(sl->title));
        memcpy(sl->help, row + 188u, sizeof(sl->help));
        for (uint32_t lang = 0; lang < 2u; ++lang) {
            sl->title[lang][FX_Z63_MENU2_TEXT_UTF16 - 1u] = 0;
            sl->help[lang][FX_Z63_MENU2_HELP_UTF16 - 1u] = 0;
        }
        if (bits[i] == 31u) {
#ifdef FX_CARD_PORT_INPUTS
            sl->visible = 0u; /* The permanent Safe Format row owns this switch. */
#endif
            continue;
        }
        if (bits[i] != 1u && master && sl->value) *launch |= UINT64_C(1) << i;
    }
    m->boot_mask = master ? enabled : 0u;
    atomic_store(&fs->gate.next_mask, enabled);
    atomic_store(&fs->gate.catalog_mask, mask & ~(Z63_GATE_BIT_SAFE_FORMAT | UINT64_C(2)));
    m->indexed = 0u;
    atomic_store(&m->catalog_count, count);
    atomic_store(&m->dirty, 1u);
    menu2_unlock(m);
    return FX_OK;
}

void fx_z63_wake_gate_writer(FxPortState *s) {
#ifdef FX_CARD_PORT_INPUTS
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    if (lw && lw->initialized) fx_worker_wait_signal(lw);
#else
    (void)s;
#endif
}

uint32_t fx_z63_toggle_locked(FxZ63FeatureState *fs, uint32_t slot) {
    FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
    uint32_t next = !sl->value;
    uint32_t index = fx_z63_switch_index(&fs->menu2, slot);
    if (index != UINT32_MAX || sl->preference_bit) {
        if (!atomic_load(&fs->gate.booted) || fx_port_media_removed()) return 0u;
        uint32_t bit = index != UINT32_MAX ? fs->menu2.boot_bits[index] : sl->preference_bit;
#ifdef FX_CARD_PORT_INPUTS
        if (bit == Z63_GATE_NRAW_OPENGATE_INDEX && !fx_z63_opengate_can_toggle()) return 0u;
#endif
        if (bit == 1u || bit == 31u) {
            uint32_t code = bit == 1u ? Z63_FEATURE_CFGMENU : Z63_FEATURE_SAFE_FORMAT;
            if (fx_z63_gate_set_feature(fx_port_state(), code, (int)next) != Z63_GATE_OK) return 0u;
        } else {
            uint64_t mask = UINT64_C(1) << bit;
            fs->gate.restore_mask &= ~mask;
            _Atomic uint64_t *target = index != UINT32_MAX ? &fs->gate.next_mask : &fs->gate.enabled_mask;
            if (next) atomic_fetch_or(target, mask);
            else atomic_fetch_and(target, ~mask);
            atomic_store(&fs->gate.dirty, 1u);
        }
        if (index != UINT32_MAX) fs->menu2.slots[index].value = next;
        if (slot == index) return 1u; /* Never replay the press in another session. */
    }
    sl->value = next;
    fx_z63_menu2_push_event_locked(sl, 1u, next);
    return 1u;
}
