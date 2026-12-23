#define Z63_GATE_OPS_IMPL 1
#include "z63_gate.h"
#include "z63_af_overlay.h"
#include "../fenestra_gate.h"
#include "fenestra_weak.h"
#include "fenestra_memory.h"
#include "fenestra_z63_sdk.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

#include <stdatomic.h>
#include <stddef.h>

#define Z63_GATE_CFG_MAGIC "FXGT4\0\0"
#define Z63_GATE_CFG_MAGIC_V3 "FXGT3\0\0"
#define Z63_GATE_CFG_MAGIC_V2 "FXGT2\0\0"
#define Z63_GATE_CFG_MAGIC_V1 "FXGT1\0\0"
/* GATE.CFG bits follow z63_feature_catalog registration order. */
#define Z63_GATE_BIT_DEBUG_BRIDGE (UINT64_C(1) << 21)
#define Z63_GATE_BIT_CARD_WRITE (UINT64_C(1) << 30)

typedef struct {
    char magic[8];
    uint32_t master_on;
    uint32_t enabled_mask;
    uint32_t enabled_mask_high;
    uint32_t crc32;
} Z63GateCfgRecord;
_Static_assert(sizeof(Z63GateCfgRecord) == 24u, "gate cfg v3 record layout");

typedef struct {
    char magic[8];
    uint32_t master_on;
    uint32_t enabled_mask;
    uint32_t crc32;
} Z63GateCfgRecordV2;
_Static_assert(sizeof(Z63GateCfgRecordV2) == 20u, "gate cfg v2 record layout");

typedef struct {
    char magic[8];
    uint32_t master_on;
    uint32_t crc32;
} Z63GateCfgRecordV1;
_Static_assert(sizeof(Z63GateCfgRecordV1) == 16u, "gate cfg v1 record layout");

static uint32_t gate_crc32(const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static uint64_t developer_mode_mask(uint64_t mask, int legacy)
{
    if (legacy || (mask & Z63_GATE_BIT_DEBUG_BRIDGE) == 0u ||
        (mask & Z63_GATE_BIT_CARD_WRITE) == 0u)
        return mask & ~(Z63_GATE_BIT_DEBUG_BRIDGE | Z63_GATE_BIT_CARD_WRITE);
    return mask;
}

int z63_gate_record_encode(int master_on, uint64_t enabled_mask,
                           uint8_t out[Z63_GATE_RECORD_BYTES])
{
    if (!out)
        return Z63_GATE_ERR_INVALID;
    Z63GateCfgRecord rec;
    memcpy(rec.magic, Z63_GATE_CFG_MAGIC, sizeof(rec.magic));
    rec.master_on = master_on ? 1u : 0u;
    rec.enabled_mask = (uint32_t)enabled_mask;
    rec.enabled_mask_high = (uint32_t)(enabled_mask >> 32);
    rec.crc32 = gate_crc32(&rec, offsetof(Z63GateCfgRecord, crc32));
    memcpy(out, &rec, sizeof(rec));
    return Z63_GATE_OK;
}

int z63_gate_record_decode(const uint8_t *raw, size_t bytes,
                           int *out_master_on, uint64_t *out_enabled_mask)
{
    if (!raw || !out_master_on || !out_enabled_mask)
        return Z63_GATE_ERR_INVALID;
    if (bytes == sizeof(Z63GateCfgRecord)) {
        Z63GateCfgRecord rec;
        memcpy(&rec, raw, sizeof(rec));
        int legacy;
        if (memcmp(rec.magic, Z63_GATE_CFG_MAGIC, sizeof(rec.magic)) == 0)
            legacy = 0;
        else if (memcmp(rec.magic, Z63_GATE_CFG_MAGIC_V3, sizeof(rec.magic)) == 0)
            legacy = 1;
        else
            return Z63_GATE_ERR_STATE;
        uint32_t expected_crc = gate_crc32(&rec, offsetof(Z63GateCfgRecord, crc32));
        if (rec.crc32 != expected_crc)
            return Z63_GATE_ERR_STATE;
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = (uint64_t)rec.enabled_mask |
                            ((uint64_t)rec.enabled_mask_high << 32);
        *out_enabled_mask = developer_mode_mask(*out_enabled_mask, legacy);
        return Z63_GATE_OK;
    }
    if (bytes == sizeof(Z63GateCfgRecordV2)) {
        Z63GateCfgRecordV2 rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, Z63_GATE_CFG_MAGIC_V2, sizeof(rec.magic)) != 0)
            return Z63_GATE_ERR_STATE;
        uint32_t expected_crc = gate_crc32(&rec, offsetof(Z63GateCfgRecordV2, crc32));
        if (rec.crc32 != expected_crc)
            return Z63_GATE_ERR_STATE;
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = developer_mode_mask(rec.enabled_mask, 1);
        return Z63_GATE_OK;
    }
    if (bytes == sizeof(Z63GateCfgRecordV1)) {
        Z63GateCfgRecordV1 rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, Z63_GATE_CFG_MAGIC_V1, sizeof(rec.magic)) != 0)
            return Z63_GATE_ERR_STATE;
        uint32_t expected_crc = gate_crc32(&rec, offsetof(Z63GateCfgRecordV1, crc32));
        if (rec.crc32 != expected_crc)
            return Z63_GATE_ERR_STATE;
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        /* FXGT1 predates independently opt-in debug bridge, LUT, Open Gate and card write. */
        *out_enabled_mask = developer_mode_mask(UINT64_C(0x01dfffff), 1);
        return Z63_GATE_OK;
    }
    return Z63_GATE_ERR_STATE;
}

