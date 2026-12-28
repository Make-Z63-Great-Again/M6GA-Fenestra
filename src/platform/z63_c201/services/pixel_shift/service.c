/* Bounded directory and I/O service. The WLM owns group policy and decoding. */
#include "photo_ready.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "port_pixel_shift.h"
#include "fenestra_memory.h"
#include "fenestra_resources.h"
#include "port_card_dma.h"
#include <stdatomic.h>

extern int fx_card_port_card_mounted(void);

enum { SCAN_DEPTH = 3, FREE = 0, IN_CALL, STOPPING };
static _Atomic uint32_t lease;
static struct {
    uint32_t depth, count, complete, seeking;
    int32_t fd[SCAN_DEPTH];
    char path[SCAN_DEPTH][FX_Z63_PIXEL_SHIFT_PATH_BYTES];
    struct {
        char path[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
        uint64_t size;
    } file[FX_Z63_PIXEL_SHIFT_MAX_FRAMES];
    FxZ63PixelShiftSelection selection;
} scan;

static FxResult close_dir(void)
{
    int32_t fd = scan.fd[--scan.depth];
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    FxResult closed = FX_PORT_FN(FX_PORT_CARD_DIR_CLOSE, uint32_t (*)(int32_t))(fd) ? FX_CLOSE : FX_OK;
    return fx_z63_app_ready() ? closed : FX_INTERRUPTED;
}

static FxResult end_job(void);

static FxResult reset_scan(void)
{
    FxResult result = end_job();
    while (scan.depth) {
        FxResult rc = close_dir();
        if (rc != FX_OK) result = rc;
    }
    memset(&scan, 0, sizeof(scan));
    return result;
}

static void stop(void)
{
    /* Never close a handle under an in-flight directory call. */
    if (atomic_exchange(&lease, STOPPING) == FREE) {
        (void)reset_scan();
        lease = FREE;
    }
}

static int allowed(void)
{
    return lease == IN_CALL && photo_feature_on(Z63_FEATURE_PIXEL_SHIFT) && !fx_port_media_removed();
}

static FxResult open_dir(const char *path)
{
    if (!allowed()) return FX_INTERRUPTED;
    int32_t fd = -1;
    uint32_t rc = fx_port_card_dir_open(path, &fd);
    if (rc == UINT32_C(0x80000010)) return FX_EMPTY;
    if (rc || fd < 0) return FX_IO;
    scan.fd[scan.depth++] = fd;
    return FX_OK;
}

static FxResult begin_scan(FxServiceReply *a)
{
    FxResult rc = reset_scan();
    if (rc != FX_OK) return rc;
    if (!fx_card_port_card_mounted()) return FX_INTERRUPTED;
    memcpy(scan.path[0], "A:\\DCIM", sizeof("A:\\DCIM"));
    scan.path[0][0] = fx_port_active_drive();
    rc = open_dir(scan.path[0]);
    if (rc != FX_OK && rc != FX_EMPTY) return rc;
    scan.complete = rc == FX_EMPTY;
    /* The camera preference seeds the group size only. It proves no shift. */
    if (!allowed()) return FX_INTERRUPTED;
    const volatile uint32_t *item = (const volatile uint32_t *)fw_view(Z63_PXS_GROUP_VALUE, sizeof(uint32_t));
    const uint32_t group = item ? *item : UINT32_MAX;
    const FxZ63PixelShiftScanBegin begin = {group <= 3u ? group : UINT32_MAX, 0u};
    memcpy(a->data, &begin, sizeof(begin));
    a->bytes = sizeof(begin);
    return FX_OK;
}

/* Reopen the directory on demand. Never keep a cursor open while the user
 * browses a full window. A single checked frame anchors a split group. */
static FxResult continue_scan(FxServiceReply *a)
{
    if (!scan.complete || scan.count != FX_Z63_PIXEL_SHIFT_MAX_FRAMES || scan.selection.count > 1u)
        return FX_STATE;
    uint32_t selected = scan.selection.count;
    uint32_t anchor = selected ? scan.selection.scan_index[0] : scan.count - 1u;
    char path[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
    memcpy(path, scan.file[anchor].path, sizeof(path));
    uint64_t size = scan.file[anchor].size;
    FxResult rc = begin_scan(a);
    if (rc != FX_OK) return rc;
    memcpy(scan.file[0].path, path, sizeof(path));
    scan.file[0].size = size;
    scan.seeking = 1u + selected;
    return FX_OK;
}

static uint32_t entry_name(const uint8_t *raw, char *name)
{
    fx_port_decode_module_dirent_name(raw, name, FX_Z63_PIXEL_SHIFT_PATH_BYTES);
    uint32_t len = 0u;
    while (name[len] && name[len] != ':' && name[len] != '?' && name[len] != '*') ++len;
    if (!len || name[len] || name[len - 1u] == '.' || name[len - 1u] == ' ') return 0;
    return len;
}

static FxResult next_entry(uint32_t limit, FxServiceReply *a)
{
    if (!scan.depth && !scan.complete) return FX_STATE;
    FxZ63PixelShiftScanEntry out = {.index = UINT32_MAX};
    for (uint32_t n = 0; scan.depth && n < limit; ++n) {
        if (!allowed()) return FX_INTERRUPTED;
        uint32_t level = scan.depth - 1u;
        _Alignas(8) uint8_t raw[0x220] = {0};
        uint32_t rc = fx_port_card_dir_next(scan.fd[level], raw);
        if (!allowed()) return FX_INTERRUPTED;
        if (rc == UINT32_C(0x80000030)) {
            FxResult closed = close_dir();
            if (closed != FX_OK) return closed;
            continue;
        }
        if (rc) return FX_IO;
        if (raw[0x20e] & 0x08u) continue;
        char name[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
        const uint32_t len = entry_name(raw, name);
        if (!len) continue;
        const int dir = (raw[0x20e] & 0x10u) != 0u;
        if (dir && scan.depth >= SCAN_DEPTH) continue;
        if (!dir && (len < 5u || memcmp(name + len - 4u, ".nef", 4u))) continue;
        uint32_t base = 0u;
        while (scan.path[level][base]) ++base;
        if (base + len + 2u > sizeof(out.path)) continue;
        char *path = dir ? scan.path[scan.depth] : out.path;
        memcpy(path, scan.path[level], base);
        path[base] = '\\';
        memcpy(path + base + 1u, name, len + 1u);
        if (dir) {
            FxResult opened = open_dir(path);
            if (opened != FX_OK && opened != FX_EMPTY) return opened;
            continue;
        }
        memcpy(&out.bytes_low, raw + 0x218, sizeof(out.bytes_low));
        memcpy(&out.bytes_high, raw + 0x21c, sizeof(out.bytes_high));
        if (!out.bytes_low && !out.bytes_high) continue;
        if (scan.seeking) {
            if (memcmp(out.path, scan.file[0].path, base + len + 2u)) continue;
            if (scan.file[0].size != (((uint64_t)out.bytes_high << 32) | out.bytes_low)) return FX_STALE;
            uint32_t include = scan.seeking - 1u;
            scan.seeking = 0u;
            if (!include) continue;
        }
        out.has_entry = 1u;
        out.index = scan.count++;
        memcpy(scan.file[out.index].path, out.path, sizeof(out.path));
        scan.file[out.index].size = ((uint64_t)out.bytes_high << 32) | out.bytes_low;
        if (scan.count == FX_Z63_PIXEL_SHIFT_MAX_FRAMES) {
            while (scan.depth) {
                FxResult closed = close_dir();
                if (closed != FX_OK) return closed;
            }
        }
        break;
    }
    if (scan.seeking && !scan.depth) return FX_STALE;
    if (scan.count == FX_Z63_PIXEL_SHIFT_MAX_FRAMES) a->value[1] = FX_Z63_PIXEL_SHIFT_IO;
    out.count = scan.count;
    out.done = scan.complete = !scan.depth;
    memcpy(a->data, &out, sizeof(out));
    a->bytes = sizeof(out);
    return FX_OK;
}

static FxResult select_frames(const FxServiceRequest *q)
{
    if (q->bytes != sizeof(scan.selection)) return FX_ARGUMENT;
    if (scan.depth) return FX_BUSY;
    FxZ63PixelShiftSelection sel;
    memcpy(&sel, q->data, sizeof(sel));
    if (sel.reserved || sel.count > scan.count) return FX_ARGUMENT;
    uint32_t seen = 0u;
    for (uint32_t i = 0u; i < sel.count; ++i) {
        uint32_t index = sel.scan_index[i];
        if (index >= scan.count || (seen & (UINT32_C(1) << index))) return FX_ARGUMENT;
        seen |= UINT32_C(1) << index;
    }
    scan.selection = sel;
    return FX_OK;
}

typedef uint32_t (*Seek64)(int32_t, int64_t, uint32_t, uint64_t *);

static Seek64 card_seek(const FxPlatform *platform)
{
    static const char key[] = "camera.card.seek64";
    if (!platform || !platform->bindings) return 0;
    for (uint32_t i = 0; i < platform->count; ++i) {
        const FxNamedBinding *b = &platform->bindings[i];
        if (!b->name || b->kind != FX_BIND_FUNCTION || b->abi != FX_CALL_U64_8) continue;
        uint32_t k = 0u;
        while (key[k] && key[k] == b->name[k]) ++k;
        if (!key[k] && !b->name[k]) return (Seek64)(uintptr_t)b->address;
    }
    return 0;
}

/* No paths, file handles or native pointers cross the binding. */
static FxResult read_window(Seek64 seek, uint32_t index, uint32_t offset, uint32_t bytes, uint8_t *bounce)
{
    const char *path = scan.file[index].path;
    if (!allowed() || path[0] != fx_port_active_drive() || !fx_card_port_card_mounted())
        return FX_INTERRUPTED;
    int32_t fd = fx_port_card_open(path, 0u, 0u);
    if (fd < 0) return FX_IO;
    uint64_t pos = UINT64_MAX;
    uint32_t got = 0u;
    FxResult result = FX_IO;
    if (allowed() && seek(fd, 0, FX_SEEK_END, &pos) == 1u && pos == scan.file[index].size &&
        allowed() && seek(fd, offset, FX_SEEK_SET, &pos) == 1u && pos == offset &&
        allowed() && !fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                fd, bounce, bytes, &got) && got == bytes) result = FX_OK;
    FxResult closed = FX_PORT_CLOSE_FILE(fd) ? FX_CLOSE : FX_OK;
    if (!fx_z63_app_ready() || fx_port_media_removed() || path[0] != fx_port_active_drive())
        return FX_INTERRUPTED;
    if (closed != FX_OK) return closed;
    return allowed() ? result : FX_INTERRUPTED;
}

#include "stream.h"

static FxResult read_selected(const FxPlatformOwner *owner, const FxServiceRequest *q,
                              FxServiceReply *a)
{
    const uint32_t required = FX_SDK_BINDING | FX_SDK_FILES;
    if (!owner || (owner->capabilities & required) != required) return FX_CAPABILITY;
    FxZ63PixelShiftRead r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (r.reserved || !r.bytes || r.bytes > sizeof(a->data)) return FX_ARGUMENT;
    if (!scan.complete || r.scan_index >= scan.count) return FX_STATE;
    uint32_t j = 0;
    while (j < scan.selection.count && scan.selection.scan_index[j] != r.scan_index) ++j;
    if (j == scan.selection.count) return FX_STATE;
    uint64_t size = scan.file[r.scan_index].size;
    if ((uint64_t)r.offset + r.bytes > size) return FX_BOUNDS;
    Seek64 seek = card_seek(owner->platform);
    if (!seek) return FX_CAPABILITY;
    _Alignas(512) uint8_t scratch[1024];
    FxResult rc = read_window(seek, r.scan_index, r.offset, r.bytes, scratch);
    if (rc == FX_OK) {
        memcpy(a->data, scratch, r.bytes);
        a->bytes = r.bytes;
    }
    return rc;
}

static FxResult dispatch(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (job.owner && op != FX_Z63_PIXEL_SHIFT_CANCEL)
        return job_call(owner, op, q, a);
    if (op == FX_Z63_PIXEL_SHIFT_RUN) return begin_job(owner, q, a);
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_CONTINUE) return q->bytes ? FX_ARGUMENT : continue_scan(a);
    if (op >= FX_Z63_PIXEL_SHIFT_SLICE) return FX_STATE;
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        FxZ63PixelShiftScanNext next;
        if (q->bytes != sizeof(next)) return FX_ARGUMENT;
        memcpy(&next, q->data, sizeof(next));
        if (next.reserved || !next.max_entries || next.max_entries > 32u) return FX_ARGUMENT;
        return next_entry(next.max_entries, a);
    }
    if (op == FX_Z63_PIXEL_SHIFT_SELECT) return select_frames(q);
    if (op == FX_Z63_PIXEL_SHIFT_READ) return read_selected(owner, q, a);
    if (q->bytes) return FX_ARGUMENT;
    switch (op) {
    case FX_Z63_PIXEL_SHIFT_SCAN_BEGIN: return begin_scan(a);
    case FX_Z63_PIXEL_SHIFT_SCAN_END: return scan.depth ? reset_scan() : FX_OK;
    case FX_Z63_PIXEL_SHIFT_STEP: return FX_CAPABILITY;
    case FX_Z63_PIXEL_SHIFT_CANCEL: {
        FxResult rc = reset_scan();
        if (rc != FX_OK) return rc;
        break;
    }
    case FX_Z63_PIXEL_SHIFT_STATUS: break;
    default: return FX_ARGUMENT;
    }
    const uint32_t ready = io_supported(owner) ? 1u : 0u;
    const FxZ63PixelShiftStatus status = {.scan_active = scan.depth != 0u, .runner_present = ready};
    a->value[0] = ready ? FX_Z63_PIXEL_SHIFT_IO : 0u;
    memcpy(a->data, &status, sizeof(status));
    a->bytes = sizeof(status);
    return FX_OK;
}

