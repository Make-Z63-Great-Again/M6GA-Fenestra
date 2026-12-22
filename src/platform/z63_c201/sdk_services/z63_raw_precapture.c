/* Firmware-facing RAW pre-capture hooks and z63.raw.precapture service. */
#include "../fenestra_gate.h"
#include "../port.h"
#include "../raw_precapture.h"
#include <stdatomic.h>

enum {
    FX_Z63_PC_FRAME_MODE_RAWJPEG = 0u,
    FX_Z63_PC_FRAME_MODE_RAW = 1u,
    FX_Z63_PC_FRAME_MODE_JPEG = 3u,
};

#define FX_Z63_PC_KEY_EFF_QUALITY 0x2403u
#define FX_Z63_PC_BATCH_SCAN 8u

#define PC_RAM_LO UINT64_C(0xa00000000)
#define PC_RAM_HI UINT64_C(0xa40000000)
#define PC_EXT_LO UINT64_C(0x840000000)
#define PC_EXT_HI UINT64_C(0x900000000)
#define PC_ALIAS UINT64_C(0x400000000)
#define PC_DIMS ((UINT32_C(4040) << 16) | UINT32_C(6064))
/* Hardware-verified StripByteCounts for 6064x4040 pre-capture HE/HE* NEFs
 * (_DSC3232-3258.NEF). Do not gate 6064x4040 on strip+0x48. */
#define PC_HE_BYTES_6064x4040 UINT32_C(9186816)

#define PC_F_IDS 0x14u
#define PC_F_Y 0x620u
#define PC_F_E 0x6c0u
#define PC_F_M 0x710u
#define PC_M_SEQ 0x120u
#define PC_M_MODE 0x294u
#define PC_M_Q 0x26cu
#define PC_M_WRITE 0x2498u
#define PC_E_BLK 0x30u
#define PC_E_PAY 0x40u
#define PC_Y_DESC 0x58u
#define PC_Y_JPEG 0x38u
#define PC_Y_JFHD 0xa0u
#define PC_Y_JVGA 0xc0u
#define PC_Y_PFULL 0x100u
#define PC_Y_PFHD 0x120u
#define PC_Y_PVGA 0x140u
#define PC_ENTRY_WMODE 0x2b8u
#define PC_PREVIEW_TYPE 1u
#define PC_ID_RAW_NIBBLE 2u
#define PC_FRAME_M_KIND 3u
#define PC_E_LEN 0x48u

