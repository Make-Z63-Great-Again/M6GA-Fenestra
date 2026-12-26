/* camera.motion.gyro v1 firmware wrappers, EVR/video hooks, init and tick. */
#include "gyro_internal.h"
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
static void *stock_pool_alloc(uint32_t bytes)
{
    return ((void *(*)(uint32_t))(uintptr_t)Z63_GYRO_POOL_ALLOC_FN)(bytes);
}
#else
static uint32_t host_movie_state_fallback(void)
{
    const volatile uint8_t *p = fw_view(Z63_GYRO_MOVIE_STATE_ADDR, 4u);
    return p ? *(const volatile uint32_t *)(const volatile void *)p : 0u;
}
__attribute__((weak)) void *fx_test_gyro_alloc(uint32_t bytes)
{
    static _Alignas(8) uint8_t pool[FX_Z63_GYRO_RING_CAP * sizeof(FxZ63GyroSample)];
    return bytes <= sizeof(pool) ? pool : 0;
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

static int route_is_installed(void)
{
    return fw_route(Z63_GYRO_ROUTE_SITE, Z63_GYRO_ROUTE_STOCK) == FW_ROUTE_READY;
}

void fxi_gyro_close_open_fd(void)
{
    uint32_t fd = atomic_load_explicit(&fxi_gyro_open_fd, memory_order_acquire);
    if (fd == GYRO_OPEN_FD_NONE) return;
    uint32_t expected = fd;
    if (!atomic_compare_exchange_strong_explicit(&fxi_gyro_open_fd, &expected,
                                                 GYRO_OPEN_FD_NONE,
                                                 memory_order_acq_rel, memory_order_acquire))
        return;
    if (atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire) && !fx_port_media_removed())
        (void)fxi_gyro_card_close((int32_t)fd);
}

/* --- Public Port hooks called by gyro_gates.S and services.c --- */
uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj)
{
    if (atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire) &&
        atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire) &&
        atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire)) {
        uint32_t state = fxi_gyro_movie_state();
        uint32_t clip = fxi_gyro_clip_observe(state);
        if (state != 2u) return Z63_GYRO_ROUTE_RESUME;
        if (clip & GYRO_CLIP_SKIP) {
            atomic_fetch_add_explicit(&fxi_gyro.ring.dropped, 1u, memory_order_relaxed);
            return Z63_GYRO_ROUTE_RESUME;
        }
        const volatile uint8_t *raw = fw_view(evr_obj + Z63_GYRO_EVR_SAMPLE_OFFSET, 12u);
        if (!raw) return Z63_GYRO_ROUTE_RESUME;

        GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(clip) % GYRO_CLIPS];
        FxZ63GyroSample sample;
        sample.ticks = fw_ticks();
        for (uint32_t axis = 0u; axis < 6u; ++axis) {
            uint16_t lo = raw[axis * 2u];
            uint16_t hi = raw[axis * 2u + 1u];
            sample.v[axis] = (int16_t)(uint16_t)(lo | (hi << 8));
        }
        sample.clip = fxi_gyro_clip_id(clip);
        if (!(clip & GYRO_CLIP_HAS_SAMPLES)) {
            atomic_store_explicit(&slot->start_ticks, sample.ticks, memory_order_relaxed);
            atomic_store_explicit(&slot->last_ticks, sample.ticks, memory_order_relaxed);
            atomic_store_explicit(&slot->tick_hz, (uint32_t)fw_rate(), memory_order_relaxed);
            atomic_store_explicit(&slot->fps_num,
                atomic_load_explicit(&fxi_gyro_fps_num, memory_order_acquire), memory_order_relaxed);
            atomic_store_explicit(&slot->fps_den,
                atomic_load_explicit(&fxi_gyro_fps_den, memory_order_acquire), memory_order_relaxed);
            atomic_store_explicit(&slot->fps_source,
                atomic_load_explicit(&fxi_gyro_fps_source, memory_order_acquire), memory_order_relaxed);
            atomic_store_explicit(&slot->rec_size,
                read_u32_safe(Z63_GYRO_REC_SIZE_ADDR), memory_order_relaxed);
            atomic_store_explicit(&slot->rec_file_type,
                read_u32_safe(Z63_GYRO_REC_FILE_TYPE_ADDR), memory_order_relaxed);
            if (!fxi_gyro_clip_flag(clip, GYRO_CLIP_HAS_SAMPLES)) return Z63_GYRO_ROUTE_RESUME;
        } else {
            atomic_store_explicit(&slot->last_ticks, sample.ticks, memory_order_release);
        }
        if (!fxi_gyro_ring_push(&fxi_gyro.ring, &sample)) {
            atomic_fetch_add_explicit(&slot->dropped, 1u, memory_order_relaxed);
        } else {
            atomic_fetch_add_explicit(&slot->samples, 1u, memory_order_relaxed);
            atomic_fetch_add_explicit(&fxi_gyro.samples, 1u, memory_order_relaxed);
            if (atomic_fetch_add_explicit(&fxi_gyro.capturing, 1u, memory_order_acq_rel) == 0u) {
                atomic_store_explicit(&fxi_gyro.start_ticks, sample.ticks, memory_order_release);
                atomic_store_explicit(&fxi_gyro.tick_hz, (uint32_t)fw_rate(), memory_order_release);
            }
        }
    }
    return Z63_GYRO_ROUTE_RESUME;
}

