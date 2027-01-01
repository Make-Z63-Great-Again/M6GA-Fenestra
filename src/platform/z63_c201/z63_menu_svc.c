/* Z6III C2.01 z63.menu v1/v2 self-declared row registry and event queue.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "z63_menu_registry.h"
#include "native_menus/menu2_projection.h"
#include "native_menus/menu3_registry.h"
#include "module_services/port_abi/port_nlog_nr.h"
#include "native_menus/photo_sdr_slot.h"
#include "fenestra_memory.h"

static Z63DynamicPage *retouch_page(FxZ63FeatureState *fs) {
    for (unsigned i = 0; i < Z63_DYNAMIC_PAGE_MAX; ++i) {
        Z63DynamicPage *d = fs->projection.dynamic[i];
        if (d && d->projected.page.identity == Z63_RETOUCH_ID) return d;
    }
    return 0;
}

static void clear_list(FxZ63FeatureState *fs, FxZ63Menu2Slot *sl) {
    /* The catalog can be reinstalled while Nikon retains text pointers. */
    if (sl->list_labels && z63_pixel_list_row(sl, fs->pixel_slot) &&
        (fs->list_menu.page.surface || fs->list_menu.page.content)) {
        Z63DynamicPage *d = retouch_page(fs);
        if (d && !d->pixel_labels) {
            d->pixel_labels = sl->list_labels;
            sl->list_labels = 0;
        }
    }
    if (sl->lut_upload) fx_port_release(sl->lut_upload);
    sl->lut_upload = 0;
    if (sl->list_labels) fx_port_release(sl->list_labels);
    sl->list_labels = 0;
    sl->list_total = sl->list_confirmed = 0u;
    sl->list_selected = FX_Z63_MENU2_LIST_NO_SELECTION;
}

static void free_slot(FxZ63FeatureState *fs, uint32_t idx, int keep_page) {
    FxZ63Menu2State *m = &fs->menu2;
    /* The same owner may immediately register the same ID in this slot. */
    fs->projection.bindings[idx].pages = 0u;
    fs->projection.bindings[idx].token = 0u;
    if (m->own_title_id == Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE) m->own_title_id = 0u;
    m->indexed = 0u;
    FxZ63Menu2Slot *sl = &m->slots[idx];
    int retained = keep_page && !m->list_m3_handle && m->list_slot_idx == idx &&
                   fs->list_built && z63_lut_list(sl);
    if (m->list_slot_idx == idx) {
        if (!m->list_m3_handle) m->list_parent = 0u;
        if (z63_pixel_list_row(sl, fs->pixel_slot)) {
            /* Text and paging index this field even after Back. Park it on the stable toggle. */
            m->list_slot_idx = sl->owner - 1u;
            if (!m->list_m3_handle) {
                uint32_t empty = Z63_TEXT_EMPTY;
                memcpy(fs->list_menu.header + 68u, &empty, sizeof(empty));
                fs->list_built = 0u; /* Keep list_origin and page handles for Back/redraw. */
            }
        }
    }
    uint32_t bound = fx_z63_switch_index(m, idx);
    if (bound != UINT32_MAX && bound != idx) m->slots[bound].visible = 1u;
    if (fx_z63_menu2_sdr_choice(sl) && fx_z63_photo_tools_sdr_detach) fx_z63_photo_tools_sdr_detach();
    uint16_t (*labels)[FX_Z63_MENU2_LIST_LABEL_UTF16] = sl->list_labels;
    if (retained) sl->list_labels = 0;
    clear_list(fs, sl);
    if (m->list_slot_idx == idx && !retained) fs->list_built = 0u;
    if (sl->gate_code >= Z63_MENU2_GATE_BASE && sl->gate_code < Z63_MENU2_GATE_BASE + Z63_MENU2_SLOTS) {
        uint32_t bit_idx = sl->gate_code - Z63_MENU2_GATE_BASE;
        uint64_t bit = UINT64_C(1) << (bit_idx & 63u);
        m->gate_used[bit_idx >> 6] &= ~bit;
        m->gate_live[bit_idx >> 6] &= ~bit;
    }
    if (retained) {
        /* Keep the live native text backing and lease identity until rebind. */
        sl->in_use = sl->visible = sl->enabled = sl->event_count = sl->event_head = 0u;
        sl->list_labels = labels;
        atomic_store(&m->lut_unpainted, 1u);
    } else memset(sl, 0, sizeof(*sl));
}

