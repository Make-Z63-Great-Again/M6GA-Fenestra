/* camera.motion.gyro v1 firmware wrappers, EVR/video hooks, init and tick. */
#include "gyro_internal.h"
#include "recording_state.h"
#include "gyro_ratio.h"
#include "gyro_motion.h"
#include "../../common/port_media.h"

/* --- Firmware wrappers (PIE-safe typed calls on target; host test hooks) --- */
#if defined(__aarch64__) && defined(FX_FREESTANDING)
static void gyro_dma_sync(const void *buf, uint32_t len)
{
    if (!buf || !len) return;
    uintptr_t a = (uintptr_t)buf;
    uintptr_t end = a + len;
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t p = a & ~(uintptr_t)63u; p < end; p += 64u)
        __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
int32_t fxi_gyro_card_open(const char *path, uint32_t flags, uint32_t attr)
{
    if (fx_port_media_removed()) return -1;
    return ((int32_t (*)(const char *, uint32_t, uint32_t))(uintptr_t)Z63_GYRO_CARD_OPEN_FN)(path, flags, attr);
}
uint32_t fxi_gyro_card_write(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done)
{
    static _Alignas(64) uint8_t s_bounce[FX_Z63_GYRO_WRITE_BYTES];
    if (bytes > sizeof(s_bounce)) return (uint32_t)FX_ARGUMENT;
    memcpy(s_bounce, buf, bytes);
    gyro_dma_sync(s_bounce, bytes);
    if (fx_port_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(uintptr_t)Z63_GYRO_CARD_WRITE_FN)(
        fd, s_bounce, bytes, done, 0);
}
uint32_t fxi_gyro_card_close(int32_t fd)
{
    if (fx_port_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(int32_t))(uintptr_t)Z63_GYRO_CARD_CLOSE_FN)(fd);
}
uint32_t fxi_gyro_card_remove(const char *path)
{
    if (fx_port_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(const char *))(uintptr_t)Z63_GYRO_CARD_REMOVE_FN)(path);
}
uint32_t fxi_gyro_card_rename(const char *from, const char *to)
{
    if (fx_port_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(const char *, const char *))(uintptr_t)Z63_GYRO_CARD_RENAME_FN)(from, to);
}
/* Keep all retained buffers in pool 0. The stock allocator takes a
 * second argument, which the common Port wrapper supplies on every call. */
extern void *fx_port_allocate(uint32_t bytes);
static void *stock_pool_alloc(uint32_t bytes) { return fx_port_allocate(bytes); }
#else
static uint32_t host_movie_state_fallback(void)
{
    const volatile uint8_t *p = fw_view(Z63_GYRO_MOVIE_STATE_ADDR, 4u);
    return p ? *(const volatile uint32_t *)(const volatile void *)p : 0u;
}
__attribute__((weak)) void *fx_test_gyro_alloc(uint32_t bytes)
{
    static FxZ63GyroSample raw[FX_Z63_GYRO_RING_CAP];
    static FxZ63GyroMotionWire motion[FX_Z63_GYRO_RING_CAP];
    static FxZ63GyroResultWire results[GYRO_RESULT_CAP];
    if (bytes == sizeof(raw)) return raw;
    if (bytes == sizeof(motion)) return motion;
    return bytes == sizeof(results) ? results : 0;
}
__attribute__((weak)) int32_t fx_test_gyro_open(const char *p, uint32_t f, uint32_t a)
{
    (void)p; (void)f; (void)a; return -1;
}
#define GYRO_HOST_IO_ERR ((uint32_t)FX_IO)
__attribute__((weak)) uint32_t fx_test_gyro_write(int32_t fd, const void *d, uint32_t n, uint32_t *done)
{
    (void)fd; (void)d; (void)n; if (done) *done = 0u; return GYRO_HOST_IO_ERR;
}
__attribute__((weak)) uint32_t fx_test_gyro_close(int32_t fd)
{
    (void)fd; return GYRO_HOST_IO_ERR;
}
__attribute__((weak)) uint32_t fx_test_gyro_remove(const char *p)
{
    (void)p; return GYRO_HOST_IO_ERR;
}
__attribute__((weak)) uint32_t fx_test_gyro_rename(const char *from, const char *to)
{
    (void)from; (void)to; return GYRO_HOST_IO_ERR;
}
int32_t fxi_gyro_card_open(const char *p, uint32_t f, uint32_t a) { return fx_test_gyro_open(p, f, a); }
uint32_t fxi_gyro_card_write(int32_t fd, const void *d, uint32_t n, uint32_t *done) { return fx_test_gyro_write(fd, d, n, done); }
uint32_t fxi_gyro_card_close(int32_t fd) { return fx_test_gyro_close(fd); }
uint32_t fxi_gyro_card_remove(const char *p) { return fx_test_gyro_remove(p); }
uint32_t fxi_gyro_card_rename(const char *f, const char *t) { return fx_test_gyro_rename(f, t); }
static void *stock_pool_alloc(uint32_t bytes) { return fx_test_gyro_alloc(bytes); }
#endif

