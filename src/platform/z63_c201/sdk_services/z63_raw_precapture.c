/* Firmware-facing RAW pre-capture hooks and z63.raw.precapture service. */
#include "../fenestra_gate.h"
#include "../port.h"
#include "../raw_precapture.h"

enum {
    FX_Z63_PC_C15 = 6u,
    FX_Z63_PC_C30 = 3u,
    FX_Z63_PC_C60 = 5u,
    FX_Z63_PC_C120 = 4u,
    FX_Z63_PC_TYPE_RAWJPEG = 0u,
    FX_Z63_PC_TYPE_RAW = 1u,
    FX_Z63_PC_TYPE_JPEG = 3u,
    FX_Z63_PC_COMP_HE_STAR = 3u,
    FX_Z63_PC_COMP_HE = 4u,
    FX_Z63_PC_FRAME_MODE_RAWJPEG = 0u,
    FX_Z63_PC_FRAME_MODE_RAW = 1u,
    FX_Z63_PC_FRAME_MODE_JPEG = 3u,
};

#define FX_Z63_PC_KEY_EFF_QUALITY 0x2403u
#define FX_Z63_PC_EFF_RAW 3u
#define FX_Z63_PC_EFF_JPEG_BASE 5u
#define FX_Z63_PC_BATCH_SCAN 8u

#define PC_RAM_LO UINT64_C(0xa00000000)
#define PC_RAM_HI UINT64_C(0xa40000000)
#define PC_EXT_LO UINT64_C(0x840000000)
#define PC_EXT_HI UINT64_C(0x900000000)
#define PC_ALIAS UINT64_C(0x400000000)
#define PC_DIMS ((UINT32_C(4040) << 16) | UINT32_C(6064))
#define PC_HE_MAX_BYTES (UINT32_C(6064) * UINT32_C(4040) * UINT32_C(3) / UINT32_C(8))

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
    uint32_t width = dims & 0xffffu, height = dims >> 16;
    if (!width || !height || width > (PC_DIMS & 0xffffu) ||
        height > (PC_DIMS >> 16)) {
        if (reason) *reason = PC_REFUSE_STRIP_DIMS;
        return 0u;
    }
    uint32_t bytes = pc_ld32(strip + PC_E_LEN);
    if (!bytes || bytes > PC_HE_MAX_BYTES) {
        if (reason) *reason = PC_REFUSE_STRIP_LENGTH;
        return 0u;
    }
    uint64_t bound = (uint64_t)width * height * 3u / 8u;
    if (bytes > bound) {
        if (reason) *reason = PC_REFUSE_STRIP_LENGTH;
        return 0u;
    }
    if (!pc_pay_ok(pc_ld64(strip + PC_E_PAY), bytes)) {
        if (reason) *reason = PC_REFUSE_STRIP_PAYLOAD;
        return 0u;
    }
    if (reason) *reason = 0u;
    return bytes;
}

static int pc_ent_ok(uint64_t entry) {
    return entry != 0u && pc_win(entry, UINT64_C(0x2c0));
}

static int pc_y_ok(uint64_t y) {
    return y != 0u && pc_win(y, UINT64_C(PC_Y_PVGA + 0x18));
}

static int pc_control_on(FxZ63PortState *port) {
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_RAW_PRECAPTURE_FEATURE_ID);
}

static int pc_he_release(uint32_t release, uint32_t compression) {
    return (release == FX_Z63_PC_C15 || release == FX_Z63_PC_C30 ||
            release == FX_Z63_PC_C60 || release == FX_Z63_PC_C120) &&
        (compression == FX_Z63_PC_COMP_HE_STAR || compression == FX_Z63_PC_COMP_HE);
}

