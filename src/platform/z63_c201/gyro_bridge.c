#include "gyro_bridge.h"

#include "port.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_weak.h"

#if !defined(__aarch64__)
__attribute__((weak)) _Atomic uint32_t fx_z63_gyro_hook_armed;
FX_WEAK_DEF(int32_t, fx_z63_journal_native_open, (const char *path, uint32_t flags, uint32_t attributes))
{
    (void)path; (void)flags; (void)attributes; return -1;
}
FX_WEAK_DEF(void *, fx_card_boot_allocate, (void *context, uint32_t bytes))
{
    static _Alignas(8) uint8_t samples[FX_Z63_GYRO_RING_CAP * sizeof(FxZ63GyroSample)];
    (void)context; return bytes <= sizeof(samples) ? samples : 0;
}
FX_WEAK_DEF(uint32_t, fx_card_boot_close, (void *context, int32_t fd))
{
    (void)context; (void)fd; return UINT32_C(0x80000001);
}
FX_WEAK_DEF(uint32_t, fx_z63_journal_native_remove, (const char *path))
{
    (void)path; return UINT32_C(0x80000001);
}
FX_WEAK_DEF(uint32_t, fx_z63_pixel_card_rename, (const char *from, const char *to))
{
    (void)from; (void)to; return UINT32_C(0x80000001);
}
#endif

#define FX_Z63_GYRO_ROUTE_SITE UINT64_C(0x41025464)
#define FX_Z63_GYRO_ROUTE_STOCK UINT32_C(0x14000009)
#define FX_Z63_GYRO_VENEER_BEGIN UINT64_C(0x401a0000)
#define FX_Z63_GYRO_VENEER_END UINT64_C(0x401fd000)
#define FX_Z63_GYRO_OPEN_FD_NONE UINT32_C(0xffffffff)
#define FX_Z63_GYRO_RAW_PATH_MAX 260u

FX_WEAK_DECL(int, fx_z63_item51_master, (const FxZ63Item51 *));

static _Atomic uint32_t g_lock, g_bound, g_owner, g_generation, g_revision;
static _Atomic uint64_t g_lease;
static _Atomic uint32_t g_open_fd;
static _Atomic uint32_t g_video_path_seq;
static char g_video_path[FX_Z63_GYRO_RAW_PATH_MAX];

/* Recordings are numbered. Samples carry the number, and name and start time
 * are kept per number until the plugin releases it. g_clip holds the number
 * being recorded and what it has so far, in one word, so that the hook, the
 * thread that opens the video and the plugin's thread agree without a lock. */
#define GYRO_CLIPS 8u
#define GYRO_CLIP_HAS_PATH 1u
#define GYRO_CLIP_HAS_SAMPLES 2u
#define GYRO_CLIP_SKIP 4u     /* ended, and no room for the next: it is left out */
#define GYRO_CLIP_SHIFT 3u
#define GYRO_CLIP_MASK (UINT32_MAX >> GYRO_CLIP_SHIFT)
typedef struct {
    _Atomic uint64_t start_ticks;
    _Atomic uint32_t tick_hz, samples, dropped;
    char path[FX_Z63_GYRO_RAW_PATH_MAX];
} GyroClipSlot;
static GyroClipSlot g_clips[GYRO_CLIPS];
static _Atomic uint32_t g_clip, g_clip_oldest;

/* For the status record only: what was seen since the camera started. */
static _Atomic uint32_t g_hook_calls[4], g_state_count, g_last_state, g_open_count, g_open_lock;
static struct { _Atomic uint32_t ms, state; } g_states[FX_Z63_GYRO_TRACE_STATES];
static FxZ63GyroTraceOpen g_opens[FX_Z63_GYRO_TRACE_OPENS];

extern uint64_t fx_z63_gyro_evr_gate(uint64_t);
#if !defined(__aarch64__)
FX_WEAK_DEF(uint64_t, fx_z63_gyro_evr_gate, (uint64_t evr_obj))
{
    return fx_z63_gyro_evr_hook(evr_obj);
}
FX_WEAK_DEF(uint32_t, fx_test_z63_gyro_route_word, (void)) { return 0u; }
#endif

static uint32_t movie_state(void)
{
#if defined(__aarch64__)
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0);
#else
    extern uint32_t fx_test_z63_movie_state;
    return fx_test_z63_movie_state;
#endif
}

static int card_removed(void)
{
#if defined(__aarch64__)
    return fx_z63_port_media_removed();
#else
    extern int fx_test_z63_media_removed;
    return fx_test_z63_media_removed;
#endif
}

#if !defined(__aarch64__)
__attribute__((weak)) uint32_t fx_test_z63_movie_state;
__attribute__((weak)) int fx_test_z63_media_removed, fx_test_z63_video_file_dead;
__attribute__((weak)) uint64_t fx_test_z63_ticks = 24000000ULL;
#endif

static uint64_t tick_count(void)
{
#if defined(__aarch64__)
    uint64_t value;
    __asm__ volatile("mrs %0,cntpct_el0" : "=r"(value));
    return value;
#else
    extern uint64_t fx_test_z63_ticks;
    return fx_test_z63_ticks;
#endif
}

static uint64_t tick_rate(void)
{
#if defined(__aarch64__)
    uint64_t value;
    __asm__ volatile("mrs %0,cntfrq_el0" : "=r"(value));
    return value;
#else
    return 24000000ULL;
#endif
}

static uint32_t tick_ms(void)
{
    uint64_t rate = tick_rate();
    return rate < 1000u ? 0u : (uint32_t)(tick_count() / (rate / 1000u));
}

/* The word above belongs to another recording path: it stays 0 while the button
 * on the camera records. What always happens is that the camera makes a video
 * file, so the files say when a recording runs. One bit per open file, in one
 * word per card; the camera's handle is the card << 16 | the bit.
 *
 * The camera may first make a file only to hold the name, close it at once and
 * open it again to write. A file closed within SHORT_MS therefore keeps the
 * recording open for GAP_MS, in which the same name may come back. */
#define GYRO_FILE_SHORT_MS 1000u
#define GYRO_FILE_GAP_MS 5000u
static _Atomic uint32_t g_video_files[2], g_files_since, g_gap_until, g_dead_since;
static char g_video_stem[FX_Z63_GYRO_RAW_PATH_MAX];

static uint32_t video_file_bit(uint32_t handle)
{
    return (handle >> 16) < 2u && (handle & 0xffffu) < 32u ? UINT32_C(1) << (handle & 0xffffu) : 0u;
}

