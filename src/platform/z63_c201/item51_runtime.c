#include "item51_runtime.h"
#include "item51.h"
#include "port.h"
#include "h265_log3g10.h"
#include "view_assist_runtime.h"
#include "fenestra.h"
#include "fenestra_memory.h"
#include "../../card_boot_native.h"
#include <stddef.h>

extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *,
                                            uint32_t, uint32_t *, void *);

static const uint8_t k_lut_cfg_magic[8] = {
    'F', 'X', 'L', 'U', 'T', '2', 0u, 0u,
};
static const uint8_t k_lut_cfg_magic_v1[8] = {
    'F', 'X', 'L', 'U', 'T', '1', 0u, 0u,
};

typedef struct {
    char magic[8];
    uint32_t strength;
    uint32_t route;
    uint32_t reserved;
    char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
    uint8_t name_sha256[32];
    uint32_t crc32;
} LutCfgRecord;
_Static_assert(sizeof(LutCfgRecord) == FX_Z63_LUT3D_CFG_BYTES,
               "LUT.CFG record layout");

typedef struct {
    char magic[8];
    uint32_t strength;
    uint32_t route;
    uint32_t reserved;
    char name[FX_Z63_LUT3D_NAME_MAX];
    uint8_t name_sha256[32];
    uint32_t crc32;
} LutCfgRecordV1;
_Static_assert(sizeof(LutCfgRecordV1) == FX_Z63_LUT3D_CFG_V1_BYTES,
               "legacy LUT.CFG record layout");

static int s_lut_cfg_loading;

static int lut3d_record_refresh(FxZ63PortState *port);
static int lut_cfg_name_valid(const char *name, size_t *out_len);

static size_t text_len(const char *s)
{
    size_t n = 0u;
    while (s && s[n]) n++;
    return n;
}

static int text_cmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

static uint32_t lut_cfg_crc32(const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (size_t i = 0u; i < bytes; i++) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; bit++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static int lut_cfg_build_record(
    LutCfgRecord *rec,
    const char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX],
    uint32_t strength, uint32_t route, uint32_t kind_mask)
{
    if (!rec || !names || (kind_mask & ~UINT32_C(0x7)) != 0u ||
        route >= FX_Z63_VA_MODE_COUNT)
        return -1;
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        size_t len = 0u;
        if (!lut_cfg_name_valid(names[log], &len))
            return -1;
    }
    memset(rec, 0, sizeof(*rec));
    memcpy(rec->magic, k_lut_cfg_magic, sizeof(rec->magic));
    rec->strength = strength;
    rec->route = route;
    rec->reserved = kind_mask;
    memcpy(rec->names, names,
           sizeof(rec->names));
    fx_sha256(rec->names, sizeof(rec->names), rec->name_sha256);
    rec->crc32 = lut_cfg_crc32(rec, offsetof(LutCfgRecord, crc32));
    return 0;
}

static int lut_cfg_write_record(const LutCfgRecord *rec)
{
    if (!rec)
        return -1;
    int32_t fd = fx_z63_journal_native_open(FX_Z63_LUT3D_CFG_PATH, 0x301u, 0u);
    if (fd < 0)
        return -1;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, rec,
                                              (uint32_t)sizeof(*rec),
                                              &written, 0);
    (void)fx_card_boot_close(0, fd);
    return (rc == 0u && written == sizeof(*rec)) ? 0 : -1;
}

static int lut_cfg_write_off(void)
{
    LutCfgRecord rec;
    char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
    memset(names, 0, sizeof(names));
    if (lut_cfg_build_record(&rec, names, FX_Z63_LUT3D_STRENGTH_DEFAULT,
                             FX_Z63_LUT3D_ROUTE_DEFAULT, 0u) != 0)
        return -1;
    return lut_cfg_write_record(&rec);
}

static int lut3d_name_suffix_ok(const char *name, size_t len)
{
    if (!name || len < 5u)
        return 0;
    if (memcmp(name + len - 5u, ".cube", 5u) == 0)
        return 1;
    return memcmp(name + len - 4u, ".cub", 4u) == 0;
}