extern uint32_t fx_z63_raw_setting_get(uint32_t key);
extern uint32_t fx_z63_pc_stock_setting_get(uint32_t key);
extern int32_t fx_z63_pc_stock_batch_get(const uint32_t *keys, int32_t *values, uint32_t count);
extern uint64_t fx_z63_pc_stock_mark(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_pc_stock_free(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_pc_stock_now(uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_pc_stock_fill(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);

typedef struct {
    _Atomic uint32_t valid, control_on, hdr_mode, raw_lossless, release;
    _Atomic uint32_t quality, compression, jpeg_tier, star;
    _Atomic uint32_t hsfc_result, combo_enabled, display_valid, display_quality;
    _Atomic uint32_t selected, selected_mode, status_hsfc, status_frame_mode;
} RawPlanState;
static RawPlanState s_plan;
static _Atomic uint32_t s_pc_mark_calls;
static _Atomic uint32_t s_pc_admit_calls;
static _Atomic uint32_t s_pc_admit_fail_why;
static _Atomic uint32_t s_pc_last_rel, s_pc_last_qual, s_pc_last_comp;
static _Atomic uint32_t s_pc_mode_not_jpeg, s_pc_mark_no_raw;
static _Atomic uint32_t s_pc_plan_clear_count, s_pc_plan_clear_why;
static _Atomic uint32_t s_pc_strip_logged;
static _Atomic uint32_t s_pc_strip_dims, s_pc_strip_raw48;
static _Atomic uint32_t s_pc_strip_pay_lo, s_pc_strip_pay_hi;

static void pc_note_strip(uint32_t dims, uint32_t raw48, uint64_t pay, int refused) {
    if (refused || !atomic_exchange_explicit(&s_pc_strip_logged, 1u, memory_order_acq_rel)) {
        atomic_store_explicit(&s_pc_strip_dims, dims, memory_order_relaxed);
        atomic_store_explicit(&s_pc_strip_raw48, raw48, memory_order_relaxed);
        atomic_store_explicit(&s_pc_strip_pay_lo, (uint32_t)pay, memory_order_relaxed);
        atomic_store_explicit(&s_pc_strip_pay_hi, (uint32_t)(pay >> 32), memory_order_relaxed);
    }
}

enum {
    PC_ADMIT_FAIL_NONE = 0u,
    PC_ADMIT_FAIL_PLAN_INVALID = 1u,
    PC_ADMIT_FAIL_CONTROL_OFF = 2u,
    PC_ADMIT_FAIL_NOT_HE_RELEASE = 3u,
    PC_ADMIT_FAIL_QUALITY = 4u,
    PC_ADMIT_FAIL_FRAME = 5u,
};

void fx_z63_pc_note_clear(uint32_t why) {
    atomic_fetch_add_explicit(&s_pc_plan_clear_count, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_pc_plan_clear_why, why, memory_order_release);
}

static uint32_t plan_word(const _Atomic uint32_t *word) {
    return atomic_load_explicit(word, memory_order_acquire);
}

#if !defined(__aarch64__)
extern int fx_test_z63_pc_window(uint64_t address, uint64_t bytes, uint32_t mode);
static int pc_test_window(uint64_t address, uint64_t bytes, uint32_t mode) {
    return fx_test_z63_pc_window(address, bytes, mode);
}
#endif

static inline uint32_t pc_ld32(uint64_t address) {
    return *(const volatile uint32_t *)(uintptr_t)address;
}

static inline uint64_t pc_ld64(uint64_t address) {
    return *(const volatile uint64_t *)(uintptr_t)address;
}

static inline void pc_st32(uint64_t address, uint32_t value) {
    *(volatile uint32_t *)(uintptr_t)address = value;
}

static inline void pc_st64(uint64_t address, uint64_t value) {
    *(volatile uint64_t *)(uintptr_t)address = value;
}

static inline void pc_barrier(void) {
#if defined(__aarch64__)
    __asm__ volatile("dmb ish" ::: "memory");
#endif
}

#if defined(__aarch64__)
static int pc_in(uint64_t address, uint64_t bytes, uint64_t lo, uint64_t hi) {
    return bytes != 0u && address >= lo && address <= hi && bytes <= hi - address;
}
#endif

static int pc_ram_block(uint64_t address, uint64_t bytes) {
    if (!address || (address & 7u) != 0u)
        return 0;
#if defined(__aarch64__)
    return pc_in(address, bytes, PC_RAM_LO, PC_RAM_HI);
#else
    return pc_test_window(address, bytes, 0u);
#endif
}

static int pc_win(uint64_t address, uint64_t bytes) {
    if (!address || (address & 7u) != 0u)
        return 0;
#if defined(__aarch64__)
    return pc_in(address, bytes, PC_RAM_LO, PC_RAM_HI) ||
           pc_in(address, bytes, PC_EXT_LO, PC_EXT_HI) ||
           pc_in(address, bytes, PC_EXT_LO + PC_ALIAS, PC_EXT_HI + PC_ALIAS);
#else
    return pc_test_window(address, bytes, 2u);
#endif
}

static int pc_pay_ok(uint64_t address, uint32_t bytes) {
    if (!address || (address & UINT64_C(0x1ff)) != 0u)
        return 0;
#if defined(__aarch64__)
    return pc_in(address, bytes, PC_RAM_LO, PC_RAM_HI) ||
           pc_in(address, bytes, PC_EXT_LO, PC_EXT_HI);
#else
    return pc_test_window(address, bytes, 1u);
#endif
}

static int pc_buf_ok(uint64_t address, uint32_t bytes) {
    if (!address || (address & UINT64_C(0x1ff)) != 0u || !bytes)
        return 0;
#if defined(__aarch64__)
    return pc_in(address, bytes, PC_RAM_LO, PC_RAM_HI) ||
           pc_in(address, bytes, PC_EXT_LO, PC_EXT_HI) ||
           pc_in(address, bytes, PC_EXT_LO + PC_ALIAS, PC_EXT_HI + PC_ALIAS);
#else
    return pc_test_window(address, bytes, 2u);
#endif
}

static int pc_m_ok(uint64_t metadata) {
    return metadata != 0u && pc_win(metadata, UINT64_C(0x2500));
}

enum {
    PC_REFUSE_FRAME = 1u,
    PC_REFUSE_STRIP_ADDRESS,
    PC_REFUSE_STRIP_FORMAT,
    PC_REFUSE_STRIP_DIMS,
    PC_REFUSE_STRIP_LENGTH,
    PC_REFUSE_STRIP_PAYLOAD,
};
static uint32_t pc_strip_ok(uint64_t strip, uint32_t *reason) {
    if (!pc_ram_block(strip, PC_E_LEN + 4u)) {
        if (reason) *reason = PC_REFUSE_STRIP_ADDRESS;
        return 0u;
    }
    if (pc_ld32(strip + PC_E_BLK) != 3u ||
        pc_ld32(strip + PC_E_BLK + 4u) != 5u) {
        if (reason) *reason = PC_REFUSE_STRIP_FORMAT;
        return 0u;
    }
    uint32_t dims = pc_ld32(strip + PC_E_BLK + 8u);
    uint32_t raw48 = pc_ld32(strip + PC_E_LEN);
    uint64_t pay = pc_ld64(strip + PC_E_PAY);
    /* Only 6064x4040 has hardware-confirmed StripByteCounts (9186816). Other
     * geometries (e.g. C60/C120 if cropped) stay fail-closed until verified. */
    if (dims != PC_DIMS) {
        pc_note_strip(dims, raw48, pay, 1);
        if (reason) *reason = PC_REFUSE_STRIP_DIMS;
        return 0u;
    }
    uint32_t bytes = PC_HE_BYTES_6064x4040;
    if (!pc_pay_ok(pay, bytes)) {
        pc_note_strip(dims, raw48, pay, 1);
        if (reason) *reason = PC_REFUSE_STRIP_PAYLOAD;
        return 0u;
    }
    pc_note_strip(dims, raw48, pay, 0);
    if (reason) *reason = 0u;
    return bytes;
}

static int pc_ent_ok(uint64_t entry) {
    return entry != 0u && pc_win(entry, UINT64_C(0x2c0));
}

static int pc_y_ok(uint64_t y) {
    return y != 0u && pc_win(y, UINT64_C(PC_Y_PVGA + 0x18));
}

static int pc_live_control(const FxZ63PortState *port) {
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_RAW_PRECAPTURE_FEATURE_ID);
}

static uint32_t pc_stock_hsfc_values(uint32_t hdr, uint32_t raw,
                                     uint32_t release) {
    return (hdr == 1u && raw == 0u && (release - 3u) < 4u) ? 1u : 0u;
}

static int pc_he_release(uint32_t release, uint32_t compression) {
    return (release - 3u) < 4u && (compression == 3u || compression == 4u);
}

static uint32_t pc_live_display(uint32_t release, uint32_t quality,
                                uint32_t compression, uint32_t jpeg_tier) {
    if (!pc_he_release(release, compression) || jpeg_tier > 2u)
        return UINT32_MAX;
    if (quality == FX_Z63_PC_FRAME_MODE_RAW)
        return 3u;
    if (quality == FX_Z63_PC_FRAME_MODE_JPEG)
        return 5u + jpeg_tier;
    if (quality == FX_Z63_PC_FRAME_MODE_RAWJPEG)
        return jpeg_tier;
    return UINT32_MAX;
}

int fx_z63_pc_combo_enabled(uint32_t release, const volatile uint32_t *shadow) {
    if (!shadow || !plan_word(&s_plan.valid) || !pc_live_control(fx_z63_port_state()))
        return 0;
    const uint32_t quality = shadow[0x0cu / 4u];
    const uint32_t compression = shadow[0xdcu / 4u];
    const uint32_t jpeg_tier = shadow[0x37cu / 4u];
    const uint32_t star = shadow[0x3a8u / 4u];
    return (quality == FX_Z63_PC_FRAME_MODE_RAWJPEG ||
            quality == FX_Z63_PC_FRAME_MODE_RAW) &&
        pc_he_release(release, compression) &&
        jpeg_tier <= 2u && star <= 1u;
}

FxZ63PcRing *fx_z63_pc_ring(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port ? &port->precapture : NULL;
}

FxZ63PcRingResult fx_z63_pc_ring_pin(FxZ63PcRing *ring,
                                     uintptr_t strip, uint64_t tag) {
    uint32_t i;
    if (!ring || !strip) return FX_Z63_PC_RING_INVALID;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        if (ring->pins[i].strip == strip) return FX_Z63_PC_RING_DUPLICATE;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == 0u) {
            ring->pins[i].strip = strip;
            ring->pins[i].tag = tag;
            ++ring->used;
            return FX_Z63_PC_RING_OK;
        }
    }
    ++ring->rejected;
    return FX_Z63_PC_RING_FULL;
}