static FxZ63SaveDiag s_gate_save_diag;
enum { Z63_GATE_EVENT_SLOTS = 8u };
static struct {
    _Atomic uint32_t lock;
    uint32_t head, tail, count, sequence;
    uint32_t kind[Z63_GATE_EVENT_SLOTS];
    uint32_t key[Z63_GATE_EVENT_SLOTS];
    uint32_t value[Z63_GATE_EVENT_SLOTS];
} s_gate_events;

void z63_svc_gate_publish_setting(uint32_t key, uint32_t value)
{
    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(
            &s_gate_events.lock, &expected, 1u,
            memory_order_acquire, memory_order_relaxed))
        return;
    if (s_gate_events.count < Z63_GATE_EVENT_SLOTS) {
        uint32_t slot = s_gate_events.tail;
        s_gate_events.sequence = s_gate_events.sequence == UINT32_MAX
            ? 1u : s_gate_events.sequence + 1u;
        s_gate_events.kind[slot] = FX_Z63_GATE_EVENT_SETTING;
        s_gate_events.key[slot] = key;
        s_gate_events.value[slot] = value;
        s_gate_events.tail = (slot + 1u) % Z63_GATE_EVENT_SLOTS;
        ++s_gate_events.count;
    }
    atomic_store_explicit(&s_gate_events.lock, 0u, memory_order_release);
}

int z63_svc_gate_take_event(uint32_t *sequence, uint32_t *kind,
                            uint32_t *key, uint32_t *value)
{
    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(
            &s_gate_events.lock, &expected, 1u,
            memory_order_acquire, memory_order_relaxed))
        return 0;
    int taken = 0;
    if (s_gate_events.count) {
        uint32_t slot = s_gate_events.head;
        if (sequence)
            *sequence = s_gate_events.sequence -
                        (s_gate_events.count - 1u);
        if (kind) *kind = s_gate_events.kind[slot];
        if (key) *key = s_gate_events.key[slot];
        if (value) *value = s_gate_events.value[slot];
        s_gate_events.head = (slot + 1u) % Z63_GATE_EVENT_SLOTS;
        --s_gate_events.count;
        taken = 1;
    }
    atomic_store_explicit(&s_gate_events.lock, 0u, memory_order_release);
    return taken;
}

