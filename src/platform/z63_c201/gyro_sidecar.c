#include "gyro_sidecar.h"
#include "save_diag.h"
#include "port.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"

/* Optional in minimal host fixtures; the real Port provides debug_bridge.c. */
extern uint32_t fx_z63_diag_dump_now(FxZ63PortState *) __attribute__((weak));

/* Stock C2.01 OS file service primitives, already hash-pinned by the Port
 * build (JOURNAL_CALLS) and resolved through the same defsym stubs. */
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
extern uint32_t fx_z63_journal_native_remove(const char *);
extern uint32_t fx_z63_pixel_card_rename(const char *, const char *);

#if !defined(__aarch64__)
/* Host fixtures that only link the movie gate need no gyro file I/O: weak
 * fail-closed defaults keep them linking; the Port resolves the strong ones. */
__attribute__((weak)) _Atomic uint32_t fx_z63_gyro_hook_armed;
__attribute__((weak)) int32_t fx_z63_journal_native_open(const char *path, uint32_t flags,
                                                         uint32_t attributes)
{
    (void)path; (void)flags; (void)attributes;
    return -1;
}
__attribute__((weak)) uint32_t fx_z63_journal_native_write(int32_t fd, const void *data,
                                                          uint32_t bytes, uint32_t *done, void *arg)
{
    (void)fd; (void)data; (void)bytes; (void)done; (void)arg;
    return UINT32_C(0x80000001);
}
__attribute__((weak)) uint32_t fx_card_boot_close(void *context, int32_t fd)
{
    (void)context; (void)fd;
    return UINT32_C(0x80000001);
}
__attribute__((weak)) uint32_t fx_z63_journal_native_remove(const char *path)
{
    (void)path;
    return UINT32_C(0x80000001);
}
__attribute__((weak)) uint32_t fx_z63_pixel_card_rename(const char *from, const char *to)
{
    (void)from; (void)to;
    return UINT32_C(0x80000001);
}
#endif

/* Stock movie state: 0 idle, 1 starting, 2 live, 3 stopping. */
static uint32_t movie_state(void)
{
#if defined(__aarch64__)
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0);
#else
    extern uint32_t fx_test_z63_movie_state;
    return fx_test_z63_movie_state;
#endif
}

#if !defined(__aarch64__)
/* Fixtures that never record start with the stock movie state idle. */
__attribute__((weak)) uint32_t fx_test_z63_movie_state;
#endif