static uint32_t read_u32_safe(uint64_t addr)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return FW_AT(uint32_t, addr);
#else
    const volatile uint8_t *p = fw_view(addr, 4u);
    return p ? *(const volatile uint32_t *)(const volatile void *)p : 0u;
#endif
}

uint32_t fxi_gyro_movie_state(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return FW_AT(uint32_t, Z63_GYRO_MOVIE_STATE_ADDR);
#else
    return host_movie_state_fallback();
#endif
}

int fxi_gyro_routes_ready(void)
{
    return fw_route(Z63_GYRO_ROUTE_SITE, Z63_GYRO_ROUTE_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_GYRO_CREATE_SITE, Z63_GYRO_CREATE_STOCK) == FW_ROUTE_READY;
}

/* --- Public Port hooks called by gyro_gates.S and services.c --- */
static int stream_active(void)
{
    return atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire) &&
           atomic_load_explicit(&fxi_gyro_bound, memory_order_acquire) && fxi_gyro_allowed();
}

/* Snapshot the active format's own setting slots once. The nine ordinary
 * rate codes match both C2.01 rational tables. Slow-motion codes need a
 * separate capture/playback timebase, so leave them unknown. */
static void capture_format(GyroClipSlot *slot)
{
    static const struct { uint64_t size, rate; } keys[] = {
        {Z63_GYRO_SIZE_0F02, Z63_GYRO_RATE_0F03}, {Z63_GYRO_SIZE_0F3F, Z63_GYRO_RATE_0F40},
        {Z63_GYRO_SIZE_0F41, Z63_GYRO_RATE_0F42}, {Z63_GYRO_SIZE_0F43, Z63_GYRO_RATE_0F44},
        {Z63_GYRO_SIZE_0F4F, Z63_GYRO_RATE_0F51}, {Z63_GYRO_SIZE_0F4E, Z63_GYRO_RATE_0F50}
    };
    static const uint8_t rates[] = {240u, 200u, 120u, 100u, 60u, 50u, 30u, 25u, 24u};
    uint32_t kind = read_u32_safe(Z63_GYRO_REC_FILE_TYPE_ADDR);
    slot->rec_file_type = kind;
    if (!kind || kind > sizeof(keys) / sizeof(keys[0])) return;
    slot->rec_size = read_u32_safe(keys[kind - 1u].size);
    if (slot->fps_source != FX_Z63_GYRO_FPS_SRC_UNKNOWN) return;
    const volatile uint8_t *p = fw_view(keys[kind - 1u].rate, sizeof(uint32_t));
    if (!p) return; /* 0 is the valid 240p selector. */
    uint32_t code = *(const volatile uint32_t *)(const volatile void *)p;
    if (code >= sizeof(rates)) return;
    uint32_t nominal = rates[code];
    slot->fps_num = (code & 1u) ? nominal : nominal * 1000u;
    slot->fps_den = (code & 1u) ? 1u : 1001u;
    slot->fps_source = FX_Z63_GYRO_FPS_SRC_SETTING;
}

#include "gyro_results.h"

