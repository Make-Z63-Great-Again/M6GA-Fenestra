/* Z6III C2.01 extension gate, GATE.CFG (FXGT7/6/5/4/3/2/1) persistence, and z63.gate v1.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "z63_menu_registry.h"
#include "module_services/camera_events.h"
#include "module_services/core/power_status.h"
#include "module_services/opengate_glue.h"
#include "module_services/port_abi/port_photo_tools.h"
#pragma weak fx_z63_photo_tools_sdr_revoke
#pragma weak fx_z63_wake_gate_writer
#include "../common/port_card_dma.h"
#include "z63_gate_record.h"

typedef struct {
    uint32_t id_code;
    uint8_t bit;
    const char *id;
} FxZ63CatalogEntry;

/* Persisted positions are independent of the service IDs. Never fill retired holes. */
static const FxZ63CatalogEntry k_catalog[] __asm__("fx_z63_gate_catalog") = {
    {Z63_FEATURE_BATTERY_GUARD, 0u, "battery_guard"},
    {Z63_FEATURE_CFGMENU, 1u, "cfgmenu"},
    {Z63_FEATURE_COMPOSE, 2u, "compose"},
    {Z63_FEATURE_FALSE_COLOR, 3u, "false_color"},
    {Z63_FEATURE_GYRO_GCSV, 4u, "gyro_gcsv"},
    {Z63_FEATURE_AI_MODEL_SWITCH, 6u, "ai_model_switch"},
    {Z63_FEATURE_NRAW_TIER, 7u, "nraw_tier"},
    {Z63_FEATURE_PAIRED_HDR, 8u, "paired_hdr"},
    {Z63_FEATURE_PHOTO_PRESETS, 9u, "photo_presets"},
    {Z63_FEATURE_R3D_NE, 11u, "r3d_ne"},
    {Z63_FEATURE_RAW_QUALITY, 12u, "raw_quality"},
    {Z63_FEATURE_VIDEO_COLOR_LUT, 13u, "video_color_lut"},
    {Z63_FEATURE_ZH_FONT, 14u, "zh_font"},
    {Z63_FEATURE_WAV_SHUTTER, 16u, "wav_shutter"},
    {Z63_FEATURE_LOG_TYPE, 18u, "item51.log_type"},
    {Z63_FEATURE_VIEW_ASSIST, 19u, "item51.view_assist"},
    {Z63_FEATURE_DEBUG_BRIDGE, 21u, "debug_bridge"},
    {Z63_FEATURE_AF_SUBJECT_OVERLAY, 22u, "af_subject_overlay"},
    {Z63_FEATURE_PIXEL_SHIFT, 23u, "pixel_shift_merge"},
    {Z63_FEATURE_PHOTO_TOOLS, 24u, "photo_tools"},
    {Z63_FEATURE_3D_LUT, 25u, "item51.custom_lut"},
    {Z63_FEATURE_NRAW_OPENGATE, Z63_GATE_NRAW_OPENGATE_INDEX, "nraw_opengate"},
    {Z63_FEATURE_THERMAL_STOP, 28u, "thermal_stop"},
    {Z63_FEATURE_PHOTO_ENHANCE, 29u, "photo_enhance"},
    {Z63_FEATURE_CARD_WRITE, 30u, "card_write"},
    {Z63_FEATURE_SAFE_FORMAT, 31u, "safe_format"},
    {Z63_FEATURE_DEHAZE, 32u, "dehaze"},
    {Z63_FEATURE_NOISEFLT, 33u, "noiseflt"},
    {Z63_FEATURE_BURST_C40, 34u, "burst_c40"},
    {Z63_FEATURE_RAW_PRECAPTURE, Z63_GATE_RAW_PRECAPTURE_INDEX, "raw_precapture"},
    {Z63_FEATURE_NLOG_NR, Z63_GATE_NLOG_NR_INDEX, "item51.nlog_nr"},
};