static int lut_cfg_name_valid(const char *name, size_t *out_len)
{
    if (!name || !out_len)
        return 0;
    size_t len = 0u;
    while (len < FX_Z63_LUT3D_NAME_MAX && name[len]) {
        unsigned char ch = (unsigned char)name[len];
        if (ch < 0x20u || ch > 0x7eu || ch == '\\' || ch == '/' || ch == ':' ||
            (ch >= 'A' && ch <= 'Z'))
            return 0;
        len++;
    }
    if (len >= FX_Z63_LUT3D_NAME_MAX)
        return 0;
    for (size_t i = len; i < FX_Z63_LUT3D_NAME_MAX; i++)
        if (name[i] != '\0')
            return 0;
    if (len > 0u && !lut3d_name_suffix_ok(name, len))
        return 0;
    *out_len = len;
    return 1;
}

/* Returns 1 on a record, 0 when absent, -1 on short/IO failure. */
static int lut_cfg_read_record(LutCfgRecord *rec, int *legacy)
{
    if (!rec || !legacy)
        return -1;
    *legacy = 0;
    int32_t fd = fx_card_boot_open(0, FX_Z63_LUT3D_CFG_PATH, FX_TEXT_READ);
    if (fd < 0)
        return 0;
    uint8_t raw[FX_Z63_LUT3D_CFG_BYTES];
    memset(raw, 0, sizeof(raw));
    uint32_t total = 0u;
    while (total < sizeof(raw)) {
        uint32_t chunk = 0u;
        uint32_t rc = fx_card_boot_read_native(0, fd,
                                               raw + total,
                                               (uint32_t)sizeof(raw) - total,
                                               &chunk);
        if (rc != 0u || chunk == 0u)
            break;
        total += chunk;
    }
    uint8_t extra = 0u;
    uint32_t extra_read = 0u;
    uint32_t extra_rc = total == sizeof(raw) ?
        fx_card_boot_read_native(0, fd, &extra, 1u, &extra_read) : 0u;
    (void)fx_card_boot_close(0, fd);
    if (extra_rc != 0u || extra_read != 0u)
        return -1;
    if (total == FX_Z63_LUT3D_CFG_V1_BYTES &&
        memcmp(raw, k_lut_cfg_magic_v1, 8u) == 0) {
        LutCfgRecordV1 old;
        memcpy(&old, raw, sizeof(old));
        size_t name_len = 0u;
        uint8_t digest[32];
        if (old.reserved != 0u ||
            old.route > FX_Z63_LUT3D_ROUTE_LEGACY_DUAL ||
            (old.strength != FX_Z63_LUT3D_STRENGTH_100 &&
             old.strength != FX_Z63_LUT3D_STRENGTH_75 &&
             old.strength != FX_Z63_LUT3D_STRENGTH_50 &&
             old.strength != FX_Z63_LUT3D_STRENGTH_25) ||
            old.crc32 != lut_cfg_crc32(&old, offsetof(LutCfgRecordV1, crc32)) ||
            !lut_cfg_name_valid(old.name, &name_len))
            return -1;
        fx_sha256(old.name, name_len, digest);
        if (memcmp(digest, old.name_sha256, sizeof(digest)) != 0)
            return -1;
        memset(rec, 0, sizeof(*rec));
        memcpy(rec->magic, k_lut_cfg_magic, sizeof(rec->magic));
        rec->strength = old.strength;
        rec->route = old.route == FX_Z63_LUT3D_ROUTE_LEGACY_MONITOR ?
                     FX_Z63_VA_MODE_MONITOR : FX_Z63_VA_MODE_BOTH;
        memcpy(rec->names[0], old.name, FX_Z63_LUT3D_NAME_MAX);
        *legacy = 1;
        return 1;
    }
    if (total != FX_Z63_LUT3D_CFG_BYTES)
        return -1;
    memcpy(rec, raw, sizeof(*rec));
    return 1;
}

