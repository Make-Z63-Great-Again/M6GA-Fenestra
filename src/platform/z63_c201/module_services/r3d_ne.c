/* camera.video.r3d_ne v1 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 (r3d_ne.c, sdk_services/z63_r3d_ne.c)
 * to the v0.4.0 FxZ63ModuleService architecture.
 *
 * Installs/restores the 26 verified stock instruction slots and 0x400-byte W2
 * cave at Z63_R3D_CAVE_BASE in RAM only (via copy-on-remap DDR alias pages).
 * Exposes fx_z63_r3d_ne_site_intact() for photo_tools compatibility checks.
 *
 * Coexistence note with rewrite/prores_grades:
 * Slot 15 rewrites Z63_R3D_SLOT15_VA (`cbnz w8, Z63_R3D_SVC_DEFAULT`) to
 * branch to Z63_R3D_STUB_SVC. That stub leaves Z63_R3D_SVC_PRORES_FALL
 * (`ldr x0, [x27, #48]`), +4 (`str w11, [sp, #60]`) and +8
 * (prores_grades RWPR_DESCRIBE_CALL) untouched, and branches back to
 * Z63_R3D_SVC_PRORES_FALL with stock registers when w8 == 0. */
#include "r3d_ne_internal.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
#endif

#define R3D_ALIAS_SLOTS 16u

int fx_z63_r3d_ne_detect(const FxZ63R3dMemIo *io)
{
    if (!io || !io->read32)
        return FX_Z63_R3D_FOREIGN;
    R3dWordSlot slots[Z63_R3D_SLOTS];
    fxi_r3d_fill_slots(slots);
    const int st = fxi_r3d_inspect_slots(io, slots, Z63_R3D_SLOTS);
    if (st < 0 || st == 2)
        return FX_Z63_R3D_FOREIGN;
    uint8_t cave[Z63_R3D_CAVE_BYTES];
    if (fxi_r3d_build_cave(io, cave) != 0)
        return FX_Z63_R3D_FOREIGN;
    int all_zero = 0;
    int all_expected = 0;
    if (fxi_r3d_range_matches(io, Z63_R3D_CAVE_BASE, cave,
                              Z63_R3D_CAVE_BYTES, &all_zero,
                              &all_expected) != 0)
        return FX_Z63_R3D_FOREIGN;
    if (st == 0)
        return all_zero ? FX_Z63_R3D_STOCK : FX_Z63_R3D_CAVE;
    return all_expected ? FX_Z63_R3D_ARMED : FX_Z63_R3D_FOREIGN;
}

int fx_z63_r3d_ne_state(void)
{
    FxZ63R3dMemIo io;
    (void)fx_z63_r3d_ne_io(&io);
    if (!io.read32)
        return FX_Z63_R3D_FOREIGN;
    R3dWordSlot slots[Z63_R3D_SLOTS];
    fxi_r3d_fill_slots(slots);
    const int st = fxi_r3d_inspect_slots(&io, slots, Z63_R3D_SLOTS);
    if (st < 0 || st == 2)
        return FX_Z63_R3D_FOREIGN;
    if (st == 0)
        return fxi_r3d_cave_all_zero(&io) ? FX_Z63_R3D_STOCK : FX_Z63_R3D_CAVE;
    return fx_z63_r3d_ne_detect(&io);
}

int fx_z63_r3d_ne_site_intact(uint64_t site, uint32_t stock)
{
    FxZ63R3dMemIo io;
    (void)fx_z63_r3d_ne_io(&io);
    if (!io.read32)
        return 0;
    const uint32_t word = io.read32(io.ctx, site);
    if (word == stock)
        return 1;
    R3dWordSlot slots[Z63_R3D_SLOTS];
    fxi_r3d_fill_slots(slots);
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
        if (slots[i].va == site)
            return slots[i].stock == stock && slots[i].target == word &&
                   !fxi_r3d_cave_all_zero(&io);
    }
    return 0;
}

