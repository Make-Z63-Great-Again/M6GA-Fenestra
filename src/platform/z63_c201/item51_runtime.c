#include "item51_runtime.h"
#include "fenestra_weak.h"
#include "item51.h"
#include "port.h"
#include "boot_timing.h"
#include "h265_log3g10.h"
#include "sdk_services/z63_log_curve.h"
#include "view_assist_runtime.h"
#include "photo_log.h"
#include "log_interlock.h"
#include "fenestra.h"
#include "fenestra_memory.h"
#include "save_diag.h"
#include "../../card_boot_native.h"
#include <stddef.h>

extern int fx_card_port_card_mounted(void);
FX_WEAK_DEF(uint32_t, fx_z63_color_read_setting, (uint32_t key,
                                                         uint32_t *value))
{
    (void)key;
    if (value) *value = 0u;
    return 0u;
}
FX_WEAK_DEF(uint32_t, fx_z63_color_write_setting, (uint32_t key,
                                                          uint32_t value))
{
    (void)key;
    (void)value;
    return 0u;
}

#if !defined(__aarch64__)
#if FX_Z63_DEV_DIAG
FX_WEAK_DEF(void, fx_z63_timing_begin, (void)) {}
FX_WEAK_DEF(void, fx_z63_timing_end, (uint32_t slot)) { (void)slot; }
FX_WEAK_DEF(void, fx_z63_timing_set, (uint32_t slot, uint32_t ms))
{
    (void)slot;
    (void)ms;
}
FX_WEAK_DEF(FxResult, fx_z63_timing_write, (const uint32_t *worker_ms, uint32_t count))
{
    (void)worker_ms;
    (void)count;
    return FX_OK;
}
FX_WEAK_DEF(void, fx_z63_bootdiag_enable, (void)) {}
FX_WEAK_DEF(FxResult, fx_z63_bootdiag_write, (const char *stage)) { (void)stage; return FX_OK; }
FX_WEAK_DEF(void, fx_z63_bootdiag_set_app_ready, (uint32_t app_ready, uint32_t ar_src,
                                                         uint32_t t_ms, uint32_t diag_step))
{
    (void)app_ready;
    (void)ar_src;
    (void)t_ms;
    (void)diag_step;
}
#endif
FX_WEAK_DEF(uint64_t, fx_card_boot_clock_ms, (void *context))
{
    (void)context;
    return 0u;
}
#endif

extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);

static const uint8_t k_lut_cfg_magic[8] = {
    'F', 'X', 'L', 'U', 'T', '3', 0u, 0u,
};
static const uint8_t k_lut_cfg_magic_v1[8] = {
    'F', 'X', 'L', 'U', 'T', '1', 0u, 0u,
};
static const uint8_t k_lut_cfg_magic_v2[8] = {
    'F', 'X', 'L', 'U', 'T', '2', 0u, 0u,
};

typedef struct {
    char magic[8];
    uint32_t strength;
    uint32_t route;
    uint32_t reserved;
    char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_CFG_NAME_MAX];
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
    char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
    uint8_t name_sha256[32];
    uint32_t crc32;
} LutCfgRecordV2;
_Static_assert(sizeof(LutCfgRecordV2) == FX_Z63_LUT3D_CFG_V2_BYTES,
               "legacy FXLUT2 record layout");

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
static int s_lut_curve_installed;
static int s_log_last_error;
/* Same step codes as gate_diag_set so one debug-bridge diag line shows whether
 * GATE.CFG and LUT.CFG fail at the same step of the shared journal path:
 * 1 not mounted, 2 open, 3 write, 4 close, 0 ok. */
static FxZ63SaveDiag s_lut3d_save_diag;

const FxZ63SaveDiag *fx_z63_lut3d_save_diag(void)
{
    return &s_lut3d_save_diag;
}

int fx_z63_item51_log_last_error(void)
{
    return s_log_last_error;
}

/* Last 3D LUT load/install failure, shown on the 0x7019 title row so a
 * real-camera failure is visible instead of silently falling back to Off. */
static int s_lut3d_error;

int fx_z63_lut3d_error(void)
{
    return s_lut3d_error;
}

static void lut3d_set_error(int err)
{
    s_lut3d_error = err;
}

static int lut3d_record_refresh(FxZ63PortState *port);
static int lut_cfg_name_valid(const char *name, size_t max, size_t *out_len);
static int lut3d_file_path(const FxZ63PortState *port, uint32_t index,
                           char path[FX_Z63_LUT3D_PATH_MAX]);
static const char *lut3d_log_prefix(uint32_t log);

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
    const char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_CFG_NAME_MAX],
    uint32_t strength, uint32_t route, uint32_t flags)
{
    /* reserved: bits 0-2 = per-log curve kind, bit 3 = photo N-Log. */
    if (!rec || !names || (flags & ~UINT32_C(0xf)) != 0u ||
        route >= FX_Z63_VA_MODE_COUNT)
        return -1;
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        size_t len = 0u;
        if (!lut_cfg_name_valid(names[log], FX_Z63_LUT3D_CFG_NAME_MAX, &len))
            return -1;
    }
    memset(rec, 0, sizeof(*rec));
    memcpy(rec->magic, k_lut_cfg_magic, sizeof(rec->magic));
    rec->strength = strength;
    rec->route = route;
    rec->reserved = flags;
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
    if (fx_card_port_card_mounted() == 0) {
        s_lut3d_save_diag.step = 1u;
        s_lut3d_save_diag.rc = 0u;
        return -1;
    }
    return fx_z63_cfg_store(FX_Z63_LUT3D_CFG_PATH, rec, (uint32_t)sizeof(*rec),
                            &s_lut3d_save_diag);
}