static uint32_t alloc_gate_code(FxZ63Menu2State *m) {
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        if (i == Z63_GATE_NRAW_OPENGATE_INDEX) continue; /* Reserved by fx_z63_menu2_gate. */
        uint64_t bit = UINT64_C(1) << (i & 63u);
        if (!(m->gate_used[i >> 6] & bit)) {
            m->gate_used[i >> 6] |= bit;
            return Z63_MENU2_GATE_BASE + i;
        }
    }
    return 0u;
}

void fx_z63_menu_svc_init(FxZ63FeatureState *fs) {
    if (!fs) return;
    memset(&fs->menu2, 0, sizeof(fs->menu2));
}

void fx_z63_menu_svc_free(FxZ63FeatureState *fs) {
    if (!fs) return;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i)
        if (fs->menu2.slots[i].in_use) free_slot(fs, i, 0);
        else if (fs->menu2.slots[i].list_labels) clear_list(fs, &fs->menu2.slots[i]);
    for (uint32_t i = 0u; i < Z63_DYNAMIC_PAGE_MAX; ++i) {
        struct Z63DynamicPage *page = atomic_exchange(&fs->projection.dynamic[i], 0);
        if (page && page->pixel_labels) fx_port_release(page->pixel_labels);
        if (page) fx_port_release(page);
    }
}

void fx_z63_menu2_push_event_locked(FxZ63Menu2Slot *slot, uint32_t event, uint32_t value) {
    if (!fx_z63_photo_event_locked(slot, value)) return;
    /* A newer OFF must cancel an ON the WLM hasn't consumed yet. */
    if (slot->preference_bit && !value) slot->event_head = slot->event_count = 0u;
    uint32_t pos = (slot->event_head + slot->event_count) % Z63_MENU2_EVENTS;
    if (slot->event_count == Z63_MENU2_EVENTS)
        slot->event_head = (slot->event_head + 1u) % Z63_MENU2_EVENTS;
    else
        ++slot->event_count;
    slot->events[pos].event = event;
    slot->events[pos].value = value;
}

void fx_z63_menu2_push_event(FxZ63Menu2Slot *slot, uint32_t event, uint32_t value) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!slot || !fs || !menu2_lock(&fs->menu2, 200u)) return;
    if (slot->in_use) fx_z63_menu2_push_event_locked(slot, event, value);
    menu2_unlock(&fs->menu2);
}

static void insert_sorted(FxZ63Menu2Slot *sl, FxZ63Menu2Slot **out, uint32_t *n, uint32_t cap) {
    uint32_t pos = *n;
    while (pos > 0u && (int32_t)sl->order < (int32_t)out[pos - 1u]->order) {
        if (pos < cap) out[pos] = out[pos - 1u];
        --pos;
    }
    if (pos < cap) out[pos] = sl;
    if (*n < cap) ++(*n);
}

static uint32_t place_start(const FxZ63Menu2State *m, uint32_t place) {
    uint32_t lo = 0u, hi = m->place_count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        if (m->slots[m->by_place[mid]].place < place) lo = mid + 1u;
        else hi = mid;
    }
    return lo;
}

/* Rebuild once per registration batch. Visibility and values are read live. */
static void index_places(FxZ63Menu2State *m) {
    m->place_count = 0u;
    for (uint32_t i = Z63_MENU2_SLOTS; i-- > 0u;) {
        if (!m->slots[i].in_use) continue;
        uint32_t pos = place_start(m, m->slots[i].place);
        memmove(m->by_place + pos + 1u, m->by_place + pos, m->place_count - pos);
        m->by_place[pos] = (uint8_t)i;
        ++m->place_count;
    }
    m->indexed = 1u;
}