FX_WEAK_DECL(void, fx_z63_blacklevel_clear_policy, (void));

void z63_gate_diag_set(uint32_t step, uint32_t rc, uint32_t bytes)
{
    s_gate_save_diag.step = step;
    s_gate_save_diag.rc = rc;
    s_gate_save_diag.bytes = bytes;
}

FxZ63SaveDiag *z63_gate_diag_record(void)
{
    return &s_gate_save_diag;
}

const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void)
{
    return &s_gate_save_diag;
}

void z63_gate_sync_port_mirrors(FxZ63PortState *port)
{
    if (!port)
        return;
    atomic_store_explicit(&port->font_active,
                          port->fenestra_adapter.font_armed ? 1u : 0u,
                          memory_order_release);
    atomic_store_explicit(&port->fenestra_master_on,
                          port->fenestra_adapter.gate.master_on ? 1u : 0u,
                          memory_order_release);
    atomic_store_explicit(&port->item51.master,
                          port->fenestra_adapter.gate.master_on ? FX_Z63_MASTER_ON : FX_Z63_MASTER_OFF,
                          memory_order_release);
    if (!port->fenestra_adapter.gate.master_on) {
        atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
        if (FX_WEAK_HOOK_PRESENT(fx_z63_blacklevel_clear_policy))
            fx_z63_blacklevel_clear_policy();
        fx_z63_af_overlay_port_reset(port);
    }
}

int z63_svc_gate_get(FxZ63PortState *port, uint32_t id_code)
{
    if (!port)
        return Z63_GATE_ERR_INVALID;
    /* Plugins start before the saved switches are loaded. "Off" would be a
     * wrong answer that a plugin asking once keeps showing: let it ask again. */
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire) &&
        !atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return Z63_GATE_ERR_STATE;
    return fx_z63_fenestra_gate_feature_enabled(port, id_code);
}

int z63_svc_gate_set(FxZ63PortState *port, uint32_t id_code, int on)
{
    return fx_z63_fenestra_gate_set_feature(port, id_code, on);
}

int z63_svc_gate_persist(FxZ63PortState *port)
{
    if (!port)
        return Z63_GATE_ERR_INVALID;
    /* GATE.CFG lives on the card: persisting before APP_READY would do
     * card I/O during early boot, which is forbidden without exception. */
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return Z63_GATE_ERR_STATE;
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    const z63_fenestra_adapter_t *adapter = &port->fenestra_adapter;
    if (!adapter->initialized || !adapter->host.state_save)
        return Z63_GATE_ERR_STORE;
    int rc = adapter->host.state_save(adapter->host.ctx,
                                      adapter->gate.master_on,
                                      adapter->gate.enabled_mask);
    return rc < 0 ? Z63_GATE_ERR_STORE : Z63_GATE_OK;
}

int z63_svc_gate_restore_factory(FxZ63PortState *port)
{
    return fx_z63_fenestra_gate_restore_factory(port);
}

#if defined(__aarch64__) && defined(FX_Z63_EMBEDDED)
extern const z63_gate_feature_ops_t __z63_gate_ops_start[];
extern const z63_gate_feature_ops_t __z63_gate_ops_end[];

int z63_gate_feature_register(const z63_gate_feature_ops_t *ops)
{
    (void)ops;
    return Z63_GATE_ERR_STATE;
}

void z63_gate_feature_clear_dynamic(void)
{
}

uint32_t z63_gate_feature_count(void)
{
    return (uint32_t)(__z63_gate_ops_end - __z63_gate_ops_start);
}

const z63_gate_feature_ops_t *z63_gate_feature_at(uint32_t index)
{
    if (index >= z63_gate_feature_count())
        return 0;
    return &__z63_gate_ops_start[index];
}