static int lut_cfg_fail_closed(FxZ63PortState *port)
{
    fx_z63_lut3d_clear();
    if (port) {
        atomic_store_explicit(&port->item51.lut3d_slot, FX_Z63_LUT3D_OFF,
                              memory_order_release);
        for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++)
            atomic_store_explicit(&port->item51.lut3d_slots[log],
                                  FX_Z63_LUT3D_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_selected, 0u,
                              memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_kind_mask, 0u,
                              memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_strength,
                              FX_Z63_LUT3D_STRENGTH_DEFAULT, memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_route,
                              FX_Z63_LUT3D_ROUTE_DEFAULT, memory_order_release);
        z63_assets_backend_t *backend = fx_z63_assets_backend(port);
        if (backend)
            (void)z63_log_type_restore_custom_io(&backend->log,
                                                 Z63_LOG_TYPE_NLOG);
    }
    fx_z63_view_assist_lut_invalidate();
    (void)lut_cfg_write_off();
    return -1;
}

int fx_z63_lut3d_config_save(FxZ63PortState *port)
{
    if (!port || s_lut_cfg_loading)
        return 0;
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_DEFAULT;
    uint32_t route = FX_Z63_LUT3D_ROUTE_DEFAULT;
    (void)fx_z63_item51_lut3d_strength(port, &strength);
    (void)fx_z63_item51_lut3d_route(port, &route);
    char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
    memset(names, 0, sizeof(names));
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t slot = FX_Z63_LUT3D_OFF;
        if (fx_z63_item51_lut3d_slot_for_log(port, log, &slot) &&
            slot < FX_Z63_LUT3D_SLOTS) {
            const char *name = fx_z63_lut3d_slot_name(port, slot);
            size_t len = text_len(name);
            if (len < FX_Z63_LUT3D_NAME_MAX)
                memcpy(names[log], name, len + 1u);
        }
    }
    uint32_t kinds = atomic_load_explicit(&port->item51.lut3d_kind_mask,
                                          memory_order_acquire);
    LutCfgRecord rec;
    if (lut_cfg_build_record(&rec, names, strength, route, kinds) != 0)
        return -1;
    return lut_cfg_write_record(&rec);
}

