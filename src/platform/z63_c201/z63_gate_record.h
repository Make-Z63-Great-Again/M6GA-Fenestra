#ifndef FX_Z63_GATE_RECORD_H
#define FX_Z63_GATE_RECORD_H

#include "z63_menu_registry.h"
#include "fenestra_memory.h"
#if defined(FX_FREESTANDING) && !defined(FX_RAM_TINY)
#include "fenestra_card_payload.h"
#endif

typedef struct {
    char magic[8];
    uint32_t master_on, enabled_mask, enabled_mask_high, crc32;
} Z63GateRecV4;

typedef struct {
    char magic[8];
    uint32_t master_on, enabled_mask, crc32;
} Z63GateRecV2;

typedef struct {
    char magic[8];
    uint32_t master_on, crc32;
} Z63GateRecV1;

static inline uint32_t gate_crc32(const void *data, uint32_t bytes) {
#if defined(FX_FREESTANDING) && !defined(FX_RAM_TINY)
    return ~fx_card_payload_crc32_step(UINT32_C(0xffffffff), (const uint8_t *)data, bytes);
#else
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (uint32_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
#endif
}

/* FXGT7 keeps the first 20 bytes of FXGT6, ten zero-padded (stem, id)
 * grants and a CRC over the entire prefix. No bit from the card selects a new WLM. */
typedef struct {
    uint8_t prefix[20];
    FxZ63PortableKey grants[Z63_PORTABLE_COUNT];
    uint32_t crc32;
} Z63GateRecV7;
_Static_assert(sizeof(Z63GateRecV7) == Z63_GATE_V7_BYTES, "FXGT7 layout");

/* Until catalog validation, saved_valid distinguishes disk grants from a missed shutdown save. */
enum { Z63_GRANTS_SAVED = 1u, Z63_GRANTS_RETRY = 2u };

static inline int decode_grants(const uint8_t *raw, int *master, uint64_t *enabled) {
    Z63GateRecV7 rec;
    memcpy(&rec, raw, sizeof(rec));
    uint32_t on;
    uint64_t mask;
    memcpy(&on, raw + 8u, sizeof(on));
    memcpy(&mask, raw + 12u, sizeof(mask));
    if (memcmp(raw, "FXGT7\0\0", 8u) || on > 1u || (mask & Z63_PORTABLE_MASK) ||
        rec.crc32 != gate_crc32(raw, offsetof(Z63GateRecV7, crc32)) || !rec.grants[0].stem[0])
        return Z63_GATE_ERR_STATE;
    uint32_t i = 0u;
    while (i < Z63_PORTABLE_COUNT && rec.grants[i].stem[0]) {
        if (!portable_key_ok(rec.grants, i)) return Z63_GATE_ERR_STATE;
        ++i;
    }
    for (uint32_t pos = sizeof(rec.prefix) + i * sizeof(FxZ63PortableKey); pos < offsetof(Z63GateRecV7, crc32); ++pos)
        if (raw[pos]) return Z63_GATE_ERR_STATE;
    *master = (int)on;
    *enabled = mask & ~Z63_GATE_VOLATILE_DEV_MASK;
    return Z63_GATE_OK;
}

static inline uint32_t encode_grants(FxZ63FeatureState *fs, int master, uint8_t *raw) {
    FxZ63GateState *gate = &fs->gate;
    /* Catalog installation publishes the mask before consuming the boot grants. */
    uint32_t pending = atomic_load(&gate->saved_valid) & Z63_GRANTS_SAVED;
    uint64_t managed = atomic_load(&gate->catalog_mask);
    uint64_t enabled = (atomic_load(&gate->enabled_mask) & ~managed) | (atomic_load(&gate->next_mask) & managed);
    fx_z63_gate_record_encode(master, enabled, raw);
    uint64_t selected = enabled & managed & Z63_PORTABLE_MASK;
    /* Preserve previously saved opt-ins if a setting is saved before discovery. */
    if (managed & Z63_PORTABLE_MASK) pending = 0u;
    if (!selected && !pending) return Z63_GATE_RECORD_BYTES;
    raw[4] = '7';
    uint8_t *out = raw + offsetof(Z63GateRecV7, grants);
    if (pending) memcpy(out, gate->saved, sizeof(gate->saved));
    else {
        memset(out, 0, sizeof(gate->saved));
        for (uint32_t i = 0; i < Z63_PORTABLE_COUNT; ++i) {
            if (!(selected & (UINT64_C(1) << (Z63_PORTABLE_FIRST + i)))) continue;
            memcpy(out, &fs->menu2.portable[i], sizeof(FxZ63PortableKey));
            out += sizeof(FxZ63PortableKey);
        }
    }
    uint32_t crc = gate_crc32(raw, offsetof(Z63GateRecV7, crc32));
    memcpy(raw + offsetof(Z63GateRecV7, crc32), &crc, sizeof(crc));
    return sizeof(Z63GateRecV7);
}

#endif