static int str_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    for (uint32_t i = 0u; i < 48u; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static int str_starts_with(const char *s, const char *prefix) {
    for (uint32_t i = 0u; prefix[i]; ++i)
        if (s[i] != prefix[i]) return 0;
    return 1;
}

static void build_gate_path(char out[32], const char *name) {
    static const char base[] = "A:\\FENESTRA\\";
    memcpy(out, base, sizeof(base));
    out[0] = fx_port_active_drive();
    uint32_t pos = (uint32_t)(sizeof(base) - 1u);
    for (uint32_t i = 0u; name[i] && pos + 1u < 32u; ++i)
        out[pos++] = name[i];
    out[pos] = '\0';
}

int fx_z63_gate_code_bit(uint32_t id_code, uint32_t *out_bit) {
    uint32_t n = (uint32_t)(sizeof(k_catalog) / sizeof(k_catalog[0]));
    for (uint32_t i = 0u; i < n; ++i) {
        if (k_catalog[i].id_code == id_code) {
            if (out_bit) *out_bit = k_catalog[i].bit;
            return 1;
        }
    }
    return 0;
}

int fx_z63_gate_record_encode(int master_on, uint64_t enabled_mask,
                              uint8_t out[Z63_GATE_RECORD_BYTES]) {
    if (!out) return Z63_GATE_ERR_INVALID;
    enabled_mask &= ~(Z63_GATE_VOLATILE_DEV_MASK | Z63_PORTABLE_MASK);
    Z63GateRecV4 rec;
    memset(&rec, 0, sizeof(rec));
    /* Older records could contain transient rows in newly reserved high bits. */
    memcpy(rec.magic, (enabled_mask & Z63_GATE_V6_MASK) ? "FXGT6\0\0" :
                      (enabled_mask & Z63_GATE_V5_MASK) ? "FXGT5\0\0" : "FXGT4\0\0", 8u);
    rec.master_on = master_on ? 1u : 0u;
    rec.enabled_mask = (uint32_t)enabled_mask;
    rec.enabled_mask_high = (uint32_t)(enabled_mask >> 32);
    rec.crc32 = gate_crc32(&rec, (uint32_t)offsetof(Z63GateRecV4, crc32));
    memcpy(out, &rec, sizeof(rec));
    return Z63_GATE_OK;
}

int fx_z63_gate_record_decode(const uint8_t *raw, uint32_t bytes,
                              int *out_master_on, uint64_t *out_enabled_mask) {
    if (!raw || !out_master_on || !out_enabled_mask) return Z63_GATE_ERR_INVALID;
    if (bytes == sizeof(Z63GateRecV7)) return decode_grants(raw, out_master_on, out_enabled_mask);
    if (bytes == sizeof(Z63GateRecV4)) {
        Z63GateRecV4 rec;
        memcpy(&rec, raw, sizeof(rec));
        int v6 = memcmp(rec.magic, "FXGT6\0\0", 8u) == 0;
        int v5 = v6 || memcmp(rec.magic, "FXGT5\0\0", 8u) == 0;
        if (!v5 && memcmp(rec.magic, "FXGT4\0\0", 8u) != 0 && memcmp(rec.magic, "FXGT3\0\0", 8u) != 0)
            return Z63_GATE_ERR_STATE;
        if (rec.crc32 != gate_crc32(&rec, (uint32_t)offsetof(Z63GateRecV4, crc32)))
            return Z63_GATE_ERR_STATE;
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = ((uint64_t)rec.enabled_mask | ((uint64_t)rec.enabled_mask_high << 32))
                            & ~(Z63_GATE_VOLATILE_DEV_MASK | Z63_PORTABLE_MASK);
        if (!v5) *out_enabled_mask &= ~Z63_GATE_V5_MASK;
        if (!v6) *out_enabled_mask &= ~Z63_GATE_V6_MASK;
        return Z63_GATE_OK;
    }
    if (bytes == sizeof(Z63GateRecV2)) {
        Z63GateRecV2 rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, "FXGT2\0\0", 8u) != 0 ||
            rec.crc32 != gate_crc32(&rec, (uint32_t)offsetof(Z63GateRecV2, crc32)))
            return Z63_GATE_ERR_STATE;
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = (uint64_t)rec.enabled_mask & ~Z63_GATE_VOLATILE_DEV_MASK;
        return Z63_GATE_OK;
    }
    if (bytes == sizeof(Z63GateRecV1)) {
        Z63GateRecV1 rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, "FXGT1\0\0", 8u) != 0 ||
            rec.crc32 != gate_crc32(&rec, (uint32_t)offsetof(Z63GateRecV1, crc32)))
            return Z63_GATE_ERR_STATE;
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = UINT64_C(0x01dfffff) & ~Z63_GATE_VOLATILE_DEV_MASK;
        return Z63_GATE_OK;
    }
    return Z63_GATE_ERR_STATE;
}