static uint32_t video_files_open(void)
{
    return atomic_load_explicit(&g_video_files[0], memory_order_acquire) |
        atomic_load_explicit(&g_video_files[1], memory_order_acquire);
}

static void video_files_forget(void)
{
    atomic_store_explicit(&g_video_files[0], 0u, memory_order_release);
    atomic_store_explicit(&g_video_files[1], 0u, memory_order_release);
    atomic_store_explicit(&g_gap_until, 0u, memory_order_release);
    atomic_store_explicit(&g_dead_since, 0u, memory_order_release);
}

/* Reads the camera's own table of open files: bit 0 in use, bit 6 not valid
 * any more. A file whose close was never seen must not keep a recording open. */
static int video_file_alive(void)
{
#if defined(__aarch64__)
    for (uint32_t card = 0u; card < 2u; ++card) {
        uint32_t bits = atomic_load_explicit(&g_video_files[card], memory_order_acquire);
        for (uint32_t i = 0u; i < 30u; ++i) {
            if (!(bits & (UINT32_C(1) << i))) continue;
            uint32_t flags = *(const volatile uint16_t *)(uintptr_t)(UINT64_C(0xa04d51048) +
                (uint64_t)card * 0x3f570u + (uint64_t)i * 0x21c8u);
            if ((flags & 0x41u) == 1u) return 1;
        }
    }
    return 0;
#else
    extern int fx_test_z63_video_file_dead;
    return !fx_test_z63_video_file_dead;
#endif
}

/* 0 idle, 1 starting, 2 recording, 3 stopping, as in the camera's own word. */
static uint32_t recorder_state(void)
{
    if (video_files_open()) {
        if (!card_removed()) {
            if (video_file_alive()) {
                if (atomic_load_explicit(&g_dead_since, memory_order_relaxed))
                    atomic_store_explicit(&g_dead_since, 0u, memory_order_relaxed);
                return 2u;
            }
            /* The camera clears its entry a moment before the close is seen here. */
            uint32_t now = tick_ms() | 1u, since = 0u;
            if (atomic_compare_exchange_strong_explicit(&g_dead_since, &since, now,
                    memory_order_relaxed, memory_order_relaxed) || now - since < GYRO_FILE_GAP_MS)
                return 2u;
        }
        video_files_forget();
    } else {
        uint32_t until = atomic_load_explicit(&g_gap_until, memory_order_acquire);
        if (until) {
            if ((int32_t)(tick_ms() - until) < 0) return 2u;
            (void)atomic_compare_exchange_strong_explicit(&g_gap_until, &until, 0u,
                memory_order_acq_rel, memory_order_relaxed);
        }
    }
    return movie_state();
}

/* The same recording: only the card and the ending may differ. */
static int video_same_name(const char *path)
{
    uint32_t n = 0u;
    if (!path[0] || !g_video_stem[0]) return 0;
    for (n = 1u; n < FX_Z63_GYRO_RAW_PATH_MAX; ++n) {
        if (path[n] != g_video_stem[n]) return 0;
        if (!path[n] || path[n] == '.') return path[n] == '.';
    }
    return 0;
}

static void trace_state(uint32_t state)
{
    if (atomic_load_explicit(&g_last_state, memory_order_relaxed) == state ||
        atomic_exchange_explicit(&g_last_state, state, memory_order_acq_rel) == state)
        return;
    uint32_t n = atomic_fetch_add_explicit(&g_state_count, 1u, memory_order_acq_rel) %
        FX_Z63_GYRO_TRACE_STATES;
    atomic_store_explicit(&g_states[n].ms, tick_ms(), memory_order_relaxed);
    atomic_store_explicit(&g_states[n].state, state, memory_order_release);
}

