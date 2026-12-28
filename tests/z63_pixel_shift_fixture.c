/* Memory-only directory records, adapted from the C2.01 v2 scan fixture. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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
        if (i >= 70u) return UINT32_C(0x80000030);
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

static uint32_t file_opens, file_closes, reads, fail_read, fail_seek, fail_close, stop_read, drop_ready_read;
static uint64_t file_size = (UINT64_C(1) << 32) + 3u, position;

/* One writable descriptor. Occupied slots are never opened for writing. */
static uint8_t image[4096], staging[4096];
static unsigned occupied, output_size, staged_pos, writes, write_fd, slot_used, raced;
static unsigned refuse, recording, allocs, no_space, short_by, checked_fd, wrong_size, bad_read;
static PowerReading battery = {PORT_POWER_BATTERY, 50u, 0u};
uint32_t fx_z63_recording_phase(void) { return recording; }
void power_status_read(PowerReading *p) { *p = battery; }
int power_status_refuses(uint32_t kind) { assert(kind == POWER_WRITE_FILE); return (int)refuse; }
void module_memory_pool(uint32_t *all, uint32_t *largest) {
    *all = *largest = no_space && allocs == no_space ? 1u << 20 : 8u << 20;
}
void *fx_port_allocate(uint32_t bytes) { ++allocs; return malloc(bytes); }
void fx_port_release(void *p) { assert(p && allocs); --allocs; free(p); }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t ptr, uint32_t n, uint32_t out) {
    (void)out;
    uintptr_t base = (uintptr_t)o->module_image;
    return n && n <= o->module_bytes && ptr >= base && ptr - base <= o->module_bytes - n ? FX_OK : FX_BOUNDS;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t ptr, void *p, uint32_t n, uint32_t out) {
    if (fx_platform_module_range(o, ptr, n, out) != FX_OK) return FX_BOUNDS;
    if (out) memcpy((void *)(uintptr_t)ptr, p, n);
    else memcpy(p, (void *)(uintptr_t)ptr, n);
    return FX_OK;
}
uint32_t test_card_unlink(const char *path) { (void)path; abort(); }
uint32_t test_card_rename(const char *from, const char *to) { (void)from; (void)to; abort(); }
static int32_t output_open(const char *path, uint32_t flags) {
    assert(!checked_fd && !write_fd && !strncmp(path, "B:\\FENESTRA\\P", 13u));
    assert(!strcmp(path + 14, "000123.DNG"));
    unsigned slot = path[13] == 'X' ? 0u : (unsigned)(path[13] - '0');
    assert(slot < 10u);
    if (flags) {
        assert(flags == 0x101u && !refuse && !recording);
        if (raced) occupied |= 1u << slot;
        if (occupied & (1u << slot)) return -1;
        slot_used = slot;
        occupied |= 1u << slot;
        write_fd = 1; output_size = staged_pos = 0;
        return 10;
    }
    if (!(occupied & (1u << slot))) return (int32_t)UINT32_C(0x80001001);
    checked_fd = 1u; staged_pos = 0;
    return 9;
}
uint32_t test_card_write(int32_t fd, const void *p, uint32_t n, uint32_t *done, void *context) {
    assert(!context && !((uintptr_t)p & 511u) && fd == 10 && write_fd && !refuse && !recording);
    assert(n <= sizeof(staging) - staged_pos && n && n >= short_by);
    if (!staged_pos && output_size) assert(output_size == 1024 && n == 1 && !staging[0]);
    *done = n - short_by;
    memcpy(staging + staged_pos, p, *done);
    staged_pos += *done;
    if (staged_pos > output_size) output_size = staged_pos;
    ++writes;
    return 0;
}

int32_t test_card_open(const char *path, uint32_t flags, uint32_t attr) {
    assert(ready && master && mounted && gate && !aborted && !fx_port_media_removed());
    if (!strncmp(path, "B:\\FENESTRA\\", 12u)) return output_open(path, flags);
    assert(!flags && !attr && !strcmp(path, "B:\\DCIM\\100nikon\\dsc_0001.nef"));
    assert(file_opens == file_closes);
    ++file_opens;
    return 7;
}

static uint32_t seek_file(int32_t fd, int64_t offset, uint32_t whence, uint64_t *pos) {
    if (fd == 10 || fd == 9) {
        assert((fd == 10 ? write_fd : checked_fd) && !offset);
        assert(whence == FX_SEEK_END || whence == FX_SEEK_SET);
        *pos = staged_pos = whence == FX_SEEK_END ? output_size + wrong_size : 0u;
        return fail_seek ? UINT32_MAX : 1u;
    }
    assert(fd == 7 && (whence == FX_SEEK_END || whence == FX_SEEK_SET));
    *pos = position = whence == FX_SEEK_END ? file_size : (uint64_t)offset;
    return fail_seek ? UINT32_MAX : 1u;
}

uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    if (fd == 9) {
        assert(checked_fd && staged_pos + n <= output_size);
        memcpy(buf, staging + staged_pos, n); staged_pos += n; *done = n - bad_read;
        return 0;
    }
    assert(fd == 7 && !((uintptr_t)buf & 511u) && n && n <= FX_SERVICE_BYTES);
    assert(position + n <= file_size && allowed());
    ++reads;
    if (stop_read) fx_z63_registration.service->stop();
    if (drop_ready_read) ready = 0;
    for (uint32_t i = 0; i < n; ++i) ((uint8_t *)buf)[i] = (uint8_t)(position + i);
    *done = n - fail_read;
    return 0;
}

uint32_t test_card_close(int32_t fd) {
    if (fd == 9) { assert(checked_fd); checked_fd = 0; return 0; }
    if (fd == 10) { assert(write_fd); write_fd = 0; return fail_close; }
    assert(fd == 7 && !fx_port_media_removed());
    ++file_closes;
    return fail_close;
}

static FxNamedBinding binding = {.name = "camera.card.seek64", .kind = FX_BIND_FUNCTION,
    .abi = FX_CALL_U64_8, .address = (uintptr_t)seek_file};
static const FxPlatform platform = {.count = 1u, .bindings = &binding};
static uint32_t generation = 2u;
static uint32_t capabilities = FX_SDK_BINDING | FX_SDK_FILES;
static FxServiceReply reply;
static FxResult invoke(uint32_t op, const void *data, uint32_t bytes) {
    FxPlatformOwner owner = {.owner = 1u, .generation = generation, .platform = &platform,
                             .capabilities = capabilities, .module_image = image, .module_bytes = sizeof(image)};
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
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    drop_ready_read = 1;
    uint32_t before_open = file_opens;
    assert(invoke(op, &r, sizeof(r)) == FX_INTERRUPTED);
    assert(!reply.bytes && file_opens == before_open + 1u && file_opens == file_closes);
    drop_ready_read = 0;
    ready = 1;
    check_scan(4u);
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    assert(invoke(op, &r, sizeof(r)) == FX_OK && file_opens == file_closes);
}

