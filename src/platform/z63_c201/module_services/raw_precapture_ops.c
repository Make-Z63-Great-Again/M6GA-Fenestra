/* z63.raw.precapture v1 live frame validation and hook operations. */
#include "raw_precapture_internal.h"
#include "photo_sdr_frame.h"
#include "burst_diag.h"

FxZ63BurstTrace fx_z63_burst_trace;

void fx_z63_burst_diag(uint32_t available, uint32_t inflight, uint32_t throttled,
                       uint32_t stop_reason)
{
    FxZ63BurstTrace *t = &fx_z63_burst_trace;
    uint32_t seq = t->sequence;
    t->sequence = seq + 1u;
    if (!seq || available < t->min_free) t->min_free = available;
    t->last_free = available;
    t->last_flight = inflight;
    if (!stop_reason) {
        t->candidates = t->candidates + 1u;
        if (throttled) t->throttles = t->throttles + 1u;
    } else {
        if (!t->stops) {
            t->first_reason = stop_reason;
            t->first_at = t->candidates;
            t->first_free = available;
            t->first_flight = inflight;
        }
        t->stops = t->stops + 1u;
    }
    t->sequence = seq + 2u;
}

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

/* The stock allocator places an allocation descriptor at E+8. It
 * rounds the base up to a 512-byte boundary before publishing E+0x40.
 * Verify available bytes after this adjustment, without adding pointers. */
static int pc_dx_allocation_ok(uint64_t strip, uint64_t pay)
{
    const uint64_t allocation = pc_ld64(strip + PC_E_ALLOCATION);
    if (!pc_win(allocation, 12u)) return 0;
    const uint64_t base = pc_ld64(allocation);
    const uint32_t capacity = pc_ld32(allocation + 8u);
    if (!base || pay < base || pay - base >= 512u) return 0;
    return capacity >= PC_HE_BYTES_4000x2664 &&
           pay - base <= capacity - PC_HE_BYTES_4000x2664;
}

static uint32_t pc_strip_ok(uint64_t strip, uint64_t metadata, uint32_t *reason)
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
    const uint32_t dims = pc_ld32(strip + PC_E_BLK + 8u);
    const uint32_t raw48 = pc_ld32(strip + PC_E_LEN);
    const uint64_t pay = pc_ld64(strip + PC_E_PAY);
    const uint32_t release = pc_ld32(metadata + PC_M_RELEASE);
    const uint32_t area = pc_ld32(metadata + PC_M_Q);
    const uint64_t rect = pc_ld64(metadata + PC_M_RAW_RECT);
    const int dx = area == PC_AREA_DX && dims == PC_DX_DIMS;
    const int fx = area == PC_AREA_FX && dims == PC_FX_DIMS && release != PC_RELEASE_C120;
    if (release - 3u >= 4u || (!fx && !dx) ||
        (dx && rect && rect != PC_DX_RECT)) {
        fxi_pc_note_strip(dims, raw48, pay, 1);
        if (reason) *reason = PC_REFUSE_STRIP_DIMS;
        return 0u;
    }
    const uint32_t bytes = dx ? PC_HE_BYTES_4000x2664 : PC_HE_BYTES_6064x4040;
    if (!pc_pay_ok(pay, bytes)) {
        fxi_pc_note_strip(dims, raw48, pay, 1);
        if (reason) *reason = PC_REFUSE_STRIP_PAYLOAD;
        return 0u;
    }
    if (dx && !pc_dx_allocation_ok(strip, pay)) {
        fxi_pc_note_strip(dims, raw48, pay, 1);
        if (reason) *reason = PC_REFUSE_STRIP_LENGTH;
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

/* Reuse the stock file-planning hook. HEIF-only does not require the
 * RAW plan or a RAW pool block. A pair must pass pc_admit and its CAS. */
static int pc_burst_hif(uint64_t req, uint64_t ids, uint64_t q, uint32_t combo)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!pc_win(req, 0x34u) || ids < PC_F_IDS) return 0;
    const uint64_t frame = ids - PC_F_IDS;
    const uint64_t ctx = pc_ld64(req + 0x18u);
    if (!pc_ram_block(frame, 0x720u) || !pc_win(ctx, 0x2580u) ||
        pc_ld64(frame + PC_F_M) != ctx || pc_ld64(req + 0x20u) != ctx + PC_M_Q ||
        q != frame + 0x38u || !pc_ld32(req + 0x30u) ||
        pc_ld32(req + 0x30u) != pc_ld32(ctx + PC_M_SEQ) ||
        pc_ld32(ctx + PC_M_MODE) != combo || pc_ld32(ctx) != PC_FRAME_M_KIND)
        return 0;
    return pt_sdr_burst_shot(ctx, frame, pc_ld32(ctx + PC_M_RELEASE));