int fx_z63_lut3d_config_boot(FxZ63PortState *port)
{
    if (!port)
        return -1;
    if (!fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
    LutCfgRecord rec;
    int legacy = 0;
    int got = lut_cfg_read_record(&rec, &legacy);
    if (got == 0)
        return 0;
    if (got < 0)
        return lut_cfg_fail_closed(port);
    if (legacy) {
        uint32_t current_log = FX_Z63_LOG_NLOG;
        (void)fx_z63_item51_log_type(port, &current_log);
        if (current_log >= FX_Z63_LOG_COUNT)
            current_log = FX_Z63_LOG_NLOG;
        LutCfgRecord migrated;
        char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
        memset(names, 0, sizeof(names));
        memcpy(names[current_log], rec.names[0], FX_Z63_LUT3D_NAME_MAX);
        if (lut_cfg_build_record(&migrated, names, rec.strength, rec.route, 0u) != 0 ||
            lut_cfg_write_record(&migrated) != 0)
            return lut_cfg_fail_closed(port);
        rec = migrated;
    }
    if (memcmp(rec.magic, k_lut_cfg_magic, sizeof(rec.magic)) != 0 ||
        (rec.reserved & ~UINT32_C(0x7)) != 0u ||
        (rec.strength != FX_Z63_LUT3D_STRENGTH_100 &&
         rec.strength != FX_Z63_LUT3D_STRENGTH_75 &&
         rec.strength != FX_Z63_LUT3D_STRENGTH_50 &&
         rec.strength != FX_Z63_LUT3D_STRENGTH_25) ||
        rec.route >= FX_Z63_VA_MODE_COUNT ||
        rec.crc32 != lut_cfg_crc32(&rec, offsetof(LutCfgRecord, crc32)))
        return lut_cfg_fail_closed(port);
    uint8_t digest[32];
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        size_t len = 0u;
        if (!lut_cfg_name_valid(rec.names[log], &len))
            return lut_cfg_fail_closed(port);
    }
    fx_sha256(rec.names, sizeof(rec.names), digest);
    if (memcmp(digest, rec.name_sha256, sizeof(digest)) != 0)
        return lut_cfg_fail_closed(port);

    s_lut_cfg_loading = 1;
    atomic_store_explicit(&port->item51.lut3d_strength, rec.strength,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_route, rec.route,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_kind_mask, rec.reserved,
                          memory_order_release);
    int have_name = 0;
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++)
        if (rec.names[log][0] != '\0')
            have_name = 1;
    if (have_name && fx_z63_lut3d_scan(port) <= 0) {
        s_lut_cfg_loading = 0;
        return lut_cfg_fail_closed(port);
    }
    uint32_t count = atomic_load_explicit(&port->item51.lut3d_name_count,
                                          memory_order_acquire);
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t slot = FX_Z63_LUT3D_OFF;
        if (rec.names[log][0] != '\0') {
            for (uint32_t i = 0u; i < FX_Z63_LUT3D_SLOTS && i < count; i++) {
                if (text_cmp(fx_z63_lut3d_slot_name(port, i),
                             rec.names[log]) == 0) {
                    slot = i;
                    break;
                }
            }
            if (slot == FX_Z63_LUT3D_OFF) {
                s_lut_cfg_loading = 0;
                return lut_cfg_fail_closed(port);
            }
        }
        atomic_store_explicit(&port->item51.lut3d_slots[log], slot,
                              memory_order_release);
    }
    uint32_t current_log = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(port, &current_log);
    if (current_log >= FX_Z63_LOG_COUNT)
        current_log = FX_Z63_LOG_NLOG;
    uint32_t slot = atomic_load_explicit(&port->item51.lut3d_slots[current_log],
                                         memory_order_acquire);
    int rc = fx_z63_lut3d_apply(port, slot);
    s_lut_cfg_loading = 0;
    if (rc != 0)
        return lut_cfg_fail_closed(port);
    return 0;
}

static int route_is_monitor(uint32_t route)
{
    return route == FX_Z63_VA_MODE_MONITOR || route == FX_Z63_VA_MODE_BOTH;
}

static int route_is_burn(uint32_t route)
{
    return route == FX_Z63_VA_MODE_BURN || route == FX_Z63_VA_MODE_BOTH;
}

static uint32_t lut3d_mode(const FxZ63PortState *port)
{
    uint32_t route = FX_Z63_LUT3D_ROUTE_DEFAULT;
    if (port)
        (void)fx_z63_item51_lut3d_route(port, &route);
    return route < FX_Z63_VA_MODE_COUNT ? route : FX_Z63_LUT3D_ROUTE_DEFAULT;
}

static int lut3d_path(FxZ63PortState *port, uint32_t slot, char path[FX_Z63_LUT3D_PATH_MAX])
{
    uint32_t count = atomic_load_explicit(&port->item51.lut3d_name_count,
                                          memory_order_acquire);
    const char *name = slot < count ? port->item51.lut3d_name[slot] : "";
    size_t plen = sizeof(FX_Z63_LUT3D_PREFIX) - 1u;
    size_t nlen = text_len(name);
    if (slot >= FX_Z63_LUT3D_SLOTS || nlen == 0u ||
        plen + nlen >= FX_Z63_LUT3D_PATH_MAX)
        return -1;
    memcpy(path, FX_Z63_LUT3D_PREFIX, plen);
    memcpy(path + plen, name, nlen + 1u);
    return 0;
}

/* Loads one log's own LUT into the sole hardware table without saving CFG. */
static int lut3d_load_for_log(FxZ63PortState *port, uint32_t log)
{
    if (!fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D)) {
        fx_z63_lut3d_clear();
        return 0;
    }
    uint32_t slot = FX_Z63_LUT3D_OFF;
    if (!fx_z63_item51_lut3d_slot_for_log(port, log, &slot))
        return -1;
    if (slot >= FX_Z63_LUT3D_SLOTS) {
        fx_z63_lut3d_clear();
        return 0;
    }
    char path[FX_Z63_LUT3D_PATH_MAX];
    if (lut3d_path(port, slot, path) != 0 ||
        fx_z63_lut3d_load_card(path) != 0) {
        fx_z63_lut3d_clear();
        return -1;
    }
    return 1;
}

