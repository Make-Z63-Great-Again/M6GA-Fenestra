/* camera.motion.gyro v1 module service core state, math, ring & lease logic.
 * Ported from origin/dev-all-features-20261224:src/platform/z63_c201/gyro_bridge.{c,h}
 * to the v0.4.0 FxZ63ModuleService architecture, with backwards-compatible
 * fps/sample-rate/tscale/gscale metadata reporting for .gcsv headers. */
#include "gyro_internal.h"
#include "../z63_ext_abi.h"

/* Hidden visibility guarantees PIE-safe ADRP+:lo12: access in gyro_gates.S. */
__attribute__((visibility("hidden"))) _Atomic uint32_t fx_z63_gyro_hook_armed;

__attribute__((visibility("hidden"))) FxZ63GyroState fxi_gyro;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_lock;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_bound;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_owner;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_generation;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_revision;
__attribute__((visibility("hidden"))) _Atomic uint64_t fxi_gyro_lease;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_video_path_seq;
__attribute__((visibility("hidden"))) char fxi_gyro_video_path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
__attribute__((visibility("hidden"))) GyroClipSlot fxi_gyro_clips[GYRO_CLIPS];
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_clip;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_clip_oldest;

/* Current video frame-rate / scale calibration config (updated via op 15 or
 * fx_z63_gyro_set_video_fps). Defaults to uncalibrated 0.001 rad/s/LSB. */
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_fps_num;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_fps_den;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_fps_source;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_base_gscale_ppb = FX_Z63_GYRO_BASE_GSCALE_PPB;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_ref_fps_num;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_ref_fps_den;
__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_scale_calibrated;

/* --- Pure integer math for .gcsv tscale, sample rate and fps-scaled gscale --- */
static uint64_t gcd_u64(uint64_t a, uint64_t b)
{
    while (b != 0u) {
        uint64_t t = a % b;
        a = b;
        b = t;
    }
    return a ? a : 1u;
}

/* Compute round(a * b / c) using only 64-bit arithmetic (avoids __udivti3). */
static uint64_t mul_div_round_u64(uint64_t a, uint64_t b, uint64_t c)
{
    if (!a || !b || !c) return 0u;
    uint64_t g1 = gcd_u64(a, c);
    a /= g1;
    c /= g1;
    uint64_t g2 = gcd_u64(b, c);
    b /= g2;
    c /= g2;
    uint64_t q = a / c;
    uint64_t r = a % c;
    if (q > UINT64_MAX / b) return UINT64_MAX;
    uint64_t hi = q * b;
    uint64_t lo;
    if (r <= UINT64_MAX / b) {
        uint64_t prod = r * b;
        uint64_t half = c / 2u;
        if (prod <= UINT64_MAX - half) prod += half;
        lo = prod / c;
    } else {
        uint64_t rs = r, cs = c;
        while (rs > UINT64_MAX / b && cs > 1u) {
            rs >>= 1;
            cs >>= 1;
        }
        lo = cs ? (rs * b + cs / 2u) / cs : 0u;
    }
    return hi > UINT64_MAX - lo ? UINT64_MAX : hi + lo;
}

uint64_t fxi_gyro_calc_tscale_fs(uint32_t tick_hz)
{
    if (!tick_hz) return 0u;
    uint64_t hz = tick_hz;
    return (GYRO_TS_SECOND_FS + hz / 2u) / hz;
}

uint32_t fxi_gyro_calc_sample_rate_hz(uint32_t samples, uint64_t duration_ticks, uint32_t tick_hz)
{
    if (samples < 2u || !duration_ticks || !tick_hz) return 0u;
    uint64_t rate = mul_div_round_u64((uint64_t)(samples - 1u), (uint64_t)tick_hz, duration_ticks);
    return rate > UINT32_MAX ? UINT32_MAX : (uint32_t)rate;
}

int fxi_gyro_fps_pair_valid(uint32_t num, uint32_t den)
{
    if (!num && !den) return 1;
    if (!num || !den) return 0;
    return (uint64_t)num <= (uint64_t)den * 1000u;
}