#else
    (void)req; (void)ids; (void)q; (void)combo;
    return 0;
#endif
}

static uint64_t pc_marked(uint64_t frame)
{
    if (!pc_ram_block(frame, 0x720u))
        return 0u;
    uint64_t metadata = pc_ld64(frame + PC_F_M);
    if (!pc_m_ok(metadata) || pc_ld32(metadata) != PC_FRAME_M_KIND ||
        pc_ld32(metadata + PC_M_WRITE) != 0u)
        return 0u;
    uint32_t combo = pc_ld32(metadata + PC_M_MODE);
    if (combo != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
        if (combo != FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG || !pt_sdr_request(frame))
#endif
            return 0u;
    }
    return pc_has_raw(frame) ? metadata : 0u;
}

static uint64_t pc_frame(uint64_t req, uint64_t ids, uint64_t q,
                         uint32_t planned, uint32_t *reason)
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
        pc_ld32(metadata + PC_M_RELEASE) != planned ||
        pc_ld32(metadata) != PC_FRAME_M_KIND ||
        pc_ld32(metadata + PC_M_MODE) != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG ||
        pc_ld32(metadata + PC_M_WRITE) != 0u) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    if (!pc_strip_ok(pc_ld64(frame + PC_F_E), metadata, reason))
        return 0u;
    uint32_t sequence = pc_ld32(req + 0x30u);
    if (!sequence || sequence != pc_ld32(metadata + PC_M_SEQ)) {
        if (reason) *reason = PC_REFUSE_FRAME;
        return 0u;
    }
    return metadata;
}

