/* Read-only portion of the C2.01 v2 pixel-shift service, adapted from
 * sdk_services/z63_pixel_shift.c. A file name is not a decoded RAW frame. */
#include "photo_ready.h"
#include "port_pixel_shift.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

extern int fx_card_port_card_mounted(void);

enum { SCAN_DEPTH = 3, FREE = 0, IN_CALL, STOPPING };
static _Atomic uint32_t lease;
static struct {
    uint32_t depth, count, complete;
    int32_t fd[SCAN_DEPTH];
    char path[SCAN_DEPTH][FX_Z63_PIXEL_SHIFT_PATH_BYTES];
    FxZ63PixelShiftSelection selection;
} scan;

static FxResult close_dir(void)
{
    int32_t fd = scan.fd[--scan.depth];
    if (!fx_z63_app_ready() || fx_port_media_removed()) return FX_INTERRUPTED;
    return FX_PORT_FN(FX_PORT_CARD_DIR_CLOSE, uint32_t (*)(int32_t))(fd) ? FX_CLOSE : FX_OK;
}

static FxResult reset_scan(void)
{
    FxResult result = FX_OK;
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
    /* No verified stock preference reader in this Port. Keep the client's group. */
    const FxZ63PixelShiftScanBegin begin = {UINT32_MAX, 0u};
    memcpy(a->data, &begin, sizeof(begin));
    a->bytes = sizeof(begin);
    return FX_OK;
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
        fx_port_decode_module_dirent_name(raw, name, sizeof(name));
        uint32_t len = 0u;
        while (name[len] && name[len] != ':' && name[len] != '?' && name[len] != '*') ++len;
        if (!len || name[len] || name[len - 1u] == '.' || name[len - 1u] == ' ') continue;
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
        out.has_entry = 1u;
        out.index = scan.count++;
        if (scan.count == FX_Z63_PIXEL_SHIFT_MAX_FRAMES) {
            while (scan.depth) {
                FxResult closed = close_dir();
                if (closed != FX_OK) return closed;
            }
        }
        break;
    }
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

static FxResult dispatch(uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        FxZ63PixelShiftScanNext next;
        if (q->bytes != sizeof(next)) return FX_ARGUMENT;
        memcpy(&next, q->data, sizeof(next));
        if (next.reserved || !next.max_entries || next.max_entries > 32u) return FX_ARGUMENT;
        return next_entry(next.max_entries, a);
    }
    if (op == FX_Z63_PIXEL_SHIFT_SELECT) return select_frames(q);
    if (q->bytes) return FX_ARGUMENT;
    switch (op) {
    case FX_Z63_PIXEL_SHIFT_SCAN_BEGIN: return begin_scan(a);
    case FX_Z63_PIXEL_SHIFT_SCAN_END: return scan.depth ? reset_scan() : FX_OK;
    case FX_Z63_PIXEL_SHIFT_RUN:
        if (scan.depth) return FX_BUSY;
        if (!scan.selection.count) return FX_STATE;
        return FX_CAPABILITY;
    case FX_Z63_PIXEL_SHIFT_STEP: return FX_CAPABILITY;
    case FX_Z63_PIXEL_SHIFT_CANCEL: {
        FxResult rc = reset_scan();
        if (rc != FX_OK) return rc;
        break;
    }
    case FX_Z63_PIXEL_SHIFT_STATUS: break;
    default: return FX_ARGUMENT;
    }
    const FxZ63PixelShiftStatus status = {.scan_active = scan.depth != 0u, .runner_present = 0u};
    memcpy(a->data, &status, sizeof(status));
    a->bytes = sizeof(status);
    return FX_OK;
}

static FxResult pixel_call(FxPlatformOwner *owner, uint32_t op,
                           const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    uint32_t expected = FREE;
    if (!atomic_compare_exchange_strong(&lease, &expected, IN_CALL)) return FX_BUSY;
    FxResult result = allowed() ? dispatch(op, q, a) : FX_INTERRUPTED;
    if (result == FX_INTERRUPTED || result == FX_IO || result == FX_CLOSE) (void)reset_scan();
    expected = IN_CALL;
    if (!atomic_compare_exchange_strong(&lease, &expected, FREE)) {
        (void)reset_scan();
        lease = FREE;
        a->bytes = 0u;
        return FX_INTERRUPTED;
    }
    return result;
}

static const FxZ63ModuleService pixel_service = {.call = pixel_call, .stop = stop};
FX_Z63_REGISTER_SERVICE(pixel_service, 0);