static uint64_t tick_count(void)
{
#if defined(__aarch64__)
    uint64_t value;
    __asm__ volatile("mrs %0,cntpct_el0" : "=r"(value));
    return value;
#else
    return 24000000ULL;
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

#define FX_Z63_GYRO_ROUTE_SITE UINT64_C(0x41025464)
#define FX_Z63_GYRO_ROUTE_STOCK UINT32_C(0x14000009)
#define FX_Z63_GYRO_VENEER_BEGIN UINT64_C(0x401a0000)
#define FX_Z63_GYRO_VENEER_END UINT64_C(0x401fd000)
extern uint64_t fx_z63_gyro_evr_gate(uint64_t);
#if !defined(__aarch64__)
__attribute__((weak)) uint64_t fx_z63_gyro_evr_gate(uint64_t evr_obj)
{
    return fx_z63_gyro_evr_hook(evr_obj);
}
__attribute__((weak)) uint32_t fx_test_z63_gyro_route_word(void)
{
    return 0u;
}
#endif

static uint32_t route_site_word(void)
{
#if defined(__aarch64__)
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_GYRO_ROUTE_SITE;
#else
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
    if ((offset & INT32_C(0x02000000)) != 0)
        offset -= INT32_C(0x04000000);
    int64_t target = (int64_t)FX_Z63_GYRO_ROUTE_SITE + (int64_t)offset * INT64_C(4);
    return target >= (int64_t)FX_Z63_GYRO_VENEER_BEGIN &&
           target < (int64_t)FX_Z63_GYRO_VENEER_END;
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

/* Timeline origin: the first live sample of the clip. CAS so the e-VR task
 * and the settings worker agree on one value; UINT64_MAX = not set yet. */
static uint64_t clip_origin(FxZ63GyroSidecar *gyro, uint64_t now)
{
    uint64_t origin = atomic_load_explicit(&gyro->start_ticks, memory_order_acquire);
    while (origin == UINT64_MAX) {
        if (atomic_compare_exchange_weak_explicit(&gyro->start_ticks, &origin, now,
                                                  memory_order_acq_rel, memory_order_acquire))
            return now;
    }
    return origin;
}

static uint32_t ring_push(FxZ63GyroRing *ring, const FxZ63GyroSample *sample)
{
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint32_t next = (head + 1u) % FX_Z63_GYRO_RING_CAP;
    if (next == atomic_load_explicit(&ring->tail, memory_order_acquire)) {
        atomic_fetch_add_explicit(&ring->dropped, 1u, memory_order_relaxed);
        return 0u;
    }
    ring->items[head] = *sample;
    atomic_store_explicit(&ring->head, next, memory_order_release);
    return 1u;
}

static uint32_t ring_pop(FxZ63GyroRing *ring, FxZ63GyroSample *out)
{
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    if (tail == head)
        return 0u;
    *out = ring->items[tail];
    atomic_store_explicit(&ring->tail, (tail + 1u) % FX_Z63_GYRO_RING_CAP, memory_order_release);
    return 1u;
}

static void reset_capture(FxZ63GyroSidecar *gyro)
{
    FxZ63GyroSample sample;
    while (ring_pop(&gyro->ring, &sample)) {
    }
    atomic_store_explicit(&gyro->capturing, 0u, memory_order_release);
    atomic_store_explicit(&gyro->start_ticks, UINT64_MAX, memory_order_release);
    atomic_store_explicit(&gyro->tick_hz, 0u, memory_order_release);
}

static void clear_path(FxZ63GyroSidecar *gyro)
{
    uint32_t seq = atomic_load_explicit(&gyro->path_seq, memory_order_acquire);
    for (;;) {
        if (seq & 1u) {
            seq = atomic_load_explicit(&gyro->path_seq, memory_order_acquire);
            continue;
        }
        if (atomic_compare_exchange_weak_explicit(&gyro->path_seq, &seq, seq + 1u,
                                                  memory_order_acq_rel, memory_order_acquire))
            break;
    }
    gyro->path[0] = '\0';
    atomic_store_explicit(&gyro->path_seq, seq + 2u, memory_order_release);
}

static void store_io_result(FxZ63GyroSidecar *gyro, _Atomic uint32_t *slot, uint32_t rc)
{
    uint32_t expected = 0u;
    atomic_store_explicit(slot, rc, memory_order_release);
    if (rc != 0u)
        (void)atomic_compare_exchange_strong_explicit(&gyro->last_result, &expected, rc,
                                                      memory_order_acq_rel, memory_order_acquire);
}

static void begin_clip_results(FxZ63GyroSidecar *gyro)
{
    atomic_store_explicit(&gyro->rows, 0u, memory_order_release);
    atomic_store_explicit(&gyro->open_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->write_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->close_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->commit_rc, FX_Z63_GYRO_RESULT_NONE, memory_order_release);
    atomic_store_explicit(&gyro->last_result, 0u, memory_order_release);
}

/* Runs on the e-VR task with interrupts live: no card I/O, bounded work. */
uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj)
{
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63GyroSidecar *gyro = port ? &port->gyro : 0;
    /* Only state 2 is a live recording; 1 (starting) and 3 (stopping) would
     * otherwise bleed stale samples into the next clip's timeline. */
    if (gyro && atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire) &&
        atomic_load_explicit(&gyro->app_ready, memory_order_acquire) &&
        atomic_load_explicit(&gyro->enabled, memory_order_acquire) &&
        movie_state() == 2u) {
        FxZ63GyroSample sample;
        uint64_t base = evr_obj + UINT64_C(0x1210);
        sample.ticks = tick_count();
        for (uint32_t axis = 0u; axis < 6u; ++axis) {
            const volatile uint16_t *p = (const volatile uint16_t *)(uintptr_t)(base + axis * 2u);
            sample.v[axis] = (int16_t)*p;
        }
        if (ring_push(&gyro->ring, &sample)) {
            atomic_fetch_add_explicit(&gyro->samples, 1u, memory_order_relaxed);
            if (atomic_fetch_add_explicit(&gyro->capturing, 1u, memory_order_acq_rel) == 0u) {
                (void)clip_origin(gyro, sample.ticks);
                atomic_store_explicit(&gyro->tick_hz, (uint32_t)tick_rate(), memory_order_release);
            }
        }
    }
    return UINT64_C(0x41025488);
}