static int apply_enable(const FxZ63R3dMemIo *io, const R3dWordSlot *slots,
                        const uint8_t cave[Z63_R3D_CAVE_BYTES], int st, int all_zero)
{
    /* Fail closed before the first write: all 26 sites stock, cave zero. */
    if (st != 0 || !all_zero || !fxi_r3d_cave_writable(io))
        return -1;
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
        if (io->writable && !io->writable(io->ctx, slots[i].va, 4u))
            return -1;
    }
    if (io->patch_block(io->ctx, Z63_R3D_CAVE_BASE, cave, Z63_R3D_CAVE_BYTES) != 0) {
        (void)fxi_r3d_zero_cave(io);
        return -1;
    }
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
        if (io->patch32(io->ctx, slots[i].va, slots[i].target) != 0) {
            (void)fxi_r3d_rollback_enable(io, slots);
            return -1;
        }
    }
    int z = 0, exp = 0;
    if (fxi_r3d_inspect_slots(io, slots, Z63_R3D_SLOTS) != 1 ||
        fxi_r3d_range_matches(io, Z63_R3D_CAVE_BASE, cave,
                              Z63_R3D_CAVE_BYTES, &z, &exp) != 0 || !exp) {
        (void)fxi_r3d_rollback_enable(io, slots);
        return -1;
    }
    return 0;
}

static int apply_disable(const FxZ63R3dMemIo *io, const R3dWordSlot *slots,
                         int st, int all_zero, int all_expected, int *undo_started)
{
    /* Disable: restore bytes exactly. Refuse to wipe an unknown cave image. */
    if (st == 0 && all_zero)
        return 0;
    if ((!all_zero && !all_expected) || !fxi_r3d_cave_writable(io))
        return -1;
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
        if (io->writable && !io->writable(io->ctx, slots[i].va, 4u))
            return -1;
    }
    if (undo_started) *undo_started = 1;
    if (fxi_r3d_write_stock_words(io, slots) != 0 || fxi_r3d_zero_cave(io) != 0)
        return -1;
    if (fxi_r3d_inspect_slots(io, slots, Z63_R3D_SLOTS) != 0)
        return -1;
    return fxi_r3d_cave_all_zero(io) ? 0 : -1;
}

static int r3d_apply(const FxZ63R3dMemIo *io, int enable, int *undo_started)
{
    if (!io || !io->read32 || !io->patch32 || !io->patch_block)
        return -1;
    R3dWordSlot slots[Z63_R3D_SLOTS];
    fxi_r3d_fill_slots(slots);
    const int st = fxi_r3d_inspect_slots(io, slots, Z63_R3D_SLOTS);
    if (st < 0 || (st == 2 && (!undo_started || !*undo_started)))
        return -1;
    uint8_t cave[Z63_R3D_CAVE_BYTES];
    if (fxi_r3d_build_cave(io, cave) != 0)
        return -1;
    int all_zero = 0;
    int all_expected = 0;
    if (fxi_r3d_range_matches(io, Z63_R3D_CAVE_BASE, cave,
                              Z63_R3D_CAVE_BYTES, &all_zero,
                              &all_expected) != 0)
        return -1;
    /* Only our interrupted undo can have a mix of stock and target words. */
    if (st == 2 && !all_expected) return -1;
    return enable ? apply_enable(io, slots, cave, st, all_zero)
                  : apply_disable(io, slots, st, all_zero, all_expected, undo_started);
}

int fx_z63_r3d_ne_apply(const FxZ63R3dMemIo *io, int enable)
{
    return r3d_apply(io, enable, 0);
}

/* --- Target DDR copy-on-remap IO backend (mirrors burst_c40_svc.c) --- */
#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t stock_video_get(uint32_t key, uint32_t *value)
{
    return ((uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_R3D_VIDEO_GET)(key, value);
}

static uint32_t stock_video_set(uint32_t key, uint32_t value)
{
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_R3D_VIDEO_SET)(key, value);
}