uintptr_t fx_z63_pc_ring_unpin(FxZ63PcRing *ring, uintptr_t strip) {
    uint32_t i;
    if (!ring || !strip) return 0u;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip) {
            ring->pins[i].strip = 0u;
            ring->pins[i].tag = 0u;
            --ring->used;
            return strip;
        }
    }
    return 0u;
}

int fx_z63_pc_ring_holds(const FxZ63PcRing *ring, uintptr_t strip) {
    uint32_t i;
    if (!ring || !strip) return 0;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        if (ring->pins[i].strip == strip) return 1;
    return 0;
}

uint32_t fx_z63_pc_hsfc(void) {
    FxZ63PortState *port = fx_z63_port_state();
    const uint32_t hdr = fx_z63_raw_setting_get(0x2100u);
    const uint32_t raw = fx_z63_raw_setting_get(0x208cu);
    const uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    const uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    const uint32_t stock = pc_stock_hsfc_values(hdr, raw, release);
    if (!plan_word(&s_plan.valid) || !pc_live_control(port))
        return stock;
    return pc_he_release(release, compression) ? 0u : stock;
}

static uint32_t pc_plan_display(FxZ63PortState *port) {
    if (!plan_word(&s_plan.valid) || !pc_live_control(port))
        return UINT32_MAX;
    return pc_live_display(fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE),
                           fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY),
                           fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION),
                           fx_z63_raw_setting_get(FX_Z63_PC_KEY_JPEG_TIER));
}

