/* Fn3 assignment ownership and configuration transactions, serialized by fn3_svc. */
#include "fn3_internal.h"
#include "../../common/port_media.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING) && defined(FX_CARD_PORT_INPUTS)
#include "card_boot_native.h"
#include "platform_port_profile.h"
#include "fenestra_port_card_shim.h"
extern int fx_z63_app_ready(void);
#endif

/* Assignments exercised by the C2.01 native OK handlers for these keys.
 * An unchanged live value is never submitted to the setter. */
static const uint8_t fn3_values[3][6] = {{0, 4, 9, 18, 34, 39}, {0, 24}, {0, 18, 34}};
static const uint8_t fn3_counts[3] = {6, 2, 3};

static int value_allowed(uint32_t slot, uint32_t value)
{
    for (uint32_t i = 0; i < fn3_counts[slot]; ++i)
        if (fn3_values[slot][i] == value) return 1;
    return 0;
}

#ifdef FX_CARD_PORT_INPUTS
static FxResult check_assignments(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                  const uint8_t *record, int saving, uint32_t confirmed);
#include "fn3_storage.h"
#endif

FxResult fxi_fn3_op_cfg_load(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes)
        return FX_ARGUMENT;
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    if (!fxi_fn3_app_ready(ops, ops_set))
        return FX_STATE;
    if (ops_set && ops->cfg_load) {
        uint32_t out_bytes = 0u;
        int rc = ops->cfg_load(ops->ctx, a->data, FX_Z63_FN3_CFG_MAX_BYTES, &out_bytes);
        if (rc == 1)
            return FX_EMPTY;
        if (rc != 0 || out_bytes > FX_Z63_FN3_CFG_MAX_BYTES)
            return FX_IO;
        a->bytes = out_bytes;
        return FX_OK;
    }
#ifdef FX_CARD_PORT_INPUTS
    return cfg_load_native(a);
#else
    return FX_CAPABILITY;
#endif
}

FxResult fxi_fn3_op_cfg_store(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                              FxZ63Fn3SaveDiag *save_diag,
                              const FxServiceRequest *q)
{
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    if (!fxi_fn3_app_ready(ops, ops_set))
        return FX_STATE;
    if (!q->bytes || q->bytes > FX_Z63_FN3_CFG_MAX_BYTES)
        return FX_ARGUMENT;
    if (!fx_z63_fn3_sites_present())
        return FX_CAPABILITY;
    if (ops_set && ops->cfg_store) {
        return ops->cfg_store(ops->ctx, q->data, q->bytes, save_diag) == 0
            ? FX_OK : FX_IO;
    }
#ifdef FX_CARD_PORT_INPUTS
    FxResult rc = cfg_store_native(ops, ops_set, q->data, q->bytes, 0u, save_diag);
    save_diag->rc = (uint32_t)rc;
    return rc;
#else
    return FX_CAPABILITY;
#endif
}

/* All accesses are serialized by the Fn3 service lock. A slot belongs to
 * this lease only while it still contains our last verified write. */
static const uint32_t setting_keys[3] = {Z63_FN3_KEY_F2, Z63_FN3_KEY_F3, Z63_FN3_KEY_G2};
static struct {
    uint32_t saved[3], applied[3], observed[3], mask, seen;
#ifdef FX_CARD_PORT_INPUTS
    uint32_t baseline[3];
#endif
} managed;

#if defined(__aarch64__) && defined(FX_FREESTANDING) && defined(FX_CARD_PORT_INPUTS)
#include "fenestra_nvm_guard.h"
#include "photo_enhance_addrs.h"
static uint32_t setting_read(void *ctx, uint32_t key)
{
    (void)ctx;
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_PE_STOCK_SETTING_GET)(key);
}

static uint32_t setting_write(void *ctx, uint32_t key, uint32_t value)
{
    (void)ctx;
    if (!fx_port_nvm_guard_active() || !fx_z63_app_ready() ||
        FW_AT(uint32_t, Z63_PE_STOCK_SET) != Z63_PE_STOCK_SET_W) return 0u;
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_PE_STOCK_SET)(key, value);
}
#endif

