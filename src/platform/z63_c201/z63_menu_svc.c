/* Z6III C2.01 z63.menu v1/v2 self-declared row registry and event queue.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "fenestra_memory.h"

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

/* Map native-page placement requests to their corresponding category page when
 * the stock-page hook for that slot is not directly attached. */
static uint32_t effective_place(uint32_t place) {
    switch (place) {
    case FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE:
    case FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA:
    case FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE:
        return FX_Z63_MENU_PLACE_CAT_PHOTO;
    case FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW:
    case FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA:
    case FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE:
    case FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE:
    case FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW:
    case FX_Z63_MENU_PLACE_RETIRED_12:
        return FX_Z63_MENU_PLACE_CAT_VIDEO;
    case FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST:
        return FX_Z63_MENU_PLACE_CAT_ASSIST;
    case FX_Z63_MENU_PLACE_NATIVE_AF_ROW:
        return FX_Z63_MENU_PLACE_CAT_FOCUS;
    default:
        return place;
    }
}

static int id_eq(const char *a, const char *b) {
    for (uint32_t i = 0u; i < FX_Z63_MENU2_ID_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static int place_ok(uint32_t place) {
    return place > 0u && place < 32u && ((Z63_MENU2_SUPPORTED_PLACES >> place) & 1u) != 0u;
}

static void free_slot(FxZ63Menu2State *m, uint32_t idx) {
    FxZ63Menu2Slot *sl = &m->slots[idx];
    if (sl->list_labels) {
        fx_port_release(sl->list_labels);
        sl->list_labels = 0;
    }
    if (sl->gate_code >= Z63_MENU2_GATE_BASE && sl->gate_code < Z63_MENU2_GATE_BASE + Z63_MENU2_SLOTS) {
        uint32_t bit_idx = sl->gate_code - Z63_MENU2_GATE_BASE;
        m->gate_used[bit_idx >> 6] &= ~(UINT64_C(1) << (bit_idx & 63u));
    }
    memset(sl, 0, sizeof(*sl));
}

static uint32_t alloc_gate_code(FxZ63Menu2State *m) {
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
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
        if (fs->menu2.slots[i].in_use) free_slot(&fs->menu2, i);
}

static int menu2_lock(FxZ63Menu2State *m, uint32_t spins) {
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

static void menu2_unlock(FxZ63Menu2State *m) {
    atomic_store_explicit(&m->lock, 0u, memory_order_release);
}

void fx_z63_menu2_push_event(FxZ63Menu2Slot *slot, uint32_t event, uint32_t value) {
    if (!slot) return;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs || !menu2_lock(&fs->menu2, 200u)) return;
    if (slot->in_use) {
        uint32_t pos = (slot->event_head + slot->event_count) % Z63_MENU2_EVENTS;
        if (slot->event_count == Z63_MENU2_EVENTS)
            slot->event_head = (slot->event_head + 1u) % Z63_MENU2_EVENTS;
        else
            ++slot->event_count;
        slot->events[pos].event = event;
        slot->events[pos].value = value;
    }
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

uint32_t fx_z63_menu2_place_slots(FxZ63FeatureState *fs, uint32_t place,
                                  FxZ63Menu2Slot **out, uint32_t cap) {
    if (!fs || !out || !cap) return 0u;
    if (!menu2_lock(&fs->menu2, 200u)) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (sl->in_use && sl->visible && sl->place == place)
            insert_sorted(sl, out, &n, cap);
    }
    menu2_unlock(&fs->menu2);
    return n;
}

uint32_t fx_z63_menu2_own_slots(FxZ63FeatureState *fs, uint32_t owner,
                                FxZ63Menu2Slot **out, uint32_t cap) {
    if (!fs || !out || !cap || !owner) return 0u;
    if (!menu2_lock(&fs->menu2, 200u)) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (sl->in_use && sl->visible && sl->owner == owner &&
            sl->place == FX_Z63_MENU_PLACE_OWN_PAGE)
            insert_sorted(sl, out, &n, cap);
    }
    menu2_unlock(&fs->menu2);
    return n;
}

FxZ63Menu2Slot *fx_z63_menu2_find_by_id(FxZ63FeatureState *fs, const char *id) {
    if (!fs || !id || !id[0]) return 0;
    if (!menu2_lock(&fs->menu2, 200u)) return 0;
    FxZ63Menu2Slot *found = 0;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        if (fs->menu2.slots[i].in_use && id_eq(fs->menu2.slots[i].id, id)) {
            found = &fs->menu2.slots[i];
            break;
        }
    }
    menu2_unlock(&fs->menu2);
    return found;
}