uint32_t fxi_gyro_calc_gscale_ppb(uint32_t base_ppb, uint32_t fps_num, uint32_t fps_den,
                                  uint32_t ref_num, uint32_t ref_den, uint32_t *out_scaled)
{
    if (out_scaled) *out_scaled = 0u;
    if (!base_ppb) base_ppb = FX_Z63_GYRO_BASE_GSCALE_PPB;
    if (!fps_num || !fps_den || !ref_num || !ref_den) return base_ppb;
    /* scaled = base_ppb * (fps_num / fps_den) / (ref_num / ref_den) */
    uint64_t step1 = mul_div_round_u64((uint64_t)base_ppb, (uint64_t)fps_num, (uint64_t)fps_den);
    if (step1 == UINT64_MAX) return base_ppb;
    uint64_t scaled = mul_div_round_u64(step1, (uint64_t)ref_den, (uint64_t)ref_num);
    if (!scaled || scaled > UINT32_MAX) return base_ppb;
    if (out_scaled) *out_scaled = 1u;
    return (uint32_t)scaled;
}

/* --- Synchronization and ownership helpers --- */
int fxi_gyro_take(void)
{
    return !atomic_exchange_explicit(&fxi_gyro_lock, 1u, memory_order_acquire);
}

/* Hooks never spin or wait for card operations. Keep the short stream
 * critical sections separate from the service/lease lock. */
static atomic_flag stream = ATOMIC_FLAG_INIT;
static _Atomic uint32_t stop_pending;

int fxi_gyro_stream_try(void)
{
    return !atomic_flag_test_and_set_explicit(&stream, memory_order_acquire);
}

void fxi_gyro_stream_give(void)
{
    atomic_flag_clear_explicit(&stream, memory_order_release);
}

int fxi_gyro_allowed(void)
{
    return video_feature_on(Z63_FEATURE_GYRO_GCSV);
}

void fxi_gyro_shutdown(void)
{
    (void)fx_z63_gyro_route_set(0);
    atomic_store_explicit(&fxi_gyro_bound, 0u, memory_order_release);
    fx_z63_gyro_set_enabled(0);
    atomic_store_explicit(&fxi_gyro.app_ready, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro_lease, 0u, memory_order_relaxed);
}

void fxi_gyro_give(void)
{
    /* A master shutdown racing an in-flight write is completed by the
     * service lock holder. Never close a descriptor under a writer. */
    for (;;) {
        if (atomic_exchange_explicit(&stop_pending, 0u, memory_order_acq_rel))
            fxi_gyro_shutdown();
        atomic_store_explicit(&fxi_gyro_lock, 0u, memory_order_seq_cst);
        if (!atomic_load_explicit(&stop_pending, memory_order_seq_cst) || !fxi_gyro_take()) return;
    }
}

static void gyro_stop(void)
{
    (void)fx_z63_gyro_route_set(0);
    atomic_store_explicit(&stop_pending, 1u, memory_order_seq_cst);
    if (!atomic_exchange_explicit(&fxi_gyro_lock, 1u, memory_order_seq_cst))
        fxi_gyro_give();
}

static int owner_ok(const FxPlatformOwner *owner, uint64_t token)
{
    return owner && token &&
        atomic_load_explicit(&fxi_gyro_bound, memory_order_acquire) &&
        atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire) == token &&
        atomic_load_explicit(&fxi_gyro_owner, memory_order_relaxed) == owner->owner &&
        atomic_load_explicit(&fxi_gyro_generation, memory_order_relaxed) == owner->generation;
}

/* --- Per-clip slot tracking (lock-free single-word coordination) --- */
uint32_t fxi_gyro_clip_id(uint32_t word) { return word >> GYRO_CLIP_SHIFT; }

static uint32_t clip_distance(uint32_t newer, uint32_t older)
{
    return (newer - older) & GYRO_CLIP_MASK;
}

/* A delayed hook must never charge a miss to a new recording or a reused slot.
 * The upper word names the active clip; the lower word counts lock misses. */
static _Atomic uint64_t stream_misses, result_misses;
/* An empty take can reuse a clip number. Tag its losses with the recorder
 * session until the path or EVR stream identifies this slot. */
static _Atomic uint64_t early_result_misses[GYRO_CLIPS];

static void note_miss(_Atomic uint64_t *counter, uint32_t word)
{
    if ((word & GYRO_CLIP_SKIP) || !(word & (GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES))) return;
    uint64_t tag = atomic_load_explicit(counter, memory_order_relaxed);
    while ((tag >> 32) == fxi_gyro_clip_id(word) && (uint32_t)tag != UINT32_MAX)
        if (atomic_compare_exchange_weak_explicit(counter, &tag, tag + 1u,
                memory_order_relaxed, memory_order_relaxed)) return;
}

