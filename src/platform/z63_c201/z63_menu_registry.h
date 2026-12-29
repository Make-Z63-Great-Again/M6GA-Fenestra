#ifndef Z63_MENU_REGISTRY_H
#define Z63_MENU_REGISTRY_H
#include "z63_features.h"

/* FXGT6 preferences for switches whose WLM waits for an explicit toggle event. */
enum { Z63_GATE_DESQ_INDEX = 42, Z63_GATE_FN3_INDEX = 44, Z63_GATE_VIDRATE_INDEX = 52 };

#define Z63_MENU2_SUPPORTED_PLACES ( \
    (1u << FX_Z63_MENU_PLACE_CAT_PHOTO) | \
    (1u << FX_Z63_MENU_PLACE_CAT_VIDEO) | \
    (1u << FX_Z63_MENU_PLACE_CAT_FOCUS) | \
    (1u << FX_Z63_MENU_PLACE_CAT_SYSTEM) | \
    (1u << FX_Z63_MENU_PLACE_OWN_PAGE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_SETUP) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST) | \
    (1u << FX_Z63_MENU_PLACE_RETIRED_12) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE) | \
    (1u << FX_Z63_MENU_PLACE_NATIVE_AF_ROW) | \
    (1u << FX_Z63_MENU_PLACE_CAT_ASSIST) | \
    (1u << FX_Z63_MENU_PLACE_CAT_DEBUG) | \
    (1u << FX_Z63_MENU_PLACE_CAT_OTHER))

static inline int id_eq(const char *a, const char *b) {
    for (uint32_t i = 0u; i < FX_Z63_MENU2_ID_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static inline int category(uint32_t place) {
    return (place >= FX_Z63_MENU_PLACE_CAT_PHOTO && place <= FX_Z63_MENU_PLACE_CAT_SYSTEM) ||
           (place >= FX_Z63_MENU_PLACE_CAT_ASSIST && place <= FX_Z63_MENU_PLACE_CAT_OTHER);
}

/* Registration order changes as WLMs start and stop. Break ties by catalog position. */
static inline int menu2_before(const FxZ63Menu2State *m, const FxZ63Menu2Slot *a, const FxZ63Menu2Slot *b) {
    if (a->order != b->order) return (int32_t)a->order < (int32_t)b->order;
    return fx_z63_switch_index(m, (uint32_t)(a - m->slots)) < fx_z63_switch_index(m, (uint32_t)(b - m->slots));
}

/* Keep one position when the WLM takes over its switch. Never move a native row. */
static inline void bind_switch(FxZ63Menu2State *m, uint32_t idx, uint32_t visible) {
    uint32_t bound = fx_z63_switch_index(m, idx);
    if (bound == UINT32_MAX || bound == idx) return;
    m->slots[bound].visible = !visible;
    m->slots[idx].place = m->slots[bound].place;
    m->slots[idx].order = m->slots[bound].order;
}

static inline int portable_name(const char *s, uint32_t size) {
    uint32_t i = 0u;
    for (; i < size && s[i]; ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              (i && (c == '-' || c == '_')))) return 0;
    }
    if (!i || i == size) return 0;
    for (; i < size; ++i) if (s[i]) return 0;
    return 1;
}

static inline int portable_key_ok(const FxZ63PortableKey *keys, uint32_t n) {
    const FxZ63PortableKey *key = &keys[n];
    if (!portable_name(key->stem, sizeof(key->stem)) || !portable_name(key->id, sizeof(key->id))) return 0;
    for (uint32_t i = 0; i < n; ++i)
        if (id_eq(keys[i].stem, key->stem) || id_eq(keys[i].id, key->id) ||
            id_eq(keys[i].stem, key->id) || id_eq(keys[i].id, key->stem)) return 0;
    return 1;
}

