#ifndef B_MENU2_TOGGLE_H
#define B_MENU2_TOGGLE_H

/* Shared self-declared z63.menu v2 toggle backed by z63.gate for legacy
 * wlm-src modules. Shares the module's request numbering, one exchange at a time,
 * retries gently, and never crashes when a feature is disabled or hidden. */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

enum {
    BM2_IDLE = 0,
    BM2_OPEN_GATE,
    BM2_OPEN_MENU,
    BM2_LOOKUP,
    BM2_GET,
    BM2_RESYNC_GET,
    BM2_REGISTER,
    BM2_EVENT,
    BM2_SET,
    BM2_UPDATE,
    BM2_PERSIST,
};

/* The switch can change without this row: the saved state is compared after
 * boot, and other menus and tools can set it. */
#define BM2_GATE_POLL_MS 2000u

typedef struct {
    const char *row_id;
    const char *gate_id;
    uint32_t place;
    int32_t order;
    const uint16_t *title_zh;
    const uint16_t *title_en;
    const uint16_t *help_zh;
    const uint16_t *help_en;
} BMenu2Spec;

typedef struct {
    FxSdkClient client;
    uint32_t owner;
    uint32_t generation;
    uint32_t ready;
    uint32_t task;
    uint64_t gate_binding;
    uint64_t menu_binding;
    uint32_t menu_handle;
    uint32_t feature_code;
    uint32_t gate_value;
    uint32_t pending_value;
    uint8_t gate_open;
    uint8_t menu_open;
    uint8_t value_ready;
    uint8_t row_registered;
    uint8_t update_pending;
    uint8_t persist_pending;
    uint8_t persist_after_update;
    uint64_t retry_at;
    uint64_t next_poll_at;
    uint64_t gate_poll_at;
} BMenu2Toggle;

static inline void bm2_zero(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0u; i < n; ++i) b[i] = 0u;
}

static inline void bm2_copy_id(char *dst, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < FX_Z63_MENU2_ID_BYTES && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    while (i < FX_Z63_MENU2_ID_BYTES) dst[i++] = '\0';
}

static inline void bm2_copy_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u;
    while (i + 1u < cap && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    while (i < cap) dst[i++] = 0u;
}

static inline void bm2_reset(BMenu2Toggle *m, uint32_t owner, uint32_t generation) {
    bm2_zero(m, (uint32_t)sizeof(*m));
    m->owner = owner;
    m->generation = generation;
    m->ready = 1u;
}

static inline int bm2_open_ok(const FxServiceReply *r) {
    return r->result == (uint32_t)FX_OK && r->value[0] != 0u &&
           r->value[1] == (uint64_t)FX_BIND_DEVICE &&
           r->value[2] == (uint64_t)FX_CALL_DEVICE;
}

static inline int bm2_register(BMenu2Toggle *m, const FxServiceModule *api,
                               const BMenu2Spec *spec) {
    FxZ63Menu2Row row;
    bm2_zero(&row, (uint32_t)sizeof(row));
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    bm2_copy_id(row.id, spec->row_id);
    row.place = spec->place;
    row.order = spec->order;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    bm2_copy_u16(row.title_zh, FX_Z63_MENU2_TEXT_UTF16, spec->title_zh);
    bm2_copy_u16(row.title_en, FX_Z63_MENU2_TEXT_UTF16, spec->title_en);
    bm2_copy_u16(row.help_zh, FX_Z63_MENU2_HELP_UTF16, spec->help_zh);
    bm2_copy_u16(row.help_en, FX_Z63_MENU2_HELP_UTF16, spec->help_en);
    row.value = m->gate_value ? 1u : 0u;
    row.visible = 1u;
    row.enabled = 1u;
    if (fx_sdk_z63_menu2_register(&m->client, api, m->menu_binding, &row) != FX_OK)
        return 0;
    m->task = BM2_REGISTER;
    return 1;
}

static inline int bm2_update(BMenu2Toggle *m, const FxServiceModule *api) {
    FxZ63Menu2Update upd;
    bm2_zero(&upd, (uint32_t)sizeof(upd));
    upd.handle = m->menu_handle;
    upd.value = m->gate_value ? 1u : 0u;
    upd.visible = 1u;
    upd.enabled = 1u;
    if (fx_sdk_z63_menu2_update(&m->client, api, m->menu_binding, &upd) != FX_OK)
        return 0;
    m->task = BM2_UPDATE;
    m->update_pending = 0u;
    return 1;
}