static int bridge_take(void)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&g_lock, 1u, memory_order_acquire)) {
        if (++tries >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void bridge_give(void)
{
    atomic_store_explicit(&g_lock, 0u, memory_order_release);
}

static int owner_ok(const FxPlatformOwner *owner, uint64_t token)
{
    return owner && token && atomic_load_explicit(&g_bound, memory_order_acquire) &&
        atomic_load_explicit(&g_lease, memory_order_acquire) == token &&
        atomic_load_explicit(&g_owner, memory_order_relaxed) == owner->owner &&
        atomic_load_explicit(&g_generation, memory_order_relaxed) == owner->generation;
}

static uint32_t route_site_word(void)
{
#if defined(__aarch64__)
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_GYRO_ROUTE_SITE;
#else
    extern uint32_t fx_test_z63_gyro_route_word(void);
    return fx_test_z63_gyro_route_word();
#endif
}

static int route_is_installed(void)
{
    uint32_t word = route_site_word();
    if (word == FX_Z63_GYRO_ROUTE_STOCK ||
        (word & UINT32_C(0xfc000000)) != UINT32_C(0x14000000))
        return 0;
    int32_t offset = (int32_t)(word & UINT32_C(0x03ffffff));
    if ((offset & INT32_C(0x02000000)) != 0) offset -= INT32_C(0x04000000);
    int64_t target = (int64_t)FX_Z63_GYRO_ROUTE_SITE + (int64_t)offset * INT64_C(4);
    return target >= (int64_t)FX_Z63_GYRO_VENEER_BEGIN &&
           target < (int64_t)FX_Z63_GYRO_VENEER_END;
}

static uint32_t clip_id(uint32_t word) { return word >> GYRO_CLIP_SHIFT; }

static uint32_t clip_distance(uint32_t newer, uint32_t older)
{
    return (newer - older) & GYRO_CLIP_MASK;
}

static void clip_clear(uint32_t id)
{
    GyroClipSlot *slot = &g_clips[id % GYRO_CLIPS];
    atomic_store_explicit(&slot->start_ticks, UINT64_MAX, memory_order_relaxed);
    atomic_store_explicit(&slot->tick_hz, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->samples, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->dropped, 0u, memory_order_relaxed);
    slot->path[0] = '\0';
}

/* Anyone who looks at the movie state calls this: once the camera has stopped,
 * what was collected belongs to a finished recording and the next number
 * begins. A name without samples stays while the camera is only starting. */
static uint32_t clip_observe(uint32_t state)
{
    trace_state(state);
    uint32_t word = atomic_load_explicit(&g_clip, memory_order_acquire);
    while (state != 2u) {
        uint32_t used = state == 1u ? GYRO_CLIP_HAS_SAMPLES :
            GYRO_CLIP_HAS_SAMPLES | GYRO_CLIP_HAS_PATH;
        if (!(word & (used | GYRO_CLIP_SKIP))) break;
        uint32_t next = (clip_id(word) + 1u) & GYRO_CLIP_MASK;
        uint32_t wanted = clip_distance(next, atomic_load_explicit(
            &g_clip_oldest, memory_order_acquire)) < GYRO_CLIPS ?
            next << GYRO_CLIP_SHIFT : word | GYRO_CLIP_SKIP;
        if (wanted == word) break;
        if (atomic_compare_exchange_weak_explicit(&g_clip, &word, wanted,
                memory_order_acq_rel, memory_order_acquire))
            return wanted;
    }
    return word;
}

/* Sets one flag on the recording in `word`. 0 if another has begun since. */
static int clip_flag(uint32_t word, uint32_t flag)
{
    uint32_t now = word;
    while (!atomic_compare_exchange_weak_explicit(&g_clip, &now, now | flag,
               memory_order_acq_rel, memory_order_acquire))
        if (clip_id(now) != clip_id(word) || (now & GYRO_CLIP_SKIP)) return 0;
    return 1;
}

/* The oldest finished recording. 0 when there is none. */
static int clip_finished(uint32_t *id)
{
    uint32_t word = clip_observe(recorder_state());
    *id = atomic_load_explicit(&g_clip_oldest, memory_order_acquire);
    uint32_t behind = clip_distance(clip_id(word), *id);
    return behind ? behind < GYRO_CLIPS : (word & GYRO_CLIP_SKIP) != 0u;
}

/* Only while nothing is captured. Numbers go on, so an old one is never valid. */
static void clips_reset(void)
{
    uint32_t next = (clip_id(atomic_load_explicit(&g_clip, memory_order_acquire)) + 1u) &
        GYRO_CLIP_MASK;
    for (uint32_t i = 0u; i < GYRO_CLIPS; ++i) clip_clear(i);
    atomic_store_explicit(&g_clip_oldest, next, memory_order_release);
    atomic_store_explicit(&g_clip, next << GYRO_CLIP_SHIFT, memory_order_release);
}

/* .MOV and .NEV, and the names the camera uses while it is still recording. */
static int movie_name(const char *path)
{
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_RAW_PATH_MAX && path[n]) ++n;
    if (n < 4u || n >= FX_Z63_GYRO_RAW_PATH_MAX || path[n - 4u] != '.') return 0;
    char a = path[n - 3u], b = path[n - 2u], c = path[n - 1u];
    if (a == '~') return (b == 'O' && c == 'V') || (b == 'E' && c == 'V') || (b == 'P' && c == '4');
    a = (char)(a | 0x20); b = (char)(b | 0x20); c = (char)(c | 0x20);
    return (a == 'm' && b == 'o' && c == 'v') || (a == 'n' && b == 'e' && c == 'v');
}

int fx_z63_gyro_route_set(FxZ63PortState *port, int on)
{
    if (!port) return -1;
    if (!on) {
        atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
        atomic_store_explicit(&port->gyro.route_installed, 0u, memory_order_release);
        return 0;
    }
    if (!atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&port->gyro.enabled, memory_order_acquire)) {
        atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
        return -1;
    }
    if (!route_is_installed()) {
        atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
        atomic_store_explicit(&port->gyro.route_installed, 0u, memory_order_release);
        return -1;
    }
    atomic_store_explicit(&port->gyro.route_installed, 1u, memory_order_release);
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 1u, memory_order_release);
    return 0;
}

static uint32_t ring_push(FxZ63GyroRing *ring, const FxZ63GyroSample *sample)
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

/* The next sample of recording `id`. Leftovers of older ones are dropped, a
 * newer one ends the search. */
static uint32_t ring_pop_clip(FxZ63GyroRing *ring, uint32_t id, FxZ63GyroSample *out)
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

static uint32_t ring_pop(FxZ63GyroRing *ring, FxZ63GyroSample *out)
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

static void reset_capture(FxZ63GyroSidecar *gyro)
{
    FxZ63GyroSample sample;
    while (ring_pop(&gyro->ring, &sample)) {}
    clips_reset();
    atomic_store_explicit(&gyro->capturing, 0u, memory_order_release);
    atomic_store_explicit(&gyro->start_ticks, UINT64_MAX, memory_order_release);
    atomic_store_explicit(&gyro->tick_hz, 0u, memory_order_release);
}

static void clear_video_path(void)
{
    uint32_t seq = atomic_load_explicit(&g_video_path_seq, memory_order_acquire);
    for (;;) {
        if (seq & 1u) {
            seq = atomic_load_explicit(&g_video_path_seq, memory_order_acquire);
            continue;
        }
        if (atomic_compare_exchange_weak_explicit(&g_video_path_seq, &seq, seq + 1u,
                                                  memory_order_acq_rel, memory_order_acquire))
            break;
    }
    g_video_path[0] = '\0';
    atomic_store_explicit(&g_video_path_seq, seq + 2u, memory_order_release);
}

static void close_open_fd(const FxZ63PortState *port)
{
    uint32_t fd = atomic_load_explicit(&g_open_fd, memory_order_acquire);
    if (fd == FX_Z63_GYRO_OPEN_FD_NONE) return;
    uint32_t expected = fd;
    if (!atomic_compare_exchange_strong_explicit(&g_open_fd, &expected,
                                                 FX_Z63_GYRO_OPEN_FD_NONE,
                                                 memory_order_acq_rel, memory_order_acquire))
        return;
    if (port && atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire))
        (void)fx_card_boot_close(0, (int32_t)fd);
}

uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj)
{
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63GyroSidecar *gyro = port ? &port->gyro : 0;
    if (gyro && atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire) &&
        atomic_load_explicit(&gyro->app_ready, memory_order_acquire) &&
        atomic_load_explicit(&gyro->enabled, memory_order_acquire)) {
        uint32_t state = recorder_state();
        uint32_t clip = clip_observe(state);
        atomic_fetch_add_explicit(&g_hook_calls[state & 3u], 1u, memory_order_relaxed);
        if (state != 2u) return UINT64_C(0x41025488);
        if (clip & GYRO_CLIP_SKIP) {
            atomic_fetch_add_explicit(&gyro->ring.dropped, 1u, memory_order_relaxed);
            return UINT64_C(0x41025488);
        }
        GyroClipSlot *slot = &g_clips[clip_id(clip) % GYRO_CLIPS];
        FxZ63GyroSample sample;
        uint64_t base = evr_obj + UINT64_C(0x1210);
        sample.ticks = tick_count();
        for (uint32_t axis = 0u; axis < 6u; ++axis) {
            const volatile uint16_t *p =
                (const volatile uint16_t *)(uintptr_t)(base + axis * 2u);
            sample.v[axis] = (int16_t)*p;
        }
        sample.clip = clip_id(clip);
        if (!(clip & GYRO_CLIP_HAS_SAMPLES)) {
            /* The start counts even if the buffer has no room for this one. */
            atomic_store_explicit(&slot->start_ticks, sample.ticks, memory_order_relaxed);
            atomic_store_explicit(&slot->tick_hz, (uint32_t)tick_rate(), memory_order_relaxed);
            if (!clip_flag(clip, GYRO_CLIP_HAS_SAMPLES)) return UINT64_C(0x41025488);
        }
        if (!ring_push(&gyro->ring, &sample)) {
            atomic_fetch_add_explicit(&slot->dropped, 1u, memory_order_relaxed);
        } else {
            atomic_fetch_add_explicit(&slot->samples, 1u, memory_order_relaxed);
            atomic_fetch_add_explicit(&gyro->samples, 1u, memory_order_relaxed);
            if (atomic_fetch_add_explicit(&gyro->capturing, 1u, memory_order_acq_rel) == 0u) {
                atomic_store_explicit(&gyro->start_ticks, sample.ticks,
                                      memory_order_release);
                atomic_store_explicit(&gyro->tick_hz, (uint32_t)tick_rate(),
                                      memory_order_release);
            }
        }
    }
    return UINT64_C(0x41025488);
}