static int movie_file(const char *path)
{
    uint32_t length = 0u;
    if (!path)
        return 0;
    while (path[length] && length < 260u)
        ++length;
    if (length < 12u || length >= 260u)
        return 0;
    const char *ext = path + length - 4u;
    int mov = ext[0] == '.' && (ext[1] | 0x20) == 'm' && (ext[2] | 0x20) == 'o' && (ext[3] | 0x20) == 'v';
    /* Nikon's C2.01 file-type pool records into .~OV / .~EV / .~P4 and
     * renames on close; accept all three stock recording temporaries. */
    int temporary = ext[0] == '.' && ext[1] == '~' &&
                    ((ext[2] == 'O' && ext[3] == 'V') ||
                     (ext[2] == 'E' && ext[3] == 'V') ||
                     (ext[2] == 'P' && ext[3] == '4'));
    return mov || temporary;
}

/* Snapshot the open gate's sidecar path without racing its seqlock writer. */
static int copy_path(FxZ63GyroSidecar *gyro, char out[FX_Z63_GYRO_PATH_MAX])
{
    for (uint32_t attempt = 0u; attempt < 4u; ++attempt) {
        uint32_t seq = atomic_load_explicit(&gyro->path_seq, memory_order_acquire);
        if (seq & 1u)
            continue;
        memcpy(out, gyro->path, FX_Z63_GYRO_PATH_MAX);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&gyro->path_seq, memory_order_acquire) == seq) {
            out[FX_Z63_GYRO_PATH_MAX - 1u] = '\0';
            return out[0] != '\0';
        }
    }
    out[0] = '\0';
    return 0;
}

/* File-service task context: latch the folder and stem the stock writer is
 * using for this clip, so the sidecar lands beside the video. */
void fx_z63_gyro_note_video_open(const char *path, int created)
{
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63GyroSidecar *gyro = port ? &port->gyro : 0;
    if (!gyro || !atomic_load_explicit(&gyro->app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&gyro->enabled, memory_order_acquire) ||
        !created || movie_state() == 0u || !movie_file(path))
        return;
    uint32_t seq = atomic_load_explicit(&gyro->path_seq, memory_order_acquire);
    if (seq & 1u)
        return;
    if (!atomic_compare_exchange_strong_explicit(&gyro->path_seq, &seq, seq + 1u,
                                                 memory_order_acq_rel, memory_order_acquire))
        return;
    uint32_t slash = 0u, length = 0u;
    while (path[length] && length < FX_Z63_GYRO_PATH_MAX - 6u) {
        if (path[length] == '\\' || path[length] == '/')
            slash = length + 1u;
        ++length;
    }
    if (!path[length] && length > slash && length - slash < FX_Z63_GYRO_STEM_MAX) {
        uint32_t stem = length;
        while (stem > slash && path[stem] != '.')
            --stem;
        if (stem > slash) {
            memcpy(gyro->path, path, stem);
            memcpy(gyro->path + stem, ".gcsv", 6u);
            atomic_store_explicit(&gyro->path_seq, seq + 2u, memory_order_release);
            atomic_fetch_add_explicit(&gyro->path_captured, 1u, memory_order_relaxed);
            return;
        }
    }
    atomic_store_explicit(&gyro->path_seq, seq + 2u, memory_order_release);
}

static size_t append_text(char *out, size_t cap, size_t pos, const char *text)
{
    while (*text && pos + 1u < cap)
        out[pos++] = *text++;
    return pos;
}

static size_t append_u64(char *out, size_t cap, size_t pos, uint64_t value)
{
    char digits[20];
    uint32_t count = 0u;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof(digits));
    while (count && pos + 1u < cap)
        out[pos++] = digits[--count];
    return pos;
}

static size_t append_i16(char *out, size_t cap, size_t pos, int16_t value)
{
    uint64_t magnitude;
    if (value < 0) {
        if (pos + 1u < cap)
            out[pos++] = '-';
        magnitude = (uint64_t)(uint32_t)(-(int32_t)value);
    } else {
        magnitude = (uint64_t)(uint32_t)value;
    }
    return append_u64(out, cap, pos, magnitude);
}

