#ifndef Z63_MENU_REGISTRY_H
#define Z63_MENU_REGISTRY_H
#include "z63_features.h"
#include "fenestra_memory.h"

/* FXGT6 preferences for switches whose WLM waits for an explicit toggle event. */
enum { Z63_GATE_DESQ_INDEX = 42, Z63_GATE_FN3_INDEX = 44, Z63_GATE_VIDRATE_INDEX = 52 };
enum { Z63_GATE_NRAW_TIER_INDEX = 7 };
#define Z63_RATE_BITS ((UINT64_C(1) << Z63_GATE_NRAW_TIER_INDEX) | (UINT64_C(1) << Z63_GATE_VIDRATE_INDEX))

/* Catalog slots change on repack. Pair only the two validated video switches. */
static inline uint32_t rate_peer(const FxZ63Menu2State *m, uint32_t index) {
    uint32_t count = atomic_load(&m->catalog_count);
    if (index >= count || m->slots[index].place != FX_Z63_MENU_PLACE_CAT_VIDEO) return UINT32_MAX;
    uint32_t bit = m->boot_bits[index];
    if (bit != Z63_GATE_VIDRATE_INDEX && bit != Z63_GATE_NRAW_TIER_INDEX) return UINT32_MAX;
    uint32_t peer = bit == Z63_GATE_VIDRATE_INDEX ? Z63_GATE_NRAW_TIER_INDEX : Z63_GATE_VIDRATE_INDEX;
    for (uint32_t i = 0; i < count; ++i)
        if (m->boot_bits[i] == peer && m->slots[i].place == FX_Z63_MENU_PLACE_CAT_VIDEO) return i;
    return UINT32_MAX;
}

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
    (1u << FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265) | \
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
    /* NRT1 may still contain a private OFF. Deliver an explicit ON even on
     * cold scene start or rebind, but only with consent for both modules. */
    int paired = rate_peer(&fs->menu2, idx) != UINT32_MAX &&
                 (fs->gate.next_mask & Z63_RATE_BITS) == Z63_RATE_BITS;
    if (idx < count && category(sl->place) && sl->visible && sl->enabled &&
        ((atomic_fetch_and(&fs->switch_enable, ~slot) & slot) || paired)) {
        uint64_t bit = UINT64_C(1) << fs->menu2.boot_bits[idx];
        if (paired) fs->gate.restore_mask &= ~bit;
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

static inline int place_ok(const FxZ63Menu2Row *row) {
    uint32_t place = row->place;
    if (place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265)
        return row->control == FX_Z63_MENU2_CONTROL_LIST && id_eq(row->id, "vidrate.h265");
    if (id_eq(row->id, "phototls.sdr"))
        return place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE &&
               row->control == FX_Z63_MENU2_CONTROL_CHOICE &&
               (row->option_count == 2u || row->option_count == 3u) && row->value < row->option_count;
    if (FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(place)) {
        uint32_t group = FX_Z63_MENU_PLACE_PAGE_GROUP(place);
        return group >= 1u && group <= 15u && FX_Z63_MENU_PLACE_PAGE_ID(place) != 0u;
    }
    return place > 0u && place < 32u && ((Z63_MENU2_SUPPORTED_PLACES >> place) & 1u) != 0u;
}

/* Report index/label changes separately from a selection acknowledgement. */
static inline int z63_m2_set_list_chunk(FxZ63Menu2Slot *sl, FxZ63Menu2ListChunk *chunk) {
    int changed = sl->list_total != chunk->total;
    for (uint32_t i = 0u; i < chunk->count; ++i) {
        uint16_t *input = chunk->labels[i];
        uint32_t length = 0u;
        while (length + 1u < FX_Z63_MENU2_LIST_LABEL_UTF16 && input[length]) ++length;
        memset(input + length, 0, sizeof(chunk->labels[i]) - length * sizeof(*input));
        uint16_t *label = sl->list_labels[chunk->offset + i];
        if (memcmp(label, chunk->labels[i], sizeof(chunk->labels[i]))) {
            memcpy(label, chunk->labels[i], sizeof(chunk->labels[i]));
            changed = 1;
        }
    }
    sl->list_total = chunk->total;
    sl->list_selected = chunk->selected;
    return changed;
}

static inline int row_ok(const FxZ63Menu2Row *row) {
    if (row->size != sizeof(*row) || row->version != FX_Z63_MENU2_VERSION ||
        row->reserved || !row->id[0] || !place_ok(row) ||
        row->control < FX_Z63_MENU2_CONTROL_TOGGLE || row->control > FX_Z63_MENU2_CONTROL_LIST ||
        row->option_count > FX_Z63_MENU2_OPTIONS) return 0;
    if (!category(row->place)) return 1;
    if (row->control == FX_Z63_MENU2_CONTROL_TOGGLE) return row->option_count <= 2u && row->value <= 1u;
    /* A plugin's page entry contains no selectable values. Its child rows
       live in OWN_PAGE and retain their own controls and event queues. */
    if (row->control == FX_Z63_MENU2_CONTROL_SUBPAGE) return !row->option_count && !row->value;
    return row->control == FX_Z63_MENU2_CONTROL_STATUS && row->option_count <= 1u;
}

#endif
