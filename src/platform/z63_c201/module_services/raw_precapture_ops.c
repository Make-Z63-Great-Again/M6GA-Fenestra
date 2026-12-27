/* z63.raw.precapture v1 live frame validation and hook operations. */
#include "raw_precapture_internal.h"

#if !(defined(__aarch64__) && defined(FX_FREESTANDING))
extern int fx_test_z63_pc_window(uint64_t address, uint64_t bytes, uint32_t mode);
static int pc_test_window(uint64_t address, uint64_t bytes, uint32_t mode)
{
    return fx_test_z63_pc_window(address, bytes, mode);
}
#endif

static inline uint32_t pc_ld32(uint64_t address)
{
    return *(const volatile uint32_t *)(uintptr_t)address;
}

static inline uint64_t pc_ld64(uint64_t address)
{
    return *(const volatile uint64_t *)(uintptr_t)address;
}

static inline void pc_st32(uint64_t address, uint32_t value)
{
    *(volatile uint32_t *)(uintptr_t)address = value;
}

static inline void pc_st64(uint64_t address, uint64_t value)
{
    *(volatile uint64_t *)(uintptr_t)address = value;
}

static inline void pc_barrier(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dmb ish" ::: "memory");
#endif
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static int pc_in(uint64_t address, uint64_t bytes, uint64_t lo, uint64_t hi)
{
    return bytes != 0u && address >= lo && address <= hi && bytes <= hi - address;
}
#endif

static int pc_ram_block(uint64_t address, uint64_t bytes)
{
    if (!address || (address & 7u) != 0u)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return pc_in(address, bytes, Z63_PC_RAM_LO, Z63_PC_RAM_HI);
#else
    return pc_test_window(address, bytes, 0u);
#endif
}

static int pc_win(uint64_t address, uint64_t bytes)
{
    if (!address || (address & 7u) != 0u)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return pc_in(address, bytes, Z63_PC_RAM_LO, Z63_PC_RAM_HI) ||
           pc_in(address, bytes, Z63_PC_EXT_LO, Z63_PC_EXT_HI) ||
           pc_in(address, bytes, Z63_PC_EXT_LO + Z63_PC_ALIAS,
                 Z63_PC_EXT_HI + Z63_PC_ALIAS);
#else
    return pc_test_window(address, bytes, 2u);
#endif
}

static int pc_pay_ok(uint64_t address, uint32_t bytes)
{
    if (!address || (address & UINT64_C(0x1ff)) != 0u)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return pc_in(address, bytes, Z63_PC_RAM_LO, Z63_PC_RAM_HI) ||
           pc_in(address, bytes, Z63_PC_EXT_LO, Z63_PC_EXT_HI);
#else
    return pc_test_window(address, bytes, 1u);
#endif
}

static int pc_buf_ok(uint64_t address, uint32_t bytes)
{
    if (!address || (address & UINT64_C(0x1ff)) != 0u || !bytes)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return pc_in(address, bytes, Z63_PC_RAM_LO, Z63_PC_RAM_HI) ||
           pc_in(address, bytes, Z63_PC_EXT_LO, Z63_PC_EXT_HI) ||
           pc_in(address, bytes, Z63_PC_EXT_LO + Z63_PC_ALIAS,
                 Z63_PC_EXT_HI + Z63_PC_ALIAS);
#else
    return pc_test_window(address, bytes, 2u);
#endif
}

static int pc_m_ok(uint64_t metadata)
{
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

static uint32_t pc_strip_ok(uint64_t strip, uint32_t release, uint32_t *reason)
{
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
    uint32_t bytes = PC_HE_BYTES_6064x4040;
    if (dims != PC_DIMS) {
        /* Only C120 crops use the encoded length. Full frames retain the
         * measured count even when the length field is unset. */
        const uint32_t width = dims & 0xffffu, height = dims >> 16;
        if (release != 4u || !width || !height || width > (PC_DIMS & 0xffffu) ||
            height > (PC_DIMS >> 16)) {
            fxi_pc_note_strip(dims, raw48, pay, 1);
            if (reason) *reason = PC_REFUSE_STRIP_DIMS;
            return 0u;
        }
        if (!raw48 || raw48 > width * height * 3u / 8u) {
            fxi_pc_note_strip(dims, raw48, pay, 1);
            if (reason) *reason = PC_REFUSE_STRIP_LENGTH;
            return 0u;
        }
        bytes = raw48;
    }
    if (!pc_pay_ok(pay, bytes)) {
        fxi_pc_note_strip(dims, raw48, pay, 1);
        if (reason) *reason = PC_REFUSE_STRIP_PAYLOAD;
        return 0u;
    }
    fxi_pc_note_strip(dims, raw48, pay, 0);
    if (reason) *reason = 0u;
    return bytes;
}

static int pc_ent_ok(uint64_t entry)
{
    return entry != 0u && pc_win(entry, UINT64_C(0x2c0));
}

static int pc_y_ok(uint64_t y)
{
    return y != 0u && pc_win(y, UINT64_C(PC_Y_PVGA + 0x18));
}

static uint32_t pc_live_display(uint32_t release, uint32_t quality,
                                uint32_t compression, uint32_t jpeg_tier)
{
    if (!fxi_pc_he_release(release, compression) || jpeg_tier > 2u)
        return UINT32_MAX;
    if (quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW)
        return 3u;
    if (quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG)
        return jpeg_tier;
    return UINT32_MAX;
}

int fx_z63_pc_combo_enabled(uint32_t release, const volatile uint32_t *shadow)
{
    if (!shadow || !release || release != fxi_pc_plan_release())
        return 0;
    const uint32_t quality = shadow[0x0cu / 4u];
    const uint32_t compression = shadow[0xdcu / 4u];
    const uint32_t jpeg_tier = shadow[0x37cu / 4u];
    const uint32_t star = shadow[0x3a8u / 4u];
    return (quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG ||
            quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW) &&
        fxi_pc_he_release(release, compression) &&
        jpeg_tier <= 2u && star <= 1u;
}

uint32_t fx_z63_pc_hsfc(void)
{
    const uint32_t release = fxi_pc_hsfc_release();
    if (!release || release != fxi_pc_plan_release())
        return release != 0u;
    const uint32_t compression = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    const uint32_t quality = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY);
    return quality <= FX_Z63_RAW_PRECAPTURE_FRAME_RAW && fxi_pc_he_release(release, compression)
        ? 0u : 1u;
}

static uint32_t pc_plan_display(void)
{
    const uint32_t release = fxi_pc_plan_release();
    if (!release || release != fxi_pc_hsfc_release())
        return UINT32_MAX;
    return pc_live_display(release,
                           fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY),
                           fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_COMPRESSION),
                           fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_JPEG_TIER));
}