int fx_z63_pc_combo_enabled(uint32_t release, const volatile uint32_t *shadow) {
    return shadow && (release == FX_Z63_PC_C15 || release == FX_Z63_PC_C30 ||
                      release == FX_Z63_PC_C60 || release == FX_Z63_PC_C120) &&
        pc_control_on(fx_z63_port_state()) &&
        shadow[0x0cu / 4u] == FX_Z63_PC_TYPE_RAWJPEG &&
        pc_he_release(release, shadow[0xdcu / 4u]) &&
        shadow[0x37cu / 4u] <= 2u && shadow[0x3a8u / 4u] <= 1u;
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

int fx_z63_pc_selection(uint32_t release, uint32_t quality,
                        uint32_t compression, uint32_t *frame_mode) {
    uint32_t mode;
    if (!frame_mode || !pc_he_release(release, compression))
        return 0;
    if (quality == FX_Z63_PC_TYPE_RAWJPEG)
        mode = FX_Z63_PC_FRAME_MODE_RAWJPEG;
    else if (quality == FX_Z63_PC_TYPE_RAW)
        mode = FX_Z63_PC_FRAME_MODE_RAW;
    else
        return 0;
    *frame_mode = mode;
    return 1;
}

static uint32_t pc_stock_hsfc(void) {
    uint32_t hdr = fx_z63_raw_setting_get(0x2100u);
    uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    uint32_t raw = fx_z63_raw_setting_get(0x208cu);
    return (hdr == 1u && raw == 0u && (release - FX_Z63_PC_C30) < 4u) ? 1u : 0u;
}

uint32_t fx_z63_pc_hsfc(void) {
    FxZ63PortState *port = fx_z63_port_state();
    if (pc_control_on(port)) {
        uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
        uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
        if (pc_he_release(release, compression))
            return 0u;
    }
    return pc_stock_hsfc();
}

static uint32_t pc_display_quality(void) {
    if (!pc_control_on(fx_z63_port_state()))
        return UINT32_MAX;
    uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    if (!pc_he_release(release, compression))
        return UINT32_MAX;
    uint32_t type = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
    uint32_t tier = fx_z63_raw_setting_get(FX_Z63_PC_KEY_JPEG_TIER);
    if (tier > 2u)
        return UINT32_MAX;
    if (type == FX_Z63_PC_TYPE_RAW)
        return FX_Z63_PC_EFF_RAW;
    if (type == FX_Z63_PC_TYPE_JPEG)
        return FX_Z63_PC_EFF_JPEG_BASE + tier;
    if (type == FX_Z63_PC_TYPE_RAWJPEG)
        return tier;
    return UINT32_MAX;
}

uint32_t fx_z63_pc_quality_read(uint32_t key) {
    uint32_t stock = fx_z63_pc_stock_setting_get(key);
    if (key != FX_Z63_PC_KEY_EFF_QUALITY)
        return stock;
    uint32_t display = pc_display_quality();
    return display == UINT32_MAX ? stock : display;
}

int32_t fx_z63_pc_quality_batch(const uint32_t *keys, int32_t *values, uint32_t count) {
    int32_t result = fx_z63_pc_stock_batch_get(keys, values, count);
    if (result != 0 || !keys || !values)
        return result;
    uint32_t display = pc_display_quality();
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
    if (!pc_control_on(port))
        return 0;
    uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    uint32_t quality = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
    uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    if (!fx_z63_pc_selection(release, quality, compression, mode))
        return 0;
    uint32_t reason = 0u;
    if (pc_frame(req, ids, q, &reason) != 0u)
        return 1;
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
            }
            uint32_t expected = mode;
            (void)__atomic_compare_exchange_n(mode_slot, &expected,
                                              FX_Z63_PC_FRAME_MODE_JPEG, 0,
                                              __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            return result;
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

FxResult z63_svc_raw_precapture_status(FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;
    uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    uint32_t quality = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
    uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    uint32_t frame_mode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    if (!fx_z63_pc_selection(release, quality, compression, &frame_mode))
        frame_mode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    const FxZ63PcRing *ring = &port->precapture;
    status->allowed = fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_RAW_PRECAPTURE_FEATURE_ID)
        ? 1u : 0u;
    status->release = release;
    status->quality = quality;
    status->compression = compression;
    status->frame_mode = frame_mode;
    status->hsfc = fx_z63_pc_hsfc();
    status->ring_used = ring->used;
    status->ring_rejected = ring->rejected;
    status->admitted = ring->admitted;
    status->kept = ring->kept;
    status->published = ring->published;
    status->refused = ring->refused;
    status->last_refused = ring->last_refused;
    return FX_OK;
}