static FxResult pixel_call(FxPlatformOwner *owner, uint32_t op,
                           const FxServiceRequest *q, FxServiceReply *a)
{
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    uint32_t expected = FREE;
    if (!atomic_compare_exchange_strong(&lease, &expected, IN_CALL)) return FX_BUSY;
    const int stale = job.owner && (!owner || job.owner != owner->owner || job.generation != owner->generation);
    FxResult result = stale ? FX_STALE : allowed() ? dispatch(owner, op, q, a) : FX_INTERRUPTED;
    if (!stale && result != FX_OK) end_job();
    if (result == FX_INTERRUPTED || result == FX_IO || result == FX_CLOSE ||
        (!stale && result == FX_STALE && op == FX_Z63_PIXEL_SHIFT_SCAN_NEXT)) (void)reset_scan();
    expected = IN_CALL;
    if (!atomic_compare_exchange_strong(&lease, &expected, FREE)) {
        (void)reset_scan();
        lease = FREE;
        a->bytes = 0u;
        /* A verified file remains complete even if STOP raced. */
        if (op != FX_Z63_PIXEL_SHIFT_COMMIT || result != FX_OK) result = FX_INTERRUPTED;
    }
    /* A short read, a failed close or a concurrent stop may have filled data. */
    if (op == FX_Z63_PIXEL_SHIFT_READ && result != FX_OK) memset(a->data, 0, sizeof(a->data));
    return result;
}

static const FxZ63ModuleService pixel_service = {.call = pixel_call, .stop = stop};
FX_Z63_REGISTER_SERVICE(pixel_service, 0);