uint32_t fx_z63_menu2_find_by_gate(FxZ63FeatureState *fs, uint32_t gate_code) {
    if (!fs || !gate_code) return 0u;
    if (!menu2_lock(&fs->menu2, 200u)) return 0u;
    uint32_t found = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        if (fs->menu2.slots[i].in_use && fs->menu2.slots[i].gate_code == gate_code) {
            found = gate_code;
            break;
        }
    }
    menu2_unlock(&fs->menu2);
    return found;
}

static FxResult menu2_register(FxZ63FeatureState *fs, FxPlatformOwner *owner, uint64_t token,
                               const FxServiceRequest *q, FxServiceReply *a) {
    if (q->bytes != sizeof(FxZ63Menu2Row)) return FX_ARGUMENT;
    FxZ63Menu2Row row;
    memcpy(&row, q->data, sizeof(row));
    if (row.size != sizeof(FxZ63Menu2Row) || row.version != FX_Z63_MENU2_VERSION ||
        row.reserved || !row.id[0] || !place_ok(row.place) ||
        row.control < FX_Z63_MENU2_CONTROL_TOGGLE || row.control > FX_Z63_MENU2_CONTROL_LIST ||
        row.option_count > FX_Z63_MENU2_OPTIONS)
        return FX_ARGUMENT;
    row.id[FX_Z63_MENU2_ID_BYTES - 1u] = '\0';
    /* Resolve catalog gate code BEFORE acquiring menu2.lock (lookup calls find_by_id/find_by_gate). */
    uint32_t cat_code = fx_z63_gate_lookup_code(fs, row.id);
    if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
    int idx = -1;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        if (fs->menu2.slots[i].in_use && id_eq(fs->menu2.slots[i].id, row.id)) {
            menu2_unlock(&fs->menu2);
            return FX_STATE;
        }
        if (idx < 0 && !fs->menu2.slots[i].in_use) idx = (int)i;
    }
    if (idx < 0) {
        menu2_unlock(&fs->menu2);
        return FX_BUDGET;
    }
    FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
    memset(sl, 0, sizeof(*sl));
    sl->owner = owner ? owner->owner : 0u;
    sl->generation = owner ? owner->generation : 0u;
    sl->token = token;
    sl->place = effective_place(row.place);
    sl->control = row.control;
    sl->order = (uint32_t)row.order;
    sl->option_count = row.option_count;
    sl->value = row.value;
    sl->visible = row.visible ? 1u : 0u;
    sl->enabled = row.enabled ? 1u : 0u;
    sl->gate_code = cat_code ? cat_code : alloc_gate_code(&fs->menu2);
    memcpy(sl->id, row.id, sizeof(sl->id));
    memcpy(sl->title[0], row.title_zh, sizeof(row.title_zh));
    memcpy(sl->title[1], row.title_en, sizeof(row.title_en));
    memcpy(sl->help[0], row.help_zh, sizeof(row.help_zh));
    memcpy(sl->help[1], row.help_en, sizeof(row.help_en));
    memcpy(sl->options, row.options, sizeof(row.options));
    sl->title[0][FX_Z63_MENU2_TEXT_UTF16 - 1u] = 0u;
    sl->title[1][FX_Z63_MENU2_TEXT_UTF16 - 1u] = 0u;
    sl->in_use = 1u;
    atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    menu2_unlock(&fs->menu2);
    a->value[0] = (uint64_t)((uint32_t)idx + 1u);
    return FX_OK;
}

static FxZ63Menu2Slot *owned_slot(FxZ63FeatureState *fs, uint32_t handle, uint64_t token) {
    if (!handle || handle > Z63_MENU2_SLOTS) return 0;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[handle - 1u];
    return (sl->in_use && sl->token == token) ? sl : 0;
}

static FxResult menu2_update(FxPortState *s, FxZ63FeatureState *fs, uint64_t token,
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
    uint32_t place = sl->place;
    uint8_t next_vis = upd.visible ? 1u : 0u;
    int vis_changed = (sl->visible != next_vis);
    sl->value = upd.value;
    sl->visible = next_vis;
    sl->enabled = upd.enabled ? 1u : 0u;
    memcpy(sl->options, upd.options, sizeof(upd.options));
    if (vis_changed)
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    menu2_unlock(&fs->menu2);
    if (place >= FX_Z63_MENU_PLACE_CAT_PHOTO && place <= FX_Z63_MENU_PLACE_CAT_SYSTEM)
        fx_port_refresh_page(s, &fs->cat_menus[place - 1u].page);
    else if (place == FX_Z63_MENU_PLACE_CAT_ASSIST)
        fx_port_refresh_page(s, &fs->cat_menus[4].page);
    else if (place == FX_Z63_MENU_PLACE_CAT_DEBUG)
        fx_port_refresh_page(s, &fs->cat_menus[5].page);
    else if (place == FX_Z63_MENU_PLACE_CAT_OTHER)
        fx_port_refresh_page(s, &fs->cat_menus[6].page);
    else if (place == FX_Z63_MENU_PLACE_OWN_PAGE && fs->own_built)
        fx_port_refresh_page(s, &fs->own_menu.page);
    return FX_OK;
}