static FxResult settings_io(const FxZ63Fn3Ops *ops, uint32_t ops_set, FxZ63Fn3Ops *io)
{
    if (ops_set) {
        *io = *ops;
        return io->setting_get ? FX_OK : FX_CAPABILITY;
    }
#if defined(__aarch64__) && defined(FX_FREESTANDING) && defined(FX_CARD_PORT_INPUTS)
    if (!fx_port_nvm_guard_active() || !fx_z63_app_ready() ||
        FW_AT(uint32_t, Z63_PE_STOCK_SETTING_GET) != Z63_PE_STOCK_SETTING_GET_W ||
        FW_AT(uint32_t, Z63_PE_STOCK_SET) != Z63_PE_STOCK_SET_W) return FX_STALE;
    io->ctx = 0;
    io->setting_get = setting_read;
    io->setting_set = setting_write;
    return FX_OK;
#else
    return FX_CAPABILITY;
#endif
}

#ifdef FX_CARD_PORT_INPUTS
/* A new slot needs a live change or an actual stock-page confirmation.
 * The ordinary CFG_STORE operation never supplies a confirmation bit. */
static FxResult check_assignments(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                  const uint8_t *record, int saving, uint32_t confirmed)
{
    if (!managed.seen) return FX_STATE;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK) return rc;
    uint32_t mask = (loaded_bytes == 28u ? loaded[9] : 0u) | confirmed;
    for (uint32_t i = 0; i < 3u; ++i) {
        uint32_t bit = 1u << i;
        if (saving && managed.baseline[i] != managed.observed[i]) mask |= bit;
        if (!(record[9] & bit)) continue;
        uint32_t value;
        memcpy(&value, record + 12u + 4u * i, 4u);
        if (saving && value != managed.observed[i]) return FX_ARGUMENT;
        if (io.setting_get(io.ctx, setting_keys[i]) != value) return FX_STALE;
    }
    return record[9] == mask ? FX_OK : FX_ARGUMENT;
}

FxResult fxi_fn3_check_report(const FxZ63Fn3Ops *ops, uint32_t ops_set)
{
    if (!record_enabled(loaded, loaded_bytes)) return FX_CAPABILITY;
    if (!primary_current()) return FX_STALE;
    return loaded_bytes == 1u ? FX_OK : check_assignments(ops, ops_set, loaded, 0, 0u);
}
#endif

int fxi_fn3_settings_held(void) { return managed.mask != 0u; }

FxResult fxi_fn3_restore_settings(const FxZ63Fn3Ops *ops, uint32_t ops_set)
{
    managed.seen = 0u;
#ifdef FX_CARD_PORT_INPUTS
    loaded_bytes = 0u;
#endif
    if (!managed.mask) return FX_OK;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK || !io.setting_set) return FX_CAPABILITY;
    for (uint32_t i = 3u; i-- > 0u;) {
        uint32_t bit = 1u << i;
        if (!(managed.mask & bit)) continue;
        uint32_t key = setting_keys[i];
        uint32_t live = io.setting_get(io.ctx, key);
        if (live == UINT32_MAX) continue; /* Unknown, retry under the same lease. */
        if (live == managed.applied[i]) {
            if (io.setting_set(io.ctx, key, managed.saved[i]) != 1u ||
                io.setting_get(io.ctx, key) != managed.saved[i]) continue;
        }
        managed.mask &= ~bit;
    }
    return managed.mask ? FX_IO : FX_OK;
}

FxResult fxi_fn3_op_settings_get(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    if (!fxi_fn3_app_ready(ops, ops_set)) return FX_STATE;
    if (q->bytes != sizeof(setting_keys) || memcmp(q->data, setting_keys, sizeof(setting_keys)))
        return FX_ARGUMENT;
#ifdef FX_CARD_PORT_INPUTS
    uint32_t first = !managed.seen;
#endif
    managed.seen = 0u;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK) return rc;
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t v = io.setting_get(io.ctx, setting_keys[i]);
        if (v == UINT32_MAX) return FX_IO;
        if ((managed.mask & (1u << i)) && v != managed.applied[i]) managed.mask &= ~(1u << i);
        a->value[i] = managed.observed[i] = v;
    }
#ifdef FX_CARD_PORT_INPUTS
    if (first) memcpy(managed.baseline, managed.observed, sizeof(managed.baseline));