static void capture_sample(uint64_t evr_obj, uint32_t mode)
{
    uint32_t state = fxi_gyro_movie_state();
    uint32_t clip = fxi_gyro_clip_observe(state);
    if (state != 2u) return;
    if (clip & GYRO_CLIP_SKIP) {
        atomic_fetch_add_explicit(&fxi_gyro.ring.dropped, 1u, memory_order_relaxed);
        return;
    }
    const volatile uint8_t *raw = fw_view(evr_obj + Z63_GYRO_EVR_SAMPLE_OFFSET, 12u);
    GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(clip) % GYRO_CLIPS];
    if (!raw) {
        atomic_fetch_add_explicit(&fxi_gyro.ring.dropped, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&slot->dropped, 1u, memory_order_relaxed);
        return;
    }
    FxZ63GyroSample sample;
    sample.ticks = fw_ticks();
    for (uint32_t axis = 0u; axis < 6u; ++axis) {
        uint16_t lo = raw[axis * 2u];
        uint16_t hi = raw[axis * 2u + 1u];
        sample.v[axis] = (int16_t)(uint16_t)(lo | (hi << 8));
    }
    sample.clip = fxi_gyro_clip_id(clip);
    if (sample.ticks == UINT64_MAX || ((clip & GYRO_CLIP_HAS_SAMPLES) &&
        sample.ticks <= atomic_load_explicit(&slot->last_ticks, memory_order_relaxed))) {
        atomic_fetch_add_explicit(&fxi_gyro.ring.dropped, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&slot->dropped, 1u, memory_order_relaxed);
        return;
    }
    if (!fxi_gyro_ring_push(&fxi_gyro.ring, &sample)) {
        atomic_fetch_add_explicit(&slot->dropped, 1u, memory_order_relaxed);
        return;
    }
    if (fxi_gyro.ring.motion) capture_motion(slot, &sample, evr_obj, mode);
    atomic_store_explicit(&slot->last_ticks, sample.ticks, memory_order_release);
    if (!(clip & GYRO_CLIP_HAS_SAMPLES)) {
        slot->base_ppb = atomic_load_explicit(&fxi_gyro_base_gscale_ppb, memory_order_relaxed);
        slot->ref_num = atomic_load_explicit(&fxi_gyro_ref_fps_num, memory_order_relaxed);
        slot->ref_den = atomic_load_explicit(&fxi_gyro_ref_fps_den, memory_order_relaxed);
        slot->calibrated = atomic_load_explicit(&fxi_gyro_scale_calibrated, memory_order_relaxed);
        atomic_store_explicit(&slot->start_ticks, sample.ticks, memory_order_relaxed);
        atomic_store_explicit(&slot->tick_hz, (uint32_t)fw_rate(), memory_order_relaxed);
        atomic_store_explicit(&slot->fps_num,
            atomic_load_explicit(&fxi_gyro_fps_num, memory_order_acquire), memory_order_relaxed);
        atomic_store_explicit(&slot->fps_den,
            atomic_load_explicit(&fxi_gyro_fps_den, memory_order_acquire), memory_order_relaxed);
        atomic_store_explicit(&slot->fps_source,
            atomic_load_explicit(&fxi_gyro_fps_source, memory_order_acquire), memory_order_relaxed);
        capture_format(slot);
        if (!fxi_gyro_clip_flag(clip, GYRO_CLIP_HAS_SAMPLES)) return;
    }
    atomic_fetch_add_explicit(&slot->samples, 1u, memory_order_relaxed);
    atomic_fetch_add_explicit(&fxi_gyro.samples, 1u, memory_order_relaxed);
    if (atomic_fetch_add_explicit(&fxi_gyro.capturing, 1u, memory_order_acq_rel) == 0u) {
        atomic_store_explicit(&fxi_gyro.start_ticks, sample.ticks, memory_order_release);
        atomic_store_explicit(&fxi_gyro.tick_hz, (uint32_t)fw_rate(), memory_order_release);
    }
}

uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj)
{
    return fx_z63_gyro_evr_mode_hook(evr_obj, UINT32_MAX);
}