static uint64_t pc_admit(uint64_t req, uint64_t ids, uint64_t q, uint32_t *mode)
{
    const uint32_t epoch = fxi_pc_epoch();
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
    /* A C120 picker change can follow JPEG standby between two WLM polls. */
    if (planned == PC_RELEASE_C120 &&
        (fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_JPEG_TIER) > 2u ||
         fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_STAR) > 1u)) {
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_QUALITY);
        return 0;
    }
    uint32_t reason = 0u;
    const uint64_t metadata = pc_frame(req, ids, q, planned, &reason);
    if (metadata) {
        /* The release dial can change while the old selector still owns
         * this request. Recheck the release and plan before marking. */
        if (fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RELEASE) != planned ||
            fxi_pc_plan_release() != planned || epoch != fxi_pc_epoch() ||
            pc_ld64(req + 0x18u) != metadata ||
            pc_ld64(ids - PC_F_IDS + PC_F_M) != metadata ||
            pc_ld32(req + 0x30u) != pc_ld32(metadata + PC_M_SEQ)) {
            fxi_pc_note_admit_why(PC_ADMIT_FAIL_PLAN_INVALID);
            return 0;
        }
        fxi_pc_note_admit_why(PC_ADMIT_FAIL_NONE);
        return metadata;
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
    const uint64_t metadata = pc_admit(req, ids, q, &mode);
    if (metadata) {
        uint32_t *mode_slot = (uint32_t *)(uintptr_t)(metadata + PC_M_MODE);
        uint32_t expected = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
        if (__atomic_compare_exchange_n(mode_slot, &expected, mode, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            int paired = mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG &&
                         pc_burst_hif(req, ids, q, mode);
            uint64_t result = fx_z63_pc_stock_mark(req, ids, q, a3, a4, a5, a6, a7);
            uint64_t frame = ids - PC_F_IDS;
            if (pc_ram_block(frame, 0x720u) && pc_has_raw(frame)) {
                if (ring->admitted != UINT32_MAX)
                    ++ring->admitted;
            } else {
                fxi_pc_note_mark_no_raw();
            }
            /* Keep the combo through all five native HEIF previews. The
             * original JPEG pair needs only a temporary change for DCF. */
            if (paired) return result;
            expected = mode;
            (void)__atomic_compare_exchange_n(mode_slot, &expected,
                                              FX_Z63_RAW_PRECAPTURE_FRAME_JPEG, 0,
                                              __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            return result;
        }
        fxi_pc_note_mode_not_jpeg();
    }
    (void)pc_burst_hif(req, ids, q, FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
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
    /* Completion steps follow the frame itself, never the current plan/gate. */
    uint64_t metadata = pc_marked(frame);
    if (metadata && strip && slot && pc_ld64(frame + PC_F_E) == strip &&
        pc_strip_ok(strip, metadata, 0)) {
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
    if (strip && pc_ram_block(frame, 0x720u)) {
        FxZ63PcRing *ring = fxi_pc_ring_ptr();
        if (pc_owns(ring, strip, pc_ld64(frame + PC_F_M))) {
            /* Return an empty R+0x6c0 to stock even if the plan ended.
             * Do not overwrite a newly published owner or free memory
             * still borrowed by the output descriptor. */
            uint64_t empty = 0u;
            uint64_t *owner = (uint64_t *)(uintptr_t)(frame + PC_F_E);
            (void)__atomic_compare_exchange_n(owner, &empty, strip, 0,
                                               __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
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
    /* Completion follows the frame's own records, not the live plan or pin
     * ledger: restore may already have handed E back to R+0x6c0, and stock
     * job teardown frees R+0x6c0 once. */
    if (!pc_ram_block(frame, 0x720u)) return;
    uint64_t strip = pc_ld64(frame + PC_F_E);
    uint64_t metadata = pc_marked(frame);
    if (!strip || !metadata) return;
    if (pc_ld32(entry + PC_ENTRY_WMODE) != 1u ||
        pc_ld64(entry) != y + PC_Y_DESC)
        return;
    if (!pc_y_ok(y) || pc_ld64(frame + PC_F_Y) != y)
        return;
    uint64_t desc = y + PC_Y_DESC;
    if (pc_ld64(desc) || pc_ld64(desc + 8u) || pc_ld64(desc + 0x10u) ||
        pc_ld64(desc + 0x18u))
        return;
    uint32_t bytes = pc_strip_ok(strip, metadata, 0);
    if (!bytes) return;
    /* RAW IFD width/height come from the descriptor below. M+0x178 and
     * M+0x17c are FNumber, even when zero. Restore only an empty RAW crop
     * rectangle using the original HSFC margins, never regular DX margins. */
    if (!pc_ld64(metadata + PC_M_RAW_RECT))
        pc_st64(metadata + PC_M_RAW_RECT,
                bytes == PC_HE_BYTES_4000x2664 ? PC_DX_RECT : PC_FX_RECT);
    pc_st64(desc, pc_ld64(strip + PC_E_BLK));
    pc_st64(desc + 8u, pc_ld64(strip + PC_E_BLK + 8u));
    pc_st64(desc + 0x18u, bytes);
    pc_barrier();
    pc_st64(desc + 0x10u, pc_ld64(strip + PC_E_PAY));
    pc_barrier();
    FxZ63PcRing *ring = fxi_pc_ring_ptr();
    if (ring->published != UINT32_MAX)
        ++ring->published;
    /* A paired HIF carries its own HEVC previews. Never alias JPEG data. */
    if (pc_ld32(metadata + 0x2fcu) != 0u ||
        pc_ld64(entry + 0x20u) != y + PC_Y_PFULL ||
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