void fx_z63_gate_init(FxZ63FeatureState *fs) {
    if (!fs) return;
    /* Warm resume retains the owner table. Replay unsaved choices only after identity checks. */
    int retry = fs->menu2.catalog_count && fs->menu2.portable[0].stem[0] && atomic_load(&fs->gate.dirty) &&
                atomic_load(&fs->gate.saved_valid) != Z63_GRANTS_SAVED;
    uint64_t next = retry ? atomic_load(&fs->gate.next_mask) & Z63_PORTABLE_MASK : 0u;
    uint32_t master = retry ? atomic_load(&fs->gate.master_on) : 1u;
    memset(&fs->gate, 0, sizeof(fs->gate));
    atomic_init(&fs->gate.master_on, master);
    fs->gate.enabled_mask = Z63_GATE_DEFAULT_MASK;
    if (retry) {
        fs->gate.next_mask = next;
        fs->gate.saved_valid = Z63_GRANTS_RETRY;
        fs->gate.dirty = 1u;
    }
}

void fx_z63_gate_publish_setting(FxZ63FeatureState *fs, uint32_t key, uint32_t value) {
    if (!fs) return;
    FX_Z63_NOTIFY(FX_Z63_EV_SETTING, 0u, key, value);
    FxZ63GateEventRing *ev = &fs->gate.events;
    uint32_t zero = 0u;
    if (!atomic_compare_exchange_strong_explicit(&ev->lock, &zero, 1u,
            memory_order_acquire, memory_order_relaxed))
        return;
    if (ev->count < Z63_GATE_EVENT_SLOTS) {
        uint32_t slot = ev->tail;
        ev->sequence = (ev->sequence == UINT32_MAX) ? 1u : ev->sequence + 1u;
        ev->kind[slot] = FX_Z63_GATE_EVENT_SETTING;
        ev->key[slot] = key;
        ev->value[slot] = value;
        ev->tail = (slot + 1u) % Z63_GATE_EVENT_SLOTS;
        ++ev->count;
    }
    atomic_store_explicit(&ev->lock, 0u, memory_order_release);
}

static int gate_take_event(FxZ63FeatureState *fs, FxZ63GateEvent *out) {
    FxZ63GateEventRing *ev = &fs->gate.events;
    uint32_t zero = 0u;
    if (!atomic_compare_exchange_strong_explicit(&ev->lock, &zero, 1u,
            memory_order_acquire, memory_order_relaxed))
        return 0;
    int got = 0;
    if (ev->count) {
        uint32_t slot = ev->head;
        out->sequence = ev->sequence - (ev->count - 1u);
        out->kind = ev->kind[slot];
        out->key = ev->key[slot];
        out->value = ev->value[slot];
        ev->head = (slot + 1u) % Z63_GATE_EVENT_SLOTS;
        --ev->count;
        got = 1;
    }
    atomic_store_explicit(&ev->lock, 0u, memory_order_release);
    return got;
}