static uint32_t live_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    return *(const volatile uint32_t *)(uintptr_t)va;
}

static int live_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    if (!len)
        return 0;
    if (va >= Z63_R3D_DATA_BASE)
        return fw_writable(va, len);
    const uintptr_t start = (uintptr_t)va & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    const uintptr_t end = ((uintptr_t)va + len + FX_BOOT_PAGE - 1u) & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
    const uint32_t exec = va < Z63_R3D_TEXT_END ? 1u : 0u;
    for (uintptr_t page = start; page < end; page += FX_BOOT_PAGE) {
        if (fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, exec) != FX_OK)
            return 0;
    }
    return fw_view(va, len) != 0;
}

static int32_t live_patch_block(void *ctx, uint64_t va, const void *bytes, uint32_t len)
{
    (void)ctx;
    if (!bytes || !len)
        return -1;
    const uint32_t exec = va < Z63_R3D_TEXT_END ? 1u : 0u;
    if (va >= Z63_R3D_DATA_BASE || fw_writable(va, len)) {
        if (!fw_writable(va, len))
            return -1;
        memcpy((void *)(uintptr_t)va, bytes, len);
        fw_flush(va, len);
        if (exec)
            fx_card_boot_sync_instructions();
        return 0;
    }
    const uint8_t *src = (const uint8_t *)bytes;
    uint32_t remaining = len;
    uintptr_t cur = (uintptr_t)va;
    const uintptr_t base = fx_card_boot_active_alias();
    while (remaining > 0u) {
        const uintptr_t page = cur & ~(uintptr_t)(FX_BOOT_PAGE - 1u);
        const uintptr_t off = cur & (uintptr_t)(FX_BOOT_PAGE - 1u);
        uint32_t chunk = (uint32_t)(FX_BOOT_PAGE - off);
        if (chunk > remaining)
            chunk = remaining;
        if (fx_card_boot_ensure_ddr_copy(page, FX_BOOT_PAGE, exec) != FX_OK)
            return -1;
        uintptr_t alias = 0u;
        for (uint32_t k = 1u; k < R3D_ALIAS_SLOTS; ++k) {
            const uintptr_t cand = base + (uintptr_t)k * FX_BOOT_PAGE;
            if (fx_card_boot_map_alias_raw(page, cand) == FX_OK) {
                alias = cand;
                break;
            }
        }
        if (!alias)
            return -1;
        fx_card_boot_invalidate_tlb();
        memcpy((void *)(alias + off), src, chunk);
        fx_card_boot_clean(alias + off, chunk);
        if (exec)
            fx_card_boot_sync_instructions();
        const FxResult unm = fx_card_boot_unmap_alias_raw(alias);
        fx_card_boot_invalidate_tlb();
        if (unm != FX_OK)
            return -1;
        cur += chunk;
        src += chunk;
        remaining -= chunk;
    }
    return 0;
}

static int32_t live_patch32(void *ctx, uint64_t va, uint32_t value)
{
    return live_patch_block(ctx, va, &value, (uint32_t)sizeof(value));
}
#else
extern uint32_t fx_test_z63_r3d_word(uintptr_t address);
extern int32_t fx_test_z63_r3d_patch32(uintptr_t address, uint32_t value);
extern int32_t fx_test_z63_r3d_patch_block(uintptr_t address, const void *bytes, uint32_t len);
extern int fx_test_z63_r3d_writable(uintptr_t address, uint32_t bytes);
extern uint32_t fx_test_z63_r3d_video_get(uint32_t key, uint32_t *value);
extern uint32_t fx_test_z63_r3d_video_set(uint32_t key, uint32_t value);

static uint32_t stock_video_get(uint32_t key, uint32_t *value)
{
    return fx_test_z63_r3d_video_get(key, value);
}

static uint32_t stock_video_set(uint32_t key, uint32_t value)
{
    return fx_test_z63_r3d_video_set(key, value);
}