void fx_z63_gyro_note_video_open(const char *path, int created)
{
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63GyroSidecar *gyro = port ? &port->gyro : 0;
    if (!gyro || !path ||
        !atomic_load_explicit(&gyro->app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&gyro->enabled, memory_order_acquire) ||
        !created)
        return;
    uint32_t state = recorder_state();
    uint32_t clip = clip_observe(state);
    if (state == 0u) return;
    uint32_t seq = atomic_load_explicit(&g_video_path_seq, memory_order_acquire);
    if (seq & 1u) return;
    if (!atomic_compare_exchange_strong_explicit(&g_video_path_seq, &seq, seq + 1u,
                                                 memory_order_acq_rel, memory_order_acquire))
        return;
    uint32_t i = 0u;
    for (; i + 1u < FX_Z63_GYRO_RAW_PATH_MAX && path[i]; ++i) g_video_path[i] = path[i];
    g_video_path[i] = '\0';
    /* One recording can open several files: a proxy, the second card, the next
     * part of a long one. The first name goes with the first sample. */
    if (state <= 2u && !(clip & (GYRO_CLIP_SKIP | GYRO_CLIP_HAS_PATH)) && movie_name(g_video_path)) {
        GyroClipSlot *slot = &g_clips[clip_id(clip) % GYRO_CLIPS];
        for (uint32_t k = 0u; k <= i; ++k) slot->path[k] = g_video_path[k];
        (void)clip_flag(clip, GYRO_CLIP_HAS_PATH);
    }
    atomic_store_explicit(&g_video_path_seq, seq + 2u, memory_order_release);
    atomic_fetch_add_explicit(&gyro->path_captured, 1u, memory_order_relaxed);
}

void fx_z63_gyro_video_opened(const char *path, uint32_t flags, int stream,
                              uint32_t result)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !path ||
        !atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&port->gyro.enabled, memory_order_acquire))
        return;
    uint32_t state = movie_state();
    /* The camera makes a file either through its own call for that, or with an
     * ordinary open that asks for a new one. A recording can come from both. */
    int created = stream || (flags & UINT32_C(0x300)) != 0u;
    int video = movie_name(path);
    uint32_t bit = result & UINT32_C(0x80000000) ? 0u : video_file_bit(result);
    int writes = created || (flags & 3u) != 0u;
    int same = video && video_same_name(path);
    /* Playback and later changes to a finished video open the file as well. */
    int named = video && bit && (created || (writes && same && recorder_state() == 2u));
    if (state == 0u && !(writes && video)) return;
    if (named) {
        int first = !video_files_open();
        if (first && !same) atomic_store_explicit(&g_gap_until, 0u, memory_order_release);
        (void)clip_observe(recorder_state());
        if (first) atomic_store_explicit(&g_files_since, tick_ms(), memory_order_relaxed);
        atomic_fetch_or_explicit(&g_video_files[result >> 16], bit, memory_order_acq_rel);
        atomic_store_explicit(&g_gap_until, 0u, memory_order_release);
        if (first) {
            uint32_t n = 0u;
            for (; n + 1u < FX_Z63_GYRO_RAW_PATH_MAX && path[n]; ++n) g_video_stem[n] = path[n];
            g_video_stem[n] = '\0';
        }
        fx_z63_gyro_note_video_open(path, 1);
    }
    if (!created && !video) return;
    /* Two threads can open files. An entry is left out rather than waited for. */
    if (atomic_exchange_explicit(&g_open_lock, 1u, memory_order_acquire)) return;
    uint32_t count = atomic_load_explicit(&g_open_count, memory_order_relaxed), i = 0u;
    FxZ63GyroTraceOpen *entry = &g_opens[count % FX_Z63_GYRO_TRACE_OPENS];
    entry->ms = tick_ms();
    entry->state = state;
    entry->flags = flags;
    entry->result = result;
    entry->kind = (created ? FX_Z63_GYRO_OPEN_NEW : 0u) |
        (stream ? FX_Z63_GYRO_OPEN_STREAM : 0u) | (named ? FX_Z63_GYRO_OPEN_NAMED : 0u);
    for (; i + 1u < FX_Z63_GYRO_TRACE_PATH_BYTES && path[i]; ++i) entry->path[i] = path[i];
    for (; i < FX_Z63_GYRO_TRACE_PATH_BYTES; ++i) entry->path[i] = '\0';
    atomic_store_explicit(&g_open_count, count + 1u, memory_order_release);
    atomic_store_explicit(&g_open_lock, 0u, memory_order_release);
}

/* Also when the switch was turned off meanwhile, and when the close failed:
 * the camera is done with the file either way. */