uint32_t fx_z63_gate_lookup_code(FxZ63FeatureState *fs, const char *id) {
    if (!id || !id[0]) return 0u;
    const char *key = str_starts_with(id, "org.m6ga.") ? id + 9u : id;
    if (str_eq(key, "cfgmenu.gate")) return Z63_FEATURE_CFGMENU;
    if (str_eq(key, "safefmt.gate")) return Z63_FEATURE_SAFE_FORMAT;
    if (str_eq(key, "rawprec.gate")) return Z63_FEATURE_RAW_PRECAPTURE;
    if (str_eq(key, "nlog_nr.gate") || str_eq(key, "nlog_nr") || str_eq(key, "nlog_nr.level"))
        return Z63_FEATURE_NLOG_NR;
    if (str_eq(key, "gyro_sidecar")) key = "gyro_gcsv";
    else if (str_eq(key, "opengate.mode") || str_eq(key, "opengate")) key = "nraw_opengate";
    else if (str_eq(key, "noise_filter")) key = "noiseflt";
    else if (str_eq(key, "pixel_shift")) key = "pixel_shift_merge";
    uint32_t n = (uint32_t)(sizeof(k_catalog) / sizeof(k_catalog[0]));
    for (uint32_t i = 0u; i < n; ++i)
        if (str_eq(key, k_catalog[i].id)) return k_catalog[i].id_code;
    return fx_z63_menu2_gate_code(fs, id);
}

extern int fx_z63_app_ready(void);
#pragma weak fx_z63_app_ready

void fx_z63_gate_boot_from_card(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || atomic_load_explicit(&fs->gate.booted, memory_order_acquire) ||
        !fx_z63_app_ready || !fx_z63_app_ready() || fx_port_media_removed()) return;
    char path[32];
    build_gate_path(path, "GATE.CFG");
    int32_t fd = fx_z63_boot_gate_open(s, path);
    int master_on = 1;
    uint64_t mask = Z63_GATE_DEFAULT_MASK;
    if (fd >= 0 && !fx_port_media_removed()) {
        uint8_t raw[Z63_GATE_V7_BYTES + 1u];
        uint32_t done = 0u;
        uint32_t rc = fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
            fd, raw, (uint32_t)sizeof(raw), &done);
        if (fx_port_media_removed()) return;
        uint32_t closed = FX_PORT_CLOSE_FILE(fd);
        if (fx_port_media_removed()) return;
        if (!rc && !closed && fx_z63_gate_record_decode(raw, done, &master_on, &mask) == Z63_GATE_OK) {
            fs->gate.master_only = done == sizeof(Z63GateRecV1);
            memcpy(fs->gate.on_card, raw, done);
            fs->gate.on_card_bytes = done;
            if (done == sizeof(Z63GateRecV7)) {
                memcpy(fs->gate.saved, raw + offsetof(Z63GateRecV7, grants), sizeof(fs->gate.saved));
                atomic_fetch_or(&fs->gate.saved_valid, Z63_GRANTS_SAVED);
            }
        }
    }
    /* Either a retained or a persisted master OFF vetoes this resume. */
    if ((fs->gate.saved_valid & Z63_GRANTS_RETRY) && !fs->gate.master_on) master_on = 0;
    atomic_store_explicit(&fs->gate.master_on, master_on ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&fs->gate.dev_mode, 0u, memory_order_release);
    fs->gate.enabled_mask = mask & ~Z63_GATE_VOLATILE_DEV_MASK;
    fs->gate.restore_mask = master_on ? mask & Z63_GATE_V6_MASK : 0u;
    fs->gate.armed_mask = fs->gate.failed_rollback_mask = 0u;
    atomic_store_explicit(&fs->gate.booted, 1u, memory_order_release);
    fs->gate.last_result = Z63_GATE_OK;
}