void fxi_gyro_missed_sample(uint32_t word)
{
    atomic_fetch_add_explicit(&fxi_gyro.ring.dropped, 1u, memory_order_relaxed);
    note_miss(&stream_misses, word);
}

void fxi_gyro_missed_result(uint32_t entry, uint32_t session)
{
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    if (fxi_gyro_clip_id(word) != fxi_gyro_clip_id(entry) || (word & GYRO_CLIP_SKIP)) return;
    uint32_t advance = fxi_gyro_other_session(word, session) ? 1u : 0u;
    if (!advance && (word & (GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES))) {
        note_miss(&result_misses, word);
        return;
    }
    if (!session) return;
    uint32_t index = (fxi_gyro_clip_id(word) + advance) % GYRO_CLIPS;
    _Atomic uint64_t *counter = &early_result_misses[index];
    uint64_t tag = atomic_load_explicit(counter, memory_order_relaxed);
    while (atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire) == word &&
           fxi_gyro_movie_snapshot().session == session) {
        uint32_t count = (tag >> 32) == session ? (uint32_t)tag : 0u;
        if (count == UINT32_MAX || atomic_compare_exchange_weak_explicit(counter, &tag,
                ((uint64_t)session << 32) | (count + 1u), memory_order_relaxed, memory_order_relaxed)) return;
    }
}

/* Results preceding both the first sample and the path are a private suffix
 * of the FIFO. An abandoned take must not publish a clip, consume capacity
 * or contaminate the next take. The stream lock also protects the consumer. */
void fxi_gyro_sync_unbound(uint32_t word, uint32_t session)
{
    if (word & (GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES | GYRO_CLIP_SKIP)) return;
    GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(word) % GYRO_CLIPS];
    uint32_t prior = atomic_load_explicit(&slot->session, memory_order_relaxed);
    if (!prior || prior == session) return;
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    ring->result_head = (ring->result_head - slot->result_rows) & ring->result_mask;
    slot->result_rows = slot->result_lost = 0u;
    atomic_store_explicit(&slot->session, 0u, memory_order_relaxed);
}

void fxi_gyro_clip_timing(uint32_t id, FxZ63GyroClipTiming *out)
{
    const GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    *out = (FxZ63GyroClipTiming){.version = FX_Z63_GYRO_TIMING_VERSION,
        .id = id, .tick_hz = atomic_load_explicit(&slot->tick_hz, memory_order_relaxed)};
    if (slot->open_ticks != UINT64_MAX) {
        out->open_ticks = slot->open_ticks;
        out->flags |= FX_Z63_GYRO_TIMING_OPEN;
    }
    if (atomic_load_explicit(&slot->samples, memory_order_relaxed)) {
        out->first_ticks = atomic_load_explicit(&slot->start_ticks, memory_order_relaxed);
        out->last_ticks = atomic_load_explicit(&slot->last_ticks, memory_order_relaxed);
        out->flags |= FX_Z63_GYRO_TIMING_SAMPLES;
    }
    if (slot->stop_ticks != UINT64_MAX) {
        out->stop_ticks = slot->stop_ticks;
        out->flags |= FX_Z63_GYRO_TIMING_STOP;
    }
}

void fxi_gyro_clip_clear(uint32_t id)
{
    GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    slot->open_ticks = slot->stop_ticks = UINT64_MAX;
    atomic_store_explicit(&slot->session, 0u, memory_order_relaxed);
    slot->motion_stamp = slot->motion_serial = 0;
    slot->result_rows = slot->result_read = slot->result_lost = 0;
    slot->motion_rows = slot->motion_read = slot->motion_lost = 0;
    atomic_store_explicit(&slot->start_ticks, UINT64_MAX, memory_order_relaxed);
    atomic_store_explicit(&slot->last_ticks, UINT64_MAX, memory_order_relaxed);
    atomic_store_explicit(&slot->tick_hz, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->samples, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->dropped, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->fps_num, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->fps_den, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->fps_source, FX_Z63_GYRO_FPS_SRC_UNKNOWN, memory_order_relaxed);
    atomic_store_explicit(&slot->rec_size, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->rec_file_type, 0u, memory_order_relaxed);
    slot->base_ppb = slot->ref_num = slot->ref_den = slot->calibrated = 0u;
    memset(slot->path, 0, sizeof(slot->path));
}