uint32_t fx_z63_pc_quality_read(uint32_t key) {
    uint32_t stock = fx_z63_pc_stock_setting_get(key);
    if (key != FX_Z63_PC_KEY_EFF_QUALITY)
        return stock;
    uint32_t display = pc_plan_display(fx_z63_port_state());
    return display == UINT32_MAX ? stock : display;
}

int32_t fx_z63_pc_quality_batch(const uint32_t *keys, int32_t *values, uint32_t count) {
    int32_t result = fx_z63_pc_stock_batch_get(keys, values, count);
    if (result != 0 || !keys || !values)
        return result;
    uint32_t display = pc_plan_display(fx_z63_port_state());
    if (display == UINT32_MAX)
        return result;
    uint32_t limit = count < FX_Z63_PC_BATCH_SCAN ? count : FX_Z63_PC_BATCH_SCAN;
    for (uint32_t i = 0u; i < limit; ++i) {
        if (keys[i] != FX_Z63_PC_KEY_EFF_QUALITY)
            continue;
        values[i] = (int32_t)display;
        break;
    }
    return result;
}

static int pc_has_raw(uint64_t frame) {
    uint32_t groups = pc_ld32(frame + PC_F_IDS);
    if (!groups || groups > 4u)
        return 0;
    for (uint32_t i = 0u; i < groups; ++i) {
        uint64_t group = frame + PC_F_IDS + 4u + 12u * i;
        uint32_t count = pc_ld32(group);
        if (count > 2u)
            return 0;
        for (uint32_t k = 0u; k < count; ++k) {
            if ((pc_ld32(group + 4u + 4u * k) & 0x0fu) == PC_ID_RAW_NIBBLE)
                return 1;
        }
    }
    return 0;
}

static uint64_t pc_marked(uint64_t frame) {
    if (!pc_ram_block(frame, 0x720u))
        return 0u;
    uint64_t metadata = pc_ld64(frame + PC_F_M);
    if (!pc_m_ok(metadata) || pc_ld32(metadata) != PC_FRAME_M_KIND ||
        pc_ld32(metadata + PC_M_MODE) != FX_Z63_PC_FRAME_MODE_JPEG ||
        pc_ld32(metadata + PC_M_WRITE) != 0u)
        return 0u;
    return pc_has_raw(frame) ? metadata : 0u;
}