/* Restore a request through the normal WLM path. A preference cannot grant a live gate. */
static inline void restore_switch(FxZ63FeatureState *fs, FxZ63Menu2Slot *sl) {
    static const struct { char stem[8], id[13]; uint8_t place, bit; } map[] = {
        {"fn3", "fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST, Z63_GATE_FN3_INDEX},
        {"desq", "desq.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, Z63_GATE_DESQ_INDEX},
        {"vidrate", "vidrate.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, Z63_GATE_VIDRATE_INDEX},
    };
    if (!sl->owner || sl->owner > FX_PORT_BOOT_ROWS || !atomic_load(&fs->gate.booted) ||
        sl->control != FX_Z63_MENU2_CONTROL_TOGGLE) return;
    uint32_t idx = sl->owner - 1u, count = atomic_load(&fs->menu2.catalog_count);
    for (uint32_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (sl->place != map[i].place || !id_eq(sl->id, map[i].id)) continue;
        /* v2 has a validated catalog. Legacy packages identify the owner by its loader stem. */
        if (count ? (idx >= count || fs->menu2.boot_bits[idx] != map[i].bit)
                  : !id_eq(fx_port_state()->boot_rows[idx].id, map[i].stem)) return;
        sl->preference_bit = map[i].bit;
        break;
    }
    uint64_t slot = UINT64_C(1) << idx;
    if (idx < count && category(sl->place) && sl->visible && sl->enabled &&
        (atomic_fetch_and(&fs->switch_enable, ~slot) & slot)) {
        uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[idx];
        if (!sl->value && (fs->gate.next_mask & bit) && fs->gate.master_on && !fx_port_media_removed()) {
            sl->value = 1u;
            fx_z63_menu2_push_event_locked(sl, FX_Z63_MENU2_CONTROL_TOGGLE, 1u);
        }
        return;
    }
    if (!sl->preference_bit) return;
    uint64_t mask = UINT64_C(1) << sl->preference_bit;
    if (!(fs->gate.restore_mask & mask)) return;
    fs->gate.restore_mask &= ~mask;
    if (!sl->visible || !sl->enabled || !atomic_load(&fs->gate.master_on) || fx_port_media_removed()) return;
    sl->value = 1u;
    fx_z63_menu2_push_event_locked(sl, FX_Z63_MENU2_CONTROL_TOGGLE, 1u);
}

static inline int menu2_lock(FxZ63Menu2State *m, uint32_t spins) {
    for (uint32_t i = 0u; i < spins; ++i) {
        uint32_t zero = 0u;
        if (atomic_compare_exchange_strong_explicit(&m->lock, &zero, 1u,
                memory_order_acquire, memory_order_relaxed))
            return 1;
#ifdef FX_FREESTANDING
        (void)FX_PORT_FN(FX_PORT_TASK_DELAY, int32_t (*)(uint32_t))(1u);
#endif
    }
    return 0;
}

static inline void menu2_unlock(FxZ63Menu2State *m) {
    atomic_store_explicit(&m->lock, 0u, memory_order_release);
}

/* The menu and gate bindings use different tokens. A recycled gate code alone
 * cannot identify the plugin acknowledging a switch. */
static inline int menu2_writeback_locked(FxZ63FeatureState *fs, uint32_t code, uint32_t on,
                                         const FxPlatformOwner *owner) {
    FxZ63Menu2State *m = &fs->menu2;
    for (uint32_t i = m->catalog_count; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *sl = &m->slots[i];
        if (!sl->in_use || sl->gate_code != code) continue;
        if (owner && (sl->owner != owner->owner || sl->generation != owner->generation))
            return Z63_GATE_ERR_GATED;
        uint32_t index = fx_z63_switch_index(m, i);
        if (index == UINT32_MAX && !sl->preference_bit) return Z63_GATE_OK;
        if (sl->event_count && sl->value != on) return Z63_GATE_ERR_GATED;
        uint32_t bit = index != UINT32_MAX ? m->boot_bits[index] : sl->preference_bit;
        if (bit >= 64u) return Z63_GATE_ERR_INVALID;
        uint64_t mask = UINT64_C(1) << bit;
        fs->gate.restore_mask &= ~mask;
        sl->value = on;
        if (index != UINT32_MAX) m->slots[index].value = on;
        if (on) fs->gate.next_mask |= mask;
        else fs->gate.next_mask &= ~mask;
        if (sl->preference_bit) {
            if (on) fs->gate.enabled_mask |= mask;
            else fs->gate.enabled_mask &= ~mask;
        }
        fs->gate.dirty = m->dirty = 1u;
        return Z63_GATE_OK;
    }
    return Z63_GATE_ERR_NOT_FOUND;
}

static inline int menu2_gate_for_owner(FxZ63FeatureState *fs, uint32_t code, const int *set,
                                       const FxPlatformOwner *owner) {
    uint32_t i = code - Z63_MENU2_GATE_BASE;
    if (i >= Z63_MENU2_SLOTS || i == Z63_GATE_NRAW_OPENGATE_INDEX) return Z63_GATE_ERR_NOT_FOUND;
    FxZ63Menu2State *m = &fs->menu2;
    if (!menu2_lock(m, 200u)) return Z63_GATE_ERR_STATE;
    uint64_t bit = UINT64_C(1) << (i & 63u);
    int result = Z63_GATE_ERR_NOT_FOUND;
    if (m->gate_used[i >> 6] & bit) {
        uint64_t *word = &m->gate_live[i >> 6];
        result = set ? menu2_writeback_locked(fs, code, *set != 0, owner) : Z63_GATE_OK;
        if (result == Z63_GATE_OK) {
            if (set) *word = *set ? (*word | bit) : (*word & ~bit);
            result = (*word & bit) != 0u;
        }
    }
    menu2_unlock(m);
    return result;
}

/* A fixed feature code may differ from the live row code (e.g. compose.gate). */
static inline int menu2_conflicting_click_locked(const FxZ63Menu2State *m, uint32_t bit, uint32_t on) {
    for (uint32_t i = m->catalog_count; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &m->slots[i];
        if (!sl->in_use || !sl->event_count || sl->value == on) continue;
        uint32_t index = fx_z63_switch_index(m, i);
        if (index != UINT32_MAX && m->boot_bits[index] == bit) return 1;
    }
    return 0;
}

/* free_slot clears pages before a different registration can reuse this text ID.
 * Reserve one bit above the native pages. A slot belongs to just one category. */
_Static_assert(Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX < 32u, "category binding mask");
#define Z63_CATEGORY_BOUND (1u << (Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX))

static inline int menu_row_bound_locked(FxZ63FeatureState *fs, uint32_t place, uint32_t idx) {
    if (idx >= Z63_MENU2_SLOTS) return 0;
    const FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
    if (place == FX_Z63_MENU_PLACE_OWN_PAGE)
        return sl->place == place && sl->owner == fs->menu2.own_page_owner;
    return (fs->projection.bindings[idx].pages & Z63_CATEGORY_BOUND) &&
           (sl->place == place || (place == FX_Z63_MENU_PLACE_CAT_SYSTEM && sl->place == FX_Z63_MENU_PLACE_CAT_DEBUG));
}

static inline int place_ok(const FxZ63Menu2Row *row) {
    uint32_t place = row->place;
    if (id_eq(row->id, "phototls.sdr"))
        return place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE &&
               row->control == FX_Z63_MENU2_CONTROL_CHOICE && row->option_count == 2u && row->value <= 1u;
    if (FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(place)) {
        uint32_t group = FX_Z63_MENU_PLACE_PAGE_GROUP(place);
        return group >= 1u && group <= 15u && FX_Z63_MENU_PLACE_PAGE_ID(place) != 0u;
    }
    return place > 0u && place < 32u && ((Z63_MENU2_SUPPORTED_PLACES >> place) & 1u) != 0u;
}

static inline int row_ok(const FxZ63Menu2Row *row) {
    if (row->size != sizeof(*row) || row->version != FX_Z63_MENU2_VERSION ||
        row->reserved || !row->id[0] || !place_ok(row) ||
        row->control < FX_Z63_MENU2_CONTROL_TOGGLE || row->control > FX_Z63_MENU2_CONTROL_LIST ||
        row->option_count > FX_Z63_MENU2_OPTIONS) return 0;
    if (!category(row->place)) return 1;
    if (row->control == FX_Z63_MENU2_CONTROL_TOGGLE) return row->option_count <= 2u && row->value <= 1u;
    return row->control == FX_Z63_MENU2_CONTROL_STATUS && row->option_count <= 1u;
}

#endif