static int lut3d_name_suffix_ok(const char *name, size_t len)
{
    if (!name || len < 5u)
        return 0;
    if (memcmp(name + len - 5u, ".cube", 5u) == 0)
        return 1;
    return memcmp(name + len - 4u, ".cub", 4u) == 0;
}

static int lut_cfg_name_valid(const char *name, size_t max, size_t *out_len)
{
    if (!name || !out_len)
        return 0;
    size_t len = 0u;
    while (len < max && name[len]) {
        unsigned char ch = (unsigned char)name[len];
        if (ch < 0x20u || ch > 0x7eu || ch == '\\' || ch == '/' || ch == ':' ||
            (ch >= 'A' && ch <= 'Z'))
            return 0;
        len++;
    }
    if (len >= max)
        return 0;
    for (size_t i = len; i < max; i++)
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
            !lut_cfg_name_valid(old.name, FX_Z63_LUT3D_NAME_MAX, &name_len))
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
    if (total == FX_Z63_LUT3D_CFG_V2_BYTES &&
        memcmp(raw, k_lut_cfg_magic_v2, 8u) == 0) {
        LutCfgRecordV2 old;
        memcpy(&old, raw, sizeof(old));
        uint8_t digest[32];
        if ((old.reserved & ~UINT32_C(0x7)) != 0u ||
            old.route >= FX_Z63_VA_MODE_COUNT ||
            old.crc32 != lut_cfg_crc32(&old, offsetof(LutCfgRecordV2, crc32)))
            return -1;
        for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
            size_t len = 0u;
            if (!lut_cfg_name_valid(old.names[log], FX_Z63_LUT3D_NAME_MAX, &len))
                return -1;
        }
        fx_sha256(old.names, sizeof(old.names), digest);
        if (memcmp(digest, old.name_sha256, sizeof(digest)) != 0)
            return -1;
        memset(rec, 0, sizeof(*rec));
        memcpy(rec->magic, k_lut_cfg_magic, sizeof(rec->magic));
        rec->strength = old.strength;
        rec->route = old.route;
        rec->reserved = old.reserved;
        for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++)
            memcpy(rec->names[log], old.names[log], FX_Z63_LUT3D_NAME_MAX);
        *legacy = 2;
        return 1;
    }
    if (total != FX_Z63_LUT3D_CFG_BYTES)
        return -1;
    memcpy(rec, raw, sizeof(*rec));
    return 1;
}

static int lut_cfg_fail_closed(FxZ63PortState *port)
{
    /* Report the cause on the menu row; never overwrite the owner's saved
     * selection with a silent Off record. */
    lut3d_set_error(fx_z63_lut3d_error() ? fx_z63_lut3d_error()
                                        : FX_Z63_LUT3D_ERR_IO);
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
        atomic_store_explicit(&port->item51.lut3d_photo_log, 0u,
                              memory_order_release);
        z63_assets_backend_t *backend = fx_z63_assets_backend(port);
        if (backend)
            (void)z63_svc_log_curve_restore(&backend->log,
                                               Z63_LOG_TYPE_NLOG);
    }
    fx_z63_view_assist_lut_invalidate();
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
    char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_CFG_NAME_MAX];
    memset(names, 0, sizeof(names));
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t fcount = fx_z63_lut3d_file_count(port);
        uint32_t fidx = atomic_load_explicit(&port->item51.lut3d_file_idx[log],
                                             memory_order_acquire);
        if (fidx < fcount) {
            const char *fname = port->item51.lut3d_file_name[fidx];
            size_t flen = text_len(fname);
            if (flen > 0u && flen < FX_Z63_LUT3D_CFG_NAME_MAX)
                memcpy(names[log], fname, flen + 1u);
            continue;
        }
        uint32_t slot = FX_Z63_LUT3D_OFF;
        if (fx_z63_item51_lut3d_slot_for_log(port, log, &slot) &&
            slot < FX_Z63_LUT3D_SLOTS) {
            const char *name = fx_z63_lut3d_slot_name(port, slot);
            size_t len = text_len(name);
            if (len < FX_Z63_LUT3D_CFG_NAME_MAX)
                memcpy(names[log], name, len + 1u);
        }
    }
    uint32_t kinds = atomic_load_explicit(&port->item51.lut3d_kind_mask,
                                          memory_order_acquire);
    uint32_t photo_log = 0u;
    (void)fx_z63_item51_lut3d_photo_log(port, &photo_log);
    LutCfgRecord rec;
    if (lut_cfg_build_record(&rec, names, strength, route,
                             kinds | (photo_log << 3)) != 0)
        return -1;
    return lut_cfg_write_record(&rec);
}