uint64_t fx_z63_gyro_evr_mode_hook(uint64_t evr_obj, uint32_t mode)
{
    if (fxi_gyro_stream_try()) {
        if (stream_active()) capture_sample(evr_obj, mode);
        fxi_gyro_stream_give();
    } else {
        uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
        if (stream_active() && fxi_gyro_movie_state() == 2u) fxi_gyro_missed_sample(word);
    }
    return Z63_GYRO_ROUTE_RESUME;
}

/* A create callback may race the EVR copy. Retain the first eligible
 * filename without spinning, and consume it under the stream lock before a
 * state transition. A delayed callback cannot be applied to another clip. */
static struct {
    _Atomic uint32_t state; /* 0 empty, 1 exclusively owned, 2 ready */
    uint32_t clip, advance;
    uint64_t ticks, lease;
    char path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
} pending;

static void remember_open(uint32_t clip, const char *path, uint64_t ticks)
{
    if (clip & (GYRO_CLIP_SKIP | GYRO_CLIP_HAS_PATH)) return;
    GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(clip) % GYRO_CLIPS];
    slot->open_ticks = ticks;
    atomic_fetch_add_explicit(&fxi_gyro_video_path_seq, 1u, memory_order_acq_rel);
    uint32_t i;
    for (i = 0u; i + 1u < FX_Z63_GYRO_VIDEO_PATH_BYTES && path[i]; ++i)
        slot->path[i] = fxi_gyro_video_path[i] = path[i];
    slot->path[i] = fxi_gyro_video_path[i] = 0;
    (void)fxi_gyro_clip_flag(clip, GYRO_CLIP_HAS_PATH);
    atomic_fetch_add_explicit(&fxi_gyro_video_path_seq, 1u, memory_order_release);
    atomic_fetch_add_explicit(&fxi_gyro.path_captured, 1u, memory_order_relaxed);
}

static void apply_open(uint32_t target, uint32_t advance, const char *path, uint64_t ticks)
{
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    if (advance && ((fxi_gyro_clip_id(word) + 1u) & GYRO_CLIP_MASK) == target)
        word = fxi_gyro_clip_transition(1u, ticks);
    if (fxi_gyro_clip_id(word) == target) remember_open(word, path, ticks);
}

void fxi_gyro_pending_open(void)
{
    if (atomic_load_explicit(&pending.state, memory_order_acquire) != 2u) return;
    if (pending.lease == atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire))
        apply_open(pending.clip, pending.advance, pending.path, pending.ticks);
    atomic_store_explicit(&pending.state, 0u, memory_order_release);
}

void fx_z63_gyro_note_video_open(const char *path, int created)
{
    if (!created || !path || !stream_active() || !fxi_gyro_movie_name(path)) return;
    uint64_t lease = atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire);
    uint32_t state = fxi_gyro_movie_state();
    if (state != 1u && state != 2u) return;
    uint64_t ticks = fw_ticks();
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    /* In the preparing state this event can be the only visible boundary.
     * Preserve it even if the *previous* clip already has a filename. */
    uint32_t advance = state == 1u && (word & (GYRO_CLIP_HAS_SAMPLES | GYRO_CLIP_SKIP));
    uint32_t target = (fxi_gyro_clip_id(word) + advance) & GYRO_CLIP_MASK;
    if (fxi_gyro_stream_try()) {
        if (stream_active() && lease == atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire)) {
            fxi_gyro_pending_open();
            apply_open(target, advance, path, ticks);
        }
        fxi_gyro_stream_give();
        return;
    }
    uint32_t empty = 0u;
    if ((!advance && (word & (GYRO_CLIP_SKIP | GYRO_CLIP_HAS_PATH))) ||
        !atomic_compare_exchange_strong_explicit(&pending.state, &empty, 1u,
            memory_order_acquire, memory_order_relaxed)) return;
    pending.lease = lease;
    pending.clip = target;
    pending.advance = advance;
    pending.ticks = ticks;
    uint32_t i;
    for (i = 0u; i + 1u < sizeof(pending.path) && path[i]; ++i) pending.path[i] = path[i];
    pending.path[i] = 0;
    atomic_store_explicit(&pending.state, 2u, memory_order_release);
}