static uint32_t format_line(char *out, uint32_t cap, uint64_t ticks, const int16_t *v)
{
    size_t pos = append_u64(out, cap, 0u, ticks);
    for (uint32_t axis = 0u; axis < 3u; ++axis) {
        pos = append_text(out, cap, pos, ",");
        pos = append_i16(out, cap, pos, v[axis]);
    }
    pos = append_text(out, cap, pos, "\n");
    if (pos < cap)
        out[pos] = '\0';
    return (uint32_t)pos;
}

/* Append text to the sidecar buffer; flush through the stock file service
 * when full. Returns 0 on success. */
static int emit(FxZ63GyroSidecar *gyro, const char *data, uint32_t length)
{
    uint32_t done = 0u;
    while (done < length) {
        uint32_t room = FX_Z63_GYRO_BUF_BYTES - gyro->used;
        uint32_t take = length - done < room ? length - done : room;
        if (!room) {
            uint32_t written = 0u;
            uint32_t rc = fx_z63_journal_native_write(gyro->fd, gyro->buf, gyro->used, &written, 0);
            if (rc != 0u || written != gyro->used) {
                store_io_result(gyro, &gyro->write_rc, rc ? rc : FX_IO);
                return -1;
            }
            store_io_result(gyro, &gyro->write_rc, 0u);
            gyro->used = 0u;
            continue;
        }
        memcpy(gyro->buf + gyro->used, data + done, take);
        gyro->used += take;
        done += take;
        if (gyro->used == FX_Z63_GYRO_BUF_BYTES && done < length) {
            uint32_t written = 0u;
            uint32_t rc = fx_z63_journal_native_write(gyro->fd, gyro->buf, gyro->used, &written, 0);
            if (rc != 0u || written != gyro->used) {
                store_io_result(gyro, &gyro->write_rc, rc ? rc : FX_IO);
                return -1;
            }
            store_io_result(gyro, &gyro->write_rc, 0u);
            gyro->used = 0u;
        }
    }
    return 0;
}

static int flush(FxZ63GyroSidecar *gyro)
{
    uint32_t written = 0u;
    uint32_t rc;
    if (!gyro->used)
        return 0;
    rc = fx_z63_journal_native_write(gyro->fd, gyro->buf, gyro->used, &written, 0);
    if (rc != 0u || written != gyro->used) {
        store_io_result(gyro, &gyro->write_rc, rc ? rc : FX_IO);
        gyro->used = 0u;
        return -1;
    }
    store_io_result(gyro, &gyro->write_rc, 0u);
    gyro->used = 0u;
    return 0;
}

static int close_clip(FxZ63GyroSidecar *gyro)
{
    int failed = flush(gyro) != 0;
    uint32_t closed = fx_card_boot_close(0, gyro->fd);
    gyro->fd = -1;
    atomic_store_explicit(&gyro->recording, 0u, memory_order_release);
    store_io_result(gyro, &gyro->close_rc, closed);
    if (closed != 0u) {
        failed = 1;
    }
    return failed ? -1 : 0;
}

static int make_temp_path(const char *path, char out[FX_Z63_GYRO_PATH_MAX])
{
    uint32_t length = 0u;
    if (!path || !out)
        return 0;
    while (path[length] && length + 1u < FX_Z63_GYRO_PATH_MAX)
        ++length;
    if (path[length] || length < 5u)
        return 0;
    if (path[length - 5u] != '.' || (path[length - 4u] | 0x20) != 'g' ||
        (path[length - 3u] | 0x20) != 'c' || (path[length - 2u] | 0x20) != 's' ||
        (path[length - 1u] | 0x20) != 'v')
        return 0;
    memcpy(out, path, length + 1u);
    out[length - 5u] = '.';
    out[length - 4u] = 't';
    out[length - 3u] = 'm';
    out[length - 2u] = 'p';
    out[length - 1u] = '\0';
    return 1;
}