static int save_record(FxZ63FeatureState *fs) {
    if (!fx_z63_app_ready || !fx_z63_app_ready() || fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    uint8_t rec[Z63_GATE_V7_BYTES] __attribute__((aligned(512)));
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    /* A runtime gate update must not undo a pending choice for the next boot. */
    uint32_t bytes = encode_grants(fs, master_on, rec);
    if (fs->gate.on_card_bytes == bytes && !memcmp(fs->gate.on_card, rec, bytes)) {
        atomic_store_explicit(&fs->gate.save_error, 0u, memory_order_release);
        return Z63_GATE_OK;
    }
    if (fx_z63_port_master_on() && power_status_refuses(POWER_WRITE_SETTINGS)) {
        atomic_store(&fs->gate.save_error, 1u);
        return Z63_GATE_ERR_STORE;
    }
    char new_path[32], cfg_path[32];
    build_gate_path(new_path, "GATE.NEW");
    build_gate_path(cfg_path, "GATE.CFG");
    int32_t fd = fx_port_card_open(new_path, 0x301u, 0u);
    if (fd < 0 || fx_port_media_removed()) {
        atomic_store_explicit(&fs->gate.save_error, 1u, memory_order_release);
        atomic_store_explicit(&fs->gate.last_save_rc, (uint32_t)fd, memory_order_release);
        fs->gate.last_result = Z63_GATE_ERR_STORE;
        return Z63_GATE_ERR_STORE;
    }
    uint32_t done = 0u;
    uint32_t wrc = FX_PORT_FN(FX_PORT_CARD_WRITE,
        uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(fd, rec, bytes, &done, 0);
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    uint32_t crc = FX_PORT_CLOSE_FILE(fd);
    if (wrc || crc || done != bytes) {
        atomic_store_explicit(&fs->gate.save_error, 1u, memory_order_release);
        atomic_store_explicit(&fs->gate.last_save_rc, wrc ? wrc : crc, memory_order_release);
        fs->gate.last_result = Z63_GATE_ERR_STORE;
        return Z63_GATE_ERR_STORE;
    }
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    /* A failed promotion can leave no GATE.CFG, even if the next choice matches the old one. */
    fs->gate.on_card_bytes = 0u;
    (void)fx_port_card_unlink(cfg_path);
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    uint32_t rrc = fx_port_card_rename(new_path, cfg_path);
    if (rrc) {
        atomic_store_explicit(&fs->gate.save_error, 1u, memory_order_release);
        atomic_store_explicit(&fs->gate.last_save_rc, rrc, memory_order_release);
        fs->gate.last_result = Z63_GATE_ERR_STORE;
        return Z63_GATE_ERR_STORE;
    }
    memcpy(fs->gate.on_card, rec, bytes);
    fs->gate.on_card_bytes = bytes;
    atomic_store_explicit(&fs->gate.save_error, 0u, memory_order_release);
    fs->gate.last_result = Z63_GATE_OK;
    return Z63_GATE_OK;
}

int fx_z63_gate_save_to_card(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load(&fs->gate.booted) || (atomic_load(&fs->gate.saved_valid) & Z63_GRANTS_RETRY))
        return Z63_GATE_ERR_STATE;
    if (atomic_exchange(&fs->gate.saving, 1u)) return Z63_GATE_ERR_STORE;
    /* A change during I/O must leave dirty set for the next tick. */
    atomic_exchange(&fs->gate.dirty, 0u);
    int rc = save_record(fs);
    if (rc != Z63_GATE_OK) atomic_store(&fs->gate.dirty, 1u);
    atomic_store(&fs->gate.saving, 0u);
    return rc;
}

int fx_z63_gate_get_feature(FxZ63FeatureState *fs, uint32_t id_code) {
    if (!fs) return 0;
    if (fx_z63_gate_volatile_dev(id_code))
        return atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
               atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire);
    uint32_t bit = 0u;
    if (fx_z63_gate_code_bit(id_code, &bit))
        return (fs->gate.enabled_mask & (UINT64_C(1) << bit)) != 0u;
    return fx_z63_menu2_gate(fs, id_code, 0) == 1;
}