uint32_t fx_z63_menu2_collect_locked(FxZ63Menu2State *m, uint32_t place, FxZ63Menu2Slot **out,
                                     uint32_t n, uint32_t cap) {
    if (!m->indexed) index_places(m);
    for (uint32_t i = place_start(m, place); i < m->place_count; ++i) {
        FxZ63Menu2Slot *sl = &m->slots[m->by_place[i]];
        if (sl->place != place) break;
        /* Keep the live gate visible to the loader and its event consumer.
         * Hide only the second video-category toggle, including its placeholder. */
        if (place == FX_Z63_MENU_PLACE_CAT_VIDEO) {
            uint32_t idx = fx_z63_switch_index(m, m->by_place[i]);
            if (idx != UINT32_MAX && m->boot_bits[idx] == Z63_GATE_NRAW_TIER_INDEX &&
                rate_peer(m, idx) != UINT32_MAX) continue;
        }
        /* The stock SDR row owns this slot. Never append a fallback third row. */
        if (sl->in_use && sl->visible && !fx_z63_menu2_sdr_choice(sl)) insert_sorted(sl, out, &n, cap);
    }
    return n;
}

uint32_t fx_z63_menu2_place_slots(FxZ63FeatureState *fs, uint32_t place,
                                  FxZ63Menu2Slot **out, uint32_t cap) {
    if (!fs || !out || !cap) return 0u;
    if (!menu2_lock(&fs->menu2, 200u)) return 0u;
    uint32_t n = fx_z63_menu2_collect_locked(&fs->menu2, place, out, 0u, cap);
    menu2_unlock(&fs->menu2);
    return n;
}

uint32_t fx_z63_menu2_own_slots_locked(FxZ63Menu2State *m, uint32_t owner,
                                       FxZ63Menu2Slot **out, uint32_t cap) {
    if (!m || !out || !cap || !owner) return 0u;
    uint32_t n = 0u;
    if (!m->indexed) index_places(m);
    for (uint32_t i = place_start(m, FX_Z63_MENU_PLACE_OWN_PAGE); i < m->place_count; ++i) {
        FxZ63Menu2Slot *sl = &m->slots[m->by_place[i]];
        if (sl->place != FX_Z63_MENU_PLACE_OWN_PAGE) break;
        if (sl->in_use && sl->visible && sl->owner == owner) insert_sorted(sl, out, &n, cap);
    }
    return n;
}

uint32_t fx_z63_menu2_gate_code(FxZ63FeatureState *fs, const char *id) {
    if (!fs || !menu2_lock(&fs->menu2, 200u)) return 0u;
    uint32_t code = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (sl->in_use && id_eq(sl->id, id)) {
            code = sl->gate_code;
            break;
        }
    }
    menu2_unlock(&fs->menu2);
    return code;
}

/* Registration order is transient. A row must never alias a persisted switch. */
int fx_z63_menu2_gate(FxZ63FeatureState *fs, uint32_t code, const int *set) {
    uint32_t i = code - Z63_MENU2_GATE_BASE;
    if (i >= Z63_MENU2_SLOTS || i == Z63_GATE_NRAW_OPENGATE_INDEX) return Z63_GATE_ERR_NOT_FOUND;
    FxZ63Menu2State *m = &fs->menu2;
    if (!menu2_lock(m, 200u)) return Z63_GATE_ERR_STATE;
    uint64_t bit = UINT64_C(1) << (i & 63u);
    int result = Z63_GATE_ERR_NOT_FOUND;
    if (m->gate_used[i >> 6] & bit) {
        uint64_t *word = &m->gate_live[i >> 6];
        if (set) *word = *set ? (*word | bit) : (*word & ~bit);
        result = (*word & bit) != 0u;
    }
    menu2_unlock(m);
    return result;
}