static int make_header(FxZ63GyroSidecar *gyro, char out[160], uint32_t *length)
{
    size_t pos = append_text(out, 160u, 0u,
        "GYROFLOW IMU LOG\nversion,1.3\nid,Nikon_Z6III_Fenestra\n"
        "orientation,XYZ\ngscale,0.001\ntscale,");
    uint64_t hz = atomic_load_explicit(&gyro->tick_hz, memory_order_acquire);
    if (!hz)
        return 0;
    uint64_t scale = (UINT64_C(1000000000000000) + hz / 2u) / hz;
    pos = append_text(out, 160u, pos, "0.");
    for (uint64_t div = UINT64_C(100000000000000); div; div /= 10u) {
        char digit[2] = { (char)('0' + (scale / div) % 10u), '\0' };
        pos = append_text(out, 160u, pos, digit);
    }
    pos = append_text(out, 160u, pos, "\nt,gx,gy,gz\n");
    if (pos + 1u >= 160u)
        return 0;
    out[pos] = '\0';
    *length = (uint32_t)pos;
    return 1;
}

/* Write only after the stock movie state has left recording. A fresh 0x302
 * temp file and close-before-rename avoid the 0x301 cache persistence trap. */
static int write_clip_after_stop(FxZ63GyroSidecar *gyro)
{
    char path[FX_Z63_GYRO_PATH_MAX];
    char temp[FX_Z63_GYRO_PATH_MAX];
    char header[160];
    uint32_t header_length = 0u;
    uint64_t origin;
    if (!copy_path(gyro, path) || !make_temp_path(path, temp)) {
        store_io_result(gyro, &gyro->open_rc, FX_STATE);
        return -1;
    }
    origin = atomic_load_explicit(&gyro->start_ticks, memory_order_acquire);
    if (origin == UINT64_MAX || !atomic_load_explicit(&gyro->samples, memory_order_acquire)) {
        store_io_result(gyro, &gyro->open_rc, FX_STATE);
        return -1;
    }
    if (!make_header(gyro, header, &header_length)) {
        store_io_result(gyro, &gyro->open_rc, FX_STATE);
        return -1;
    }
    /* The stock rename is no-replace. Remove only our derived temp name first
     * so a retry cannot append to a stale partial file. */
    (void)fx_z63_journal_native_remove(temp);
    int32_t fd = fx_z63_journal_native_open(temp, 0x302u, 0u);
    if (fd < 0) {
        store_io_result(gyro, &gyro->open_rc, (uint32_t)fd);
        return -1;
    }
    store_io_result(gyro, &gyro->open_rc, 0u);
    gyro->fd = fd;
    gyro->used = 0u;
    atomic_store_explicit(&gyro->recording, 1u, memory_order_release);
    if (emit(gyro, header, header_length) != 0)
        goto fail;
    for (;;) {
        FxZ63GyroSample sample;
        char line[FX_Z63_GYRO_LINE_MAX];
        if (!ring_pop(&gyro->ring, &sample))
            break;
        if (sample.ticks < origin)
            continue;
        uint32_t length = format_line(line, sizeof(line), sample.ticks - origin, sample.v);
        if (emit(gyro, line, length) != 0)
            goto fail;
        atomic_fetch_add_explicit(&gyro->rows, 1u, memory_order_release);
    }
    if (close_clip(gyro) != 0)
        goto fail_closed;
    /* Keep the video untouched. The final sidecar is the only existing target
     * that may be removed before the no-replace rename. */
    (void)fx_z63_journal_native_remove(path);
    uint32_t renamed = fx_z63_pixel_card_rename(temp, path);
    store_io_result(gyro, &gyro->commit_rc, renamed);
    if (renamed != 0u) {
        (void)fx_z63_journal_native_remove(temp);
        return -1;
    }
    atomic_fetch_add_explicit(&gyro->clips_done, 1u, memory_order_release);
    return 0;

fail:
    (void)close_clip(gyro);
fail_closed:
    (void)fx_z63_journal_native_remove(temp);
    return -1;
}