int fx_z63_port_master_on(void) {
    if (fx_port_media_removed()) return 0;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    return fs ? (atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u) : 0;
}

int fx_z63_gate_set_master(FxPortState *s, int on) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return Z63_GATE_ERR_INVALID;
    if (!on) {
        /* Skip unarmed features so turning off never reports bogus rollback failures. */
        fs->gate.failed_rollback_mask = 0u;
        atomic_store_explicit(&fs->gate.dev_mode, 0u, memory_order_release);
        atomic_store_explicit(&fs->gate.master_on, 0u, memory_order_release);
        fx_z63_cancel_pixel(fs);
        atomic_fetch_add(&fs->debug_ticket, 1u);
        /* Protection remains independent of the extension master switch. */
        fx_z63_module_services_stop_all();
        atomic_store_explicit(&fs->native_reset, 1u, memory_order_release);
        if (atomic_load_explicit(&fs->font.font_active, memory_order_acquire) ||
            (fs->gate.armed_mask & Z63_GATE_BIT_ZH_FONT)) {
            fx_z63_font_detach(s);
            fs->gate.armed_mask &= ~Z63_GATE_BIT_ZH_FONT;
        }
        fx_ptp_enable(fx_port_core_ptp(s), 0);
        fx_linux_revoke();
        fs->gate.armed_mask = 0u;
    } else {
        atomic_store_explicit(&fs->gate.master_on, 1u, memory_order_release);
        fs->gate.failed_rollback_mask = 0u;
        fs->font.autoload_done = 0u;
    }
    atomic_store_explicit(&fs->gate.dirty, 1u, memory_order_release);
    fs->gate.last_result = Z63_GATE_OK;
    atomic_store(&fs->menu2.dirty, 1u);
    fx_z63_gate_publish_setting(fs, 0u, on ? 1u : 0u);
    return Z63_GATE_OK;
}

int fx_z63_gate_set_dev_mode(FxPortState *s, int on) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return Z63_GATE_ERR_INVALID;
    if (on && !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire))
        return Z63_GATE_ERR_GATED;
    atomic_store_explicit(&fs->gate.dev_mode, on ? 1u : 0u, memory_order_release);
    if (!on) fx_linux_revoke();
    fx_z63_gate_publish_setting(fs, Z63_FEATURE_DEBUG_BRIDGE, on ? 1u : 0u);
    return Z63_GATE_OK;
}

#ifdef FX_CARD_PORT_INPUTS
int fx_z63_gate_toggle_safe_format(FxPortState *s) {
    if (!s) return Z63_GATE_ERR_INVALID;
    return fx_z63_gate_set_feature(s, Z63_FEATURE_SAFE_FORMAT, !fx_z63_gate_safe_format(s, 0));
}
#endif

/* GATE_SET on a persisted Menu2 switch must also update next_mask and dirty;
 * leave plain Menu2 rows unpersisted and push no TOGGLE back to the caller. */
static void note_menu2_gate_set(FxZ63FeatureState *fs, uint32_t code, int value) {
    FxZ63Menu2State *m = &fs->menu2; uint64_t mask_bit = 0u;
    if (!menu2_lock(m, 200u)) return;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        FxZ63Menu2Slot *sl = &m->slots[i]; uint32_t index, bit;
        if (!sl->in_use || sl->gate_code != code) continue; index = fx_z63_switch_index(m, i);
        if (index == UINT32_MAX && !sl->preference_bit) break; bit = index != UINT32_MAX ? m->boot_bits[index] : sl->preference_bit;
        mask_bit = bit < 64u ? UINT64_C(1) << bit : 0u;
        fs->gate.restore_mask &= ~mask_bit; sl->value = m->slots[index == UINT32_MAX ? i : index].value = (uint32_t)(value != 0);
        if (value) { atomic_fetch_or(&fs->gate.next_mask, mask_bit); if (sl->preference_bit) atomic_fetch_or(&fs->gate.enabled_mask, mask_bit); }
        else { atomic_fetch_and(&fs->gate.next_mask, ~mask_bit); if (sl->preference_bit) atomic_fetch_and(&fs->gate.enabled_mask, ~mask_bit); }
        atomic_store(&fs->gate.dirty, 1u); atomic_store(&m->dirty, 1u);
        break;
    }
    menu2_unlock(m);
}