void fx_z63_gyro_note_video_open(const char *path, int created)
{
    if (!path || !created ||
        !atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire))
        return;
    uint32_t state = fxi_gyro_movie_state();
    uint32_t clip = fxi_gyro_clip_observe(state);
    if (state == 0u) return;
    uint32_t seq = atomic_load_explicit(&fxi_gyro_video_path_seq, memory_order_acquire);
    if (seq & 1u) return;
    if (!atomic_compare_exchange_strong_explicit(&fxi_gyro_video_path_seq, &seq, seq + 1u,
                                                 memory_order_acq_rel, memory_order_acquire))
        return;
    uint32_t i = 0u;
    for (; i + 1u < FX_Z63_GYRO_VIDEO_PATH_BYTES && path[i]; ++i) fxi_gyro_video_path[i] = path[i];
    fxi_gyro_video_path[i] = '\0';
    if (state <= 2u && !(clip & (GYRO_CLIP_SKIP | GYRO_CLIP_HAS_PATH)) && fxi_gyro_movie_name(fxi_gyro_video_path)) {
        GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(clip) % GYRO_CLIPS];
        for (uint32_t k = 0u; k <= i; ++k) slot->path[k] = fxi_gyro_video_path[k];
        (void)fxi_gyro_clip_flag(clip, GYRO_CLIP_HAS_PATH);
    }
    atomic_store_explicit(&fxi_gyro_video_path_seq, seq + 2u, memory_order_release);
    atomic_fetch_add_explicit(&fxi_gyro.path_captured, 1u, memory_order_relaxed);
}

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
        !route_is_installed()) {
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
        if (!atomic_load_explicit(&fxi_gyro.ring.items, memory_order_acquire)) {
            FxZ63GyroSample *items = (FxZ63GyroSample *)stock_pool_alloc(
                FX_Z63_GYRO_RING_CAP * (uint32_t)sizeof(*items));
            if (!items) return;
            atomic_store_explicit(&fxi_gyro.ring.items, items, memory_order_release);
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
    fxi_gyro_close_open_fd();
    atomic_store_explicit(&fxi_gyro.recording, 0u, memory_order_release);
    fxi_gyro_reset_capture();
    fxi_gyro_clear_video_path();
    atomic_store_explicit(&fxi_gyro.last_live, 0u, memory_order_release);
}

void fx_z63_gyro_init(void)
{
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_open_fd, GYRO_OPEN_FD_NONE, memory_order_release);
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
    if (fxi_gyro_take()) {
        atomic_store_explicit(&fxi_gyro_bound, 0u, memory_order_release);
        atomic_store_explicit(&fxi_gyro_owner, 0u, memory_order_relaxed);
        atomic_store_explicit(&fxi_gyro_generation, 0u, memory_order_relaxed);
        atomic_store_explicit(&fxi_gyro_lease, 0u, memory_order_relaxed);
        atomic_store_explicit(&fxi_gyro_revision, 0u, memory_order_release);
        fxi_gyro_give();
    }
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
    if (!atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire))
        return;
    uint32_t state = fxi_gyro_movie_state();
    (void)fxi_gyro_clip_observe(state);
    uint32_t live = (state == 1u || state == 2u) ? 1u : 0u;
    uint32_t prev_live = atomic_exchange_explicit(&fxi_gyro.last_live, live, memory_order_acq_rel);
    atomic_store_explicit(&fxi_gyro.last_movie_state, state, memory_order_release);
    if (live && !prev_live)
        atomic_fetch_add_explicit(&fxi_gyro.video_start_events, 1u, memory_order_relaxed);
    else if (!live && prev_live)
        atomic_fetch_add_explicit(&fxi_gyro.video_end_events, 1u, memory_order_relaxed);
}