uint32_t fx_z63_pc_quality_read(uint32_t key)
{
    uint32_t stock = fx_z63_pc_stock_setting_get(key);
    if (key != FX_Z63_PC_KEY_EFF_QUALITY)
        return stock;
    uint32_t display = pc_plan_display();
    return display == UINT32_MAX ? stock : display;
}

int32_t fx_z63_pc_quality_batch(const uint32_t *keys, int32_t *values, uint32_t count)
{
    int32_t result = fx_z63_pc_stock_batch_get(keys, values, count);
    if (result != 0 || !keys || !values)
        return result;
    uint32_t limit = count < FX_Z63_PC_BATCH_SCAN ? count : FX_Z63_PC_BATCH_SCAN;
    for (uint32_t i = 0u; i < limit; ++i) {
        if (keys[i] != FX_Z63_PC_KEY_EFF_QUALITY)
            continue;
        const uint32_t display = pc_plan_display();
        if (display != UINT32_MAX)
            values[i] = (int32_t)display;
        break;
    }
    return result;
}

static int pc_has_raw(uint64_t frame)
{
    int found = 0;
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
                found = 1;
        }
    }
    return found;
}

static uint64_t pc_marked(uint64_t frame)
{
    if (!pc_ram_block(frame, 0x720u))
        return 0u;
    uint64_t metadata = pc_ld64(frame + PC_F_M);
    if (!pc_m_ok(metadata) || pc_ld32(metadata) != PC_FRAME_M_KIND ||
        pc_ld32(metadata + PC_M_MODE) != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG ||
        pc_ld32(metadata + PC_M_WRITE) != 0u)
        return 0u;
    return pc_has_raw(frame) ? metadata : 0u;
}