int fx_z63_menu2_reset_gates(FxZ63FeatureState *fs) {
    if (!menu2_lock(&fs->menu2, 200u)) return Z63_GATE_ERR_STATE;
    memset(fs->menu2.gate_live, 0, sizeof(fs->menu2.gate_live));
    fs->gate.restore_mask = 0u;
    atomic_store(&fs->gate.saved_valid, 0u);
    atomic_fetch_and(&fs->gate.enabled_mask, ~Z63_PORTABLE_MASK);
    atomic_store(&fs->gate.next_mask, 0u);
    atomic_store(&fs->switch_enable, 0u);
    fx_z63_cancel_pixel(fs);
    atomic_fetch_add(&fs->debug_ticket, 1u);
    for (uint32_t i = 0; i < fs->menu2.catalog_count; ++i) {
        if (fs->gate.catalog_mask & (UINT64_C(1) << fs->menu2.boot_bits[i]))
            atomic_fetch_or(&fs->switch_pending, UINT64_C(1) << i);
        fs->menu2.slots[i].value = fs->menu2.boot_bits[i] == 31u;
    }
    for (uint32_t i = fs->menu2.catalog_count; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        uint32_t index = fx_z63_switch_index(&fs->menu2, i);
        int portable = index != UINT32_MAX && fs->menu2.boot_bits[index] >= Z63_PORTABLE_FIRST;
        if (!sl->preference_bit && !portable && !(sl->in_use && sl->value && index != UINT32_MAX))
            continue;
        sl->event_head = sl->event_count = 0u;
        sl->value = 0u;
        fx_z63_menu2_push_event_locked(sl, FX_Z63_MENU2_CONTROL_TOGGLE, 0u);
    }
    atomic_store(&fs->menu2.dirty, 1u);
    menu2_unlock(&fs->menu2);
    return Z63_GATE_OK;
}

void fx_z63_nlog_nr_menu_changed(void) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (fs) atomic_store(&fs->menu2.dirty, 1u);
}

void fx_z63_log_display_menu_changed(void) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (fs) atomic_store(&fs->menu2.dirty, 1u);
}

static int find_row_slot(FxZ63FeatureState *fs, const char *id) {
    int idx = -1, fresh = -1, fallback = -1;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if ((sl->in_use || z63_lut_list(sl)) && id_eq(sl->id, id)) return (int)i;
        if (sl->in_use) continue;
        if (z63_lut_list(sl) && fs->menu2.list_slot_idx == i && fs->list_built && !fs->menu2.list_m3_handle) continue;
        if (idx < 0 && id_eq(fs->projection.bindings[i].id, id)) idx = (int)i;
        else if (fresh < 0 && !fs->projection.bindings[i].id[0]) fresh = (int)i;
        else if (fallback < 0) fallback = (int)i;
    }
    return idx >= 0 ? idx : fresh >= 0 ? fresh : fallback;
}

static int prepare_row_slot(FxZ63FeatureState *fs, FxZ63Menu2Slot *sl, const FxPlatformOwner *owner,
                            uint64_t token, const FxZ63Menu2Row *row) {
    int reuse = z63_lut_list(sl) && id_eq(sl->id, row->id) &&
                sl->place == row->place && sl->control == row->control;
    int same = reuse && owner && sl->owner == owner->owner && sl->generation == owner->generation &&
               sl->token == token;
    /* A repeated LUT registration can recover a lost acknowledgement. */
    if (sl->in_use) return same && sl->order == (uint32_t)row->order &&
        !memcmp(sl->title[0], row->title_zh, sizeof(row->title_zh)) &&
        !memcmp(sl->title[1], row->title_en, sizeof(row->title_en));
    if (fs->list_built && !fs->menu2.list_m3_handle && sl == &fs->menu2.slots[fs->menu2.list_slot_idx]) {
        if (!reuse && z63_lut_list(sl)) return 0;
        if (same) fs->menu2.list_parent = fs->menu2.list_origin >> 16;
    }
    uint16_t (*labels)[FX_Z63_MENU2_LIST_LABEL_UTF16] = sl->list_labels;
    if (!reuse && labels) fx_port_release(labels);
    memset(sl, 0, sizeof(*sl));
    if (reuse) sl->list_labels = labels;
    return 1;
}