static inline int bm2_run(BMenu2Toggle *m, const FxServiceModule *api,
                          const BMenu2Spec *spec) {
    if (!m || !api || !spec) return 0;
    if (!m->ready || m->owner != api->owner || m->generation != api->generation)
        bm2_reset(m, api->owner, api->generation);
    if (api->event == FX_EVENT_STOP)
        return 0;
    if (m->client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&m->client, api, &reply);
        if (taken == FX_BUSY) return 1;
        uint32_t done = m->task;
        m->task = BM2_IDLE;
        if (taken != FX_OK) {
            m->client.pending = 0u;
            m->retry_at = api->time_ms + 1000u;
            return 0;
        }
        FxResult res = (FxResult)reply.result;
        switch (done) {
        case BM2_OPEN_GATE:
            if (bm2_open_ok(&reply)) {
                m->gate_binding = reply.value[0];
                m->gate_open = 1u;
            } else {
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        case BM2_OPEN_MENU:
            if (bm2_open_ok(&reply)) {
                m->menu_binding = reply.value[0];
                m->menu_open = 1u;
            } else {
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        case BM2_LOOKUP: {
            uint32_t code = 0u;
            if (fx_sdk_z63_gate_take_lookup(&reply, &code) == FX_OK && code)
                m->feature_code = code;
            else
                m->retry_at = api->time_ms + 1000u;
            break;
        }
        case BM2_GET:
        case BM2_RESYNC_GET:
            m->gate_poll_at = api->time_ms + BM2_GATE_POLL_MS;
            if (res == FX_OK && reply.value[0] <= 1u) {
                const uint32_t was = m->gate_value;
                m->gate_value = (uint32_t)reply.value[0];
                m->value_ready = 1u;
                if (done == BM2_RESYNC_GET ||
                    (m->row_registered && m->gate_value != was)) {
                    m->update_pending = 1u;
                    m->persist_after_update = 0u;
                }
            } else {
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        case BM2_REGISTER: {
            uint32_t h = 0u;
            if (fx_sdk_z63_menu2_take_register(&reply, &h) == FX_OK) {
                m->menu_handle = h;
                m->row_registered = 1u;
                m->next_poll_at = api->time_ms + 250u;
            } else {
                m->retry_at = api->time_ms + 1000u;
            }
            break;
        }
        case BM2_EVENT: {
            FxZ63Menu2Event ev;
            FxResult r = fx_sdk_z63_menu2_take_event(&reply, &ev);
            m->next_poll_at = api->time_ms + 250u;
            if (r == FX_OK && ev.handle == m->menu_handle &&
                ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && ev.value <= 1u) {
                m->pending_value = ev.value;
                if (fx_sdk_z63_gate_set(&m->client, api, m->gate_binding,
                                        m->feature_code, ev.value) == FX_OK) {
                    m->task = BM2_SET;
                    return 1;
                }
                m->retry_at = api->time_ms + 500u;
            } else if (r == FX_STALE || r == FX_CAPABILITY) {
                m->row_registered = 0u;
                m->menu_handle = 0u;
            }
            break;
        }
        case BM2_SET:
            if (res == FX_OK) {
                m->gate_value = m->pending_value;
                m->update_pending = 1u;
                m->persist_after_update = 1u;
            } else {
                if (fx_sdk_z63_gate_get(&m->client, api, m->gate_binding,
                                        m->feature_code) == FX_OK) {
                    m->task = BM2_RESYNC_GET;
                    return 1;
                }
                m->retry_at = api->time_ms + 500u;
            }
            break;
        case BM2_UPDATE:
            if (res == FX_OK) {
                m->update_pending = 0u;
                if (m->persist_after_update) {
                    m->persist_after_update = 0u;
                    m->persist_pending = 1u;
                }
            } else {
                m->update_pending = 1u;
                m->retry_at = api->time_ms + 500u;
            }
            break;
        case BM2_PERSIST:
            if (res == FX_OK || res == FX_STATE || res == FX_CAPABILITY)
                m->persist_pending = 0u;
            else
                m->retry_at = api->time_ms + 500u;
            break;
        default:
            break;
        }
    }
    if (api->time_ms < m->retry_at)
        return 0;
    if (!m->gate_open) {
        if (fx_sdk_open(&m->client, api, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION) == FX_OK) {
            m->task = BM2_OPEN_GATE;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->menu_open) {
        if (fx_sdk_open(&m->client, api, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION) == FX_OK) {
            m->task = BM2_OPEN_MENU;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->feature_code) {
        if (fx_sdk_z63_gate_lookup(&m->client, api, m->gate_binding, spec->gate_id) == FX_OK) {
            m->task = BM2_LOOKUP;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->value_ready) {
        if (fx_sdk_z63_gate_get(&m->client, api, m->gate_binding, m->feature_code) == FX_OK) {
            m->task = BM2_GET;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (!m->row_registered) {
        if (bm2_register(m, api, spec))
            return 1;
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (m->update_pending) {
        if (bm2_update(m, api))
            return 1;
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (m->persist_pending) {
        if (fx_sdk_z63_gate_persist(&m->client, api, m->gate_binding) == FX_OK) {
            m->task = BM2_PERSIST;
            return 1;
        }
        m->retry_at = api->time_ms + 250u;
        return 0;
    }
    if (api->time_ms >= m->gate_poll_at) {
        if (fx_sdk_z63_gate_get(&m->client, api, m->gate_binding, m->feature_code) == FX_OK) {
            m->task = BM2_GET;
            return 1;
        }
        m->gate_poll_at = api->time_ms + 250u;
    }
    if (api->time_ms >= m->next_poll_at) {
        if (fx_sdk_z63_menu2_event(&m->client, api, m->menu_binding, m->menu_handle) == FX_OK) {
            m->task = BM2_EVENT;
            return 1;
        }
        m->next_poll_at = api->time_ms + 250u;
    }
    return 0;
}

/* 1 while a menu request is still waiting for its reply. Check it before a stop
 * path submits anything: the module has a single request slot. */
static inline int bm2_waiting(const BMenu2Toggle *m, const FxServiceModule *api) {
    return m->owner == api->owner && m->generation == api->generation &&
           m->client.pending && api->exchange &&
           api->exchange->reply.sequence != m->client.pending;
}

/* Returns 1 when a menu exchange is in flight, 0 when idle.
 * Core numbers all requests of one module as a single gapless series, so the
 * menu continues the numbering of the module's own client and hands it back.
 * It never submits while that client has a request in flight. */
static inline int bm2_step(BMenu2Toggle *m, FxSdkClient *client,
                           const FxServiceModule *api, const BMenu2Spec *spec) {
    if (!m || !client || !api || !spec || client->pending) return 0;
    if (!m->ready || m->owner != api->owner || m->generation != api->generation)
        bm2_reset(m, api->owner, api->generation);
    m->client.sequence = client->sequence;
    int busy = bm2_run(m, api, spec);
    client->sequence = m->client.sequence;
    return busy;
}

#endif