#if FX_Z63_SERVICE_COUNT
void fx_z63_movie_created(const char *path, uint32_t ticket)
{
    if (ticket && path && fxi_gyro_movie_name(path)) fx_z63_recording_created(ticket);
    fx_z63_gyro_note_video_open(path, 1);
}
#endif

int fx_z63_gyro_set_video_fps(uint32_t fps_num, uint32_t fps_den)
{
    if (!fxi_gyro_fps_pair_valid(fps_num, fps_den)) return -1;
    atomic_store_explicit(&fxi_gyro_fps_num, fps_num, memory_order_release);
    atomic_store_explicit(&fxi_gyro_fps_den, fps_den, memory_order_release);
    atomic_store_explicit(&fxi_gyro_fps_source,
        fps_num ? FX_Z63_GYRO_FPS_SRC_EXTERNAL : FX_Z63_GYRO_FPS_SRC_UNKNOWN,
        memory_order_release);
    return 0;
}

int fx_z63_gyro_route_set(int on)
{
    if (!on) {
        atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
        atomic_store_explicit(&fxi_gyro.route_installed, 0u, memory_order_release);
        return 0;
    }
    if (!atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire) ||
        !fxi_gyro_routes_ready()) {
        atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
        atomic_store_explicit(&fxi_gyro.route_installed, 0u, memory_order_release);
        return -1;
    }
    atomic_store_explicit(&fxi_gyro.route_installed, 1u, memory_order_release);
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 1u, memory_order_release);
    return 0;
}

void fx_z63_gyro_mark_app_ready(void)
{
    atomic_store_explicit(&fxi_gyro.app_ready, 1u, memory_order_release);
}

void fx_z63_gyro_set_enabled(int on)
{
    if (on) {
        if (!atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire)) return;
        /* Retain successful allocations for the life of the Port. A small
         * pool must still be able to provide the R4 stream on its own. */
        FxZ63GyroRing *ring = &fxi_gyro.ring;
        if (!atomic_load_explicit(&ring->items, memory_order_acquire)) {
            FxZ63GyroSample *items = stock_pool_alloc(FX_Z63_GYRO_RING_CAP * sizeof(*items));
            if (!items) return;
            atomic_store_explicit(&ring->items, items, memory_order_release);
        }
        if (!ring->motion)
            ring->motion = stock_pool_alloc(FX_Z63_GYRO_RING_CAP * sizeof(*ring->motion));
        ring->result_enabled = 0u;
        if (ring->motion && result_routes_ready()) {
            if (!ring->results)
                ring->results = stock_pool_alloc(GYRO_RESULT_CAP * sizeof(*ring->results));
            ring->result_enabled = ring->results != NULL;
        }
        fxi_gyro_reset_capture();
        fxi_gyro_clear_video_path();
        atomic_store_explicit(&fxi_gyro.recording, 0u, memory_order_release);
        atomic_store_explicit(&fxi_gyro.last_movie_state, 0u, memory_order_release);
        atomic_store_explicit(&fxi_gyro.last_live, 0u, memory_order_release);
        atomic_store_explicit(&fxi_gyro.ring.head, 0u, memory_order_seq_cst);
        atomic_store_explicit(&fxi_gyro.ring.tail, 0u, memory_order_seq_cst);
        atomic_store_explicit(&fxi_gyro.enabled, 1u, memory_order_release);
        return;
    }
    atomic_store_explicit(&fxi_gyro.enabled, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
    fxi_gyro_finish_file();
    atomic_store_explicit(&fxi_gyro.recording, 0u, memory_order_release);
    /* A hook already running can finish safely. The next attach always
     * reinitializes the stream before publishing its lease. */
    if (fxi_gyro_stream_try()) {
        fxi_gyro_reset_capture();
        fxi_gyro_clear_video_path();
        fxi_gyro_stream_give();
    }
    atomic_store_explicit(&fxi_gyro.last_live, 0u, memory_order_release);
}