#endif
    managed.seen = 1u;
    return FX_OK;
}

static FxResult apply_setting(const FxZ63Fn3Ops *io, uint32_t i, uint32_t want)
{
    uint32_t key = setting_keys[i], bit = 1u << i;
    uint32_t old = io->setting_get(io->ctx, key);
    if (old != managed.observed[i]) return FX_STALE;
    if (old == want) return FX_OK;
    if (!value_allowed(i, old)) return FX_STALE;
    /* Reassigning the same managed key must preserve its original baseline.
     * A failed setter can still have written want. Never undo a third value. */
    if (!(managed.mask & bit)) managed.saved[i] = old;
    uint32_t result = io->setting_set(io->ctx, key, want);
    uint32_t actual = io->setting_get(io->ctx, key);
    if (actual == want || actual == UINT32_MAX) {
        managed.applied[i] = want;
        managed.mask |= bit;
    }
    return result == 1u && actual == want ? FX_OK : FX_IO;
}

#ifdef FX_CARD_PORT_INPUTS
FxResult fxi_fn3_assign(const FxZ63Fn3Ops *ops, uint32_t ops_set, uint32_t slot,
                       uint32_t index, FxZ63Fn3SaveDiag *diag, FxServiceReply *a)
{
    if (slot >= 3u || index >= fn3_counts[slot]) return FX_ARGUMENT;
    if (!managed.seen || !loaded_bytes) return FX_STATE;
    if (!cfg_can_write()) return FX_INTERRUPTED;
    if (!primary_current()) return FX_STALE;
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK || !io.setting_set) return FX_CAPABILITY;
    const uint32_t want = fn3_values[slot][index];
    const uint32_t bit = 1u << slot;
    if (!cfg_can_write()) return FX_INTERRUPTED;
    rc = apply_setting(&io, slot, want);
    if (rc != FX_OK) return rc;
    managed.observed[slot] = want;
    a->value[0] = 0u;
    if (!cfg_authorizes(slot, want)) {
        uint8_t record[28] = {'F','X','F','3','1',0,0,0,1};
        if (loaded_bytes == sizeof(record)) memcpy(record, loaded, sizeof(record));
        record[9] |= (uint8_t)bit;
        memcpy(record + 12u + 4u * slot, &want, sizeof(want));
        uint32_t crc = ~fx_card_payload_crc32_step(UINT32_MAX, record, 24u);
        memcpy(record + 24u, &crc, sizeof(crc));
        rc = cfg_store_native(ops, ops_set, record, sizeof(record), bit, diag);
        if (rc != FX_OK) return rc;
        a->value[0] = 1u;
    }
    memcpy(a->data, loaded, loaded_bytes);
    a->bytes = loaded_bytes;
    return FX_OK;
}
#endif

FxResult fxi_fn3_op_settings_set(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const FxServiceRequest *q)
{
    if (!fxi_fn3_app_ready(ops, ops_set)) return FX_STATE;
    FxZ63Fn3Setting settings[3];
    if (q->bytes != sizeof(settings)) return FX_ARGUMENT;
    if (!fx_z63_fn3_sites_present()) return FX_CAPABILITY;
    memcpy(settings, q->data, sizeof(settings));
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (settings[i].key != setting_keys[i] ||
            (settings[i].value != managed.observed[i] && !value_allowed(i, settings[i].value)))
            return FX_ARGUMENT;
    }
    if (!managed.seen || managed.mask) return FX_STATE;
#ifdef FX_CARD_PORT_INPUTS
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (settings[i].value != managed.observed[i] &&
            !cfg_authorizes(i, settings[i].value)) return FX_CAPABILITY;
    }
    if (!primary_current()) return FX_STALE;
#endif
    FxZ63Fn3Ops io;
    FxResult rc = settings_io(ops, ops_set, &io);
    if (rc != FX_OK || !io.setting_set) return FX_CAPABILITY;
    for (uint32_t i = 0u; i < 3u; ++i) {
        rc = apply_setting(&io, i, settings[i].value);
        if (rc != FX_OK) break;
    }
    if (rc != FX_OK && fxi_fn3_restore_settings(ops, ops_set) != FX_OK) return FX_IO;
    return rc;
}