static FxResult menu2_register(FxZ63FeatureState *fs, FxPlatformOwner *owner, uint64_t token,
                               const FxServiceRequest *q, FxServiceReply *a) {
    if (q->bytes != sizeof(FxZ63Menu2Row)) return FX_ARGUMENT;
    FxZ63Menu2Row row;
    memcpy(&row, q->data, sizeof(row));
    if (!row_ok(&row)) return FX_ARGUMENT;
    row.id[FX_Z63_MENU2_ID_BYTES - 1u] = '\0';
    uint32_t cat_code = fx_z63_gate_lookup_code(0, row.id);
    if (fx_z63_portable_owner(&fs->menu2, owner) &&
        (cat_code || row.place == FX_Z63_MENU_PLACE_CAT_DEBUG || row.place == FX_Z63_MENU_PLACE_RETIRED_12 ||
         id_eq(row.id, "dev_mode") || id_eq(row.id, "phototls.sdr") || id_eq(row.id, "phototls.gate") ||
         id_eq(row.id, "videocol.lut"))) return FX_INTERRUPTED;
    if (id_eq(row.id, "nlog_nr.level") && (row.place != FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE ||
        row.control != FX_Z63_MENU2_CONTROL_CHOICE || row.option_count != FX_Z63_NLOG_NR_COUNT ||
        row.value >= row.option_count)) return FX_ARGUMENT;
    if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
    int idx = find_row_slot(fs, row.id);
    if (idx < 0) {
        menu2_unlock(&fs->menu2);
        return FX_BUDGET;
    }
    FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
    int live = sl->in_use != 0u;
    int ok = prepare_row_slot(fs, sl, owner, token, &row);
    if (!ok || live) {
        menu2_unlock(&fs->menu2);
        if (!ok) return FX_STATE;
        a->value[0] = (uint64_t)((uint32_t)idx + 1u);
        return FX_OK;
    }
    sl->owner = owner ? owner->owner : 0u;
    sl->generation = owner ? owner->generation : 0u;
    sl->token = token;
    sl->place = row.place;
    sl->control = row.control;
    sl->order = (uint32_t)row.order;
    sl->option_count = row.option_count;
    sl->value = row.value;
    sl->visible = row.visible ? 1u : 0u;
    sl->enabled = row.enabled ? 1u : 0u;
    sl->gate_code = cat_code ? cat_code : alloc_gate_code(&fs->menu2);
    if (fx_z63_gate_builtin_row(cat_code)) sl->visible = 0u;
    bind_switch(&fs->menu2, (uint32_t)idx, sl->visible);
    memcpy(sl->id, row.id, sizeof(sl->id));
    restore_switch(fs, sl);
    memcpy(sl->title[0], row.title_zh, sizeof(row.title_zh));
    memcpy(sl->title[1], row.title_en, sizeof(row.title_en));
    memcpy(sl->help[0], row.help_zh, sizeof(row.help_zh));
    memcpy(sl->help[1], row.help_en, sizeof(row.help_en));
    memcpy(sl->options, row.options, sizeof(row.options));
    sl->title[0][FX_Z63_MENU2_TEXT_UTF16 - 1u] = 0u;
    sl->title[1][FX_Z63_MENU2_TEXT_UTF16 - 1u] = 0u;
    sl->in_use = 1u;
    if (owner && owner->owner && owner->owner <= FX_PORT_BOOT_ROWS)
        atomic_fetch_add(&fs->boot_log.registered[owner->owner - 1u], 1u);
    fs->menu2.indexed = 0u;
    atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    menu2_unlock(&fs->menu2);
    a->value[0] = (uint64_t)((uint32_t)idx + 1u);
    return FX_OK;
}