void fx_z63_gyro_video_closed(uint32_t handle)
{
    uint32_t bit = video_file_bit(handle), now = tick_ms();
    if (!bit || !(atomic_load_explicit(&g_video_files[handle >> 16], memory_order_acquire) & bit))
        return;
    /* The gap is set before the file is taken off, so that no one looks between. */
    if (now - atomic_load_explicit(&g_files_since, memory_order_relaxed) < GYRO_FILE_SHORT_MS)
        atomic_store_explicit(&g_gap_until, (now + GYRO_FILE_GAP_MS) | 1u, memory_order_release);
    (void)atomic_fetch_and_explicit(&g_video_files[handle >> 16], ~bit, memory_order_acq_rel);
    (void)clip_observe(recorder_state());
    if (atomic_exchange_explicit(&g_open_lock, 1u, memory_order_acquire)) return;
    uint32_t count = atomic_load_explicit(&g_open_count, memory_order_relaxed);
    for (uint32_t back = 1u; back <= FX_Z63_GYRO_TRACE_OPENS && back <= count; ++back) {
        FxZ63GyroTraceOpen *entry = &g_opens[(count - back) % FX_Z63_GYRO_TRACE_OPENS];
        if (entry->result != handle || !(entry->kind & FX_Z63_GYRO_OPEN_NAMED)) continue;
        if (!(entry->kind & FX_Z63_GYRO_OPEN_CLOSED)) {
            uint32_t ms = now - entry->ms;
            entry->kind |= FX_Z63_GYRO_OPEN_CLOSED |
                (ms > 0xffffffu ? 0xffffffu : ms) << FX_Z63_GYRO_OPEN_MS_SHIFT;
        }
        break;
    }
    atomic_store_explicit(&g_open_lock, 0u, memory_order_release);
}

static void fill_trace(const FxZ63PortState *port, FxZ63GyroTrace *out)
{
    const FxZ63GyroSidecar *gyro = &port->gyro;
    memset(out, 0, sizeof(*out));
    out->movie_state = recorder_state();
    trace_state(out->movie_state);
    out->now_ms = tick_ms();
    out->tick_hz = (uint32_t)tick_rate();
    out->enabled = atomic_load_explicit(&gyro->enabled, memory_order_acquire);
    out->app_ready = atomic_load_explicit(&gyro->app_ready, memory_order_acquire);
    out->route_installed = atomic_load_explicit(&gyro->route_installed, memory_order_acquire);
    out->hook_armed = atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire);
    for (uint32_t i = 0u; i < 4u; ++i)
        out->hook_calls[i] = atomic_load_explicit(&g_hook_calls[i], memory_order_relaxed);
    out->samples = atomic_load_explicit(&gyro->samples, memory_order_acquire);
    out->ring_dropped = atomic_load_explicit(&gyro->ring.dropped, memory_order_acquire);
    out->state_count = atomic_load_explicit(&g_state_count, memory_order_acquire);
    for (uint32_t i = 0u; i < FX_Z63_GYRO_TRACE_STATES; ++i) {
        out->states[i].state = atomic_load_explicit(&g_states[i].state, memory_order_acquire);
        out->states[i].ms = atomic_load_explicit(&g_states[i].ms, memory_order_relaxed);
    }
    if (!atomic_exchange_explicit(&g_open_lock, 1u, memory_order_acquire)) {
        out->open_count = atomic_load_explicit(&g_open_count, memory_order_relaxed);
        memcpy(out->opens, g_opens, sizeof(out->opens));
        atomic_store_explicit(&g_open_lock, 0u, memory_order_release);
    }
    out->revision = out->state_count + out->open_count;
}

void fx_z63_gyro_init(FxZ63PortState *port)
{
    if (!port) return;
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
    atomic_store_explicit(&g_open_fd, FX_Z63_GYRO_OPEN_FD_NONE, memory_order_release);
    clear_video_path();
    video_files_forget();
    clips_reset();
    FxZ63GyroSidecar *gyro = &port->gyro;
    gyro->fd = -1;
    gyro->used = 0u;
    atomic_store_explicit(&gyro->enabled, 0u, memory_order_release);
    atomic_store_explicit(&gyro->app_ready, 0u, memory_order_release);
    atomic_store_explicit(&gyro->capturing, 0u, memory_order_release);
    atomic_store_explicit(&gyro->recording, 0u, memory_order_release);
    atomic_store_explicit(&gyro->clips_done, 0u, memory_order_release);
    atomic_store_explicit(&gyro->last_result, 0u, memory_order_release);
    atomic_store_explicit(&gyro->open_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->write_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->close_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->commit_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->video_start_events, 0u, memory_order_release);
    atomic_store_explicit(&gyro->video_end_events, 0u, memory_order_release);
    atomic_store_explicit(&gyro->samples, 0u, memory_order_release);
    atomic_store_explicit(&gyro->path_captured, 0u, memory_order_release);
    atomic_store_explicit(&gyro->rows, 0u, memory_order_release);
    atomic_store_explicit(&gyro->tick_hz, 0u, memory_order_release);
    atomic_store_explicit(&gyro->path_seq, 0u, memory_order_release);
    atomic_store_explicit(&gyro->route_installed, 0u, memory_order_release);
    atomic_store_explicit(&gyro->last_movie_state, 0u, memory_order_release);
    atomic_store_explicit(&gyro->last_live, 0u, memory_order_release);
    atomic_store_explicit(&gyro->ring.head, 0u, memory_order_release);
    atomic_store_explicit(&gyro->ring.tail, 0u, memory_order_release);
    atomic_store_explicit(&gyro->ring.dropped, 0u, memory_order_release);
    gyro->path[0] = '\0';
    atomic_store_explicit(&gyro->start_ticks, UINT64_MAX, memory_order_release);
    if (bridge_take()) {
        atomic_store_explicit(&g_bound, 0u, memory_order_release);
        atomic_store_explicit(&g_owner, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_generation, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_lease, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_revision, 0u, memory_order_release);
        bridge_give();
    }
}

void fx_z63_gyro_mark_app_ready(FxZ63PortState *port)
{
    if (!port) return;
    atomic_store_explicit(&port->gyro.app_ready, 1u, memory_order_release);
}