static FxResult menu2_list_set(FxZ63FeatureState *fs, uint64_t token, const FxServiceRequest *q) {
    if (q->bytes != sizeof(FxZ63Menu2ListChunk)) return FX_ARGUMENT;
    FxZ63Menu2ListChunk chunk;
    memcpy(&chunk, q->data, sizeof(chunk));
    if (chunk.reserved || chunk.total > FX_Z63_MENU2_LIST_MAX ||
        chunk.count > FX_Z63_MENU2_LIST_CHUNK ||
        chunk.offset > chunk.total || chunk.count > chunk.total - chunk.offset)
        return FX_ARGUMENT;
    if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
    FxZ63Menu2Slot *sl = owned_slot(fs, chunk.handle, token);
    if (!sl) {
        menu2_unlock(&fs->menu2);
        return FX_STALE;
    }
    if (!chunk.total) {
        if (sl->list_labels) { fx_port_release(sl->list_labels); sl->list_labels = 0; }
        sl->list_total = 0u;
        sl->list_selected = FX_Z63_MENU2_LIST_NO_SELECTION;
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    if (!sl->list_labels) {
        uint32_t bytes = FX_Z63_MENU2_LIST_MAX * FX_Z63_MENU2_LIST_LABEL_UTF16 * 2u;
        sl->list_labels = fx_port_allocate(bytes);
        if (!sl->list_labels) {
            menu2_unlock(&fs->menu2);
            return FX_BUDGET;
        }
        memset(sl->list_labels, 0, bytes);
    }
    for (uint32_t i = 0u; i < chunk.count; ++i) {
        memcpy(sl->list_labels[chunk.offset + i], chunk.labels[i], sizeof(chunk.labels[i]));
        sl->list_labels[chunk.offset + i][FX_Z63_MENU2_LIST_LABEL_UTF16 - 1u] = 0u;
    }
    sl->list_total = chunk.total;
    sl->list_selected = chunk.selected;
    atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    menu2_unlock(&fs->menu2);
    return FX_OK;
}

static FxResult menu2_call(FxPortState *s, FxZ63FeatureState *fs, FxPlatformOwner *owner,
                           uint64_t token, uint32_t sub, const FxServiceRequest *q,
                           FxServiceReply *a) {
    if (sub == FX_Z63_MENU2_REGISTER) return menu2_register(fs, owner, token, q, a);
    if (sub == FX_Z63_MENU2_UPDATE) return menu2_update(s, fs, token, q);
    if (sub == FX_Z63_MENU2_UNREGISTER && q->bytes == 8u) {
        uint32_t handle = 0u;
        memcpy(&handle, q->data, 4u);
        if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
        FxZ63Menu2Slot *sl = owned_slot(fs, handle, token);
        if (!sl) {
            menu2_unlock(&fs->menu2);
            return FX_STALE;
        }
        free_slot(&fs->menu2, handle - 1u);
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    if (sub == FX_Z63_MENU2_PLACE_INFO && q->bytes == 0u) {
        a->value[0] = Z63_MENU2_SUPPORTED_PLACES;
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
        if (sl->list_labels) { fx_port_release(sl->list_labels); sl->list_labels = 0; }
        sl->list_total = 0u;
        sl->list_selected = FX_Z63_MENU2_LIST_NO_SELECTION;
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    return FX_ARGUMENT;
}

FxResult fx_z63_menu_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (op == FX_RESOURCE_ATTACH) { *cookie = 1u; return FX_OK; }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (fs && menu2_lock(&fs->menu2, 500u)) {
            for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i)
                if (fs->menu2.slots[i].in_use && fs->menu2.slots[i].token == token)
                    free_slot(&fs->menu2, i);
            atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
            menu2_unlock(&fs->menu2);
        }
        *cookie = 0u;
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie || !fs) return FX_STATE;
    uint32_t cmd = (uint32_t)q->arg[2];
    if ((cmd >> 8) == FX_Z63_MENU2_VERSION)
        return menu2_call(s, fs, owner, token, cmd & 0xffu, q, a);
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