static uint64_t pc_frame(uint64_t req, uint64_t ids, uint64_t q, uint32_t release, uint32_t *reason)
{
    if (!pc_win(req, 0x34u) || ids < PC_F_IDS) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    uint64_t metadata = pc_ld64(req + 0x18u);
    uint64_t frame = ids - PC_F_IDS;
    if (!pc_m_ok(metadata) || !pc_ram_block(frame, 0x720u) ||
        pc_ld64(req + 0x20u) != metadata + PC_M_Q || q != frame + 0x38u ||
        pc_ld64(frame + PC_F_M) != metadata ||
        pc_ld32(metadata) != PC_FRAME_M_KIND ||
        pc_ld32(metadata + PC_M_MODE) != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG ||
        pc_ld32(metadata + PC_M_WRITE) != 0u) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    if (!pc_strip_ok(pc_ld64(frame + PC_F_E), release, reason))
        return 0u;
    uint32_t sequence = pc_ld32(req + 0x30u);
    if (!sequence || sequence != pc_ld32(metadata + PC_M_SEQ)) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    return frame;
}

static int pc_admit(uint64_t req, uint64_t ids, uint64_t q, uint32_t *mode)
{
    const uint32_t planned = fxi_pc_plan_release();
    if (!planned || planned != fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RELEASE)) {
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_PLAN_INVALID);
        return 0;
    }
    FxZ63PcRing *ring = fxi_pc_ring_ptr();
    const uint32_t quality = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY);
    const uint32_t compression = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    fxi_pc_note_admit_inputs(planned, quality, compression);
    if (!fxi_pc_stock_hsfc_values(fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_HDR),
            fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RAW_LOSSLESS), planned)) {
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_CONTROL_OFF);
        return 0;
    }
    if (!fxi_pc_he_release(planned, compression)) {
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_NOT_HE_RELEASE);
        return 0;
    }
    if (quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG)
        *mode = FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG;
    else if (quality == FX_Z63_RAW_PRECAPTURE_FRAME_RAW)
        *mode = FX_Z63_RAW_PRECAPTURE_FRAME_RAW;
    else {
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_QUALITY);
        return 0;
    }
    uint32_t reason = 0u;
    if (pc_frame(req, ids, q, planned, &reason) != 0u) {
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_NONE);
        return 1;
    }
    fxi_pc_note_admit_why(PC_ADMIT_FAIL_FRAME);
    if (ring->refused != UINT32_MAX)
        ++ring->refused;
    ring->last_refused = reason;
    return 0;
}