const z63_gate_feature_ops_t *z63_gate_feature_lookup(uint32_t id_code)
{
    for (const z63_gate_feature_ops_t *p = __z63_gate_ops_start;
         p < __z63_gate_ops_end; ++p) {
        if (p->id_code == id_code)
            return p;
    }
    return 0;
}
#else
enum { Z63_GATE_OPS_CAP = 64u };
static const z63_gate_feature_ops_t *s_gate_ops[Z63_GATE_OPS_CAP];
static uint32_t s_gate_ops_count;

int z63_gate_feature_register(const z63_gate_feature_ops_t *ops)
{
    if (!ops || !ops->id_code)
        return Z63_GATE_ERR_INVALID;
    for (uint32_t i = 0u; i < s_gate_ops_count; ++i) {
        if (s_gate_ops[i] && s_gate_ops[i]->id_code == ops->id_code) {
            s_gate_ops[i] = ops;
            return Z63_GATE_OK;
        }
    }
    if (s_gate_ops_count >= Z63_GATE_OPS_CAP)
        return Z63_GATE_ERR_FULL;
    s_gate_ops[s_gate_ops_count++] = ops;
    return Z63_GATE_OK;
}

void z63_gate_feature_clear_dynamic(void)
{
    s_gate_ops_count = 0u;
}

uint32_t z63_gate_feature_count(void)
{
    return s_gate_ops_count;
}

const z63_gate_feature_ops_t *z63_gate_feature_at(uint32_t index)
{
    return index < s_gate_ops_count ? s_gate_ops[index] : 0;
}

const z63_gate_feature_ops_t *z63_gate_feature_lookup(uint32_t id_code)
{
    for (uint32_t i = 0u; i < s_gate_ops_count; ++i) {
        if (s_gate_ops[i] && s_gate_ops[i]->id_code == id_code)
            return s_gate_ops[i];
    }
    return 0;
}
#endif

int z63_gate_feature_is_enabled(const FxZ63PortState *port, uint32_t id_code)
{
    if (!port)
        return 0;
    const z63_gate_feature_ops_t *ops = z63_gate_feature_lookup(id_code);
    if (ops && ops->control && (ops->ops_mask & Z63_GATE_HAS_IS_ENABLED) != 0u)
        return ops->control((FxZ63PortState *)(uintptr_t)port,
                            Z63_GATE_OP_IS_ENABLED);
    return fx_z63_fenestra_gate_feature_enabled(port, id_code);
}

/* Debug bridge descriptors live here via weak symbols so debug_bridge.c
 * remains untouched by gate refactors. */
FX_WEAK_DECL(void, fx_z63_debug_revoke, (FxZ63PortState *));
FX_WEAK_DECL(int, fx_z63_debug_arm, (FxZ63PortState *));
FX_WEAK_DECL(int, fx_z63_debug_write_arm, (FxZ63PortState *, int));

static int debug_bridge_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        if (FX_WEAK_HOOK_PRESENT(fx_z63_debug_arm) && !fx_z63_debug_arm(port))
            return -1;
    } else if (op == Z63_GATE_OP_ROLLBACK) {
        if (FX_WEAK_HOOK_PRESENT(fx_z63_debug_revoke))
            fx_z63_debug_revoke(port);
    }
    return 0;
}

static int card_write_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        if (FX_WEAK_HOOK_PRESENT(fx_z63_debug_write_arm) && !fx_z63_debug_write_arm(port, 1))
            return -1;
    } else if (op == Z63_GATE_OP_ROLLBACK) {
        if (FX_WEAK_HOOK_PRESENT(fx_z63_debug_write_arm))
            (void)fx_z63_debug_write_arm(port, 0);
    }
    return 0;
}

Z63_GATE_REGISTER_FEATURE(debug_bridge, {
    .id_code = Z63_FEATURE_DEBUG_BRIDGE,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK,
    .control = debug_bridge_gate_ctrl,
});

Z63_GATE_REGISTER_FEATURE(card_write, {
    .id_code = Z63_FEATURE_CARD_WRITE,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK,
    .control = card_write_gate_ctrl,
});