static int lut3d_sync_native(FxZ63PortState *port, uint32_t mode)
{
    if (!fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST))
        return 0;
    return fx_z63_item51_apply_view_assist(
        port, route_is_monitor(mode) ? FX_Z63_VIEW_ASSIST_ON : FX_Z63_VIEW_ASSIST_OFF);
}

static int lut3d_restore_log_backend(FxZ63PortState *port,
                                     z63_assets_backend_t *backend,
                                     uint32_t log, uint32_t strength,
                                     int had_lut_curve)
{
    int loaded = lut3d_load_for_log(port, log);
    if (had_lut_curve && loaded > 0 && fx_z63_lut3d_active()) {
        uint16_t curve[229];
        if (fx_z63_lut3d_resample_curve229_q15(strength, curve) &&
            z63_log_type_apply_custom_curve_io(&backend->log, curve) == 0)
            return 0;
    }
    return z63_log_type_restore_custom_io(&backend->log, log);
}

static int lut3d_record_refresh(FxZ63PortState *port)
{
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return -1;
    uint32_t route = FX_Z63_LUT3D_ROUTE_DEFAULT;
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    (void)fx_z63_item51_lut3d_route(port, &route);
    (void)fx_z63_item51_lut3d_strength(port, &strength);
    uint32_t type = Z63_LOG_TYPE_NLOG;
    if (fx_z63_item51_log_type(port, &type)) {
        type = type == FX_Z63_LOG_SLOG3 ? Z63_LOG_TYPE_SLOG3 :
               type == FX_Z63_LOG_LOG3G10 ? Z63_LOG_TYPE_LOG3G10 :
                                            Z63_LOG_TYPE_NLOG;
    } else {
        type = Z63_LOG_TYPE_NLOG;
    }
    if (route_is_burn(route) && fx_z63_lut3d_active() &&
        fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D)) {
        uint16_t curve[229];
        if (!fx_z63_lut3d_resample_curve229_q15(strength, curve))
            return -1;
        return z63_log_type_apply_custom_curve_io(&backend->log, curve);
    }
    return z63_log_type_restore_custom_io(&backend->log, type);
}

int fx_z63_item51_apply_log_type(FxZ63PortState *port, uint32_t type)
{
    if (!port || type >= FX_Z63_LOG_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LOG_TYPE) ||
        fx_z63_item51_record_busy())
        return -1;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return -1;
    uint32_t route = FX_Z63_LUT3D_ROUTE_DUAL;
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    (void)fx_z63_item51_lut3d_route(port, &route);
    (void)fx_z63_item51_lut3d_strength(port, &strength);
    uint32_t wanted_log = type;
    uint32_t old_log = 0u;
    (void)fx_z63_item51_log_type(port, &old_log);
    int had_lut_curve = route_is_burn(route) && fx_z63_lut3d_active() &&
                        fx_z63_item51_feature_allowed(&port->item51,
                                                      FX_Z63_ITEM51_ALLOW_LUT3D);
    int loaded = lut3d_load_for_log(port, wanted_log);
    if (loaded < 0) {
        (void)lut3d_load_for_log(port, old_log);
        return -1;
    }
    int lut_curve = route_is_burn(route) && fx_z63_lut3d_active() &&
                    fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D);
    /* A record LUT may own the S-Log3 cave; switch it without a preimage test. */
    if (!lut_curve &&
        (had_lut_curve ? z63_log_type_restore_custom_io(&backend->log, type) :
                         z63_log_type_apply_io(&backend->log, type)) != 0) {
        (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                        had_lut_curve);
        return -1;
    }
    if (lut_curve) {
        uint16_t curve[229];
        if (!fx_z63_lut3d_resample_curve229_q15(strength, curve) ||
            z63_log_type_apply_custom_curve_io(&backend->log, curve) != 0) {
            (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                            had_lut_curve);
            return -1;
        }
    }
    if (!fx_z63_item51_select_log_type(port, type)) {
        (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                        had_lut_curve);
        return -1;
    }
    if (fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D) &&
        atomic_load_explicit(&port->item51.lut3d_selected, memory_order_acquire)) {
        uint32_t slot = FX_Z63_LUT3D_OFF;
        if (fx_z63_item51_lut3d_slot_for_log(port, type, &slot))
            (void)fx_z63_item51_select_lut3d_for_log(port, type, slot);
    }
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