static uint64_t pc_frame(uint64_t req, uint64_t ids, uint64_t q, uint32_t *reason) {
    uint64_t metadata = pc_ld64(req + 0x18u);
    uint64_t frame = ids - PC_F_IDS;
    if (!pc_m_ok(metadata) || !pc_ram_block(frame, 0x720u) ||
        pc_ld64(req + 0x20u) != metadata + PC_M_Q || q != frame + 0x38u ||
        pc_ld64(frame + PC_F_M) != metadata ||
        pc_ld32(metadata) != PC_FRAME_M_KIND ||
        pc_ld32(metadata + PC_M_MODE) != FX_Z63_PC_FRAME_MODE_JPEG ||
        pc_ld32(metadata + PC_M_WRITE) != 0u) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    if (!pc_strip_ok(pc_ld64(frame + PC_F_E), reason))
        return 0u;
    uint32_t sequence = pc_ld32(req + 0x30u);
    if (!sequence || sequence != pc_ld32(metadata + PC_M_SEQ)) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    return frame;
}

static int pc_admit(FxZ63PortState *port, uint64_t req, uint64_t ids,
                    uint64_t q, uint32_t *mode) {
    atomic_fetch_add_explicit(&s_pc_admit_calls, 1u, memory_order_relaxed);
    const uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    const uint32_t quality = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
    const uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    atomic_store_explicit(&s_pc_last_rel, release, memory_order_relaxed);
    atomic_store_explicit(&s_pc_last_qual, quality, memory_order_relaxed);
    atomic_store_explicit(&s_pc_last_comp, compression, memory_order_relaxed);
    if (!plan_word(&s_plan.valid)) {
        atomic_store_explicit(&s_pc_admit_fail_why, PC_ADMIT_FAIL_PLAN_INVALID, memory_order_release);
        return 0;
    }
    if (!pc_live_control(port)) {
        atomic_store_explicit(&s_pc_admit_fail_why, PC_ADMIT_FAIL_CONTROL_OFF, memory_order_release);
        return 0;
    }
    if (!pc_he_release(release, compression)) {
        atomic_store_explicit(&s_pc_admit_fail_why, PC_ADMIT_FAIL_NOT_HE_RELEASE, memory_order_release);
        return 0;
    }
    if (quality == FX_Z63_PC_FRAME_MODE_RAWJPEG)
        *mode = FX_Z63_PC_FRAME_MODE_RAWJPEG;
    else if (quality == FX_Z63_PC_FRAME_MODE_RAW)
        *mode = FX_Z63_PC_FRAME_MODE_RAW;
    else {
        atomic_store_explicit(&s_pc_admit_fail_why, PC_ADMIT_FAIL_QUALITY, memory_order_release);
        return 0;
    }
    uint32_t reason = 0u;
    if (pc_frame(req, ids, q, &reason) != 0u) {
        atomic_store_explicit(&s_pc_admit_fail_why, PC_ADMIT_FAIL_NONE, memory_order_release);
        return 1;
    }
    atomic_store_explicit(&s_pc_admit_fail_why, PC_ADMIT_FAIL_FRAME, memory_order_release);
    FxZ63PcRing *ring = fx_z63_pc_ring();
    if (ring) {
        if (ring->refused != UINT32_MAX)
            ++ring->refused;
        ring->last_refused = reason;
    }
    return 0;
}