int fx_z63_lut3d_config_boot(FxZ63PortState *port)
{
    if (!port)
        return -1;
    if (!fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
#if FX_Z63_DEV_DIAG
    fx_z63_timing_begin();
#endif
    LutCfgRecord rec;
    int legacy = 0;
    int got = lut_cfg_read_record(&rec, &legacy);
    if (got == 0)
        return 0;
    if (got < 0)
        return lut_cfg_fail_closed(port);
    if (legacy) {
        LutCfgRecord migrated;
        char names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_CFG_NAME_MAX];
        memset(names, 0, sizeof(names));
        if (legacy == 1) {
            /* FXLUT1 held one name; it belongs to the Log selected at boot. */
            uint32_t current_log = FX_Z63_LOG_NLOG;
            (void)fx_z63_item51_log_type(port, &current_log);
            if (current_log >= FX_Z63_LOG_COUNT)
                current_log = FX_Z63_LOG_NLOG;
            memcpy(names[current_log], rec.names[0], FX_Z63_LUT3D_NAME_MAX);
        } else {
            memcpy(names, rec.names, sizeof(names));
        }
        if (lut_cfg_build_record(&migrated, names, rec.strength, rec.route,
                                 rec.reserved) != 0 ||
            lut_cfg_write_record(&migrated) != 0)
            return lut_cfg_fail_closed(port);
        rec = migrated;
    }
    if (memcmp(rec.magic, k_lut_cfg_magic, sizeof(rec.magic)) != 0 ||
        (rec.reserved & ~UINT32_C(0xf)) != 0u ||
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
        if (!lut_cfg_name_valid(rec.names[log], FX_Z63_LUT3D_CFG_NAME_MAX, &len))
            return lut_cfg_fail_closed(port);
    }
    fx_sha256(rec.names, sizeof(rec.names), digest);
    if (memcmp(digest, rec.name_sha256, sizeof(digest)) != 0)
        return lut_cfg_fail_closed(port);
#if FX_Z63_DEV_DIAG
    fx_z63_timing_end(FX_T_LUT_CFG);
#endif

    s_lut_cfg_loading = 1;
    atomic_store_explicit(&port->item51.lut3d_strength, rec.strength,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_route, rec.route,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_kind_mask, rec.reserved & UINT32_C(0x7),
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_photo_log,
                          (rec.reserved >> 3) & 1u, memory_order_release);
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
    uint32_t fcount = fx_z63_lut3d_file_count(port);
    uint32_t matched_file[FX_Z63_LOG_COUNT];
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t slot = FX_Z63_LUT3D_OFF;
        uint32_t fidx = FX_Z63_LUT3D_FILE_OFF;
        if (rec.names[log][0] != '\0') {
            for (uint32_t i = 0u; i < fcount; i++) {
                if (text_cmp(fx_z63_lut3d_file_name(port, i),
                             rec.names[log]) == 0) {
                    fidx = i;
                    break;
                }
            }
            for (uint32_t i = 0u; i < FX_Z63_LUT3D_SLOTS && i < count; i++) {
                if (text_cmp(fx_z63_lut3d_slot_name(port, i),
                             rec.names[log]) == 0) {
                    slot = i;
                    break;
                }
            }
            if (fidx == FX_Z63_LUT3D_FILE_OFF && slot == FX_Z63_LUT3D_OFF) {
                s_lut_cfg_loading = 0;
                return lut_cfg_fail_closed(port);
            }
            if (slot == FX_Z63_LUT3D_OFF)
                slot = 0u;
        }
        matched_file[log] = fidx;
        atomic_store_explicit(&port->item51.lut3d_file_idx[log], fidx,
                              memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_slots[log], slot,
                              memory_order_release);
    }
    uint32_t current_log = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(port, &current_log);
    if (current_log >= FX_Z63_LOG_COUNT)
        current_log = FX_Z63_LOG_NLOG;
    int rc = 0;
    if (matched_file[current_log] < fcount) {
        rc = fx_z63_lut3d_apply_file(port, matched_file[current_log]);
    } else {
        uint32_t slot = atomic_load_explicit(&port->item51.lut3d_slots[current_log],
                                             memory_order_acquire);
        rc = fx_z63_lut3d_apply(port, slot);
    }
    s_lut_cfg_loading = 0;
    if (fx_z63_lut3d_error() == FX_Z63_LUT3D_ERR_INPUT) {
        /* The saved cube targets another input log; keep it selected and show
         * the reason instead of wiping the owner's record. */
        fx_z63_lut3d_clear();
        fx_z63_view_assist_lut_invalidate();
        return 0;
    }
    if (rc != 0)
        return lut_cfg_fail_closed(port);
    /* The saved choice cannot always run at boot, e.g. with no LUT selected.
     * It stays off then, but the file keeps it: the menu owns LUT.CFG. */
    if (((rec.reserved >> 3) & 1u) != 0u &&
        fx_z63_lut3d_apply_photo_log(port, 1u) != 0)
        atomic_store_explicit(&port->item51.lut3d_photo_log, 0u,
                              memory_order_release);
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
    uint32_t log = 0u;
    (void)fx_z63_item51_log_type(port, &log);
    if (log >= FX_Z63_LOG_COUNT)
        log = FX_Z63_LOG_NLOG;
    const char *prefix = lut3d_log_prefix(log);
    size_t plen = text_len(prefix);
    size_t nlen = text_len(name);
    if (slot >= FX_Z63_LUT3D_SLOTS || nlen == 0u ||
        plen + nlen >= FX_Z63_LUT3D_PATH_MAX)
        return -1;
    memcpy(path, prefix, plen);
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
    char path[FX_Z63_LUT3D_PATH_MAX];
    if (log < FX_Z63_LOG_COUNT) {
        uint32_t fidx = atomic_load_explicit(&port->item51.lut3d_file_idx[log],
                                             memory_order_acquire);
        if (fidx < fx_z63_lut3d_file_count(port)) {
            if (lut3d_file_path(port, fidx, path) != 0 ||
                fx_z63_lut3d_load_card(path) != 0) {
                fx_z63_lut3d_clear();
                return -1;
            }
            return 1;
        }
    }
    uint32_t slot = FX_Z63_LUT3D_OFF;
    if (!fx_z63_item51_lut3d_slot_for_log(port, log, &slot))
        return -1;
    if (slot >= FX_Z63_LUT3D_SLOTS) {
        fx_z63_lut3d_clear();
        return 0;
    }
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
    /* LUT-owned View Assist state is separate from the explicit menu choice. */
    if (!route_is_monitor(mode))
        return fx_z63_view_assist_lut_restore(port);
    return fx_z63_view_assist_lut_sync(port, FX_Z63_VIEW_ASSIST_ON);
}

static uint32_t lut_curve_type(uint32_t log)
{
    return log == FX_Z63_LOG_LOG3G10 ? Z63_LOG_TYPE_LOG3G10 :
           log == FX_Z63_LOG_SLOG3 ? Z63_LOG_TYPE_SLOG3 :
                                     Z63_LOG_TYPE_SLOG3;
}