void fx_z63_gyro_set_enabled(FxZ63PortState *port, int on)
{
    if (!port) return;
    FxZ63GyroSidecar *gyro = &port->gyro;
    if (on) {
        if (!atomic_load_explicit(&gyro->app_ready, memory_order_acquire)) return;
        if (!atomic_load_explicit(&gyro->ring.items, memory_order_acquire)) {
            FxZ63GyroSample *items = fx_card_boot_allocate(
                0, FX_Z63_GYRO_RING_CAP * (uint32_t)sizeof(*items));
            if (!items) return;
            atomic_store_explicit(&gyro->ring.items, items, memory_order_release);
        }
        reset_capture(gyro);
        clear_video_path();
        atomic_store_explicit(&gyro->recording, 0u, memory_order_release);
        atomic_store_explicit(&gyro->last_movie_state, 0u, memory_order_release);
        atomic_store_explicit(&gyro->last_live, 0u, memory_order_release);
        atomic_store_explicit(&gyro->ring.head, 0u, memory_order_seq_cst);
        atomic_store_explicit(&gyro->ring.tail, 0u, memory_order_seq_cst);
        atomic_store_explicit(&gyro->enabled, 1u, memory_order_release);
        return;
    }
    atomic_store_explicit(&gyro->enabled, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
    video_files_forget();
    close_open_fd(port);
    atomic_store_explicit(&gyro->recording, 0u, memory_order_release);
    reset_capture(gyro);
    clear_video_path();
    atomic_store_explicit(&gyro->last_live, 0u, memory_order_release);
}

static void gyro_status(FxZ63PortState *port, uint32_t out[4])
{
    FxZ63GyroSidecar *gyro = port ? &port->gyro : 0;
    if (!gyro) {
        for (uint32_t i = 0u; i < 4u; ++i) out[i] = 0u;
        return;
    }
    out[0] = atomic_load_explicit(&gyro->clips_done, memory_order_acquire);
    out[1] = atomic_load_explicit(&gyro->rows, memory_order_acquire);
    out[2] = atomic_load_explicit(&gyro->recording, memory_order_acquire);
    out[3] = atomic_load_explicit(&gyro->last_result, memory_order_acquire);
}

void fx_z63_gyro_debug_snapshot(FxZ63PortState *port, uint32_t out[16])
{
    if (!out) return;
    memset(out, 0, sizeof(uint32_t) * 16u);
    if (!port) return;
    FxZ63GyroSidecar *gyro = &port->gyro;
    out[0] = atomic_load_explicit(&gyro->enabled, memory_order_acquire);
    out[1] = atomic_load_explicit(&gyro->app_ready, memory_order_acquire);
    out[2] = atomic_load_explicit(&gyro->route_installed, memory_order_acquire);
    out[3] = atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire);
    out[4] = atomic_load_explicit(&gyro->samples, memory_order_acquire);
    out[5] = atomic_load_explicit(&gyro->ring.dropped, memory_order_acquire);
    out[6] = atomic_load_explicit(&gyro->video_start_events, memory_order_acquire);
    out[7] = atomic_load_explicit(&gyro->video_end_events, memory_order_acquire);
    out[8] = atomic_load_explicit(&gyro->path_captured, memory_order_acquire);
    out[9] = atomic_load_explicit(&gyro->rows, memory_order_acquire);
    out[10] = atomic_load_explicit(&gyro->recording, memory_order_acquire);
    out[11] = atomic_load_explicit(&gyro->open_rc, memory_order_acquire);
    out[12] = atomic_load_explicit(&gyro->write_rc, memory_order_acquire);
    out[13] = atomic_load_explicit(&gyro->close_rc, memory_order_acquire);
    out[14] = atomic_load_explicit(&gyro->commit_rc, memory_order_acquire);
    out[15] = atomic_load_explicit(&gyro->last_result, memory_order_acquire);
}

void fx_z63_gyro_finish(FxZ63PortState *port)
{
    if (!port) return;
    fx_z63_gyro_set_enabled(port, 0);
    (void)fx_z63_gyro_route_set(port, 0);
}

static void copy_video_path(char out[FX_Z63_GYRO_RAW_PATH_MAX], uint32_t *seq_out)
{
    for (uint32_t attempt = 0u; attempt < 4u; ++attempt) {
        uint32_t seq = atomic_load_explicit(&g_video_path_seq, memory_order_acquire);
        if (seq & 1u) continue;
        for (uint32_t i = 0u; i < FX_Z63_GYRO_RAW_PATH_MAX; ++i) out[i] = g_video_path[i];
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&g_video_path_seq, memory_order_acquire) == seq) {
            out[FX_Z63_GYRO_RAW_PATH_MAX - 1u] = '\0';
            if (seq_out) *seq_out = seq;
            return;
        }
    }
    out[0] = '\0';
    if (seq_out) *seq_out = 0u;
}

static void fill_status(const FxZ63PortState *port, FxZ63GyroStatus *out)
{
    memset(out, 0, sizeof(*out));
    const FxZ63GyroSidecar *gyro = &port->gyro;
    out->start_ticks = atomic_load_explicit(&gyro->start_ticks, memory_order_acquire);
    out->revision = atomic_load_explicit(&g_revision, memory_order_acquire);
    out->writable = atomic_load_explicit(&gyro->app_ready, memory_order_acquire) &&
        (!FX_WEAK_HOOK_PRESENT(fx_z63_item51_master) || fx_z63_item51_master(&port->item51)) ? 1u : 0u;
    out->enabled = atomic_load_explicit(&gyro->enabled, memory_order_acquire);
    out->app_ready = atomic_load_explicit(&gyro->app_ready, memory_order_acquire);
    out->route_installed =
        atomic_load_explicit(&gyro->route_installed, memory_order_acquire);
    out->hook_armed = atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire);
    out->recording = atomic_load_explicit(&gyro->recording, memory_order_acquire);
    out->clips_done = atomic_load_explicit(&gyro->clips_done, memory_order_acquire);
    out->rows = atomic_load_explicit(&gyro->rows, memory_order_acquire);
    out->last_error = atomic_load_explicit(&gyro->last_result, memory_order_acquire);
    out->movie_state = recorder_state();
    out->samples = atomic_load_explicit(&gyro->samples, memory_order_acquire);
    out->ring_dropped = atomic_load_explicit(&gyro->ring.dropped, memory_order_acquire);
    uint32_t head = atomic_load_explicit(&gyro->ring.head, memory_order_acquire);
    uint32_t tail = atomic_load_explicit(&gyro->ring.tail, memory_order_acquire);
    out->ring_count = head >= tail ? head - tail : FX_Z63_GYRO_RING_CAP - tail + head;
    out->tick_hz = atomic_load_explicit(&gyro->tick_hz, memory_order_acquire);
    out->path_sequence = atomic_load_explicit(&g_video_path_seq, memory_order_acquire);
    out->video_start_events =
        atomic_load_explicit(&gyro->video_start_events, memory_order_acquire);
    out->video_end_events =
        atomic_load_explicit(&gyro->video_end_events, memory_order_acquire);
    out->path_captured = atomic_load_explicit(&gyro->path_captured, memory_order_acquire);
    out->open_rc = atomic_load_explicit(&gyro->open_rc, memory_order_acquire);
    out->write_rc = atomic_load_explicit(&gyro->write_rc, memory_order_acquire);
    out->close_rc = atomic_load_explicit(&gyro->close_rc, memory_order_acquire);
    out->commit_rc = atomic_load_explicit(&gyro->commit_rc, memory_order_acquire);
    out->last_movie_state =
        atomic_load_explicit(&gyro->last_movie_state, memory_order_acquire);
    out->last_live = atomic_load_explicit(&gyro->last_live, memory_order_acquire);
}