void fx_z63_gyro_init(void)
{
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
    fxi_gyro_clear_video_path();
    fxi_gyro_clips_reset();
    atomic_store_explicit(&fxi_gyro.enabled, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.app_ready, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.capturing, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.recording, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.clips_done, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.last_result, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.open_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&fxi_gyro.write_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&fxi_gyro.close_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&fxi_gyro.commit_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&fxi_gyro.video_start_events, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.video_end_events, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.samples, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.path_captured, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.rows, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.tick_hz, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.start_ticks, UINT64_MAX, memory_order_release);
    atomic_store_explicit(&fxi_gyro.route_installed, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.last_movie_state, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.last_live, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.ring.head, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.ring.tail, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.ring.dropped, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_fps_num, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_fps_den, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_fps_source, FX_Z63_GYRO_FPS_SRC_UNKNOWN, memory_order_release);
    atomic_store_explicit(&fxi_gyro_base_gscale_ppb, FX_Z63_GYRO_BASE_GSCALE_PPB, memory_order_release);
    atomic_store_explicit(&fxi_gyro_ref_fps_num, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_ref_fps_den, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_scale_calibrated, 0u, memory_order_release);
}

void fx_z63_gyro_debug_snapshot(uint32_t out[16])
{
    if (!out) return;
    memset(out, 0, sizeof(uint32_t) * 16u);
    out[0] = atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire);
    out[1] = atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire);
    out[2] = atomic_load_explicit(&fxi_gyro.route_installed, memory_order_acquire);
    out[3] = atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire);
    out[4] = atomic_load_explicit(&fxi_gyro.samples, memory_order_acquire);
    out[5] = atomic_load_explicit(&fxi_gyro.ring.dropped, memory_order_acquire);
    out[6] = atomic_load_explicit(&fxi_gyro.video_start_events, memory_order_acquire);
    out[7] = atomic_load_explicit(&fxi_gyro.video_end_events, memory_order_acquire);
    out[8] = atomic_load_explicit(&fxi_gyro.path_captured, memory_order_acquire);
    out[9] = atomic_load_explicit(&fxi_gyro.rows, memory_order_acquire);
    out[10] = atomic_load_explicit(&fxi_gyro.recording, memory_order_acquire);
    out[11] = atomic_load_explicit(&fxi_gyro.open_rc, memory_order_acquire);
    out[12] = atomic_load_explicit(&fxi_gyro.write_rc, memory_order_acquire);
    out[13] = atomic_load_explicit(&fxi_gyro.close_rc, memory_order_acquire);
    out[14] = atomic_load_explicit(&fxi_gyro.commit_rc, memory_order_acquire);
    out[15] = atomic_load_explicit(&fxi_gyro.last_result, memory_order_acquire);
}

void fx_z63_gyro_tick(void)
{
    if (!atomic_load_explicit(&fxi_gyro_bound, memory_order_acquire) || !fxi_gyro_take()) return;
    if (!stream_active() || !fxi_gyro_routes_ready()) {
        fxi_gyro_shutdown();
        fxi_gyro_give();
        return;
    }
    if (!fxi_gyro_stream_try()) {
        fxi_gyro_give();
        return;
    }
    uint32_t state = fxi_gyro_movie_state();
    (void)fxi_gyro_clip_observe(state);
    uint32_t live = (state == 1u || state == 2u) ? 1u : 0u;
    atomic_store_explicit(&fxi_gyro.recording, live, memory_order_release);
    uint32_t prev_live = atomic_exchange_explicit(&fxi_gyro.last_live, live, memory_order_acq_rel);
    atomic_store_explicit(&fxi_gyro.last_movie_state, state, memory_order_release);
    if (live && !prev_live)
        atomic_fetch_add_explicit(&fxi_gyro.video_start_events, 1u, memory_order_relaxed);
    else if (!live && prev_live)
        atomic_fetch_add_explicit(&fxi_gyro.video_end_events, 1u, memory_order_relaxed);
    fxi_gyro_stream_give();
    fxi_gyro_give();
}