uint64_t fx_z63_pc_mark(uint64_t req, uint64_t ids, uint64_t q,
                        uint64_t a3, uint64_t a4, uint64_t a5,
                        uint64_t a6, uint64_t a7)
{
    FxZ63PcRing *ring = fxi_pc_ring_ptr();
    fxi_pc_note_mark_call();
    uint32_t mode = FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG;
    if (pc_admit(req, ids, q, &mode)) {
        uint64_t metadata = pc_ld64(req + 0x18u);
        uint32_t *mode_slot = (uint32_t *)(uintptr_t)(metadata + PC_M_MODE);
        uint32_t expected = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
        if (__atomic_compare_exchange_n(mode_slot, &expected, mode, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            uint64_t result = fx_z63_pc_stock_mark(req, ids, q, a3, a4, a5, a6, a7);
            uint64_t frame = ids - PC_F_IDS;
            if (pc_ram_block(frame, 0x720u) && pc_has_raw(frame)) {
                if (ring->admitted != UINT32_MAX)
                    ++ring->admitted;
            } else {
                fxi_pc_note_mark_no_raw();
            }
            expected = mode;
            (void)__atomic_compare_exchange_n(mode_slot, &expected,
                                              FX_Z63_RAW_PRECAPTURE_FRAME_JPEG, 0,
                                              __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            return result;
        }
        fxi_pc_note_mode_not_jpeg();
    }
    return fx_z63_pc_stock_mark(req, ids, q, a3, a4, a5, a6, a7);
}

static int pc_owns(const FxZ63PcRing *ring, uint64_t strip, uint64_t metadata)
{
    if (!strip || !metadata) return 0;
    for (uint32_t i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        if (ring->pins[i].strip == strip) return ring->pins[i].tag == metadata;
    return 0;
}

uint64_t fx_z63_pc_keep(uint64_t strip, uint64_t frame, uint64_t slot)
{
    FxZ63PcRing *ring = fxi_pc_ring_ptr();
    const uint32_t release = fxi_pc_plan_release();
    uint64_t metadata = release ? pc_marked(frame) : 0u;
    if (metadata && slot && pc_ld64(frame + PC_F_E) == strip && pc_strip_ok(strip, release, 0)) {
        FxZ63PcRingResult pinned = fx_z63_pc_ring_pin(ring, (uintptr_t)strip, metadata);
        if (pinned == FX_Z63_PC_RING_OK ||
            (pinned == FX_Z63_PC_RING_DUPLICATE && pc_owns(ring, strip, metadata))) {
            if (ring->kept != UINT32_MAX)
                ++ring->kept;
            pc_st64(slot, strip);
            pc_barrier();
            return 0u;
        }
    }
    return fx_z63_pc_stock_free(strip, frame, slot, 0u, 0u, 0u, 0u, 0u);
}

uint64_t fx_z63_pc_restore(uint64_t slot, uint64_t frame)
{
    uint64_t strip = slot ? pc_ld64(slot) : 0u;
    FxZ63PcRing *ring = fxi_pc_ring_ptr();
    if (strip && ring->used && pc_ram_block(frame, 0x720u) &&
        pc_owns(ring, strip, pc_ld64(frame + PC_F_M))) {
        if (fxi_pc_plan_release() && pc_marked(frame) && !pc_ld64(frame + PC_F_E)) {
            pc_st64(frame + PC_F_E, strip);
            pc_barrier();
        } else {
            (void)fx_z63_pc_ring_unpin(ring, (uintptr_t)strip);
        }
    }
    return fx_z63_pc_stock_now(slot, frame, 0u, 0u, 0u, 0u, 0u, 0u);
}

static int pc_preview(uint64_t y, uint32_t source, uint32_t dest)
{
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

static void pc_fill(uint64_t frame, uint64_t y, uint64_t entry)
{
    FxZ63PcRing *ring = fxi_pc_ring_ptr();
    if (!ring->used) return;
    uint64_t strip = pc_ld64(frame + PC_F_E);
    if (!pc_owns(ring, strip, pc_ld64(frame + PC_F_M))) return;
    const uint32_t release = fxi_pc_plan_release();
    if (!release || !pc_marked(frame)) {
        (void)fx_z63_pc_ring_unpin(ring, (uintptr_t)strip);
        return;
    }
    if (pc_ld32(entry + PC_ENTRY_WMODE) != 1u ||
        pc_ld64(entry) != y + PC_Y_DESC)
        return;
    if (!pc_y_ok(y) || pc_ld64(frame + PC_F_Y) != y)
        return;
    uint64_t desc = y + PC_Y_DESC;
    if (pc_ld64(desc) || pc_ld64(desc + 8u) || pc_ld64(desc + 0x10u) ||
        pc_ld64(desc + 0x18u))
        return;
    uint32_t bytes = pc_strip_ok(strip, release, 0);
    if (!bytes) {
        (void)fx_z63_pc_ring_unpin(ring, (uintptr_t)strip);
        return;
    }
    pc_st64(desc, pc_ld64(strip + PC_E_BLK));
    pc_st64(desc + 8u, pc_ld64(strip + PC_E_BLK + 8u));
    pc_st64(desc + 0x18u, bytes);
    pc_barrier();
    pc_st64(desc + 0x10u, pc_ld64(strip + PC_E_PAY));
    pc_barrier();
    (void)fx_z63_pc_ring_unpin(ring, (uintptr_t)strip);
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
}

uint64_t fx_z63_pc_fill(uint64_t kind, uint64_t frame, uint64_t y,
                        uint64_t a3, uint64_t a4, uint64_t entry,
                        uint64_t a6, uint64_t a7)
{
    uint64_t result = fx_z63_pc_stock_fill(kind, frame, y, a3, a4, entry, a6, a7);
    if (pc_ent_ok(entry) && pc_ram_block(frame, 0x720u))
        pc_fill(frame, y, entry);
    return result;
}
