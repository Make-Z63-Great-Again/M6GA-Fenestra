/* Memory-only directory records, adapted from the C2.01 v2 scan fixture. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t dir_open(const char *, int32_t *);
static uint32_t dir_next(int32_t, void *);
static uint32_t dir_close(int32_t);
#include "service.c"

static int ready, master, gate, mounted, aborted, dir_error, missing, stop_in_next;
static uint32_t opens, closes, calls, cursor[3], many;
static uint32_t preference, preference_reads, unavailable;
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    assert(ready && master && gate && mounted && !aborted && !fx_port_media_removed());
    assert(at == UINT64_C(0xa03f0ac54) && bytes == sizeof(preference));
    ++preference_reads;
    return unavailable ? NULL : (const uint8_t *)&preference;
}
static FxPortState port;
static struct FxZ63FeatureState { int unused; } fs;
_Atomic uint32_t fx_port_media_lost;
FxPortState *fx_port_state(void) { port.feature_state = &fs; return &port; }
int fx_z63_app_ready(void) { return ready; }
int fx_z63_port_master_on(void) { return master && !fx_port_media_removed(); }
int fx_card_port_boot_aborted(void) { return aborted; }
int fx_card_port_card_mounted(void) { assert(ready); return mounted; }
int fx_z63_gate_get_feature(struct FxZ63FeatureState *s, uint32_t id) {
    assert(s == &fs && id == Z63_FEATURE_PIXEL_SHIFT);
    return gate;
}

static uint32_t dir_open(const char *path, int32_t *fd) {
    static const char *const dirs[] = {"B:\\DCIM", "B:\\DCIM\\100nikon", "B:\\DCIM\\100nikon\\sub"};
    assert(ready && master && gate && mounted && !aborted && !fx_port_media_removed());
    if (missing) return UINT32_C(0x80000010);
    for (int32_t i = 0; i < 3; ++i) {
        if (!strcmp(path, dirs[i])) {
            *fd = i;
            cursor[i] = 0u;
            ++opens;
            return 0u;
        }
    }
    assert(0 && "out-of-scope directory");
    return 1u;
}

static uint32_t dir_next(int32_t fd, void *buf) {
    static const char *const names[3][10] = {
        {"..", ".. ", "A:bad", "x/y", "100NIKON", "root.NEF", "skip.jpg", "empty.nef"},
        {"DSC_0002.NEF", "DSC_0001.NEF", "SUB"}, {"DSC_0003.NEF", "TOO_DEEP"}
    };
    assert(ready && gate && !fx_port_media_removed() && fd >= 0 && fd < 3);
    ++calls;
    if (dir_error) return 1u;
    if (stop_in_next) fx_z63_registration.service->stop();
    uint32_t i = cursor[fd]++;
    char generated[24];
    const char *name;
    if (many) {
        assert(i < 32u);
        snprintf(generated, sizeof(generated), "DSC_%04u.NEF", i);
        name = generated;
    } else {
        name = names[fd][i];
        if (!name) return UINT32_C(0x80000030);
    }
    uint8_t *raw = buf;
    size_t len = strlen(name);
    if (len < 12u) memcpy(raw, name, len + 1u);
    else for (size_t j = 0; j < len; ++j) raw[14u + j * 2u] = (uint8_t)name[j];
    raw[0x20e] = !many && ((fd == 0 && i <= 4u) || (fd == 1 && i == 2u) ||
                          (fd == 2 && i == 1u)) ? 0x10u : 0x20u;
    if (strcmp(name, "empty.nef")) { raw[0x218] = 3u; raw[0x21c] = 1u; }
    return 0u;
}

static uint32_t dir_close(int32_t fd) {
    assert(ready && !fx_port_media_removed() && fd >= 0 && fd < 3);
    ++closes;
    assert(closes <= opens);
    return 0u;
}

static uint32_t file_opens, file_closes, reads, fail_read, fail_seek, fail_close, stop_read;
static uint64_t file_size = (UINT64_C(1) << 32) + 3u, position;

int32_t test_card_open(const char *path, uint32_t flags, uint32_t attr) {
    assert(ready && master && mounted && gate && !aborted && !fx_port_media_removed());
    assert(!flags && !attr && !strcmp(path, "B:\\DCIM\\100nikon\\dsc_0001.nef"));
    assert(file_opens == file_closes);
    ++file_opens;
    return 7;
}

static uint32_t seek_file(int32_t fd, int64_t offset, uint32_t whence, uint64_t *pos) {
    assert(fd == 7 && (whence == FX_SEEK_END || whence == FX_SEEK_SET));
    *pos = position = whence == FX_SEEK_END ? file_size : (uint64_t)offset;
    return fail_seek ? UINT32_MAX : 1u;
}

uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    assert(fd == 7 && !((uintptr_t)buf & 511u) && n && n <= FX_SERVICE_BYTES);
    assert(position + n <= file_size && allowed());
    ++reads;
    if (stop_read) fx_z63_registration.service->stop();
    for (uint32_t i = 0; i < n; ++i) ((uint8_t *)buf)[i] = (uint8_t)(position + i);
    *done = n - fail_read;
    return 0;
}

uint32_t test_card_close(int32_t fd) {
    assert(fd == 7 && ready && !fx_port_media_removed());
    ++file_closes;
    return fail_close;
}

static FxNamedBinding binding = {.name = "camera.card.seek64", .kind = FX_BIND_FUNCTION,
    .abi = FX_CALL_U64_8, .address = (uintptr_t)seek_file};
static const FxPlatform platform = {.count = 1u, .bindings = &binding};
static uint32_t capabilities = FX_SDK_BINDING | FX_SDK_FILES;
static FxServiceReply reply;
static FxResult invoke(uint32_t op, const void *data, uint32_t bytes) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 2u, .platform = &platform,
                             .capabilities = capabilities};
    FxServiceRequest req = {.bytes = bytes};
    if (bytes) memcpy(req.data, data, bytes);
    memset(&reply, 0, sizeof(reply));
    return fx_z63_registration.service->call(&owner, op, &req, &reply);
}

static void check_scan(uint32_t count) {
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63PixelShiftScanBegin));
    FxZ63PixelShiftScanBegin begin;
    memcpy(&begin, reply.data, sizeof begin);
    assert(!begin.reserved && begin.preferred_raw ==
           (unavailable || preference > 3u ? UINT32_MAX : preference));
    FxZ63PixelShiftScanNext next = {1u, 0u};
    uint32_t seen = 0u;
    for (unsigned n = 0u; n < 64u; ++n) {
        uint32_t prev = calls;
        assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &next, sizeof(next)) == FX_OK);
        assert(calls <= prev + 1u && reply.bytes == sizeof(FxZ63PixelShiftScanEntry));
        FxZ63PixelShiftScanEntry entry;
        memcpy(&entry, reply.data, sizeof(entry));
        if (entry.has_entry) {
            assert(entry.index == seen && entry.bytes_low == 3u && entry.bytes_high == 1u);
            if (!many && !seen) assert(!strcmp(entry.path, "B:\\DCIM\\100nikon\\dsc_0002.nef"));
            ++seen;
        }
        assert(entry.count == seen);
        if (entry.done) { assert(seen == count && opens == closes); return; }
    }
    assert(0 && "scan did not terminate");
}

static void check_reads(void) {
    const uint32_t op = FX_Z63_PIXEL_SHIFT_READ;
    FxZ63PixelShiftRead r = {1, 123, FX_SERVICE_BYTES, 0};
    FxZ63PixelShiftSelection sel = {.count = 1, .scan_index = {1}};
    assert(invoke(op, &r, sizeof(r)) == FX_STATE);
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    capabilities = FX_SDK_BINDING;
    assert(invoke(op, &r, sizeof(r)) == FX_CAPABILITY && !file_opens && !reply.bytes);
    capabilities = FX_SDK_FILES;
    assert(invoke(op, &r, sizeof(r)) == FX_CAPABILITY && !file_opens && !reply.bytes);
    capabilities = FX_SDK_BINDING | FX_SDK_FILES;
    assert(invoke(op, &r, sizeof(r) - 1u) == FX_ARGUMENT);
    r.scan_index = 0;
    assert(invoke(op, &r, sizeof(r)) == FX_STATE);
    r.scan_index = 1;
    r.reserved = 1;
    assert(invoke(op, &r, sizeof(r)) == FX_ARGUMENT);
    r.reserved = 0;
    r.bytes = 0;
    assert(invoke(op, &r, sizeof(r)) == FX_ARGUMENT);
    r.bytes = FX_SERVICE_BYTES + 1u;
    assert(invoke(op, &r, sizeof(r)) == FX_ARGUMENT);
    r.bytes = FX_SERVICE_BYTES;
    r.offset = UINT32_MAX;
    assert(invoke(op, &r, sizeof(r)) == FX_BOUNDS);
    r.offset = 123;
    binding.abi = FX_CALL_DEVICE;
    assert(invoke(op, &r, sizeof(r)) == FX_CAPABILITY && !file_opens);
    binding.abi = FX_CALL_U64_8;
    assert(invoke(op, &r, sizeof(r)) == FX_OK && reply.bytes == r.bytes);
    for (uint32_t i = 0; i < r.bytes; ++i) assert(reply.data[i] == (uint8_t)(123u + i));
    assert(reads == 1 && file_opens == file_closes);
    for (unsigned i = 0; i < 11; ++i) {
        check_scan(4u);
        assert(invoke(op, &r, sizeof(r)) == FX_STATE);
        assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
        if (i == 0) ++file_size;
        if (i == 1) fail_seek = 1;
        if (i == 2) fail_read = 1;
        if (i == 3) fail_close = 1;
        if (i == 4) stop_read = 1;
        if (i == 5) gate = 0;
        if (i == 6) ready = 0;
        if (i == 7) mounted = 0;
        if (i == 8) master = 0;
        if (i == 9) aborted = 1;
        if (i == 10) fx_port_media_lost = 1;
        uint32_t before = file_opens;
        assert(invoke(op, &r, sizeof(r)) == (i < 3 ? FX_IO : i == 3 ? FX_CLOSE : FX_INTERRUPTED));
        assert(!reply.bytes && file_opens == file_closes && file_opens == before + (i < 5));
        for (uint32_t k = 0; k < sizeof(reply.data); ++k) assert(!reply.data[k]);
        if (i == 0) --file_size;
        fail_seek = fail_read = fail_close = stop_read = 0;
        master = gate = ready = mounted = 1;
        aborted = 0;
        fx_port_media_lost = 0;
        assert(invoke(op, &r, sizeof(r)) == FX_STATE);
    }
    assert(reads == 4);
    check_scan(4u);
}

int main(void) {
    const FxZ63ServiceRegistration *reg = &fx_z63_registration;
    assert(!strcmp(reg->name, FX_Z63_PIXEL_SHIFT_BINDING) && reg->version == FX_Z63_PIXEL_SHIFT_VERSION);
    assert(!reg->tick && !reg->service->shared);
    master = gate = mounted = 1;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) != FX_OK);
    ready = 1; gate = 0;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) != FX_OK);
    gate = 1; mounted = 0;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) != FX_OK);
    mounted = 1; aborted = 1;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) != FX_OK && !opens);
    aborted = 0; missing = 1;
    assert(!preference_reads);
    for (preference = 0u; preference <= 4u; ++preference) check_scan(0u);
    preference = 2u; unavailable = 1;
    check_scan(0u);
    assert(preference_reads == 6u);
    unavailable = missing = 0;
    check_scan(4u);
    assert(opens == 3u);
    check_reads();
    FxZ63PixelShiftSelection sel = {.count = 4u, .scan_index = {1, 0, 2, 3}};
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    assert(invoke(FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u) == FX_CAPABILITY);
    assert(invoke(FX_Z63_PIXEL_SHIFT_STEP, NULL, 0u) == FX_CAPABILITY);
    assert(invoke(FX_Z63_PIXEL_SHIFT_STATUS, NULL, 0u) == FX_OK);
    FxZ63PixelShiftStatus st;
    memcpy(&st, reply.data, sizeof(st));
    assert(reply.bytes == sizeof(st) && !st.runner_present && !st.busy && !st.scan_active);
    assert(st.merge_state != FX_Z63_PIXEL_SHIFT_DONE && !st.completion_sequence);
    sel.scan_index[1] = 4u;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_ARGUMENT);
    sel.scan_index[1] = 1u;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_ARGUMENT);
    many = 1u;
    check_scan(32u);
    for (sel.count = 4u; sel.count <= 32u; sel.count *= 2u) {
        for (uint32_t i = 0; i < sel.count; ++i) sel.scan_index[i] = 31u - i;
        assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
        assert(invoke(FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u) == FX_CAPABILITY);
    }
    assert(invoke(FX_Z63_PIXEL_SHIFT_CANCEL, NULL, 0u) == FX_OK);
    assert(invoke(FX_Z63_PIXEL_SHIFT_RUN, NULL, 0u) == FX_STATE);
    FxZ63PixelShiftScanNext next = {33u, 0u};
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) == FX_OK);
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &next, sizeof(next)) == FX_ARGUMENT);
    next.max_entries = 16u; dir_error = 1;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &next, sizeof(next)) == FX_IO && opens == closes);
    dir_error = 0;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) == FX_OK);
    stop_in_next = 1;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &next, sizeof(next)) == FX_INTERRUPTED);
    stop_in_next = 0;
    assert(opens == closes);
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) == FX_OK);
    gate = 0;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &next, sizeof(next)) != FX_OK && opens == closes);
    gate = 1;
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) == FX_OK);
    reg->service->stop(); reg->service->stop();
    assert(opens == closes);
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_BEGIN, NULL, 0u) == FX_OK);
    fx_port_media_lost = 1u;
    reg->service->stop();
    assert(opens == closes + 1u);
    puts("PASS bounded DCIM scan, selected reads, permissions, teardown and missing runner");
    return 0;
}