uint32_t fxi_gyro_clip_observe(FxZ63RecordingSnapshot take)
{
    fxi_gyro_pending_open(take);
    /* Two recordings can pass between callbacks. A pathless sample still
     * belongs to its own take, even when no idle tick separated them. */
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    fxi_gyro_sync_unbound(word, take.phase == 2u ? take.session : 0u);
    if (fxi_gyro_other_session(word, take.session)) return fxi_gyro_clip_transition(0u, UINT64_MAX);
    return take.phase == 2u ? word : fxi_gyro_clip_transition(take.phase, UINT64_MAX);
}

/* Stream lock held. A deferred create retains the original boundary tick. */
uint32_t fxi_gyro_clip_transition(uint32_t state, uint64_t ticks)
{
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    while (state != 2u) {
        uint32_t used = state == 1u ? GYRO_CLIP_HAS_SAMPLES :
            (GYRO_CLIP_HAS_SAMPLES | GYRO_CLIP_HAS_PATH);
        if (!(word & (used | GYRO_CLIP_SKIP))) break;
        uint32_t next = (fxi_gyro_clip_id(word) + 1u) & GYRO_CLIP_MASK;
        uint32_t wanted = clip_distance(next, atomic_load_explicit(
            &fxi_gyro_clip_oldest, memory_order_acquire)) < GYRO_CLIPS ?
            (next << GYRO_CLIP_SHIFT) : (word | GYRO_CLIP_SKIP);
        if (wanted == word) break;
        if (atomic_compare_exchange_weak_explicit(&fxi_gyro_clip, &word, wanted,
                memory_order_acq_rel, memory_order_acquire)) {
            if (!(word & GYRO_CLIP_SKIP)) {
                GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(word) % GYRO_CLIPS];
                slot->stop_ticks = ticks == UINT64_MAX ? fw_ticks() : ticks;
                uint64_t prev = atomic_exchange_explicit(&stream_misses,
                    (uint64_t)next << 32, memory_order_relaxed);
                atomic_fetch_add_explicit(&slot->dropped, (uint32_t)prev, memory_order_relaxed);
                uint64_t lost = (uint32_t)atomic_exchange_explicit(&result_misses,
                    (uint64_t)next << 32, memory_order_relaxed);
                uint64_t early = atomic_exchange_explicit(
                    &early_result_misses[fxi_gyro_clip_id(word) % GYRO_CLIPS], 0u, memory_order_relaxed);
                if ((early >> 32) == atomic_load_explicit(&slot->session, memory_order_relaxed))
                    lost += (uint32_t)early;
                slot->result_lost += lost > UINT32_MAX - slot->result_lost ?
                    UINT32_MAX - slot->result_lost : (uint32_t)lost;
            }
            return wanted;
        }
    }
    return word;
}

int fxi_gyro_clip_flag(uint32_t word, uint32_t flag)
{
    uint32_t now = word;
    while (!atomic_compare_exchange_weak_explicit(&fxi_gyro_clip, &now, now | flag,
               memory_order_acq_rel, memory_order_acquire))
        if (fxi_gyro_clip_id(now) != fxi_gyro_clip_id(word) || (now & GYRO_CLIP_SKIP)) return 0;
    return 1;
}

int fxi_gyro_clip_finished(uint32_t *id)
{
    uint32_t word = fxi_gyro_clip_observe(fxi_gyro_movie_snapshot());
    *id = atomic_load_explicit(&fxi_gyro_clip_oldest, memory_order_acquire);
    uint32_t behind = clip_distance(fxi_gyro_clip_id(word), *id);
    return behind ? behind < GYRO_CLIPS : (word & GYRO_CLIP_SKIP) != 0u;
}

void fxi_gyro_clips_reset(void)
{
    uint32_t next = (fxi_gyro_clip_id(atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire)) + 1u) &
        GYRO_CLIP_MASK;
    for (uint32_t i = 0u; i < GYRO_CLIPS; ++i) {
        fxi_gyro_clip_clear(i);
        atomic_store_explicit(&early_result_misses[i], 0u, memory_order_relaxed);
    }
    atomic_store_explicit(&stream_misses, (uint64_t)next << 32, memory_order_relaxed);
    atomic_store_explicit(&result_misses, (uint64_t)next << 32, memory_order_relaxed);
    atomic_store_explicit(&fxi_gyro_clip_oldest, next, memory_order_release);
    atomic_store_explicit(&fxi_gyro_clip, next << GYRO_CLIP_SHIFT, memory_order_release);
}