int fx_z63_item51_log_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return -1;
    if (z63_log_type_apply_io(&backend->log, Z63_LOG_TYPE_NLOG) != 0)
        return -1;
    uint32_t route = FX_Z63_LUT3D_ROUTE_DUAL;
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    (void)fx_z63_item51_lut3d_route(port, &route);
    (void)fx_z63_item51_lut3d_strength(port, &strength);
    if (route_is_burn(route) && fx_z63_lut3d_active() &&
        fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D)) {
        uint16_t curve[229];
        if (!fx_z63_lut3d_resample_curve229_q15(strength, curve) ||
            z63_log_type_apply_custom_curve_io(&backend->log, curve) != 0)
            return -1;
    }
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

static int scan_name_ok(const char *name, uint32_t len)
{
    if (len < 5u || len >= FX_Z63_LUT3D_NAME_MAX)
        return 0;
    return lut3d_name_suffix_ok(name, len);
}

int fx_z63_lut3d_scan(FxZ63PortState *port)
{
    if (!port)
        return -1;
    uint32_t prev_slots[FX_Z63_LOG_COUNT];
    char prev_names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
    memset(prev_names, 0, sizeof(prev_names));
    uint32_t current_log = 0u;
    (void)fx_z63_item51_log_type(port, &current_log);
    if (current_log >= FX_Z63_LOG_COUNT)
        current_log = FX_Z63_LOG_NLOG;
    int had_selection = 0;
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t slot = FX_Z63_LUT3D_OFF;
        (void)fx_z63_item51_lut3d_slot_for_log(port, log, &slot);
        prev_slots[log] = slot;
        if (slot < FX_Z63_LUT3D_SLOTS) {
            memcpy(prev_names[log], port->item51.lut3d_name[slot],
                   FX_Z63_LUT3D_NAME_MAX);
            if (log == current_log)
                had_selection = 1;
        }
    }
    atomic_store_explicit(&port->item51.lut3d_name_count, 0u, memory_order_release);
    for (uint32_t i = 0u; i < FX_Z63_LUT3D_SLOTS; i++)
        port->item51.lut3d_name[i][0] = '\0';
    int32_t fd = -1;
    if (fx_z63_directory_open(FX_Z63_LUT3D_DIR, &fd) != 0u || fd < 0) {
        if (had_selection)
            (void)fx_z63_lut3d_restore(port);
        for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++)
            atomic_store_explicit(&port->item51.lut3d_slots[log],
                                  FX_Z63_LUT3D_OFF, memory_order_release);
        return 0;
    }
    uint32_t found = 0u;
    for (uint32_t entries = 0u; entries < 64u; entries++) {
        uint8_t raw[0x220] __attribute__((aligned(8)));
        memset(raw, 0, sizeof(raw));
        uint32_t status = fx_z63_directory_next(fd, raw);
        if (status == UINT32_C(0x80000030))
            break;
        if (status != 0u)
            break;
        if ((raw[0x20e] & 0x10u) != 0u)
            continue;
        int long_name = raw[14] != 0u || raw[15] != 0u;
        uint32_t limit = long_name ? FX_Z63_LUT3D_NAME_MAX : 13u;
        char name[FX_Z63_LUT3D_NAME_MAX];
        uint32_t len = 0u;
        int terminated = 0;
        for (uint32_t i = 0u; i < limit; i++) {
            uint32_t ch = long_name ?
                ((uint32_t)raw[14u + 2u * i] | ((uint32_t)raw[15u + 2u * i] << 8)) :
                (uint32_t)raw[i];
            if (ch == 0u) {
                terminated = 1;
                break;
            }
            if (ch < 0x20u || ch > 0x7eu || ch == '\\' || ch == '/' || ch == ':')
                break;
            if (ch >= 'A' && ch <= 'Z')
                ch += 32u;
            name[len++] = (char)ch;
        }
        if (!terminated || len == 0u)
            continue;
        name[len] = '\0';
        if (!scan_name_ok(name, len))
            continue;
        uint32_t pos;
        if (found < FX_Z63_LUT3D_SLOTS) {
            pos = found++;
        } else if (text_cmp(name, port->item51.lut3d_name[FX_Z63_LUT3D_SLOTS - 1u]) < 0) {
            pos = FX_Z63_LUT3D_SLOTS - 1u;
        } else {
            continue;
        }
        while (pos > 0u &&
               text_cmp(name, port->item51.lut3d_name[pos - 1u]) < 0) {
            memcpy(port->item51.lut3d_name[pos],
                   port->item51.lut3d_name[pos - 1u], FX_Z63_LUT3D_NAME_MAX);
            pos--;
        }
        memcpy(port->item51.lut3d_name[pos], name, len + 1u);
    }
    (void)fx_z63_directory_close(fd);
    atomic_store_explicit(&port->item51.lut3d_name_count, found, memory_order_release);
    int current_changed = 0;
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t slot = prev_slots[log];
        if (slot >= FX_Z63_LUT3D_SLOTS)
            continue;
        int changed = slot >= found ||
            text_cmp(prev_names[log], port->item51.lut3d_name[slot]) != 0;
        if (changed) {
            atomic_store_explicit(&port->item51.lut3d_slots[log],
                                  FX_Z63_LUT3D_OFF, memory_order_release);
            if (log == current_log)
                current_changed = 1;
        }
    }
    if (had_selection && current_changed)
        (void)fx_z63_lut3d_restore(port);
    return (int)found;
}