uint64_t fx_z63_pc_mark(uint64_t req, uint64_t ids, uint64_t q,
                        uint64_t a3, uint64_t a4, uint64_t a5,
                        uint64_t a6, uint64_t a7) {
    atomic_fetch_add_explicit(&s_pc_mark_calls, 1u, memory_order_relaxed);
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t mode = FX_Z63_PC_FRAME_MODE_RAWJPEG;
    if (pc_admit(port, req, ids, q, &mode)) {
        uint64_t metadata = pc_ld64(req + 0x18u);
        uint32_t *mode_slot = (uint32_t *)(uintptr_t)(metadata + PC_M_MODE);
        if (__atomic_load_n(mode_slot, __ATOMIC_ACQUIRE) == FX_Z63_PC_FRAME_MODE_JPEG) {
            __atomic_store_n(mode_slot, mode, __ATOMIC_RELEASE);
            uint64_t result = fx_z63_pc_stock_mark(req, ids, q, a3, a4, a5, a6, a7);
            uint64_t frame = ids - PC_F_IDS;
            if (pc_ram_block(frame, 0x720u) && pc_has_raw(frame)) {
                FxZ63PcRing *ring = fx_z63_pc_ring();
                if (ring && ring->admitted != UINT32_MAX)
                    ++ring->admitted;
            } else {
                atomic_fetch_add_explicit(&s_pc_mark_no_raw, 1u, memory_order_relaxed);
            }
            uint32_t expected = mode;
            (void)__atomic_compare_exchange_n(mode_slot, &expected,
                                              FX_Z63_PC_FRAME_MODE_JPEG, 0,
                                              __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            return result;
        } else {
            atomic_fetch_add_explicit(&s_pc_mode_not_jpeg, 1u, memory_order_relaxed);
        }
    }
    return fx_z63_pc_stock_mark(req, ids, q, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_pc_keep(uint64_t strip, uint64_t frame, uint64_t slot) {
    if (strip && slot && pc_marked(frame) && pc_ld64(frame + PC_F_E) == strip) {
        FxZ63PcRing *ring = fx_z63_pc_ring();
        FxZ63PcRingResult pinned = ring
            ? fx_z63_pc_ring_pin(ring, (uintptr_t)strip, pc_ld64(frame + PC_F_M))
            : FX_Z63_PC_RING_FULL;
        if (pinned == FX_Z63_PC_RING_OK || pinned == FX_Z63_PC_RING_DUPLICATE) {
            if (ring->kept != UINT32_MAX)
                ++ring->kept;
            pc_st64(slot, strip);
            pc_barrier();
            return 0u;
        }
    }
    return fx_z63_pc_stock_free(strip, frame, slot, 0u, 0u, 0u, 0u, 0u);
}

uint64_t fx_z63_pc_restore(uint64_t slot, uint64_t frame) {
    uint64_t strip = slot ? pc_ld64(slot) : 0u;
    if (strip && pc_marked(frame) && pc_ld64(frame + PC_F_E) == 0u) {
        pc_st64(frame + PC_F_E, strip);
        pc_barrier();
    }
    return fx_z63_pc_stock_now(slot, frame, 0u, 0u, 0u, 0u, 0u, 0u);
}

static int pc_preview(uint64_t y, uint32_t source, uint32_t dest) {
    uint64_t ys = y + source;
    uint64_t yd = y + dest;
    if (pc_ld64(yd - 8u) || pc_ld64(yd) || pc_ld64(yd + 8u) ||
        pc_ld64(yd + 0x10u))
        return 0;
    uint32_t dims = pc_ld32(ys + 4u);
    uint32_t length = pc_ld32(ys + 0x10u);
    uint32_t capacity = pc_ld32(ys - 8u);
    uint64_t address = pc_ld64(ys + 8u);
    if (pc_ld32(ys) != PC_PREVIEW_TYPE || !(dims & 0xffffu) || !(dims >> 16) ||
        !length || length > capacity || !pc_buf_ok(address, capacity))
        return 0;
    pc_st64(yd, pc_ld64(ys));
    pc_st32(yd - 8u, capacity);
    pc_st32(yd + 0x10u, length);
    pc_barrier();
    pc_st64(yd + 8u, address);
    return 1;
}

static void pc_fill(uint64_t frame, uint64_t y, uint64_t entry) {
    if (pc_ld32(entry + PC_ENTRY_WMODE) != 1u ||
        pc_ld64(entry) != y + PC_Y_DESC)
        return;
    if (!pc_y_ok(y) || pc_ld64(frame + PC_F_Y) != y)
        return;
    if (!pc_marked(frame))
        return;
    uint64_t desc = y + PC_Y_DESC;
    if (pc_ld64(desc) || pc_ld64(desc + 8u) || pc_ld64(desc + 0x10u) ||
        pc_ld64(desc + 0x18u))
        return;
    uint64_t strip = pc_ld64(frame + PC_F_E);
    uint32_t bytes = pc_strip_ok(strip, NULL);
    if (!bytes)
        return;
    FxZ63PcRing *ring = fx_z63_pc_ring();
    if (!ring || !fx_z63_pc_ring_holds(ring, (uintptr_t)strip))
        return;
    pc_st64(desc, pc_ld64(strip + PC_E_BLK));
    pc_st64(desc + 8u, pc_ld64(strip + PC_E_BLK + 8u));
    pc_st64(desc + 0x18u, bytes);
    pc_barrier();
    pc_st64(desc + 0x10u, pc_ld64(strip + PC_E_PAY));
    pc_barrier();
    if (ring->published != UINT32_MAX)
        ++ring->published;
    if (pc_ld64(entry + 0x20u) != y + PC_Y_PFULL ||
        pc_ld64(entry + 8u) != y + PC_Y_PFHD ||
        pc_ld64(entry + 0x10u) != y + PC_Y_PVGA)
        return;
    (void)pc_preview(y, PC_Y_JPEG, PC_Y_PFULL);
    (void)pc_preview(y, PC_Y_JFHD, PC_Y_PFHD);
    (void)pc_preview(y, PC_Y_JVGA, PC_Y_PVGA);
    pc_barrier();
    (void)fx_z63_pc_ring_unpin(fx_z63_pc_ring(), (uintptr_t)strip);
}

uint64_t fx_z63_pc_fill(uint64_t kind, uint64_t frame, uint64_t y,
                        uint64_t a3, uint64_t a4, uint64_t entry,
                        uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_pc_stock_fill(kind, frame, y, a3, a4, entry, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (port && pc_ent_ok(entry) && pc_ram_block(frame, 0x720u))
        pc_fill(frame, y, entry);
    return result;
}

FxResult z63_svc_raw_precapture_snapshot(
    FxZ63PortState *port, FxZ63RawPrecaptureInputs *inputs)
{
    if (!port || !inputs)
        return FX_ARGUMENT;
    inputs->control_on = pc_live_control(port) ? 1u : 0u;
    inputs->hdr_mode = fx_z63_raw_setting_get(0x2100u);
    inputs->raw_lossless = fx_z63_raw_setting_get(0x208cu);
    inputs->release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    inputs->quality = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
    inputs->compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    inputs->jpeg_tier = fx_z63_raw_setting_get(FX_Z63_PC_KEY_JPEG_TIER);
    inputs->star = fx_z63_raw_setting_get(0x06000504u);
    return FX_OK;
}

FxResult z63_svc_raw_precapture_configure(
    FxZ63PortState *port, const FxZ63RawPrecapturePlan *plan)
{
    if (!port || !plan || plan->reserved ||
        plan->valid > 1u || plan->control_on > 1u ||
        plan->combo_enabled > 1u || plan->display_valid > 1u ||
        plan->selected > 1u ||
        (plan->selected_mode != FX_Z63_RAW_PRECAPTURE_FRAME_RAW &&
         plan->selected_mode != FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG &&
         plan->selected_mode != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG))
        return FX_ARGUMENT;
    atomic_store_explicit(&s_plan.control_on, plan->control_on, memory_order_release);
    atomic_store_explicit(&s_plan.hdr_mode, plan->hdr_mode, memory_order_release);
    atomic_store_explicit(&s_plan.raw_lossless, plan->raw_lossless, memory_order_release);
    atomic_store_explicit(&s_plan.release, plan->release, memory_order_release);
    atomic_store_explicit(&s_plan.quality, plan->quality, memory_order_release);
    atomic_store_explicit(&s_plan.compression, plan->compression, memory_order_release);
    atomic_store_explicit(&s_plan.jpeg_tier, plan->jpeg_tier, memory_order_release);
    atomic_store_explicit(&s_plan.star, plan->star, memory_order_release);
    atomic_store_explicit(&s_plan.hsfc_result, plan->hsfc_result, memory_order_release);
    atomic_store_explicit(&s_plan.combo_enabled, plan->combo_enabled, memory_order_release);
    atomic_store_explicit(&s_plan.display_valid, plan->display_valid, memory_order_release);
    atomic_store_explicit(&s_plan.display_quality, plan->display_quality, memory_order_release);
    atomic_store_explicit(&s_plan.selected, plan->selected, memory_order_release);
    atomic_store_explicit(&s_plan.selected_mode, plan->selected_mode, memory_order_release);
    atomic_store_explicit(&s_plan.status_hsfc, plan->status_hsfc, memory_order_release);
    atomic_store_explicit(&s_plan.status_frame_mode, plan->status_frame_mode,
                          memory_order_release);
    if (!plan->valid && plan_word(&s_plan.valid))
        fx_z63_pc_note_clear(3u);
    atomic_store_explicit(&s_plan.valid, plan->valid, memory_order_release);
    return FX_OK;
}

FxResult z63_svc_raw_precapture_clear(FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    if (plan_word(&s_plan.valid))
        fx_z63_pc_note_clear(1u);
    atomic_store_explicit(&s_plan.valid, 0u, memory_order_release);
    return FX_OK;
}

FxResult z63_svc_raw_precapture_status(FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;
    FxZ63RawPrecaptureInputs in;
    const FxResult snap = z63_svc_raw_precapture_snapshot(port, &in);
    if (snap != FX_OK)
        return snap;
    const uint32_t stock_hsfc = pc_stock_hsfc_values(in.hdr_mode, in.raw_lossless, in.release);
    const int active = plan_word(&s_plan.valid) && in.control_on;
    const uint32_t hsfc = (active && pc_he_release(in.release, in.compression))
        ? 0u : stock_hsfc;
    uint32_t selected_mode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    if (active && pc_he_release(in.release, in.compression) &&
        (in.quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG ||
         in.quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW))
        selected_mode = in.quality;
    const FxZ63PcRing *ring = &port->precapture;
    status->allowed = in.control_on;
    status->release = in.release;
    status->quality = in.quality;
    status->compression = in.compression;
    status->frame_mode = hsfc ? FX_Z63_RAW_PRECAPTURE_FRAME_JPEG : selected_mode;
    status->hsfc = hsfc;
    status->ring_used = ring->used;
    status->ring_rejected = ring->rejected;
    status->admitted = ring->admitted;
    status->kept = ring->kept;
    status->published = ring->published;
    status->refused = ring->refused;
    status->last_refused = ring->last_refused;
    return FX_OK;
}

void fx_z63_pc_diag(const FxZ63PortState *port, uint32_t *plan_valid,
                    uint32_t *frame_mode, uint32_t *mark_calls) {
    const uint32_t pv = plan_word(&s_plan.valid) ? 1u : 0u;
    uint32_t fm = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    if (pv && pc_live_control(port)) {
        const uint32_t rel = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
        const uint32_t q = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
        const uint32_t comp = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
        if (pc_he_release(rel, comp) &&
            (q == FX_Z63_PC_FRAME_MODE_RAWJPEG || q == FX_Z63_PC_FRAME_MODE_RAW))
            fm = q;
    }
    if (plan_valid) *plan_valid = pv;
    if (frame_mode) *frame_mode = fm;
    if (mark_calls) *mark_calls = atomic_load_explicit(&s_pc_mark_calls, memory_order_relaxed);
}

void fx_z63_pc_diag_ex(uint32_t out[9]) {
    if (!out) return;
    out[0] = atomic_load_explicit(&s_pc_admit_calls, memory_order_relaxed);
    out[1] = atomic_load_explicit(&s_pc_admit_fail_why, memory_order_acquire);
    out[2] = atomic_load_explicit(&s_pc_last_rel, memory_order_relaxed);
    out[3] = atomic_load_explicit(&s_pc_last_qual, memory_order_relaxed);
    out[4] = atomic_load_explicit(&s_pc_last_comp, memory_order_relaxed);
    out[5] = atomic_load_explicit(&s_pc_mode_not_jpeg, memory_order_relaxed);
    out[6] = atomic_load_explicit(&s_pc_mark_no_raw, memory_order_relaxed);
    out[7] = atomic_load_explicit(&s_pc_plan_clear_count, memory_order_relaxed);
    out[8] = atomic_load_explicit(&s_pc_plan_clear_why, memory_order_acquire);
}

void fx_z63_pc_strip_diag(uint32_t out[4]) {
    if (!out) return;
    out[0] = atomic_load_explicit(&s_pc_strip_dims, memory_order_relaxed);
    out[1] = atomic_load_explicit(&s_pc_strip_raw48, memory_order_relaxed);
    out[2] = atomic_load_explicit(&s_pc_strip_pay_lo, memory_order_relaxed);
    out[3] = atomic_load_explicit(&s_pc_strip_pay_hi, memory_order_relaxed);
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int raw_precap_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    FxResult r = z63_svc_raw_precapture_clear(port);
    if (op == Z63_GATE_OP_ROLLBACK && r != FX_OK)
        return -1;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(raw_precapture, {
    .id_code = Z63_FEATURE_RAW_PRECAPTURE,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK,
    .control = raw_precap_gate_ctrl,
});