static FxZ63Menu2Slot *owned_slot(FxZ63FeatureState *fs, uint32_t handle, uint64_t token) {
    if (handle <= fs->menu2.catalog_count || handle > Z63_MENU2_SLOTS) return 0;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[handle - 1u];
    return (sl->in_use && sl->token == token) ? sl : 0;
}

static FxResult menu2_update(FxZ63FeatureState *fs, uint64_t token,
                             const FxServiceRequest *q) {
    if (q->bytes != sizeof(FxZ63Menu2Update)) return FX_ARGUMENT;
    FxZ63Menu2Update upd;
    memcpy(&upd, q->data, sizeof(upd));
    if (upd.reserved) return FX_ARGUMENT;
    if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
    FxZ63Menu2Slot *sl = owned_slot(fs, upd.handle, token);
    if (!sl) {
        menu2_unlock(&fs->menu2);
        return FX_STALE;
    }
    const int sdr = fx_z63_menu2_sdr_choice(sl);
    if ((sdr && upd.value >= sl->option_count) ||
        (category(sl->place) && sl->control == FX_Z63_MENU2_CONTROL_TOGGLE && upd.value > 1u) ||
        (id_eq(sl->id, "nlog_nr.level") && upd.value >= FX_Z63_NLOG_NR_COUNT)) {
        menu2_unlock(&fs->menu2);
        return FX_ARGUMENT;
    }
    /* A LUT index belongs to a specific complete set of display labels. */
    if (z63_lut_list(sl)) upd.value = sl->value;
    if (fx_z63_gate_builtin_row(sl->gate_code)) upd.visible = 0u;
    bind_switch(&fs->menu2, upd.handle - 1u, upd.visible);
    if (sl->event_count && (sl->preference_bit || fx_z63_switch_index(&fs->menu2, upd.handle - 1u) != UINT32_MAX))
        upd.value = sl->value;
    if (sdr) {
        if (!upd.visible || !upd.enabled) {
            sl->event_head = sl->event_count = 0u;
            if (fx_z63_photo_tools_sdr_detach) fx_z63_photo_tools_sdr_detach();
        } else if (sl->event_count) {
            upd.value = sl->events[sl->event_head].value; /* newer than this UPDATE */
        }
    }
    /* An SDR acknowledgement can change the displayed format even when
     * its requested index already matches. Refresh the live page once. */
    if (!sdr && sl->value == upd.value && sl->visible == !!upd.visible && sl->enabled == !!upd.enabled &&
        !memcmp(sl->options, upd.options, sizeof(sl->options))) {
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    sl->value = upd.value;
    sl->visible = upd.visible ? 1u : 0u;
    sl->enabled = upd.enabled ? 1u : 0u;
    memcpy(sl->options, upd.options, sizeof(upd.options));
    atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    menu2_unlock(&fs->menu2);
    return FX_OK;
}

#include "native_menus/menu2_lut_upload.h"

static FxResult menu2_call(FxZ63FeatureState *fs, FxPlatformOwner *owner,
                           uint64_t token, uint32_t sub, const FxServiceRequest *q,
                           FxServiceReply *a) {
    if (sub == FX_Z63_MENU2_REGISTER) {
        FxResult result = menu2_register(fs, owner, token, q, a);
        if (result != FX_OK && owner && owner->owner && owner->owner <= FX_PORT_BOOT_ROWS)
            atomic_store(&fs->boot_log.register_error[owner->owner - 1u], result);
        return result;
    }
    if (sub == FX_Z63_MENU2_UPDATE) return menu2_update(fs, token, q);
    if (sub == FX_Z63_MENU2_UNREGISTER && q->bytes == 8u) {
        uint32_t handle = 0u;
        memcpy(&handle, q->data, 4u);
        if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
        FxZ63Menu2Slot *sl = owned_slot(fs, handle, token);
        if (!sl) {
            menu2_unlock(&fs->menu2);
            return FX_STALE;
        }
        free_slot(fs, handle - 1u, 1);
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    if (sub == FX_Z63_MENU2_PLACE_INFO && q->bytes == 0u) {
        a->value[0] = Z63_MENU2_SUPPORTED_PLACES;
        a->value[1] = FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG;
        return FX_OK;
    }
    if (sub == FX_Z63_MENU2_EVENT && q->bytes == 8u) {
        uint32_t handle = 0u;
        memcpy(&handle, q->data, 4u);
        if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
        FxZ63Menu2Slot *sl = owned_slot(fs, handle, token);
        if (!sl) {
            menu2_unlock(&fs->menu2);
            return FX_STALE;
        }
        if (!sl->event_count) {
            menu2_unlock(&fs->menu2);
            return FX_EMPTY;
        }
        FxZ63Menu2Event ev = {handle, sl->events[sl->event_head].event,
                              sl->events[sl->event_head].value, 0u};
        sl->event_head = (sl->event_head + 1u) % Z63_MENU2_EVENTS;
        --sl->event_count;
        /* Delivery starts work. Only a subsequent UPDATE can acknowledge completion. */
        if (z63_pixel_list_row(sl, fs->pixel_slot)) sl->value = 0u;
        if (fx_z63_menu2_sdr_choice(sl) && fx_z63_photo_tools_sdr_input) fx_z63_photo_tools_sdr_input(0);
        menu2_unlock(&fs->menu2);
        memcpy(a->data, &ev, sizeof(ev));
        a->bytes = (uint32_t)sizeof(ev);
        return FX_OK;
    }
    if (sub == FX_Z63_MENU2_LIST_SET) return menu2_list_set(fs, token, q);
    if (sub == FX_Z63_MENU2_LIST_CLEAR && q->bytes == 8u) {
        uint32_t handle = 0u;
        memcpy(&handle, q->data, 4u);
        if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
        FxZ63Menu2Slot *sl = owned_slot(fs, handle, token);
        if (!sl) {
            menu2_unlock(&fs->menu2);
            return FX_STALE;
        }
        reset_list(fs, sl);
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    return FX_ARGUMENT;
}

#pragma weak fx_z63_menu3_call
#pragma weak fx_z63_menu3_detach_token

FxResult fx_z63_menu_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (op == FX_RESOURCE_ATTACH) { *cookie = 1u; return FX_OK; }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (fs) {
            if (!menu2_lock(&fs->menu2, 500u)) return FX_BUSY;
            for (uint32_t i = fs->menu2.catalog_count; i < Z63_MENU2_SLOTS; ++i)
                if (fs->menu2.slots[i].in_use && fs->menu2.slots[i].token == token)
                    free_slot(fs, i, 1);
            atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
            menu2_unlock(&fs->menu2);
        }
        if (fx_z63_menu3_detach_token) {
            FxResult rc = fx_z63_menu3_detach_token(token);
            if (rc != FX_OK) return rc;
        }
        *cookie = 0u;
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie || !fs) return FX_STATE;
    uint32_t cmd = (uint32_t)q->arg[2];
    if ((cmd >> 8) == FX_Z63_MENU3_VERSION)
        return fx_z63_menu3_call ? fx_z63_menu3_call(owner, token, cmd & 0xffu, q, a) : FX_CAPABILITY;
    if ((cmd >> 8) == FX_Z63_MENU2_VERSION)
        return menu2_call(fs, owner, token, cmd & 0xffu, q, a);
    /* v1 compatibility stub */
    if (cmd == FX_Z63_MENU_REGISTER && q->bytes == sizeof(FxZ63MenuRegister)) {
        FxZ63MenuRegister req;
        memcpy(&req, q->data, sizeof(req));
        a->value[0] = req.id_code ? req.id_code : 1u;
        return FX_OK;
    }
    if (cmd == FX_Z63_MENU_SHOW || cmd == FX_Z63_MENU_UNREGISTER || cmd == FX_Z63_MENU_DISPATCH)
        return FX_OK;
    return FX_ARGUMENT;
}