static int lut3d_restore_log_backend(FxZ63PortState *port,
                                     z63_assets_backend_t *backend,
                                     uint32_t log, uint32_t strength,
                                     int had_lut_curve)
{
    int loaded = lut3d_load_for_log(port, log);
    if (had_lut_curve && loaded > 0 && fx_z63_lut3d_active()) {
        uint16_t curve[229];
        if (fx_z63_lut3d_resample_curve229_q15(
                strength, fx_z63_log_curve_base(log), curve) &&
            z63_svc_log_curve_apply_custom(
                &backend->log, lut_curve_type(log), curve) == 0) {
            s_lut_curve_installed = 1;
            return 0;
        }
    }
    int rc = z63_svc_log_curve_restore(&backend->log, log);
    if (rc == 0)
        s_lut_curve_installed = 0;
    return rc;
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
        if (!fx_z63_lut3d_resample_curve229_q15(
                strength, fx_z63_log_curve_base(type), curve))
            return -1;
        int rc = z63_svc_log_curve_apply_custom(
            &backend->log, lut_curve_type(type), curve);
        if (rc == 0)
            s_lut_curve_installed = 1;
        return rc;
    }
    if (!s_lut_curve_installed)
        return 0;
    int rc = z63_svc_log_curve_restore(&backend->log, type);
    if (rc == 0)
        s_lut_curve_installed = 0;
    return rc;
}

int fx_z63_item51_apply_log_type(FxZ63PortState *port, uint32_t type)
{
    s_log_last_error = -1;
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
        s_log_last_error = -3;
        return -1;
    }
    int lut_curve = route_is_burn(route) && fx_z63_lut3d_active() &&
                    fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D);
    /* A record LUT may own the S-Log3 cave; switch it without a preimage test. */
    if (!lut_curve &&
        (had_lut_curve ? z63_svc_log_curve_restore(&backend->log, type) :
                         z63_svc_log_curve_apply(&backend->log, type)) != 0) {
        (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                        had_lut_curve);
        s_log_last_error = -4;
        return -1;
    }
    if (!lut_curve)
        s_lut_curve_installed = 0;
    if (lut_curve) {
        uint16_t curve[229];
        if (!fx_z63_lut3d_resample_curve229_q15(
                strength, fx_z63_log_curve_base(type), curve) ||
            z63_svc_log_curve_apply_custom(
                &backend->log, lut_curve_type(type), curve) != 0) {
            (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                            had_lut_curve);
            s_log_last_error = -4;
            return -1;
        }
        s_lut_curve_installed = 1;
    }
    if (!fx_z63_item51_select_log_type(port, type)) {
        (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                        had_lut_curve);
        s_log_last_error = -4;
        return -1;
    }
    uint32_t file_type = 0u, tone_key = 0u, tone = 0u, old_tone = 0u;
    int file_read_ok =
        fx_z63_color_read_setting(FX_Z63_LOG_FILE_TYPE_KEY, &file_type) == 1u;
    int format_supported = file_read_ok &&
        fx_z63_log_custom_supported(file_type, type);
    if (type != FX_Z63_LOG_NLOG || format_supported) {
        tone_key = file_read_ok ? fx_z63_log_tone_key(file_type) : 0u;
        uint32_t wanted_tone = format_supported ?
            fx_z63_log_expected_tone(file_type, type) : UINT32_MAX;
        int old_tone_valid = tone_key != 0u &&
            fx_z63_color_read_setting(tone_key, &old_tone) == 1u;
        int tone_ok = type == FX_Z63_LOG_NLOG ?
            (tone_key == 0u || (wanted_tone != UINT32_MAX && old_tone_valid &&
                fx_z63_color_write_setting(tone_key, wanted_tone) == 1u &&
                fx_z63_color_read_setting(tone_key, &tone) == 1u &&
                tone == wanted_tone)) :
            (wanted_tone != UINT32_MAX && old_tone_valid &&
                fx_z63_color_write_setting(tone_key, wanted_tone) == 1u &&
                fx_z63_color_read_setting(tone_key, &tone) == 1u &&
                tone == wanted_tone);
        if (!tone_ok) {
            if (old_tone_valid && wanted_tone != UINT32_MAX)
                (void)fx_z63_color_write_setting(tone_key, old_tone);
            (void)fx_z63_item51_select_log_type(port, old_log);
            (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                            had_lut_curve);
            s_log_last_error = format_supported ? -5 : -7;
            return -1;
        }
    }
    if (fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D) &&
        atomic_load_explicit(&port->item51.lut3d_selected, memory_order_acquire)) {
        uint32_t slot = FX_Z63_LUT3D_OFF;
        if (fx_z63_item51_lut3d_slot_for_log(port, type, &slot) &&
            !fx_z63_item51_select_lut3d_for_log(port, type, slot)) {
            (void)fx_z63_item51_select_log_type(port, old_log);
            (void)lut3d_restore_log_backend(port, backend, old_log, strength,
                                            had_lut_curve);
            s_log_last_error = -6;
            return -1;
        }
    }
    fx_z63_view_assist_lut_invalidate();
    s_log_last_error = 0;
    return 0;
}

int fx_z63_item51_log_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return -1;
    uint32_t old_log = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(port, &old_log);
    if (old_log == FX_Z63_LOG_NLOG && !s_lut_curve_installed &&
        !atomic_load_explicit(&port->item51.log_type_selected, memory_order_acquire)) {
        fx_z63_view_assist_lut_invalidate();
        return 0;
    }
    if (z63_svc_log_curve_apply(&backend->log, Z63_LOG_TYPE_NLOG) != 0)
        return -1;
    s_lut_curve_installed = 0;
    uint32_t route = FX_Z63_LUT3D_ROUTE_DUAL;
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    (void)fx_z63_item51_lut3d_route(port, &route);
    (void)fx_z63_item51_lut3d_strength(port, &strength);
    if (route_is_burn(route) && fx_z63_lut3d_active() &&
        fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D)) {
        uint16_t curve[229];
        if (!fx_z63_lut3d_resample_curve229_q15(
                strength, fx_z63_log_curve_base(old_log), curve) ||
            z63_svc_log_curve_apply_custom(
                &backend->log, lut_curve_type(old_log), curve) != 0)
            return -1;
        s_lut_curve_installed = 1;
    }
    /* The tone setting stays: a custom Log already records under N-Log, and
     * any other value is the user's own SDR or HLG. */
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