static uint32_t live_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    return fx_test_z63_r3d_word((uintptr_t)va);
}

static int32_t live_patch32(void *ctx, uint64_t va, uint32_t value)
{
    (void)ctx;
    return fx_test_z63_r3d_patch32((uintptr_t)va, value);
}

static int32_t live_patch_block(void *ctx, uint64_t va, const void *bytes, uint32_t len)
{
    (void)ctx;
    return fx_test_z63_r3d_patch_block((uintptr_t)va, bytes, len);
}

static int live_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    return fx_test_z63_r3d_writable((uintptr_t)va, len);
}
#endif

int fx_z63_r3d_ne_io(FxZ63R3dMemIo *io)
{
    if (!io)
        return 0;
    io->read32 = live_read32;
    io->patch32 = live_patch32;
    io->patch_block = live_patch_block;
    io->writable = live_writable;
    io->ctx = 0;
    return 1;
}

/* --- Module service state machine (camera.video.r3d_ne v1) --- */
extern int fx_z63_app_ready(void);

/* DETACH drops the binding before stop. Serialize its undo with calls and idle retries. */
static atomic_flag s_lock = ATOMIC_FLAG_INIT;
static _Atomic uint32_t s_pending;
static uint32_t s_revision, s_last_result;
static uint32_t s_written, s_saved_valid, s_saved_type;
static uint32_t s_owner, s_generation;
static int s_undo_started;

static int record_busy(void)
{
    return fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE;
}

static FxResult r3d_reply(FxServiceReply *reply)
{
    if (!reply)
        return FX_ARGUMENT;
    uint32_t type = 0u;
    if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &type) != 1u)
        return FX_IO;
    const int state = fx_z63_r3d_ne_state();
    const FxZ63R3dNeStatus status = {
        .revision = s_revision,
        .state = (uint32_t)state,
        .enabled = type == FX_Z63_R3D_NE_FILE_TYPE_NEV ? 1u : 0u,
        .mode_id = state == FX_Z63_R3D_ARMED ? FX_Z63_R3D_NE_FILE_TYPE_NEV : type,
        .last_result = s_last_result,
        .flags = (record_busy() ? FX_Z63_R3D_NE_FLAG_BUSY : 0u) |
                 (fx_z63_app_ready() ? FX_Z63_R3D_NE_FLAG_READY : 0u),
    };
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

static FxResult r3d_clear(void)
{
    if (s_written) {
        atomic_store_explicit(&s_pending, 1u, memory_order_release);
        if (record_busy()) return FX_BUSY;
        FxZ63R3dMemIo io;
        (void)fx_z63_r3d_ne_io(&io);
        uint32_t current;
        if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &current) != 1u ||
            current > FX_Z63_R3D_NE_FILE_TYPE_NEV)
            return FX_IO;
        if (current == FX_Z63_R3D_NE_FILE_TYPE_NEV) {
            if (!s_saved_valid || fx_z63_r3d_ne_detect(&io) != FX_Z63_R3D_ARMED)
                return FX_STATE;
            if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &current) != 1u ||
                current != FX_Z63_R3D_NE_FILE_TYPE_NEV) return FX_IO;
            if (record_busy()) return FX_BUSY;
            if (stock_video_set(Z63_R3D_FILE_TYPE_KEY, s_saved_type) != 1u ||
                stock_video_get(Z63_R3D_FILE_TYPE_KEY, &current) != 1u || current != s_saved_type)
                return FX_IO;
        }
        /* Never replay this selector again, even if writer rollback needs a retry. */
        s_saved_valid = 0u;
        s_saved_type = 0u;
        if (record_busy()) return FX_BUSY;
        if (r3d_apply(&io, 0, &s_undo_started) != 0) return FX_IO;
        s_undo_started = 0;
        s_written = 0u;
        ++s_revision;
    }
    atomic_store_explicit(&s_pending, 0u, memory_order_release);
    return FX_OK;
}