static void check_stream(void) {
    const FxZ63PixelShiftSelection sel = {.count=4u, .scan_index={1,0,2,3}};
    FxZ63PixelShiftRun r = {4u, 0x123u, 256u, 1024u};
    FxZ63PixelShiftStage h = {(uintptr_t)image, 0u, 512u}, payload = {(uintptr_t)image + 512, 512u, 512u};
    FxZ63PixelShiftSlice slice = {(uintptr_t)image + 1024u, (uintptr_t)image + 2048u, 1u, 33u, 50u, 0u};
    const uint32_t start = FX_Z63_PIXEL_SHIFT_RUN, write = FX_Z63_PIXEL_SHIFT_STAGE;
    const uint32_t exchange = FX_Z63_PIXEL_SHIFT_SLICE, commit = FX_Z63_PIXEL_SHIFT_COMMIT;
    memcpy(image, "II*\0\x08\0\0\0", 8);
    capabilities |= FX_SDK_MEMORY;
    assert(invoke(FX_Z63_PIXEL_SHIFT_STATUS, NULL, 0u) == FX_OK && reply.value[0] == FX_Z63_PIXEL_SHIFT_IO);
    assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    occupied = 0x3ffu;
    assert(invoke(start, &r, sizeof(r)) == FX_STALE && !allocs && !writes);
    occupied = 0;
    for (unsigned i = 0; i < 3; ++i) {
        battery = (PowerReading){i == 2u ? PORT_POWER_UNKNOWN : PORT_POWER_BATTERY,
                                 i ? 55u : 9u, i == 1u};
        assert(invoke(start, &r, sizeof(r)) == FX_INTERRUPTED && !allocs && !writes);
        check_scan(4u);
        assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    }
    battery = (PowerReading){PORT_POWER_EXTERNAL, PORT_POWER_NO_PERCENT, 0u};
    no_space = 3;
    assert(invoke(start, &r, sizeof(r)) == FX_BUDGET && !allocs && !occupied);
    no_space = 0;
    for (unsigned n = 0; n < 3; ++n) {
        short_by = (unsigned[]){512, 511, 1}[n];
        assert(invoke(start, &r, sizeof(r)) == FX_OK);
        assert(invoke(write, &h, sizeof(h)) == FX_IO && slot_used == n && !allocs && !write_fd);
        assert(!staging[0] && output_size == 512u - short_by);
        check_scan(4u);
        assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
    }
    short_by = 0;
    battery = (PowerReading){PORT_POWER_BATTERY, 10u, 0u};
    assert(invoke(start, &r, sizeof(r)) == FX_OK && allocs == 5);
    assert(invoke(write, &h, sizeof(h)) == FX_OK && occupied == 15u && slot_used == 3u && !staging[0]);
    ++generation;
    assert(invoke(FX_Z63_PIXEL_SHIFT_CANCEL, NULL, 0) == FX_STALE && write_fd && allocs == 5);
    --generation;
    assert(invoke(exchange, &slice, sizeof(slice)) == FX_OK && reply.value[0] == 50 && image[2048] == 33);
    image[1024] = 42; slice.scan_index = 2; slice.bytes = 0;
    assert(invoke(exchange, &slice, sizeof(slice)) == FX_OK);
    image[1024] = 0; slice.scan_index = 1;
    assert(invoke(exchange, &slice, sizeof(slice)) == FX_OK && image[1024] == 42);
    assert(invoke(write, &payload, sizeof(payload)) == FX_OK && output_size == 1024 && !staging[0]);
    assert(invoke(commit, NULL, 0) == FX_OK && reply.value[0] == 1024u && !write_fd && !allocs);
    assert(!memcmp(staging, image, output_size) && invoke(commit, NULL, 0) == FX_STATE);
    for (int i = 0; i < 18; ++i) {
        check_scan(4u);
        occupied = output_size = 0;
        assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &sel, sizeof(sel)) == FX_OK);
        assert(invoke(start, &r, sizeof(r)) == FX_OK);
        if (i == 17) { /* A different writer won between the check and create. */
            unsigned before = writes;
            raced = 1;
            assert(invoke(write, &h, sizeof(h)) != FX_OK && !allocs && !write_fd && writes == before);
            raced = 0;
            continue;
        }
        assert(invoke(write, &h, sizeof(h)) == FX_OK && !staging[0]);
        switch (i) {
        case 0: assert(invoke(commit, NULL, 0) == FX_STATE); break;
        case 1: assert(invoke(write, &h, sizeof(h)) == FX_BOUNDS); break;
        case 2: short_by = 1; assert(invoke(write, &payload, sizeof(payload)) == FX_IO); break;
        case 3: slice.history = 1; assert(invoke(exchange, &slice, sizeof(slice)) == FX_BOUNDS); break;
        case 4: assert(invoke(FX_Z63_PIXEL_SHIFT_CANCEL, NULL, 0u) == FX_OK); break;
        case 5: refuse = 1; assert(invoke(write, &payload, sizeof(payload)) == FX_INTERRUPTED); break;
        case 6: recording = 1; assert(invoke(write, &payload, sizeof(payload)) == FX_INTERRUPTED); break;
        case 7: fx_z63_registration.service->stop(); break;
        case 12: gate = 0; assert(invoke(write, &payload, sizeof(payload)) == FX_INTERRUPTED); break;
        case 13: fx_port_media_lost = 1u; assert(invoke(commit, NULL, 0) == FX_INTERRUPTED); break;
        case 14: ready = 0; assert(invoke(commit, NULL, 0) == FX_INTERRUPTED); break;
        case 15: battery.exhausted = 1; assert(invoke(write, &payload, sizeof(payload)) == FX_INTERRUPTED); break;
        default:
            assert(invoke(write, &payload, sizeof(payload)) == FX_OK);
            if (i == 8) wrong_size = 1;
            if (i == 9) short_by = 1;
            if (i == 10) staging[32] ^= 1;
            if (i == 11) fail_close = 1;
            if (i == 16) bad_read = 1;
            assert(invoke(commit, NULL, 0) != FX_OK);
        }
        assert(!allocs && !checked_fd && occupied == 1);
        if (i != 10 && i != 11 && i != 16) assert(!staging[0]);
        if (i == 13) write_fd = 0; /* removed media owns the old handle */
        assert(!write_fd);
        ready = gate = 1; fx_port_media_lost = 0;
        wrong_size = refuse = short_by = recording = fail_close = bad_read = battery.exhausted = 0;
    }
    capabilities &= ~FX_SDK_MEMORY;
    check_scan(4u);
    puts("PASS pixel stream memory limits, owner ranges, exclusive creation, header commit, battery and fault cleanup");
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
    check_stream();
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
    assert(reply.value[1] == FX_Z63_PIXEL_SHIFT_IO);
    for (unsigned page = 0; page < 3; ++page) {
        if (page == 1) {
            /* Shift the window back to the selected frame of a split set. */
            FxZ63PixelShiftSelection anchor = {.count = 1u, .scan_index = {4u}};
            assert(invoke(FX_Z63_PIXEL_SHIFT_SELECT, &anchor, sizeof(anchor)) == FX_OK);
        }
        assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_CONTINUE, NULL, 0u) == FX_OK);
        FxZ63PixelShiftScanNext limit = {8u, 0u};
        FxZ63PixelShiftScanEntry row;
        unsigned from = page == 0 ? 32u : page == 1 ? 36u : 68u;
        for (unsigned i = 0; i < 50; ++i) {
            unsigned before = calls;
            assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_NEXT, &limit, sizeof(limit)) == FX_OK);
            assert(calls - before <= 8u);
            memcpy(&row, reply.data, sizeof(row));
            if (row.has_entry) {
                char name[24];
                snprintf(name, sizeof(name), "dsc_%04u.nef", from + row.index);
                assert(strstr(row.path, name));
            }
            if (row.done) break;
        }
        assert(row.done && row.count == (page == 2 ? 2u : 32u) && opens == closes);
    }
    assert(invoke(FX_Z63_PIXEL_SHIFT_SCAN_CONTINUE, NULL, 0u) == FX_STATE);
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
    puts("PASS bounded DCIM scan, selected reads, permissions, teardown and scan-only fallback");
    return 0;
}