const char *fx_z63_lut3d_slot_name(const FxZ63PortState *port, uint32_t slot)
{
    if (!port || slot >= FX_Z63_LUT3D_SLOTS ||
        slot >= atomic_load_explicit(&port->item51.lut3d_name_count, memory_order_acquire))
        return "";
    return port->item51.lut3d_name[slot];
}

int fx_z63_lut3d_apply(FxZ63PortState *port, uint32_t slot)
{
    if (!port || slot > FX_Z63_LUT3D_OFF ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D) ||
        fx_z63_item51_record_busy())
        return -1;
    int was_active = fx_z63_lut3d_active();
    if (slot == FX_Z63_LUT3D_OFF) {
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d(port, FX_Z63_LUT3D_OFF);
        fx_z63_view_assist_lut_invalidate();
        int rc = was_active ? lut3d_record_refresh(port) : 0;
        (void)fx_z63_lut3d_config_save(port);
        return rc;
    }
    char path[FX_Z63_LUT3D_PATH_MAX];
    if (lut3d_path(port, slot, path) != 0) {
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d(port, FX_Z63_LUT3D_OFF);
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        (void)fx_z63_lut3d_config_save(port);
        return -1;
    }
    if (fx_z63_lut3d_load_card(path) != 0) {
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d(port, FX_Z63_LUT3D_OFF);
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        (void)fx_z63_lut3d_config_save(port);
        return -1;
    }
    if (!fx_z63_item51_select_lut3d(port, slot)) {
        fx_z63_lut3d_clear();
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        (void)fx_z63_lut3d_config_save(port);
        return -1;
    }
    if (lut3d_sync_native(port, lut3d_mode(port)) != 0) {
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d(port, FX_Z63_LUT3D_OFF);
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        (void)fx_z63_lut3d_config_save(port);
        return -1;
    }
    if (lut3d_record_refresh(port) != 0) {
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d(port, FX_Z63_LUT3D_OFF);
        (void)lut3d_record_refresh(port);
        fx_z63_view_assist_lut_invalidate();
        (void)fx_z63_lut3d_config_save(port);
        return -1;
    }
    fx_z63_view_assist_lut_invalidate();
    (void)fx_z63_lut3d_config_save(port);
    return 0;
}