int fx_z63_gate_set_feature(FxPortState *s, uint32_t id_code, int on) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !id_code) return Z63_GATE_ERR_INVALID;
    if (id_code == Z63_FEATURE_SAFE_FORMAT &&
        (!atomic_load(&fs->gate.booted) || (!on && !atomic_load(&fs->gate.master_on))))
        return Z63_GATE_ERR_GATED;
    if (fx_z63_gate_volatile_dev(id_code)) return fx_z63_gate_set_dev_mode(s, on);
#ifdef FX_CARD_PORT_INPUTS
    if (id_code == Z63_FEATURE_SAFE_FORMAT && (!atomic_load(&fs->gate.booted) || fx_port_media_removed()))
        return Z63_GATE_ERR_GATED;
    if (id_code == Z63_FEATURE_NRAW_OPENGATE &&
        (!atomic_load_explicit(&fs->gate.booted, memory_order_acquire) ||
         !fx_z63_opengate_can_toggle())) return Z63_GATE_ERR_GATED;
#endif
    uint32_t bit = 0u;
    if (!fx_z63_gate_code_bit(id_code, &bit)) {
        int value = fx_z63_menu2_gate(fs, id_code, &on);
        if (value < 0) return value;
        note_menu2_gate_set(fs, id_code, value);
        if (atomic_load(&fs->gate.dirty) && fx_z63_wake_gate_writer)
            fx_z63_wake_gate_writer(s);
        fx_z63_gate_publish_setting(fs, id_code, (uint32_t)value);
        return Z63_GATE_OK;
    }
    uint64_t mask_bit = UINT64_C(1) << bit;
    if (on) fs->gate.enabled_mask |= mask_bit;
    else fs->gate.enabled_mask &= ~mask_bit;
    /* Persisted slots and next-boot catalog loading read next_mask; keep it in
     * sync for static k_catalog entries without disturbing Menu2-only rows. */
    if (on) fs->gate.next_mask |= mask_bit;
    else fs->gate.next_mask &= ~mask_bit;
    if (id_code == Z63_FEATURE_PHOTO_TOOLS && !on && fx_z63_photo_tools_sdr_revoke)
        fx_z63_photo_tools_sdr_revoke();
    if (id_code == Z63_FEATURE_NLOG_NR)
        atomic_store(&fs->menu2.dirty, 1u);
    if (id_code == Z63_FEATURE_ZH_FONT) {
        if (!on) {
            fx_z63_font_detach(s);
            fs->gate.armed_mask &= ~Z63_GATE_BIT_ZH_FONT;
        } else {
            fs->font.autoload_done = 0u;
        }
    }
    atomic_store_explicit(&fs->gate.dirty, 1u, memory_order_release);
    fx_z63_gate_publish_setting(fs, id_code, on ? 1u : 0u);
    return Z63_GATE_OK;
}

int fx_z63_gate_safe_format(FxPortState *s, int toggle) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load(&fs->gate.booted)) return 1;
    if (toggle) (void)fx_z63_gate_set_feature(s, Z63_FEATURE_SAFE_FORMAT,
                                             !fx_z63_gate_get_feature(fs, Z63_FEATURE_SAFE_FORMAT));
    return fx_z63_gate_get_feature(fs, Z63_FEATURE_SAFE_FORMAT);
}