int fxi_gyro_movie_name(const char *path)
{
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_VIDEO_PATH_BYTES && path[n]) ++n;
    if (n < 4u || n >= FX_Z63_GYRO_VIDEO_PATH_BYTES || path[n - 4u] != '.') return 0;
    char a = path[n - 3u], b = path[n - 2u], c = path[n - 1u];
    if (a == '~') return (b == 'O' && c == 'V') || (b == 'E' && c == 'V') || (b == 'P' && c == '4');
    a = (char)(a | 0x20); b = (char)(b | 0x20); c = (char)(c | 0x20);
    return (a == 'm' && b == 'o' && c == 'v') || (a == 'n' && b == 'e' && c == 'v') ||
           (a == 'm' && b == 'p' && c == '4');
}

/* --- Sample ring buffer (single-slot-reserved lock-free SPSC) --- */
uint32_t fxi_gyro_ring_push(FxZ63GyroRing *ring, const FxZ63GyroSample *sample)
{
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint32_t next = (head + 1u) % FX_Z63_GYRO_RING_CAP;
    if (next == atomic_load_explicit(&ring->tail, memory_order_acquire)) {
        atomic_fetch_add_explicit(&ring->dropped, 1u, memory_order_relaxed);
        return 0u;
    }
    FxZ63GyroSample *items = atomic_load_explicit(&ring->items, memory_order_acquire);
    if (!items) return 0u;
    items[head] = *sample;
    atomic_store_explicit(&ring->head, next, memory_order_release);
    return 1u;
}

uint32_t fxi_gyro_ring_pop_clip(FxZ63GyroRing *ring, uint32_t id, FxZ63GyroSample *out)
{
    const FxZ63GyroSample *items = atomic_load_explicit(&ring->items, memory_order_acquire);
    if (!items) return 0u;
    for (;;) {
        uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
        uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
        if (tail == head) return 0u;
        uint32_t ahead = clip_distance(items[tail].clip, id);
        if (ahead && ahead < GYRO_CLIPS) return 0u;
        *out = items[tail];
        atomic_store_explicit(&ring->tail, (tail + 1u) % FX_Z63_GYRO_RING_CAP,
                              memory_order_release);
        if (!ahead) return 1u;
    }
}

uint32_t fxi_gyro_ring_pop(FxZ63GyroRing *ring, FxZ63GyroSample *out)
{
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    if (tail == head) return 0u;
    const FxZ63GyroSample *items = atomic_load_explicit(&ring->items, memory_order_acquire);
    if (!items) return 0u;
    *out = items[tail];
    atomic_store_explicit(&ring->tail, (tail + 1u) % FX_Z63_GYRO_RING_CAP,
                          memory_order_release);
    return 1u;
}

void fxi_gyro_reset_capture(void)
{
    /* The stream lock excludes producers while discarding the queue. */
    uint32_t head = atomic_load_explicit(&fxi_gyro.ring.head, memory_order_acquire);
    atomic_store_explicit(&fxi_gyro.ring.tail, head, memory_order_release);
    fxi_gyro.ring.last_history = 0;
    fxi_gyro.ring.motion_head = fxi_gyro.ring.motion_tail = 0;
    fxi_gyro.ring.result_head = fxi_gyro.ring.result_tail = 0;
    fxi_gyro_clips_reset();
    atomic_store_explicit(&fxi_gyro.capturing, 0u, memory_order_release);
    atomic_store_explicit(&fxi_gyro.start_ticks, UINT64_MAX, memory_order_release);
    atomic_store_explicit(&fxi_gyro.tick_hz, 0u, memory_order_release);
}

void fxi_gyro_clear_video_path(void)
{
    uint32_t seq = atomic_load_explicit(&fxi_gyro_video_path_seq, memory_order_acquire);
    for (;;) {
        if (seq & 1u) {
            seq = atomic_load_explicit(&fxi_gyro_video_path_seq, memory_order_acquire);
            continue;
        }
        if (atomic_compare_exchange_weak_explicit(&fxi_gyro_video_path_seq, &seq, seq + 1u,
                                                  memory_order_acq_rel, memory_order_acquire))
            break;
    }
    memset(fxi_gyro_video_path, 0, sizeof(fxi_gyro_video_path));
    atomic_store_explicit(&fxi_gyro_video_path_seq, seq + 2u, memory_order_release);
}