/* Settings-worker context (33 ms). Card I/O is deferred until the stop edge. */
void fx_z63_gyro_tick(FxZ63PortState *port)
{
    if (!port)
        return;
    FxZ63GyroSidecar *gyro = &port->gyro;
    if (!atomic_load_explicit(&gyro->app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&gyro->enabled, memory_order_acquire))
        return;
    uint32_t state = movie_state();
    int live = state == 1u || state == 2u;
    uint32_t was_live = atomic_exchange_explicit(&gyro->last_live, live ? 1u : 0u,
                                                 memory_order_acq_rel);
    atomic_store_explicit(&gyro->last_movie_state, state, memory_order_release);
    int started = live && !was_live;
    int ended = !live && was_live;
    if (started) {
        atomic_fetch_add_explicit(&gyro->video_start_events, 1u, memory_order_relaxed);
        begin_clip_results(gyro);
    }
    if (ended) {
        atomic_fetch_add_explicit(&gyro->video_end_events, 1u, memory_order_relaxed);
        (void)write_clip_after_stop(gyro);
        reset_capture(gyro);
        clear_path(gyro);
        if (fx_z63_diag_dump_now)
            (void)fx_z63_diag_dump_now(port);
    }
}

void fx_z63_gyro_init(FxZ63PortState *port)
{
    if (!port)
        return;
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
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
    gyro->path[0] = 0;
    atomic_store_explicit(&gyro->start_ticks, UINT64_MAX, memory_order_release);
}

void fx_z63_gyro_mark_app_ready(FxZ63PortState *port)
{
    if (!port)
        return;
    atomic_store_explicit(&port->gyro.app_ready, 1u, memory_order_release);
}

void fx_z63_gyro_set_enabled(FxZ63PortState *port, int on)
{
    if (!port)
        return;
    FxZ63GyroSidecar *gyro = &port->gyro;
    if (on) {
        if (!atomic_load_explicit(&gyro->app_ready, memory_order_acquire))
            return;
        reset_capture(gyro);
        clear_path(gyro);
        begin_clip_results(gyro);
        atomic_store_explicit(&gyro->last_movie_state, 0u, memory_order_release);
        atomic_store_explicit(&gyro->last_live, 0u, memory_order_release);
        atomic_store_explicit(&gyro->ring.head, 0u, memory_order_seq_cst);
        atomic_store_explicit(&gyro->ring.tail, 0u, memory_order_seq_cst);
        atomic_store_explicit(&gyro->start_ticks, UINT64_MAX, memory_order_release);
        atomic_store_explicit(&gyro->tick_hz, 0u, memory_order_release);
        atomic_store_explicit(&gyro->path_seq, 0u, memory_order_release);
        atomic_store_explicit(&gyro->enabled, 1u, memory_order_release);
        return;
    }
    atomic_store_explicit(&gyro->enabled, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_gyro_hook_armed, 0u, memory_order_release);
    if (atomic_load_explicit(&gyro->app_ready, memory_order_acquire) &&
        atomic_load_explicit(&gyro->recording, memory_order_acquire))
        (void)close_clip(gyro);
    reset_capture(gyro);
    clear_path(gyro);
    atomic_store_explicit(&gyro->last_live, 0u, memory_order_release);
}

void fx_z63_gyro_status(FxZ63PortState *port, uint32_t out[4])
{
    FxZ63GyroSidecar *gyro = port ? &port->gyro : 0;
    if (!gyro) {
        for (uint32_t i = 0u; i < 4u; ++i)
            out[i] = 0u;
        return;
    }
    out[0] = atomic_load_explicit(&gyro->clips_done, memory_order_acquire);
    out[1] = atomic_load_explicit(&gyro->rows, memory_order_acquire);
    out[2] = atomic_load_explicit(&gyro->recording, memory_order_acquire);
    out[3] = atomic_load_explicit(&gyro->last_result, memory_order_acquire);
}

void fx_z63_gyro_debug_snapshot(FxZ63PortState *port, uint32_t out[16])
{
    if (!out)
        return;
    memset(out, 0, sizeof(uint32_t) * 16u);
    if (!port)
        return;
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
    if (!port)
        return;
    FxZ63GyroSidecar *gyro = &port->gyro;
    atomic_store_explicit(&gyro->enabled, 0u, memory_order_release);
    (void)fx_z63_gyro_route_set(port, 0);
    if (atomic_load_explicit(&gyro->app_ready, memory_order_acquire) &&
        atomic_load_explicit(&gyro->recording, memory_order_acquire))
        (void)close_clip(gyro);
    reset_capture(gyro);
    clear_path(gyro);
}