int fx_z63_gate_restore_factory(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return Z63_GATE_ERR_INVALID;
    if (fx_z63_menu2_reset_gates(fs) != Z63_GATE_OK) return Z63_GATE_ERR_STATE;
    if (fx_z63_photo_tools_sdr_revoke) fx_z63_photo_tools_sdr_revoke();
    fs->gate.enabled_mask = Z63_GATE_DEFAULT_MASK;
    fs->gate.failed_rollback_mask = 0u;
    atomic_store_explicit(&fs->gate.dev_mode, 0u, memory_order_release);
    atomic_store_explicit(&fs->gate.master_on, 1u, memory_order_release);
    fs->font.autoload_done = 0u;
    fx_ptp_enable(fx_port_core_ptp(s), 0);
    fx_linux_revoke();
    atomic_store_explicit(&fs->gate.dirty, 1u, memory_order_release);
    fs->gate.last_result = Z63_GATE_OK;
    return Z63_GATE_OK;
}

FxResult fx_z63_gate_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b; (void)token;
    if (op == FX_RESOURCE_ATTACH) { *cookie = 1u; return FX_OK; }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) { *cookie = 0u; return FX_OK; }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie) return FX_STATE;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return FX_STATE;
    uint32_t cmd = (uint32_t)q->arg[2];
    if (fx_z63_portable_owner(&fs->menu2, owner) && cmd != FX_Z63_GATE_GET && cmd != FX_Z63_GATE_LOOKUP)
        return FX_INTERRUPTED;
    if (cmd == FX_Z63_GATE_GET && q->bytes == sizeof(FxZ63GateRequest)) {
        FxZ63GateRequest req; memcpy(&req, q->data, sizeof(req));
        int master = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
        a->value[0] = req.id_code == Z63_FEATURE_SAFE_FORMAT
            ? (uint64_t)fx_z63_gate_safe_format(s, 0) : (uint64_t)(master && fx_z63_gate_get_feature(fs, req.id_code));
        a->value[1] = (uint64_t)master;
        return FX_OK;
    }
    if (cmd == FX_Z63_GATE_SET && q->bytes == sizeof(FxZ63GateRequest)) {
        FxZ63GateRequest req; memcpy(&req, q->data, sizeof(req));
        if (req.value > 1u) return FX_ARGUMENT;
        int rc = fx_z63_gate_set_feature(s, req.id_code, req.value != 0u);
        return rc == Z63_GATE_OK ? FX_OK : (rc == Z63_GATE_ERR_GATED ? FX_INTERRUPTED : FX_ARGUMENT);
    }
    if (cmd == FX_Z63_GATE_PERSIST && q->bytes == 0u) {
        if (!atomic_load_explicit(&fs->gate.booted, memory_order_acquire)) return FX_STATE;
        return fx_z63_gate_save_to_card(s) == Z63_GATE_OK ? FX_OK : FX_IO;
    }
    if (cmd == FX_Z63_GATE_RESTORE_FACTORY && q->bytes == 0u)
        return fx_z63_gate_restore_factory(s) == Z63_GATE_OK ? FX_OK : FX_STATE;
    if (cmd == FX_Z63_GATE_EVENT_POLL && q->bytes == 0u) {
        FxZ63GateEvent ev;
        if (!gate_take_event(fs, &ev)) return FX_EMPTY;
        memcpy(a->data, &ev, sizeof(ev)); a->bytes = (uint32_t)sizeof(ev);
        return FX_OK;
    }
    if (cmd == FX_Z63_GATE_LOOKUP && q->bytes == FX_Z63_MENU2_ID_BYTES) {
        char id[FX_Z63_MENU2_ID_BYTES]; memcpy(id, q->data, sizeof(id)); id[sizeof(id) - 1u] = '\0';
        uint32_t code = fx_z63_gate_lookup_code(fs, id);
        if (!code) return FX_EMPTY;
        a->value[0] = code; return FX_OK;
    }
    return FX_ARGUMENT;
}