static int scan_name_ok(const char *name, uint32_t len)
{
    if (len < 5u || len >= FX_Z63_LUT3D_FILE_NAME_MAX || name[0] == '.')
        return 0;
    return lut3d_name_suffix_ok(name, len);
}

/* Folder of the Log being shot; a cube is listed and read only from there. */
static const char *lut3d_log_dir(uint32_t log)
{
    if (log == FX_Z63_LOG_SLOG3)
        return FX_Z63_LUT3D_SLOG3_DIR;
    if (log == FX_Z63_LOG_LOG3G10)
        return FX_Z63_LUT3D_LOG3G10_DIR;
    return FX_Z63_LUT3D_NLOG_DIR;
}

static const char *lut3d_log_prefix(uint32_t log)
{
    if (log == FX_Z63_LOG_SLOG3)
        return FX_Z63_LUT3D_SLOG3_PREFIX;
    if (log == FX_Z63_LOG_LOG3G10)
        return FX_Z63_LUT3D_LOG3G10_PREFIX;
    return FX_Z63_LUT3D_NLOG_PREFIX;
}

static int lut3d_file_path(const FxZ63PortState *port, uint32_t index,
                           char path[FX_Z63_LUT3D_PATH_MAX])
{
    uint32_t count = atomic_load_explicit(&port->item51.lut3d_file_count,
                                          memory_order_acquire);
    if (index >= count || index >= FX_Z63_LUT3D_MAX_FILES)
        return -1;
    uint32_t log = 0u;
    (void)fx_z63_item51_log_type(port, &log);
    if (log >= FX_Z63_LOG_COUNT)
        log = FX_Z63_LOG_NLOG;
    const char *prefix = lut3d_log_prefix(log);
    const char *name = port->item51.lut3d_file_name[index];
    size_t plen = text_len(prefix);
    size_t nlen = text_len(name);
    if (nlen == 0u || plen + nlen >= FX_Z63_LUT3D_PATH_MAX)
        return -1;
    memcpy(path, prefix, plen);
    memcpy(path + plen, name, nlen + 1u);
    return 0;
}

static void lut3d_scan_insert(FxZ63PortState *port, uint32_t *found,
                              uint32_t src, const char *name, uint32_t len)
{
    uint32_t pos = 0u;
    if (*found < FX_Z63_LUT3D_MAX_FILES) {
        pos = (*found)++;
    } else {
        uint32_t last = FX_Z63_LUT3D_MAX_FILES - 1u;
        if (text_cmp(name, port->item51.lut3d_file_name[last]) >= 0)
            return;
        pos = last;
    }
    while (pos > 0u) {
        if (text_cmp(name, port->item51.lut3d_file_name[pos - 1u]) >= 0)
            break;
        memcpy(port->item51.lut3d_file_name[pos],
               port->item51.lut3d_file_name[pos - 1u],
               FX_Z63_LUT3D_FILE_NAME_MAX);
        pos--;
    }
    port->item51.lut3d_file_src[pos] = (uint8_t)src;
    memcpy(port->item51.lut3d_file_name[pos], name, len + 1u);
}

static void lut3d_scan_dir(FxZ63PortState *port, const char *dir,
                           uint32_t src, uint32_t *found)
{
    int32_t fd = -1;
    if (fx_z63_directory_open(dir, &fd) != 0u || fd < 0)
        return;
    for (uint32_t entries = 0u; entries < 128u; entries++) {
        uint8_t raw[0x220] __attribute__((aligned(8)));
        memset(raw, 0, sizeof(raw));
        uint32_t status = fx_z63_directory_next(fd, raw);
        if (status == UINT32_C(0x80000030) || status != 0u)
            break;
        if ((raw[0x20e] & 0x10u) != 0u)
            continue;
        int long_name = raw[14] != 0u || raw[15] != 0u;
        uint32_t limit = long_name ? FX_Z63_LUT3D_FILE_NAME_MAX : 13u;
        char name[FX_Z63_LUT3D_FILE_NAME_MAX];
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
        lut3d_scan_insert(port, found, src, name, len);
    }
    (void)fx_z63_directory_close(fd);
}