static int path_ok(const char *path)
{
    if (!path || !path[0]) return 0;
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && path[n]) ++n;
    return n > 0u && n < FX_Z63_GYRO_PATH_BYTES;
}

FxResult fx_z63_gyro_resource(void *context, uint32_t op, const FxNamedBinding *binding,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *request, FxServiceReply *reply)
{
    (void)context; (void)binding;
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie) return FX_BUSY;
        if (!bridge_take()) return FX_BUSY;
        FxResult result = FX_OK;
        if (!(owner->capabilities & FX_SDK_BINDING)) result = FX_CAPABILITY;
        else if (atomic_load_explicit(&g_bound, memory_order_acquire)) result = FX_BUSY;
        else {
            atomic_store_explicit(&g_owner, owner->owner, memory_order_relaxed);
            atomic_store_explicit(&g_generation, owner->generation, memory_order_relaxed);
            atomic_store_explicit(&g_lease, token, memory_order_relaxed);
            atomic_store_explicit(&g_revision, 1u, memory_order_release);
            atomic_store_explicit(&g_open_fd, FX_Z63_GYRO_OPEN_FD_NONE,
                                  memory_order_release);
            atomic_store_explicit(&g_bound, 1u, memory_order_release);
            *cookie = token;
        }
        bridge_give();
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        uint32_t bound_here = 0u;
        if (bridge_take()) {
            if (*cookie == token || op == FX_RESOURCE_PANIC) {
                atomic_store_explicit(&g_bound, 0u, memory_order_release);
                atomic_store_explicit(&g_owner, 0u, memory_order_relaxed);
                atomic_store_explicit(&g_generation, 0u, memory_order_relaxed);
                atomic_store_explicit(&g_lease, 0u, memory_order_relaxed);
                *cookie = 0u;
                bound_here = 1u;
            }
            bridge_give();
        }
        if (bound_here) close_open_fd(fx_z63_port_state());
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !request || !reply) return FX_ARGUMENT;
    if (!owner_ok(owner, token) || *cookie != token) return FX_STALE;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_INTERRUPTED;
    uint32_t command = (uint32_t)request->arg[2];
    if (command == FX_Z63_GYRO_STATUS) {
        if (request->bytes || !reply) return FX_ARGUMENT;
        uint32_t status[4];
        gyro_status(port, status);
        memcpy(reply->data, status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_STATUS_V2) {
        if (request->bytes) return FX_ARGUMENT;
        if (!bridge_take()) return FX_BUSY;
        FxZ63GyroStatus status;
        fill_status(port, &status);
        atomic_store_explicit(&g_revision, status.revision, memory_order_relaxed);
        bridge_give();
        memcpy(reply->data, &status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_SAMPLE_READ) {
        FxZ63GyroReadRequest request_data;
        if (request->bytes != sizeof(request_data)) return FX_ARGUMENT;
        memcpy(&request_data, request->data, sizeof(request_data));
        if (!request_data.max_samples || request_data.max_samples > 48u ||
            request_data.reserved)
            return FX_ARGUMENT;
        FxZ63GyroSampleWire out[48];
        uint32_t count = 0u;
        for (; count < request_data.max_samples; ++count) {
            FxZ63GyroSample sample;
            if (!ring_pop(&port->gyro.ring, &sample)) break;
            out[count].ticks = sample.ticks;
            for (uint32_t axis = 0u; axis < 3u; ++axis)
                out[count].v[axis] = sample.v[axis];
        }
        if (count) memcpy(reply->data, out, count * (uint32_t)sizeof(out[0]));
        reply->value[0] = count;
        reply->bytes = count * (uint32_t)sizeof(out[0]);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_VIDEO_PATH) {
        if (request->bytes) return FX_ARGUMENT;
        char path[FX_Z63_GYRO_RAW_PATH_MAX];
        uint32_t seq = 0u;
        copy_video_path(path, &seq);
        memcpy(reply->data, path, sizeof(path));
        reply->value[0] = seq;
        reply->bytes = (uint32_t)sizeof(path);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_CLIP_DONE) {
        if (request->bytes) return FX_ARGUMENT;
        reset_capture(&port->gyro);
        clear_video_path();
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_CLIP_GET) {
        if (request->bytes) return FX_ARGUMENT;
        uint32_t id;
        if (!clip_finished(&id)) return FX_OK;
        GyroClipSlot *slot = &g_clips[id % GYRO_CLIPS];
        FxZ63GyroClip clip;
        memset(&clip, 0, sizeof(clip));
        clip.id = id;
        clip.start_ticks = atomic_load_explicit(&slot->start_ticks, memory_order_acquire);
        clip.tick_hz = atomic_load_explicit(&slot->tick_hz, memory_order_acquire);
        clip.samples = atomic_load_explicit(&slot->samples, memory_order_acquire);
        clip.dropped = atomic_load_explicit(&slot->dropped, memory_order_acquire);
        memcpy(clip.path, slot->path, sizeof(clip.path));
        clip.path[sizeof(clip.path) - 1u] = '\0';
        memcpy(reply->data, &clip, sizeof(clip));
        reply->value[0] = 1u;
        reply->bytes = (uint32_t)sizeof(clip);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_TRACE) {
        if (request->bytes) return FX_ARGUMENT;
        FxZ63GyroTrace trace;
        fill_trace(port, &trace);
        memcpy(reply->data, &trace, sizeof(trace));
        reply->bytes = (uint32_t)sizeof(trace);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_CLIP_SAMPLES || command == FX_Z63_GYRO_CLIP_RELEASE) {
        FxZ63GyroClipRequest wanted;
        uint32_t id, count = 0u;
        FxZ63GyroSample sample;
        if (request->bytes != sizeof(wanted)) return FX_ARGUMENT;
        memcpy(&wanted, request->data, sizeof(wanted));
        if (!clip_finished(&id) || wanted.id != id) return FX_STALE;
        if (command == FX_Z63_GYRO_CLIP_RELEASE) {
            if (wanted.max_samples) return FX_ARGUMENT;
            while (ring_pop_clip(&port->gyro.ring, id, &sample)) {}
            clip_clear(id);
            uint32_t word = atomic_load_explicit(&g_clip, memory_order_acquire);
            atomic_store_explicit(&g_clip_oldest, (id + 1u) & GYRO_CLIP_MASK,
                                  memory_order_release);
            /* It was the newest too, so nothing follows until the camera is idle. */
            if (id == clip_id(word)) (void)clip_observe(recorder_state());
            return FX_OK;
        }
        if (!wanted.max_samples ||
            wanted.max_samples > FX_SERVICE_BYTES / sizeof(FxZ63GyroSampleWire))
            return FX_ARGUMENT;
        while (count < wanted.max_samples && ring_pop_clip(&port->gyro.ring, id, &sample)) {
            FxZ63GyroSampleWire wire;
            memset(&wire, 0, sizeof(wire));
            wire.ticks = sample.ticks;
            for (uint32_t axis = 0u; axis < 3u; ++axis) wire.v[axis] = sample.v[axis];
            memcpy(reply->data + count * sizeof(wire), &wire, sizeof(wire));
            ++count;
        }
        reply->value[0] = count;
        reply->bytes = count * (uint32_t)sizeof(FxZ63GyroSampleWire);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_PUBLISH) {
        if (request->bytes != sizeof(FxZ63GyroPublish)) return FX_ARGUMENT;
        FxZ63GyroPublish published;
        memcpy(&published, request->data, sizeof(published));
        if (!bridge_take()) return FX_BUSY;
        FxZ63GyroSidecar *gyro = &port->gyro;
        atomic_store_explicit(&gyro->clips_done, published.clips_done, memory_order_release);
        atomic_store_explicit(&gyro->rows, published.rows, memory_order_release);
        atomic_store_explicit(&gyro->recording, published.recording ? 1u : 0u,
                              memory_order_release);
        atomic_store_explicit(&gyro->last_result, published.last_error, memory_order_release);
        atomic_store_explicit(&gyro->open_rc, published.open_rc, memory_order_release);
        atomic_store_explicit(&gyro->write_rc, published.write_rc, memory_order_release);
        atomic_store_explicit(&gyro->close_rc, published.close_rc, memory_order_release);
        atomic_store_explicit(&gyro->commit_rc, published.commit_rc, memory_order_release);
        atomic_store_explicit(&gyro->video_start_events, published.video_start_events,
                              memory_order_release);
        atomic_store_explicit(&gyro->video_end_events, published.video_end_events,
                              memory_order_release);
        atomic_store_explicit(&gyro->path_captured, published.path_captured,
                              memory_order_release);
        atomic_store_explicit(&gyro->last_movie_state, published.last_movie_state,
                              memory_order_release);
        atomic_store_explicit(&gyro->last_live, published.last_live, memory_order_release);
        uint32_t revision = atomic_load_explicit(&g_revision, memory_order_acquire);
        atomic_store_explicit(&g_revision, revision + 1u, memory_order_release);
        bridge_give();
        return FX_OK;
    }
    if (command < FX_Z63_GYRO_FILE_OPEN || command > FX_Z63_GYRO_FILE_RENAME)
        return FX_ARGUMENT;
    if (!atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire))
        return FX_INTERRUPTED;
    if (command == FX_Z63_GYRO_FILE_OPEN) {
        FxZ63GyroFileOpen file;
        if (request->bytes != sizeof(file)) return FX_ARGUMENT;
        memcpy(&file, request->data, sizeof(file));
        if (!path_ok(file.path) || file.flags != 0x302u || file.attributes)
            return FX_ARGUMENT;
        if (atomic_load_explicit(&g_open_fd, memory_order_acquire) !=
            FX_Z63_GYRO_OPEN_FD_NONE)
            return FX_BUSY;
        int32_t fd = fx_z63_journal_native_open(file.path, file.flags, file.attributes);
        reply->value[0] = (uint32_t)fd;
        if (fd >= 0)
            atomic_store_explicit(&g_open_fd, (uint32_t)fd, memory_order_release);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_FILE_WRITE) {
        FxZ63GyroFileWrite write;
        if (request->bytes != sizeof(write)) return FX_ARGUMENT;
        memcpy(&write, request->data, sizeof(write));
        if (!write.bytes || write.bytes > FX_Z63_GYRO_WRITE_BYTES) return FX_ARGUMENT;
        if (write.handle != atomic_load_explicit(&g_open_fd, memory_order_acquire))
            return FX_STALE;
        uint32_t done = 0u;
        uint32_t rc = fx_z63_journal_native_write((int32_t)write.handle,
                                                  write.data, write.bytes, &done, 0);
        reply->value[0] = rc ? rc : (done == write.bytes ? 0u : FX_IO);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_FILE_CLOSE) {
        FxZ63GyroFileHandle handle;
        if (request->bytes != sizeof(handle)) return FX_ARGUMENT;
        memcpy(&handle, request->data, sizeof(handle));
        uint32_t expected = atomic_load_explicit(&g_open_fd, memory_order_acquire);
        if (handle.handle == FX_Z63_GYRO_HANDLE_ANY) handle.handle = expected;
        if (handle.handle != expected || expected == FX_Z63_GYRO_OPEN_FD_NONE)
            return FX_STALE;
        if (!atomic_compare_exchange_strong_explicit(&g_open_fd, &expected,
                                                     FX_Z63_GYRO_OPEN_FD_NONE,
                                                     memory_order_acq_rel, memory_order_acquire))
            return FX_STALE;
        reply->value[0] = fx_card_boot_close(0, (int32_t)handle.handle);
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_FILE_REMOVE) {
        FxZ63GyroFilePath file;
        if (request->bytes != sizeof(file)) return FX_ARGUMENT;
        memcpy(&file, request->data, sizeof(file));
        if (!path_ok(file.path)) return FX_ARGUMENT;
        reply->value[0] = fx_z63_journal_native_remove(file.path);
        return FX_OK;
    }
    FxZ63GyroFileRename rename_request;
    if (request->bytes != sizeof(rename_request)) return FX_ARGUMENT;
    memcpy(&rename_request, request->data, sizeof(rename_request));
    if (!path_ok(rename_request.from) || !path_ok(rename_request.to)) return FX_ARGUMENT;
    reply->value[0] = fx_z63_pixel_card_rename(rename_request.from, rename_request.to);
    return FX_OK;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int gyro_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        fx_z63_gyro_set_enabled(port, 1);
        if (atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire) &&
            fx_z63_gyro_route_set(port, 1) < 0) {
            fx_z63_gyro_set_enabled(port, 0);
            return -1;
        }
        return 0;
    }
    if (op == Z63_GATE_OP_ROLLBACK) {
        fx_z63_gyro_set_enabled(port, 0);
        (void)fx_z63_gyro_route_set(port, 0);
        return 0;
    }
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && atomic_load_explicit(&port->gyro.enabled, memory_order_acquire) != 0u;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(gyro_gcsv, {
    .id_code = Z63_FEATURE_GYRO_GCSV,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_IS_ENABLED,
    .control = gyro_gate_ctrl,
});