static FxResult r3d_enable(const FxPlatformOwner *owner)
{
    if (!fx_z63_app_ready()) return FX_INTERRUPTED;
    if (record_busy() || atomic_load_explicit(&s_pending, memory_order_acquire)) return FX_BUSY;
    FxZ63R3dMemIo io;
    (void)fx_z63_r3d_ne_io(&io);
    const int before = fx_z63_r3d_ne_detect(&io);
    if (before != (s_written ? FX_Z63_R3D_ARMED : FX_Z63_R3D_STOCK))
        return FX_CAPABILITY;
    uint32_t type;
    if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &type) != 1u) return FX_IO;
    if (type == FX_Z63_R3D_NE_FILE_TYPE_NEV && s_written && s_saved_valid) return FX_OK;
    if (type > FX_Z63_R3D_NE_FILE_TYPE_NRAW) return FX_STATE;
    if (!s_written) {
        if (fx_z63_r3d_ne_apply(&io, 1) != 0) return FX_IO;
        s_written = 1u;
        s_owner = owner->owner;
        s_generation = owner->generation;
    }
    s_saved_valid = 0u;
    uint32_t observed;
    if (record_busy() || stock_video_get(Z63_R3D_FILE_TYPE_KEY, &observed) != 1u || observed != type) {
        (void)r3d_clear();
        return record_busy() ? FX_BUSY : FX_IO;
    }
    s_saved_type = type;
    s_saved_valid = 1u;
    if (stock_video_set(Z63_R3D_FILE_TYPE_KEY, FX_Z63_R3D_NE_FILE_TYPE_NEV) != 1u ||
        stock_video_get(Z63_R3D_FILE_TYPE_KEY, &observed) != 1u || observed != FX_Z63_R3D_NE_FILE_TYPE_NEV) {
        (void)r3d_clear();
        return FX_IO;
    }
    ++s_revision;
    return FX_OK;
}

static FxResult r3d_command(const FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q)
{
    if (s_written && (owner->owner != s_owner || owner->generation != s_generation))
        return FX_BUSY;
    if (op == FX_Z63_R3D_NE_CLEAR)
        return q->bytes ? FX_ARGUMENT : r3d_clear();
    FxZ63R3dNeSet set;
    if (op != FX_Z63_R3D_NE_SET || q->bytes != sizeof(set)) return FX_ARGUMENT;
    memcpy(&set, q->data, sizeof(set));
    if (!set.enabled || set.mode_selector != FX_Z63_R3D_NE_FILE_TYPE_NEV || set.flags)
        return FX_ARGUMENT;
    if (set.expected_revision != s_revision) return FX_STALE;
    return r3d_enable(owner);
}

static FxResult r3d_call(FxPlatformOwner *owner, uint32_t op,
                         const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (atomic_flag_test_and_set_explicit(&s_lock, memory_order_acquire)) return FX_BUSY;
    FxResult r = FX_OK;
    if (op == FX_Z63_R3D_NE_STATUS) {
        if (q->bytes) r = FX_ARGUMENT;
    } else {
        r = r3d_command(owner, op, q);
        s_last_result = (uint32_t)r;
    }
    if (r == FX_OK) r = r3d_reply(a);
    atomic_flag_clear_explicit(&s_lock, memory_order_release);
    return r;
}

void fx_z63_r3d_ne_tick(void)
{
    if (!atomic_load_explicit(&s_pending, memory_order_acquire) ||
        atomic_flag_test_and_set_explicit(&s_lock, memory_order_acquire)) return;
    if (atomic_load_explicit(&s_pending, memory_order_acquire))
        s_last_result = (uint32_t)r3d_clear();
    atomic_flag_clear_explicit(&s_lock, memory_order_release);
}

static void r3d_stop(void)
{
    atomic_store_explicit(&s_pending, 1u, memory_order_release);
    fx_z63_r3d_ne_tick();
}

const FxZ63ModuleService fx_z63_r3d_ne_service = {
    .call = r3d_call,
    .stop = r3d_stop,
};