void fxi_gyro_copy_video_path(char out[FX_Z63_GYRO_VIDEO_PATH_BYTES], uint32_t *seq_out)
{
    for (uint32_t attempt = 0u; attempt < 4u; ++attempt) {
        uint32_t seq = atomic_load_explicit(&fxi_gyro_video_path_seq, memory_order_acquire);
        if (seq & 1u) continue;
        for (uint32_t i = 0u; i < FX_Z63_GYRO_VIDEO_PATH_BYTES; ++i) out[i] = fxi_gyro_video_path[i];
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&fxi_gyro_video_path_seq, memory_order_acquire) == seq) {
            out[FX_Z63_GYRO_VIDEO_PATH_BYTES - 1u] = '\0';
            if (seq_out) *seq_out = seq;
            return;
        }
    }
    out[0] = '\0';
    if (seq_out) *seq_out = 0u;
}

static FxResult gyro_attach(const FxPlatformOwner *owner, uint64_t token)
{
    const uint32_t required = FX_SDK_BINDING | FX_SDK_FILES;
    if ((owner->capabilities & required) != required) return FX_CAPABILITY;
    if (atomic_load_explicit(&fxi_gyro_bound, memory_order_acquire)) return FX_BUSY;
    if (!fxi_gyro_allowed()) return FX_INTERRUPTED;
    if (!fxi_gyro_routes_ready()) return FX_CAPABILITY;
    if (!fxi_gyro_stream_try()) return FX_BUSY;
    fx_z63_gyro_init();
    fx_z63_gyro_mark_app_ready();
    fx_z63_gyro_set_enabled(1);
    FxResult result = FX_OK;
    if (!atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire)) result = FX_BUDGET;
    else if (!fxi_gyro_allowed() || fx_z63_gyro_route_set(1)) result = FX_INTERRUPTED;
    if (result == FX_OK) {
        atomic_store_explicit(&fxi_gyro_owner, owner->owner, memory_order_relaxed);
        atomic_store_explicit(&fxi_gyro_generation, owner->generation, memory_order_relaxed);
        atomic_store_explicit(&fxi_gyro_lease, token, memory_order_relaxed);
        atomic_store_explicit(&fxi_gyro_revision, 1u, memory_order_release);
        atomic_store_explicit(&fxi_gyro_bound, 1u, memory_order_release);
    }
    fxi_gyro_stream_give();
    if (result != FX_OK) fxi_gyro_shutdown();
    return result;
}

static FxResult gyro_shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                            const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !token) return FX_ARGUMENT;
    if (!fxi_gyro_take()) return FX_BUSY;
    FxResult result = FX_OK;
    if (op == FX_RESOURCE_ATTACH) {
        result = gyro_attach(owner, token);
    } else if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        /* The Core can still hold an old lease after stop_all. */
        if (owner_ok(owner, token)) {
            if (op == FX_RESOURCE_DETACH) fxi_gyro_finalize_pending();
            fxi_gyro_shutdown();
        }
    } else if (op != FX_RESOURCE_CALL || !q || !a) {
        result = FX_ARGUMENT;
    } else if (!owner_ok(owner, token)) {
        result = FX_STALE;
    } else if (!fxi_gyro_allowed() || !atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire)) {
        fxi_gyro_shutdown();
        result = FX_INTERRUPTED;
    } else {
        uint32_t cmd = (uint32_t)q->arg[2];
        if (cmd == FX_Z63_GYRO_CLIP_RELEASE) {
            result = fxi_gyro_release(q, a);
        } else if ((cmd == FX_Z63_GYRO_CLIP_GET && q->bytes) ||
            cmd == FX_Z63_GYRO_WRITE_PACKETS ||
            (cmd >= FX_Z63_GYRO_FILE_OPEN && cmd <= FX_Z63_GYRO_FILE_RENAME)) {
            result = fxi_gyro_call(cmd, q, a);
        } else if (fxi_gyro_stream_try()) {
            result = fxi_gyro_call(cmd, q, a);
            fxi_gyro_stream_give();
        } else result = FX_BUSY;
    }
    fxi_gyro_give();
    return result;
}

const FxZ63ModuleService fx_z63_gyro_service = {.shared = gyro_shared, .stop = gyro_stop};