int fx_z63_lut3d_scan(FxZ63PortState *port)
{
    if (!port)
        return -1;
#if FX_Z63_DEV_DIAG
    fx_z63_timing_begin();
#endif
    uint32_t prev_slots[FX_Z63_LOG_COUNT];
    char prev_names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_NAME_MAX];
    uint32_t prev_file_idx[FX_Z63_LOG_COUNT];
    char prev_file_names[FX_Z63_LOG_COUNT][FX_Z63_LUT3D_FILE_NAME_MAX];
    memset(prev_names, 0, sizeof(prev_names));
    memset(prev_file_names, 0, sizeof(prev_file_names));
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
        uint32_t fidx = atomic_load_explicit(&port->item51.lut3d_file_idx[log],
                                             memory_order_acquire);
        prev_file_idx[log] = fidx;
        if (fidx < FX_Z63_LUT3D_MAX_FILES) {
            memcpy(prev_file_names[log], port->item51.lut3d_file_name[fidx],
                   FX_Z63_LUT3D_FILE_NAME_MAX);
            if (log == current_log)
                had_selection = 1;
        }
    }
    atomic_store_explicit(&port->item51.lut3d_name_count, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_file_count, 0u, memory_order_release);
    for (uint32_t i = 0u; i < FX_Z63_LUT3D_SLOTS; i++)
        port->item51.lut3d_name[i][0] = '\0';
    for (uint32_t i = 0u; i < FX_Z63_LUT3D_MAX_FILES; i++) {
        port->item51.lut3d_file_src[i] = 0u;
        port->item51.lut3d_file_name[i][0] = '\0';
    }
    uint32_t found = 0u;
    /* Only the folder of the Log being shot; files keep name order. */
    lut3d_scan_dir(port, lut3d_log_dir(current_log), FX_Z63_LUT3D_SRC_USER, &found);
    if (found == 0u) {
        if (had_selection)
            (void)fx_z63_lut3d_restore(port);
#if FX_Z63_DEV_DIAG
        fx_z63_timing_end(FX_T_LUT_SCAN);
#endif
        for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
            atomic_store_explicit(&port->item51.lut3d_slots[log],
                                  FX_Z63_LUT3D_OFF, memory_order_release);
            atomic_store_explicit(&port->item51.lut3d_file_idx[log],
                                  FX_Z63_LUT3D_FILE_OFF, memory_order_release);
        }
        atomic_store_explicit(&port->item51.lut3d_page, 0u, memory_order_release);
        lut3d_set_error(FX_Z63_LUT3D_ERR_INPUT);
        return 0;
    }
    if (fx_z63_lut3d_error() == FX_Z63_LUT3D_ERR_INPUT)
        lut3d_set_error(0);
    lut3d_set_error(0);
    atomic_store_explicit(&port->item51.lut3d_file_count, found, memory_order_release);
    uint32_t short_count = 0u;
    for (uint32_t i = 0u; i < found && short_count < FX_Z63_LUT3D_SLOTS; i++) {
        size_t nlen = text_len(port->item51.lut3d_file_name[i]);
        if (nlen > 0u && nlen < FX_Z63_LUT3D_NAME_MAX) {
            memcpy(port->item51.lut3d_name[short_count],
                   port->item51.lut3d_file_name[i], nlen + 1u);
            short_count++;
        }
    }
    atomic_store_explicit(&port->item51.lut3d_name_count, short_count, memory_order_release);
    uint32_t pages = (found + FX_Z63_LUT3D_PAGE_SLOTS - 1u) / FX_Z63_LUT3D_PAGE_SLOTS;
    uint32_t cur_page = atomic_load_explicit(&port->item51.lut3d_page, memory_order_acquire);
    if (cur_page >= pages)
        atomic_store_explicit(&port->item51.lut3d_page, 0u, memory_order_release);
    int current_changed = 0;
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        uint32_t slot = prev_slots[log];
        if (slot < FX_Z63_LUT3D_SLOTS) {
            int changed = slot >= short_count ||
                text_cmp(prev_names[log], port->item51.lut3d_name[slot]) != 0;
            if (changed) {
                atomic_store_explicit(&port->item51.lut3d_slots[log],
                                      FX_Z63_LUT3D_OFF, memory_order_release);
                if (log == current_log)
                    current_changed = 1;
            }
        }
        uint32_t fidx = prev_file_idx[log];
        if (fidx < FX_Z63_LUT3D_MAX_FILES) {
            int changed = fidx >= found ||
                text_cmp(prev_file_names[log], port->item51.lut3d_file_name[fidx]) != 0;
            if (changed) {
                atomic_store_explicit(&port->item51.lut3d_file_idx[log],
                                      FX_Z63_LUT3D_FILE_OFF, memory_order_release);
                if (log == current_log)
                    current_changed = 1;
            }
        }
    }
    if (had_selection && current_changed)
        (void)fx_z63_lut3d_restore(port);
#if FX_Z63_DEV_DIAG
    fx_z63_timing_end(FX_T_LUT_SCAN);
#endif
    return (int)found;
}

uint32_t fx_z63_lut3d_file_count(const FxZ63PortState *port)
{
    if (!port)
        return 0u;
    return atomic_load_explicit(&port->item51.lut3d_file_count, memory_order_acquire);
}

uint32_t fx_z63_lut3d_file_selected(const FxZ63PortState *port)
{
    if (!port)
        return FX_Z63_LUT3D_FILE_OFF;
    uint32_t log = 0u;
    (void)fx_z63_item51_log_type(port, &log);
    if (log >= FX_Z63_LOG_COUNT)
        log = FX_Z63_LOG_NLOG;
    return atomic_load_explicit(&port->item51.lut3d_file_idx[log], memory_order_acquire);
}

uint32_t fx_z63_lut3d_file_src(const FxZ63PortState *port, uint32_t index)
{
    if (!port || index >= fx_z63_lut3d_file_count(port))
        return FX_Z63_LUT3D_SRC_USER;
    return port->item51.lut3d_file_src[index];
}

const char *fx_z63_lut3d_file_name(const FxZ63PortState *port, uint32_t index)
{
    if (!port || index >= fx_z63_lut3d_file_count(port))
        return "";
    return port->item51.lut3d_file_name[index];
}

uint32_t fx_z63_lut3d_page(const FxZ63PortState *port)
{
    if (!port)
        return 0u;
    uint32_t pages = fx_z63_lut3d_page_count(port);
    uint32_t page = atomic_load_explicit(&port->item51.lut3d_page, memory_order_acquire);
    return page < pages ? page : 0u;
}

uint32_t fx_z63_lut3d_page_count(const FxZ63PortState *port)
{
    uint32_t count = fx_z63_lut3d_file_count(port);
    if (count == 0u)
        return 1u;
    return (count + FX_Z63_LUT3D_PAGE_SLOTS - 1u) / FX_Z63_LUT3D_PAGE_SLOTS;
}