int fx_z63_lut3d_restore(FxZ63PortState *port)
{
    int was_active = fx_z63_lut3d_active();
    fx_z63_lut3d_clear();
    if (!port)
        return -1;
    uint32_t log = 0u;
    (void)fx_z63_item51_log_type(port, &log);
    if (log >= FX_Z63_LOG_COUNT)
        log = FX_Z63_LOG_NLOG;
    atomic_store_explicit(&port->item51.lut3d_slots[log], FX_Z63_LUT3D_OFF,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_slot, FX_Z63_LUT3D_OFF,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_selected, 0u, memory_order_release);
    int refreshed = was_active ? lut3d_record_refresh(port) : 0;
    fx_z63_view_assist_lut_invalidate();
    return refreshed;
}

int fx_z63_lut3d_apply_strength(FxZ63PortState *port, uint32_t strength)
{
    if (!port || !fx_z63_item51_select_lut3d_strength(port, strength))
        return -1;
    fx_z63_view_assist_lut_invalidate();
    if (!fx_z63_lut3d_active() ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D)) {
        (void)fx_z63_lut3d_config_save(port);
        return 0;
    }
    int rc = lut3d_record_refresh(port);
    (void)fx_z63_lut3d_config_save(port);
    return rc;
}

int fx_z63_lut3d_apply_route(FxZ63PortState *port, uint32_t route)
{
    if (!port)
        return -1;
    uint32_t previous = lut3d_mode(port);
    if (!fx_z63_item51_select_lut3d_route(port, route))
        return -1;
    if (lut3d_sync_native(port, route) != 0) {
        (void)fx_z63_item51_select_lut3d_route(port, previous);
        (void)lut3d_sync_native(port, previous);
        return -1;
    }
    fx_z63_view_assist_lut_invalidate();
    int rc = fx_z63_lut3d_active() ? lut3d_record_refresh(port) : 0;
    (void)fx_z63_lut3d_config_save(port);
    return rc;
}

int fx_z63_lut3d_apply_kind(FxZ63PortState *port, uint32_t kind)
{
    if (!port || !fx_z63_item51_select_lut3d_kind(port, kind))
        return -1;
    fx_z63_view_assist_lut_invalidate();
    (void)fx_z63_lut3d_config_save(port);
    return 0;
}

int fx_z63_lut3d_pipeline_sample_q16(FxZ63PortState *port,
                                     uint16_t r, uint16_t g, uint16_t b,
                                     uint16_t out[3])
{
    uint32_t slot = FX_Z63_LUT3D_OFF;
    if (!port || !out || !fx_z63_item51_lut3d_slot(port, &slot) ||
        slot >= FX_Z63_LUT3D_SLOTS)
        return 0;
    if (lut3d_mode(port) == FX_Z63_VA_MODE_OFF)
        return 0;
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    (void)fx_z63_item51_lut3d_strength(port, &strength);
    return fx_z63_lut3d_sample_mix_q16(r, g, b, strength, out);
}

int fx_z63_lut3d_preview_sample_q16(FxZ63PortState *port,
                                    uint16_t r, uint16_t g, uint16_t b,
                                    uint16_t out[3])
{
    if (!route_is_monitor(lut3d_mode(port)))
        return 0;
    return fx_z63_lut3d_pipeline_sample_q16(port, r, g, b, out);
}

int fx_z63_lut3d_record_sample_q16(FxZ63PortState *port,
                                   uint16_t r, uint16_t g, uint16_t b,
                                   uint16_t out[3])
{
    if (!route_is_burn(lut3d_mode(port)))
        return 0;
    return fx_z63_lut3d_pipeline_sample_q16(port, r, g, b, out);
}