void fx_z63_lut3d_page_step(FxZ63PortState *port, int delta)
{
    if (!port)
        return;
    uint32_t pages = fx_z63_lut3d_page_count(port);
    if (pages <= 1u) {
        atomic_store_explicit(&port->item51.lut3d_page, 0u, memory_order_release);
        return;
    }
    uint32_t cur = fx_z63_lut3d_page(port);
    uint32_t next = delta < 0 ? (cur == 0u ? pages - 1u : cur - 1u)
                              : (cur + 1u >= pages ? 0u : cur + 1u);
    atomic_store_explicit(&port->item51.lut3d_page, next, memory_order_release);
}

int fx_z63_lut3d_apply_file(FxZ63PortState *port, uint32_t index)
{
    if (!port ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D) ||
        fx_z63_item51_record_busy())
        return -1;
    uint32_t log = 0u;
    (void)fx_z63_item51_log_type(port, &log);
    if (log >= FX_Z63_LOG_COUNT)
        log = FX_Z63_LOG_NLOG;
    if (index == FX_Z63_LUT3D_FILE_OFF) {
        atomic_store_explicit(&port->item51.lut3d_file_idx[log],
                              FX_Z63_LUT3D_FILE_OFF, memory_order_release);
        lut3d_set_error(0);
        return fx_z63_lut3d_apply(port, FX_Z63_LUT3D_OFF);
    }
    int was_active = fx_z63_lut3d_active();
    char path[FX_Z63_LUT3D_PATH_MAX];
    if (index >= fx_z63_lut3d_file_count(port)) {
        lut3d_set_error(FX_Z63_LUT3D_ERR_IO);
        return -1;
    }
    int lerr = lut3d_file_path(port, index, path);
    if (lerr != 0)
        lerr = FX_Z63_LUT3D_ERR_IO;
    else
        lerr = fx_z63_lut3d_load_card(path);
    if (lerr != 0) {
        /* Keep the row selected so the menu can show why it failed instead of
         * silently dropping back to Off.  The previous LUT stays installed. */
        atomic_store_explicit(&port->item51.lut3d_file_idx[log], index,
                              memory_order_release);
        lut3d_set_error(lerr);
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d_photo_log(port, 0u);
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        return -1;
    }
    lut3d_set_error(0);
    atomic_store_explicit(&port->item51.lut3d_file_idx[log], index,
                          memory_order_release);
    /* A LOG3G10-folder cube is the decoder itself: curve A must be identity or
     * the stock Log->709 decode runs twice and the image goes grey.  Creative
     * folders (NLOG/SLOG3) keep stock decode then LUT. */
    (void)fx_z63_item51_select_lut3d_kind(port, log == FX_Z63_LOG_LOG3G10
        ? FX_Z63_LUT3D_KIND_PASSTHROUGH : FX_Z63_LUT3D_KIND_CREATIVE);
    /* Mirror into legacy slot index when it fits the short-name FXLUT2 slots. */
    uint32_t mirror_slot = index < FX_Z63_LUT3D_SLOTS &&
        text_cmp(port->item51.lut3d_file_name[index],
                 port->item51.lut3d_name[index]) == 0
        ? index : 0u;
    (void)fx_z63_item51_select_lut3d(port, mirror_slot);
    /* Keep the parsed LUT active for monitor/menu even if optional native sync or
     * record-curve cave write reports failure on hardware. */
    (void)lut3d_sync_native(port, lut3d_mode(port));
    if (lut3d_record_refresh(port) != 0)
        lut3d_set_error(FX_Z63_LUT3D_ERR_INSTALL);
    fx_z63_view_assist_lut_invalidate();
    if (fx_z63_lut3d_config_save(port) != 0 && fx_z63_lut3d_error() == 0)
        lut3d_set_error(FX_Z63_LUT3D_ERR_SAVE);
    return 0;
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
        uint32_t log = FX_Z63_LOG_NLOG;
        (void)fx_z63_item51_log_type(port, &log);
        if (log >= FX_Z63_LOG_COUNT)
            log = FX_Z63_LOG_NLOG;
        lut3d_set_error(0);
        fx_z63_lut3d_clear();
        int va_rc = lut3d_sync_native(port, FX_Z63_VA_MODE_OFF);
        atomic_store_explicit(&port->item51.lut3d_file_idx[log],
                              FX_Z63_LUT3D_FILE_OFF, memory_order_release);
        (void)fx_z63_item51_select_lut3d(port, FX_Z63_LUT3D_OFF);
        (void)fx_z63_item51_select_lut3d_photo_log(port, 0u);
        fx_z63_view_assist_lut_invalidate();
        int rc = was_active ? lut3d_record_refresh(port) : 0;
        if (va_rc != 0) rc = -1;
        (void)fx_z63_lut3d_config_save(port);
        return rc;
    }
    char path[FX_Z63_LUT3D_PATH_MAX];
    int lerr = lut3d_path(port, slot, path);
    if (lerr != 0)
        lerr = FX_Z63_LUT3D_ERR_IO;
    else
        lerr = fx_z63_lut3d_load_card(path);
    if (lerr != 0) {
        lut3d_set_error(lerr);
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d_photo_log(port, 0u);
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        return -1;
    }
    lut3d_set_error(0);
    if (!fx_z63_item51_select_lut3d(port, slot)) {
        lut3d_set_error(FX_Z63_LUT3D_ERR_INSTALL);
        fx_z63_lut3d_clear();
        (void)fx_z63_item51_select_lut3d_photo_log(port, 0u);
        fx_z63_view_assist_lut_invalidate();
        if (was_active)
            (void)lut3d_record_refresh(port);
        return -1;
    }
    /* Keep the loaded LUT active even if optional native sync or burn curve fails. */
    (void)lut3d_sync_native(port, lut3d_mode(port));
    if (lut3d_record_refresh(port) != 0)
        lut3d_set_error(FX_Z63_LUT3D_ERR_INSTALL);
    fx_z63_view_assist_lut_invalidate();
    if (fx_z63_lut3d_config_save(port) != 0 && fx_z63_lut3d_error() == 0)
        lut3d_set_error(FX_Z63_LUT3D_ERR_SAVE);
    return 0;
}

int fx_z63_lut3d_restore(FxZ63PortState *port)
{
    int was_active = fx_z63_lut3d_active();
    fx_z63_lut3d_clear();
    int va_rc = fx_z63_view_assist_lut_restore(port);
    if (!port)
        return -1;
    uint32_t log = 0u;
    (void)fx_z63_item51_log_type(port, &log);
    if (log >= FX_Z63_LOG_COUNT)
        log = FX_Z63_LOG_NLOG;
    atomic_store_explicit(&port->item51.lut3d_slots[log], FX_Z63_LUT3D_OFF,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_file_idx[log], FX_Z63_LUT3D_FILE_OFF,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_slot, FX_Z63_LUT3D_OFF,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_selected, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_photo_log, 0u, memory_order_release);
    int refreshed = was_active ? lut3d_record_refresh(port) : 0;
    fx_z63_view_assist_lut_invalidate();
    return va_rc != 0 ? va_rc : refreshed;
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
    int custom = fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D);
    if (lut3d_sync_native(port, route) != 0 ||
        (custom && fx_z63_lut3d_active() && lut3d_record_refresh(port) != 0)) {
        (void)fx_z63_item51_select_lut3d_route(port, previous);
        (void)lut3d_sync_native(port, previous);
        fx_z63_view_assist_lut_invalidate();
        return -1;
    }
    if (!route_is_monitor(route))
        (void)fx_z63_item51_select_lut3d_photo_log(port, 0u);
    fx_z63_view_assist_lut_invalidate();
    if (custom)
        (void)fx_z63_lut3d_config_save(port);
    return 0;
}

int fx_z63_lut3d_apply_kind(FxZ63PortState *port, uint32_t kind)
{
    if (!port || !fx_z63_item51_select_lut3d_kind(port, kind))
        return -1;
    fx_z63_view_assist_lut_invalidate();
    (void)fx_z63_lut3d_config_save(port);
    return 0;
}

int fx_z63_lut3d_apply_photo_log(FxZ63PortState *port, uint32_t on)
{
    if (!port || on > 1u ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D) ||
        fx_z63_item51_record_busy())
        return -1;
    if (on != 0u) {
        uint32_t route = lut3d_mode(port);
        if (!fx_z63_lut3d_active() || !route_is_monitor(route) ||
            !fx_z63_item51_feature_allowed(&port->item51,
                                           FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) ||
             fx_z63_view_assist_lut_sync(port, FX_Z63_VIEW_ASSIST_ON) != 0)
            return -1;
    }
    if (!fx_z63_item51_select_lut3d_photo_log(port, on))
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

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static void reset_lut3d_state(FxZ63PortState *port)
{
    atomic_store_explicit(&port->item51.lut3d_slot, FX_Z63_LUT3D_OFF,
                          memory_order_release);
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++)
        atomic_store_explicit(&port->item51.lut3d_slots[log],
                              FX_Z63_LUT3D_OFF, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_kind_mask, 0u,
                          memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_selected, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_strength,
                          FX_Z63_LUT3D_STRENGTH_DEFAULT, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_route,
                          FX_Z63_LUT3D_ROUTE_DEFAULT, memory_order_release);
    atomic_store_explicit(&port->item51.lut3d_photo_log, 0u,
                          memory_order_release);
}

static int log_type_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                                 memory_order_release);
        return 0;
    }
    if (op == Z63_GATE_OP_ROLLBACK) {
        int restored = fx_z63_item51_log_restore(port);
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                                  memory_order_release);
        atomic_store_explicit(&port->item51.log_type, FX_Z63_LOG_NLOG, memory_order_release);
        atomic_store_explicit(&port->item51.log_type_selected, 0u, memory_order_release);
        return restored < 0 ? -1 : 0;
    }
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && (atomic_load_explicit(&port->item51.allowed, memory_order_acquire) &
                        FX_Z63_ITEM51_ALLOW_LOG_TYPE) != 0u;
    return 0;
}

static int lut3d_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_LUT3D,
                                 memory_order_release);
        atomic_store_explicit(&port->lut_config_restored, 0u, memory_order_release);
        return 0;
    }
    if (op == Z63_GATE_OP_ROLLBACK) {
        int restored = fx_z63_lut3d_restore(port);
        atomic_store_explicit(&port->lut_config_restored, 0u, memory_order_release);
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_LUT3D,
                                  memory_order_release);
        reset_lut3d_state(port);
        return restored < 0 ? -1 : 0;
    }
    if (op == Z63_GATE_OP_RESET) {
        reset_lut3d_state(port);
        atomic_store_explicit(&port->lut_config_restored, 0u, memory_order_release);
        return 0;
    }
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && (atomic_load_explicit(&port->item51.allowed, memory_order_acquire) &
                        FX_Z63_ITEM51_ALLOW_LUT3D) != 0u;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(log_type, {
    .id_code = Z63_FEATURE_LOG_TYPE,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_IS_ENABLED,
    .control = log_type_gate_ctrl,
});

Z63_GATE_REGISTER_FEATURE(lut3d, {
    .id_code = Z63_FEATURE_3D_LUT,
    .flags = Z63_GATE_FF_LUT_CONFIG_SYNC,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK |
                Z63_GATE_HAS_RESET | Z63_GATE_HAS_IS_ENABLED,
    .control = lut3d_gate_ctrl,
});
