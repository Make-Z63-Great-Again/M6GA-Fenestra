#define _CRT_SECURE_NO_WARNINGS
#include "catalog.h"
#include "module_stage.h"
#include "port.h"
#include "sdk.h"
#include "sdk_services/z63_card_write.h"
#include "photo_color.h"
#include "video_controls.h"
#include "../src/card_boot_native.h"
#include "fenestra_extensions.h"
#include "fenestra_hooks.h"
#include "fenestra_module_bus.h"
#include "fenestra_resources.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_z63_raw_quality.h"
#include "../core/extension_gate/z63_feature_catalog.h"
#include "sdk_services/z63_gate.h"
#include "sdk_services/z63_log_curve.h"
#include "sdk_services/z63_menu.h"

#include "sdk_services/z63_view_assist.h"
#include "sdk_services/z63_pixel_shift.h"
#include "sdk_services/z63_photo_tools.h"
#include "sdk_services/z63_photo_enhance.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FxResult fx_z63_nraw_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    (void)owner; (void)q; (void)a;
    if (!cookie)
        return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie)
            return FX_BUSY;
        *cookie = token;
        return FX_OK;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (*cookie != token)
            return FX_STALE;
        if (op == FX_RESOURCE_DETACH)
            *cookie = 0u;
        return FX_OK;
    }
    return FX_CAPABILITY;
}

FxResult fx_z63_assets_resource(uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    (void)op; (void)q; (void)a;
    return FX_CAPABILITY;
}

FxResult fx_z63_r3d_ne_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    (void)op; (void)owner; (void)token; (void)cookie; (void)q; (void)a;
    return FX_CAPABILITY;
}

static uint8_t package[65536];
static uint32_t package_bytes, offset, cursor, opens, closes, dir_closes;
static int mounted, aborted, conflict, close_error;
static uint32_t quality_index = 7u, release_mode, quality_context = 1u, alternate_context;
static uint32_t quality_writes;
static int blocked_write, bad_read_preimage, bad_write_preimage, bad_quality_type;
static FxZ63PortState port_state;
static const uint8_t sample_config[] = "camera settings";
static const uint8_t *current;
static uint32_t current_size;

static uint32_t volume = 12u, sets, monitor_calls, ignore_set, revoking;
static uint32_t nraw_tier = 1u, nraw_sets, nraw_ignore, nraw_fail, nraw_bad_read;
uint32_t fx_test_z63_record_active;
uint32_t fx_test_z63_movie_state, fx_test_z63_monitor_active = 1u, fx_test_z63_monitor_applied;
int32_t fx_test_z63_monitor_dispatch = 1, fx_test_z63_monitor_ack = 2;

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *out) {
    assert(out);
    if (key == 0x03000f33u) { *out = volume; return 1u; }
    if (key == 0x05000f55u) {
        if (nraw_bad_read) return 0u;
        *out = nraw_tier;
        return 1u;
    }
    return 0u;
}
uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value) {
    if (key == 0x03000f33u) {
        assert(value <= 30u);
        ++sets;
        if (!ignore_set) volume = value;
        if (revoking) aborted = 1;
        return 1u;
    }
    if (key == 0x05000f55u) {
        assert(value <= 1u);
        ++nraw_sets;
        if (nraw_fail == 1u) return 0u;
        if (nraw_fail == 2u) { nraw_tier = value; return 0u; }
        if (!nraw_ignore) nraw_tier = value;
        if (revoking) aborted = 1;
        return 1u;
    }
    assert(0);
    return 0u;
}
int fx_z63_record_active(void) { return (int)fx_test_z63_record_active; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
void fx_z63_video_native_monitor(uint32_t active) {
    assert(active == 1u);
    ++monitor_calls;
    fx_test_z63_monitor_applied = volume;
}

int fx_card_port_boot_aborted(void) { return aborted; }
int fx_card_port_card_mounted(void) { return mounted; }
FxZ63PortState *fx_z63_port_state(void) { return &port_state; }
int fx_z63_port_admits_modules(void) { return mounted && !aborted; }
int fx_z63_data_service_guard_active(void) { return 1; }
/* One small card for the writing half of card.files. */
static struct { char path[128]; uint8_t data[512]; uint32_t size; int used; } card_file[4];
#define record_busy fx_test_z63_movie_state   /* what item51.c looks at */
static int card_open_at = -1, media_out;
static uint32_t card_at, removes, creates;
static int card_find(const char *path) {
    for (int i = 0; i < 4; ++i)
        if (card_file[i].used && strcmp(card_file[i].path, path) == 0) return i;
    return -1;
}
int fx_z63_port_media_removed(void) { return media_out == 1; }
int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attributes) {
    assert(flags == 0x302u && attributes == 0x20u && card_find(path) < 0);
    ++creates;
    for (int i = 0; i < 4; ++i) if (!card_file[i].used) {
        memset(&card_file[i], 0, sizeof(card_file[i]));
        card_file[i].used = 1;
        strcpy(card_file[i].path, path);
        card_open_at = i; card_at = 0u;
        return 20;
    }
    return -1;
}
uint32_t fx_z63_journal_native_remove(const char *path) {
    const int i = card_find(path);
    if (i < 0) return UINT32_C(0x80000010);
    card_file[i].used = 0; ++removes;
    return 0u;
}
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to) {
    const int i = card_find(from);
    assert(card_find(to) < 0);
    if (i < 0) return UINT32_C(0x80000010);
    strcpy(card_file[i].path, to);
    return 0u;
}
uint32_t fx_z63_card_seek64(int32_t fd, int64_t to, uint32_t whence, uint64_t *position) {
    *position = 0u;
    if (media_out == 2) return UINT32_C(0x80000001);   /* the guard's answer */
    assert(fd == 20 || fd == 12);
    const int64_t base = whence == 0u ? 0 : whence == 1u ? (int64_t)card_at : (int64_t)card_file[card_open_at].size;
    if (base + to < 0) return 0u;
    card_at = (uint32_t)(base + to);
    *position = card_at;
    return 1u;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *done, void *arg) {
    assert(fd == 20 && !arg && card_open_at >= 0 && card_at + bytes <= 512u);
    memcpy(card_file[card_open_at].data + card_at, data, bytes);
    card_at += bytes;
    if (card_at > card_file[card_open_at].size) card_file[card_open_at].size = card_at;
    *done = bytes;
    return 0u;
}
int fx_z63_raw_preimage(int write) { return !bad_read_preimage && (!write || !bad_write_preimage); }
uint32_t fx_z63_raw_index_get(void) { return quality_index; }
uint32_t fx_z63_raw_setting_get(uint32_t key) {
    switch (key) {
    case 0x06000502u:
        return bad_quality_type ? 2u : quality_index < 6u ? 0u : quality_index == 6u ? 1u : 3u;
    case 0x2026u: return release_mode;
    case 0x2100u: return quality_context;
    case 0x208cu: return alternate_context;
    default: assert(0); return UINT32_MAX;
    }
}
void fx_z63_raw_index_set(uint32_t index) {
    assert(index <= FX_Z63_RAW_QUALITY_MAX_INDEX);
    ++quality_writes;
    if (!blocked_write) quality_index = index;
}
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) { (void)ctx; return malloc(bytes); }
void fx_card_boot_release(void *ctx, void *p) { (void)ctx; free(p); }
FxResult fx_card_boot_wait_ms(void *ctx, uint32_t ms) { (void)ctx; (void)ms; return FX_OK; }

uint32_t fx_z63_directory_open(const char *path, int32_t *fd) {
    assert(mounted && !aborted && strcmp(path, "A:\\FENESTRA") == 0);
    *fd = 11;
    cursor = 0;
    return 0;
}

uint32_t fx_z63_directory_next(int32_t fd, void *entry) {
    assert(fd == 11);
    if (cursor >= (conflict ? 2u : 1u)) return UINT32_C(0x80000030);
    uint8_t *raw = entry;
    const char *name = cursor++ ? "Z63ULTRA.OFF" : "Z63ULTRA.WLM";
    memcpy(raw, name, strlen(name) + 1u);
    for (uint32_t i = 0; i < 4u; ++i) raw[0x218u + i] = (uint8_t)(package_bytes >> (8u * i));
    return 0;
}

uint32_t fx_z63_directory_close(int32_t fd) {
    assert(fd == 11);
    ++dir_closes;
    return 0;
}

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx;
    assert(mode == FX_TEXT_READ);
    if (strncmp(path, "A:\\FENESTRA\\", 12u) == 0 && !strstr(path, "z63ultra")) {
        const int i = card_find(path);
        if (i < 0) return (int32_t)UINT32_C(0x80000010);
        card_open_at = i; card_at = 0u;
        return 20;
    }
    if (strcmp(path, "A:\\FENESTRA\\z63ultra.wlm") == 0) {
        current = package;
        current_size = package_bytes;
    } else {
        assert(strcmp(path, "A:\\NLOADER\\APPS\\Z63P.CFG") == 0 ||
               strcmp(path, "A:\\NLOADER\\APPS\\Z63LIVE.CFG") == 0);
        current = sample_config;
        current_size = sizeof(sample_config);
    }
    ++opens;
    offset = 0;
    return 12;
}

uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *out, uint32_t bytes, uint32_t *actual) {
    (void)ctx;
    if (fd == 20) {
        const uint32_t left = card_file[card_open_at].size - card_at;
        *actual = left < bytes ? left : bytes;
        memcpy(out, card_file[card_open_at].data + card_at, *actual);
        card_at += *actual;
        return 0;
    }
    assert(fd == 12);
    *actual = current_size - offset;
    if (*actual > 239u) *actual = 239u;
    if (*actual > bytes) *actual = bytes;
    memcpy(out, current + offset, *actual);
    offset += *actual;
    return 0;
}

uint32_t fx_card_boot_close(void *ctx, int32_t fd) {
    (void)ctx;
    if (fd == 20) return 0u;
    assert(fd == 12);
    ++closes;
    return (uint32_t)close_error;
}

FxExtensionDomain *fx_native_extensions(FxPlatformOwner *owner) { (void)owner; return 0; }
void fx_native_module_fault(FxPlatformOwner *owner, FxResult r) { (void)owner; (void)r; assert(0); }
FxHookRegistry *fx_native_hooks(void) { return 0; }
FxNativeMappingRegistry *fx_native_mappings(void) { return 0; }
FxModuleBus *fx_native_module_bus(void) { return 0; }
FxResult fx_native_hook_page(FxPlatformOwner *owner, uint8_t *p, FxHookCell *c, uint32_t *retained) {
    (void)owner; (void)p; (void)c;
    *retained = 0u;
    return FX_CAPABILITY;
}

static FxResult dispatch(FxPlatformOwner *owner, uint64_t bind_op, uint64_t arg1, uint64_t arg2,
                         const void *data, uint32_t bytes, FxServiceReply *reply) {
    FxServiceRequest request = {.operation = FX_S_PLATFORM, .bytes = bytes, .arg = {bind_op, arg1, arg2}};
    if (bytes) memcpy(request.data, data, bytes);
    return fx_platform_dispatch(owner, &request, reply);
}

static Z63VideoStatus video_status(FxPlatformOwner *owner, uint64_t token) {
    FxServiceReply reply;
    FxResult status_result = dispatch(owner, FX_BIND_CALL, token, Z63_VIDEO_STATUS, 0, 0, &reply);
    if (status_result != FX_OK) fprintf(stderr, "video_status failed: %d owner=%u token=%llu phase=%d settings=%u admits=%d aborted=%d\n",
                                        (int)status_result, owner->owner, (unsigned long long)token,
                                        (int)atomic_load(&owner->phase),
                                        atomic_load(&port_state.settings),
                                        fx_z63_port_admits_modules(), aborted);
    assert(status_result == FX_OK);
    Z63VideoStatus status;
    assert(reply.bytes == sizeof(status));
    memcpy(&status, reply.data, sizeof(status));
    return status;
}

static void test_video(void) {
    static FxPlatformOwner owner, other;
    const FxPlatform *platform = fx_z63_sdk_platform();
    assert(fx_platform_init(&owner, platform, 3u, 1u, FX_SDK_BINDING) == FX_OK);
    assert(fx_platform_init(&other, platform, 4u, 1u, FX_SDK_QUERY) == FX_OK);
    FxServiceReply reply;
    static const char binding_name[64] = Z63_VIDEO_BINDING;
    assert(dispatch(&other, FX_BIND_OPEN, Z63_VIDEO_BINDING_VERSION, 0, binding_name, sizeof(binding_name), &reply) == FX_CAPABILITY);
    assert(dispatch(&owner, FX_BIND_OPEN, 1u, 0, binding_name, sizeof(binding_name), &reply) == FX_CAPABILITY);
    assert(dispatch(&owner, FX_BIND_OPEN, Z63_VIDEO_BINDING_VERSION, 0, binding_name, sizeof(binding_name), &reply) == FX_OK);
    uint64_t token = reply.value[0];
    const uint32_t bit = 1u << Z63_VIDEO_MONITOR_VOLUME;
    const uint32_t nraw_bit = 1u << Z63_VIDEO_NRAW_BITRATE;

    Z63VideoStatus status = video_status(&owner, token);
    assert(status.revision && status.readable == (bit | nraw_bit) &&
           status.writable == (bit | nraw_bit));
    assert(status.value[Z63_VIDEO_MONITOR_VOLUME] == 12u);
    assert(status.value[Z63_VIDEO_NRAW_BITRATE] == 1u);
    Z63VideoSet set = {status.revision, Z63_VIDEO_MONITOR_VOLUME, 13u};
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(sets == 1u && monitor_calls == 1u && fx_test_z63_monitor_applied == 13u);
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_STALE);
    status = video_status(&owner, token);
    assert(status.value[Z63_VIDEO_MONITOR_VOLUME] == 13u);
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(sets == 1u);

    set.value = 31u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_ARGUMENT);
    set.control = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_CAPABILITY);
    set.control = Z63_VIDEO_MONITOR_VOLUME;
    set.value = 14u;
    fx_test_z63_movie_state = 2u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_STALE);
    status = video_status(&owner, token);
    assert(status.readable == (bit | nraw_bit) && !status.writable);
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_BUSY);
    fx_test_z63_movie_state = 0u;
    fx_test_z63_monitor_ack = 0;
    assert(!(video_status(&owner, token).writable & bit));
    fx_test_z63_monitor_ack = 2;
    assert(sets == 1u);

    set.expected_revision = video_status(&owner, token).revision;
    ignore_set = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_INTEGRITY);
    assert(sets == 2u && monitor_calls == 1u);
    ignore_set = 0u;
    set.expected_revision = video_status(&owner, token).revision;
    revoking = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_INTERRUPTED);
    assert(sets == 3u && monitor_calls == 1u);
    aborted = 0;
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0, 0, 0, &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_STATUS, 0, 0, &reply) == FX_STALE);
}

/* G2 stock N-RAW tier: bounded two-value control with the same revision,
 * admission, readback and restore rules as the volume row. */
static void test_video_nraw(void) {
    static FxPlatformOwner owner;
    const FxPlatform *platform = fx_z63_sdk_platform();
    assert(fx_platform_init(&owner, platform, 5u, 1u, FX_SDK_BINDING) == FX_OK);
    FxServiceReply reply;
    static const char binding_name[64] = Z63_VIDEO_BINDING;
    assert(dispatch(&owner, FX_BIND_OPEN, Z63_VIDEO_BINDING_VERSION, 0, binding_name,
                    sizeof(binding_name), &reply) == FX_OK);
    uint64_t token = reply.value[0];
    const uint32_t nraw_bit = 1u << Z63_VIDEO_NRAW_BITRATE;

    nraw_tier = 1u;
    revoking = 0u;
    aborted = 0;
    fx_test_z63_record_active = 0u;
    fx_test_z63_movie_state = 0u;
    fx_test_z63_monitor_active = 1u;
    fx_test_z63_monitor_dispatch = 1;
    fx_test_z63_monitor_ack = 2;

    Z63VideoStatus status = video_status(&owner, token);
    assert(status.readable & nraw_bit && status.writable & nraw_bit);
    assert(status.value[Z63_VIDEO_NRAW_BITRATE] == 1u);

    /* Unknown tier values never reach the stock setter. */
    Z63VideoSet set = {status.revision, Z63_VIDEO_NRAW_BITRATE, 2u};
    uint32_t before = nraw_sets;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_ARGUMENT);
    assert(nraw_sets == before && nraw_tier == 1u);
    /* Crop stays unsupported: only the tier row is enabled. */
    set.control = Z63_VIDEO_NRAW_CROP;
    set.value = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_CAPABILITY);

    /* Stale revision is refused before any write. */
    set.control = Z63_VIDEO_NRAW_BITRATE;
    set.expected_revision = status.revision - 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_STALE);
    assert(nraw_sets == before && nraw_tier == 1u);

    /* A real change, then a same-value set that must not touch the setter. */
    set.expected_revision = video_status(&owner, token).revision;
    set.value = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(nraw_sets == before + 1u && nraw_tier == 0u);
    status = video_status(&owner, token);
    assert(status.value[Z63_VIDEO_NRAW_BITRATE] == 0u);
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(nraw_sets == before + 1u);

    /* Every non-idle record phase makes the row read-only, not only ACTIVE:
     * ARMED, STOPPING and FAULT must be refused before the stock write. */
    static const uint32_t busy_phases[] = {
        FX_Z63_RECORD_ARMED, FX_Z63_RECORD_ACTIVE,
    };
    for (unsigned i = 0; i < sizeof(busy_phases) / sizeof(busy_phases[0]); ++i) {
        atomic_store(&port_state.record.phase, busy_phases[i]);
        status = video_status(&owner, token);
        assert(status.readable & nraw_bit && !(status.writable & nraw_bit));
        set.expected_revision = status.revision;
        set.value = 1u;
        assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_BUSY);
        assert(nraw_tier == 0u);
    }
    atomic_store(&port_state.record.phase, FX_Z63_RECORD_IDLE);
    /* A BEGIN that already asked the stock path, and a still-bound lease,
     * block the row even while the phase is back to IDLE. */
    atomic_store(&port_state.record.requested, 1u);
    status = video_status(&owner, token);
    assert(!(status.writable & nraw_bit));
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_BUSY);
    atomic_store(&port_state.record.requested, 0u);
    port_state.record.bound = 1u;
    status = video_status(&owner, token);
    assert(!(status.writable & nraw_bit));
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_BUSY);
    port_state.record.bound = 0u;
    assert(nraw_tier == 0u);
    fx_test_z63_movie_state = 2u;
    status = video_status(&owner, token);
    assert(!(status.writable & nraw_bit));
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_BUSY);
    fx_test_z63_movie_state = 0u;

    /* Read failure hides the row; a failing setter is IO, not a value change. */
    nraw_bad_read = 1u;
    status = video_status(&owner, token);
    assert(!(status.readable & nraw_bit));
    set.expected_revision = status.revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_IO);
    nraw_bad_read = 0u;
    nraw_fail = 1u;
    set.expected_revision = video_status(&owner, token).revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_IO);
    assert(nraw_tier == 0u);
    nraw_fail = 0u;

    /* A failing setter that changed the native value is explicitly rolled
     * back to the value observed before the operation. */
    nraw_fail = 2u;
    set.expected_revision = video_status(&owner, token).revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_IO);
    assert(nraw_tier == 0u);
    nraw_fail = 0u;

    /* A setter that reports success without moving the key is integrity and
     * the original tier is written back. */
    nraw_ignore = 1u;
    set.expected_revision = video_status(&owner, token).revision;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_INTEGRITY);
    assert(nraw_tier == 0u);
    nraw_ignore = 0u;

    /* Restore the original tier. */
    set.expected_revision = video_status(&owner, token).revision;
    set.value = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(nraw_tier == 0u);
    set.expected_revision = video_status(&owner, token).revision;
    set.value = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, Z63_VIDEO_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(nraw_tier == 1u);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0, 0, 0, &reply) == FX_OK);
}

static z63_assets_backend_t named_backend;
static uint32_t named_log_apply_calls, named_view_queries;
static uint32_t named_menu_show_calls, named_menu_dispatch_calls;
static int named_gate_enabled = 1;
static uint32_t named_pixel_calls;
static uint32_t named_tools_status_calls, named_tools_tone_calls;
static uint32_t named_tools_area_calls, named_tools_report_calls;
static uint32_t named_tools_restore_calls, named_tools_sdr, named_tools_area;
static uint32_t named_tools_routeb_calls, named_tools_xmp_calls;
static uint32_t named_enhance_status_calls, named_enhance_write_calls;
static uint32_t named_enhance_report_calls, named_enhance_clear_calls;
static uint32_t named_enhance_write, named_enhance_report_active;

FxResult z63_svc_tone_resource(const FxServiceRequest *q, FxServiceReply *a) {
    if (!q || !a || q->arg[3] || q->bytes != 8u)
        return FX_ARGUMENT;
    uint32_t key_value[2];
    memcpy(key_value, q->data, sizeof(key_value));
    if (key_value[0] != FX_Z63_TONE_KEY_MONITOR_VOLUME)
        return FX_CAPABILITY;
    if (q->arg[2] != FX_Z63_TONE_GET || key_value[1])
        return FX_ARGUMENT;
    uint32_t value = 12u;
    memcpy(a->data, &value, sizeof(value));
    a->bytes = sizeof(value);
    return FX_OK;
}

z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *port) {
    (void)port;
    return &named_backend;
}

/* z63.menu v2 engine link stubs: this fixture exercises v1 only. */
void fx_z63_menu_sync_projection(FxZ63PortState *port) { (void)port; }
int z63_font_glyph_present(const struct z63_font_ops *ops, uint32_t cp)
{
    (void)ops; (void)cp;
    return 1;
}

int z63_svc_log_curve_detect(const z63_mem_io_t *io) {
    assert(io == &named_backend.log);
    return FX_Z63_LOG_CURVE_LOG3G10;
}

int z63_svc_log_curve_apply(const z63_mem_io_t *io, uint32_t type) {
    assert(io == &named_backend.log && type == FX_Z63_LOG_CURVE_SLOG3);
    named_log_apply_calls++;
    return 0;
}

int z63_svc_log_curve_apply_custom(const z63_mem_io_t *io, uint32_t type,
                                   const uint16_t curve[FX_Z63_LOG_CURVE_POINTS]) {
    assert(io == &named_backend.log && curve && type <= FX_Z63_LOG_CURVE_LOG3G10);
    return 0;
}

int z63_svc_log_curve_restore(const z63_mem_io_t *io, uint32_t type) {
    assert(io == &named_backend.log && type <= FX_Z63_LOG_CURVE_LOG3G10);
    return 0;
}

uint64_t z63_svc_view_assist_table(FxZ63PortState *port, uint32_t table) {
    assert(port == &port_state && table <= FX_Z63_VIEW_ASSIST_TABLE_CURVE_B);
    named_view_queries++;
    return UINT64_C(0x12345678);
}

void z63_svc_view_assist_sync(FxZ63PortState *port, uint32_t log_type) {
    assert(port == &port_state && log_type <= FX_Z63_LOG_CURVE_LOG3G10);
}

void z63_svc_view_assist_restore(void) {}
void z63_svc_view_assist_invalidate(void) {}

int z63_svc_menu_register(void *ctx, const z63_extension_desc_t *desc,
                          void **out_handle) {
    assert(ctx == &port_state && desc && out_handle);
    if (port_state.ext_rows[0].in_use)
        return Z63_GATE_ERR_FULL;
    port_state.ext_rows[0].desc = *desc;
    port_state.ext_rows[0].in_use = 1u;
    *out_handle = &port_state.ext_rows[0];
    return Z63_GATE_OK;
}

int z63_svc_menu_show(void *ctx, void *handle, int visible) {
    assert(ctx == &port_state && handle == &port_state.ext_rows[0]);
    assert(visible == 0 || visible == 1);
    named_menu_show_calls++;
    return Z63_GATE_OK;
}

int z63_svc_menu_unregister(void *ctx, void *handle) {
    assert(ctx == &port_state && handle == &port_state.ext_rows[0]);
    memset(&port_state.ext_rows[0], 0, sizeof(port_state.ext_rows[0]));
    return Z63_GATE_OK;
}

int z63_svc_menu_dispatch(void *ctx, void *handle, uint32_t event,
                          uint32_t value) {
    assert(ctx == &port_state && handle == &port_state.ext_rows[0]);
    assert(event == 7u && value == 9u);
    named_menu_dispatch_calls++;
    return Z63_GATE_OK;
}

int z63_svc_gate_get(FxZ63PortState *port, uint32_t id_code) {
    assert(port == &port_state && id_code == Z63_FEATURE_CFGMENU);
    return named_gate_enabled;
}

int z63_svc_gate_set(FxZ63PortState *port, uint32_t id_code, int on) {
    assert(port == &port_state && id_code == Z63_FEATURE_CFGMENU);
    named_gate_enabled = on ? 1 : 0;
    return Z63_GATE_OK;
}

int z63_svc_gate_persist(FxZ63PortState *port) {
    assert(port == &port_state);
    return Z63_GATE_OK;
}

int z63_svc_gate_restore_factory(FxZ63PortState *port) {
    assert(port == &port_state);
    named_gate_enabled = 1;
    return Z63_GATE_OK;
}

FxResult z63_svc_pixel_shift_call(FxZ63PortState *port,
                                  const FxServiceRequest *request,
                                  FxServiceReply *reply) {
    assert(port == &port_state);
    assert(request && reply);
    named_pixel_calls++;
    uint32_t op = (uint32_t)request->arg[2];
    if (op == FX_Z63_PIXEL_SHIFT_STATUS) {
        FxZ63PixelShiftStatus status;
        memset(&status, 0, sizeof(status));
        status.busy = 0u;
        status.merge_state = FX_Z63_PIXEL_SHIFT_DONE;
        status.progress_staged = 3u;
        status.progress_total = 8u;
        status.completion_sequence = 4u;
        status.scan_active = 1u;
        memcpy(reply->data, &status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
        return FX_OK;
    }
    if (op == FX_Z63_PIXEL_SHIFT_SCAN_NEXT) {
        FxZ63PixelShiftScanNext next;
        if (request->bytes != sizeof(next))
            return FX_ARGUMENT;
        memcpy(&next, request->data, sizeof(next));
        return next.reserved || !next.max_entries || next.max_entries > 32u
            ? FX_ARGUMENT : FX_OK;
    }
    if (op == FX_Z63_PIXEL_SHIFT_SELECT) {
        FxZ63PixelShiftSelection selection;
        if (request->bytes != sizeof(selection))
            return FX_ARGUMENT;
        memcpy(&selection, request->data, sizeof(selection));
        return selection.reserved ||
               selection.count > FX_Z63_PIXEL_SHIFT_MAX_FRAMES
            ? FX_ARGUMENT : FX_OK;
    }
    if (op > FX_Z63_PIXEL_SHIFT_CANCEL)
        return FX_ARGUMENT;
    return FX_OK;
}

static FxZ63PhotoToolsReport named_tools_report;
static FxZ63PhotoToolsRouteB named_tools_routeb;

FxResult z63_svc_photo_tools_status(FxZ63PortState *port,
                                    FxZ63PhotoToolsStatus *status) {
    assert(port == &port_state && status);
    named_tools_status_calls++;
    status->flags = FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE;
    status->stock_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    status->tone_mode = 0u;
    status->release_mode = 1u;
    status->stock_sdr_heif = 0u;
    status->reserved = 0u;
    return FX_OK;
}

FxResult z63_svc_photo_tools_write_area(FxZ63PortState *port, uint32_t area) {
    assert(port == &port_state);
    named_tools_area = area;
    named_tools_area_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_tools_write_tone(FxZ63PortState *port, uint32_t mode) {
    assert(port == &port_state && mode <= 1u);
    named_tools_sdr = mode;
    named_tools_tone_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_tools_restore(FxZ63PortState *port) {
    assert(port == &port_state);
    named_tools_restore_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_tools_report(FxZ63PortState *port,
                                    const FxZ63PhotoToolsReport *report) {
    assert(port == &port_state && report);
    named_tools_report = *report;
    named_tools_report_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_tools_routeb_config(FxZ63PortState *port,
                                           const FxZ63PhotoToolsRouteB *config) {
    assert(port == &port_state && config);
    named_tools_routeb = *config;
    named_tools_routeb_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_tools_xmp_chunk(FxZ63PortState *port,
                                       const FxZ63PhotoToolsXmpChunk *chunk,
                                       uint32_t bytes) {
    assert(port == &port_state && chunk && bytes);
    named_tools_xmp_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_tools_xmp_commit(FxZ63PortState *port,
                                        const FxZ63PhotoToolsXmpChunk *commit) {
    assert(port == &port_state && commit);
    return FX_OK;
}

FxResult z63_svc_photo_enhance_status(FxZ63PortState *port,
                                      FxZ63PhotoEnhanceStatus *status) {
    assert(port == &port_state && status);
    named_enhance_status_calls++;
    status->flags = FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED |
                    FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE;
    status->smoothing_stock = 0u;
    status->lenr_stock = 1u;
    status->release_stock = 0u;
    return FX_OK;
}

FxResult z63_svc_photo_enhance_write_smoothing(FxZ63PortState *port,
                                               uint32_t stock_value) {
    assert(port == &port_state);
    named_enhance_write = stock_value;
    named_enhance_write_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_enhance_report(FxZ63PortState *port,
                                      const FxZ63PhotoEnhanceReport *report) {
    assert(port == &port_state && report);
    named_enhance_report_active = report->active;
    named_enhance_report_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_enhance_clear(FxZ63PortState *port) {
    assert(port == &port_state);
    named_enhance_clear_calls++;
    return FX_OK;
}

FxResult z63_svc_photo_enhance_config_read(FxZ63PortState *port,
                                           uint8_t *out, uint32_t *bytes) {
    assert(port == &port_state && out && bytes);
    memset(out, 0, FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES);
    *bytes = FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES;
    return FX_OK;
}

FxResult z63_svc_photo_enhance_config_write(FxZ63PortState *port,
                                            const uint8_t *raw, uint32_t bytes) {
    assert(port == &port_state && raw &&
           bytes == FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES);
    return FX_OK;
}


static void test_sdk(void) {
    uint32_t count_before = opens;
    close_error = 0;
    static FxPlatformOwner owner, ungranted;
    FxServiceReply reply;
    static const char binding_name[64] = "card.files";
    assert(fx_platform_init(&ungranted, fx_z63_sdk_platform(), 1u, 1u, FX_Z63_SDK_CAPS & ~FX_SDK_FILES) == FX_OK);
    assert(dispatch(&ungranted, FX_BIND_OPEN, 1u, 0, binding_name, sizeof(binding_name), &reply) == FX_CAPABILITY);
    assert(fx_platform_init(&owner, fx_z63_sdk_platform(), 2u, 1u, FX_Z63_SDK_CAPS) == FX_OK);
    assert(dispatch(&owner, FX_BIND_OPEN, 1u, 0, binding_name, sizeof(binding_name), &reply) == FX_OK);
    uint64_t binding = reply.value[0];
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_QUERY, 0, 0, &reply) == FX_OK);
    FxFileInfo info;
    memcpy(&info, reply.data, sizeof(info));
    assert(reply.bytes == sizeof(info) && info.abi == 1u);
    assert(info.boot_drive == (uint32_t)'A');
    /* No module image is attached here, so no *_MODULE transfers. */
    assert(info.operations == ((1u << FX_FILE_OPEN) | (1u << FX_FILE_READ) | (1u << FX_FILE_CLOSE) |
        (1u << FX_FILE_QUERY) | (1u << FX_FILE_SEEK) | (1u << FX_FILE_WRITE) | (1u << FX_FILE_RENAME) |
        (1u << FX_FILE_OPEN_EXT) | (1u << FX_FILE_DIRECTORY_OPEN) | (1u << FX_FILE_DIRECTORY_NEXT) |
        (1u << FX_FILE_DIRECTORY_CLOSE)));

    FxFileRequest file = {.mode = FX_FILE_WRITE_TRUNCATE, .name = "A:/NLOADER/APPS/Z63P.CFG"};
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_OPEN, &file, sizeof(file), &reply) == FX_CAPABILITY);
    file.mode = FX_FILE_READ_ONLY;
    file.name[0] = 'B';
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_OPEN, &file, sizeof(file), &reply) == FX_CAPABILITY);
    file.name[0] = 'A';
    mounted = 0;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_OPEN, &file, sizeof(file), &reply) == FX_TIMEOUT);
    assert(opens == count_before);
    mounted = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_OPEN, &file, sizeof(file), &reply) == FX_OK);
    file.handle = reply.value[0];
    file.bytes = sizeof(sample_config) + 1u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_READ, &file, sizeof(file), &reply) == FX_OK);
    assert(reply.bytes == sizeof(sample_config) && !memcmp(reply.data, sample_config, reply.bytes));
    aborted = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_READ, &file, sizeof(file), &reply) == FX_INTERRUPTED);
    uint32_t closes_before = closes;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_CLOSE, &file, sizeof(file), &reply) == FX_OK);
    assert(closes == closes_before + 1u);
    aborted = 0;
    file = (FxFileRequest){.name = "A:/NLOADER/APPS/Z63LIVE.CFG"};
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_OPEN, &file, sizeof(file), &reply) == FX_OK);
    file.handle = reply.value[0];
    close_error = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_CLOSE, &file, sizeof(file), &reply) == FX_CLOSE);
    file.bytes = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_FILE_READ, &file, sizeof(file), &reply) == FX_CLOSE);
    assert(dispatch(&owner, FX_BIND_CLOSE, binding, 0, 0, 0, &reply) == FX_CLOSE);
    assert(closes == closes_before + 2u);
}

static FxResult card_call(FxPlatformOwner *o, uint64_t b, uint32_t op, const void *p, uint32_t n, FxServiceReply *a) {
    return dispatch(o, FX_BIND_CALL, b, op, p, n, a);
}
static FxResult card_open(FxPlatformOwner *o, uint64_t b, const char *name, uint32_t mode, FxServiceReply *a) {
    FxFileRequest q = {.mode = mode};
    strcpy(q.name, name);
    return card_call(o, b, FX_FILE_OPEN, &q, sizeof(q), a);
}
static void card_put(FxPlatformOwner *o, uint64_t b, uint64_t h, const char *text, FxResult want) {
    struct { FxFileRequest q; char data[32]; } m;
    memset(&m, 0, sizeof(m));
    m.q.handle = h; m.q.bytes = (uint32_t)strlen(text);
    memcpy(m.data, text, m.q.bytes);
    FxServiceReply a;
    assert(card_call(o, b, FX_FILE_WRITE, &m, (uint32_t)sizeof(m.q) + m.q.bytes, &a) == want);
    assert(want != FX_OK || a.value[0] == m.q.bytes);
}
static void card_shut(FxPlatformOwner *o, uint64_t b, uint64_t h) {
    const FxFileRequest q = {.handle = h};
    FxServiceReply a;
    assert(card_call(o, b, FX_FILE_CLOSE, &q, sizeof(q), &a) == FX_OK);
}

static void test_card_write(void) {
    static const char *const good[] = {
        "GUIDE.CFG", "A:\\FENESTRA\\GUIDE.CFG", "a:/fenestra/guide.cfg", "MERGED/1.NEFX", "MERGED\\B_1.DAT",
        "GUIDE0.DAT", "SX.CFG", "GATEX.CFG"};
    static const char *const bad[] = {
        "", "BOOT.BIN", "x.wlm", "X.Wlm", "PORTS/P.TXT", "plugins/a.cfg", "Fonts/a", "MODELS/a.dat", "NVM/a",
        "S_236BBD.0", "b_236BBD.FLG", "P_1.TXT", "GATE.CFG", "gate.new", "LUT.CFG", "BOOTREC.TXT", "../a", "MERGED/../a",
        "a/b/c", "a.", "a ", " a", "a/", "/a", "a//b", "a*", "a:b", "B:/FENESTRA/A.CFG", "A:/DCIM/A.JPG", "A:/A.CFG",
        "A:/FENESTRA", "A:/FENESTRA/", "A:FENESTRA", "C:/FENESTRA/A.CFG"};
    for (uint32_t i = 0u; i < sizeof(good) / sizeof(*good); ++i)
        assert(z63_svc_card_write_allowed(good[i], 128u));
    for (uint32_t i = 0u; i < sizeof(bad) / sizeof(*bad); ++i)
        assert(!z63_svc_card_write_allowed(bad[i], 128u));
    assert(!z63_svc_card_write_allowed("GUIDE.CFG", 9u));   /* not terminated */

    close_error = 0; mounted = 1; aborted = 0;
    static FxPlatformOwner owner;
    static const char name[64] = "card.files", readonly[64] = "z63.file";
    FxServiceReply a;
    assert(fx_platform_init(&owner, fx_z63_sdk_platform(), 3u, 1u, FX_Z63_SDK_CAPS) == FX_OK);
    assert(dispatch(&owner, FX_BIND_OPEN, 1u, 0, name, sizeof(name), &a) == FX_OK);
    const uint64_t b = a.value[0];

    /* Not before APP_READY. */
    const uint32_t ready = atomic_load(&port_state.app_ready);
    atomic_store(&port_state.app_ready, 0u);
    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_WRITE_TRUNCATE, &a) == FX_INTERRUPTED);
    atomic_store(&port_state.app_ready, 1u);
    /* Not during a movie. */
    record_busy = 1;
    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_WRITE_TRUNCATE, &a) == FX_BUSY && !creates);
    record_busy = 0;

    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_WRITE_TRUNCATE, &a) == FX_OK && creates == 1u && !removes);
    uint64_t h = a.value[0];
    card_put(&owner, b, h, "first long text", FX_OK);
    record_busy = 1; card_put(&owner, b, h, "x", FX_BUSY); record_busy = 0;
    mounted = 0; card_put(&owner, b, h, "x", FX_TIMEOUT); mounted = 1;
    media_out = 1; card_put(&owner, b, h, "x", FX_INTERRUPTED); media_out = 0;
    card_shut(&owner, b, h);

    /* Replacing: the old entry goes, a new one is made, nothing old is left. */
    assert(card_open(&owner, b, "A:/FENESTRA/GUIDE.CFG", FX_FILE_WRITE_TRUNCATE, &a) == FX_OK && removes == 1u && creates == 2u);
    h = a.value[0]; card_put(&owner, b, h, "second", FX_OK); card_shut(&owner, b, h);
    int at = card_find("A:\\FENESTRA\\GUIDE.CFG");
    assert(at >= 0 && card_file[at].size == 6u && !memcmp(card_file[at].data, "second", 6u));
    /* A new file only. */
    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_CREATE_EXCLUSIVE, &a) == FX_IO && removes == 1u && creates == 2u);
    /* Changing in place and raw flags are not offered; reserved names neither. */
    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_READ_WRITE, &a) == FX_CAPABILITY);
    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_ORIGINAL_FLAGS, &a) == FX_CAPABILITY);
    assert(card_open(&owner, b, "GATE.CFG", FX_FILE_WRITE_TRUNCATE, &a) == FX_CAPABILITY);
    assert(card_open(&owner, b, "A:/DCIM/1.JPG", FX_FILE_WRITE_TRUNCATE, &a) == FX_CAPABILITY);
    FxFilePathRequest ext = {.mode = FX_FILE_WRITE_TRUNCATE, .name = "PLUGINS/A.TXT"};
    assert(card_call(&owner, b, FX_FILE_OPEN_EXT, &ext, sizeof(ext), &a) == FX_CAPABILITY);
    assert(removes == 1u && creates == 2u);

    /* Seek, tell and size on a file opened for reading. */
    assert(card_open(&owner, b, "GUIDE.CFG", FX_FILE_READ_ONLY, &a) == FX_OK);
    h = a.value[0];
    card_put(&owner, b, h, "x", FX_ARGUMENT);
    FxFileSeekRequest seek = {h, 0, FX_SEEK_END, 0u};
    assert(card_call(&owner, b, FX_FILE_SEEK, &seek, sizeof(seek), &a) == FX_OK && a.value[0] == 6u);
    seek = (FxFileSeekRequest){h, 3, FX_SEEK_SET, 0u};
    assert(card_call(&owner, b, FX_FILE_SEEK, &seek, sizeof(seek), &a) == FX_OK && a.value[0] == 3u);
    FxFileRequest rd = {.handle = h, .bytes = 16u};
    assert(card_call(&owner, b, FX_FILE_READ, &rd, sizeof(rd), &a) == FX_OK && a.bytes == 3u && !memcmp(a.data, "ond", 3u));
    /* The media guard's error number must not read as "moved to 0". */
    media_out = 2;
    assert(card_call(&owner, b, FX_FILE_SEEK, &seek, sizeof(seek), &a) == FX_IO);
    media_out = 0;
    card_shut(&owner, b, h);

    FxFileRename mv = {"GUIDE.CFG", "MERGED/OLD.CFG"};
    record_busy = 1;
    assert(card_call(&owner, b, FX_FILE_RENAME, &mv, sizeof(mv), &a) == FX_BUSY);
    record_busy = 0;
    assert(card_call(&owner, b, FX_FILE_RENAME, &mv, sizeof(mv), &a) == FX_OK && card_find("A:\\FENESTRA\\MERGED\\OLD.CFG") >= 0);
    strcpy(mv.to, "GATE.CFG");
    assert(card_call(&owner, b, FX_FILE_RENAME, &mv, sizeof(mv), &a) == FX_CAPABILITY);

    /* z63.file stays read-only. */
    assert(dispatch(&owner, FX_BIND_OPEN, 1u, 0, readonly, sizeof(readonly), &a) == FX_OK);
    const uint64_t r = a.value[0];
    assert(card_open(&owner, r, "GUIDE.CFG", FX_FILE_WRITE_TRUNCATE, &a) == FX_CAPABILITY);
    assert(card_call(&owner, r, FX_FILE_OPEN_EXT, &ext, sizeof(ext), &a) == FX_CAPABILITY);
    assert(card_call(&owner, r, FX_FILE_RENAME, &mv, sizeof(mv), &a) == FX_CAPABILITY);
    card_put(&owner, r, 1u, "x", FX_CAPABILITY);
    FxFileInfo info;
    assert(card_call(&owner, r, FX_FILE_QUERY, 0, 0u, &a) == FX_OK);
    memcpy(&info, a.data, sizeof(info));
    assert(info.boot_drive == (uint32_t)'A');
    assert(!(info.operations & ((1u << FX_FILE_WRITE) | (1u << FX_FILE_WRITE_MODULE) | (1u << FX_FILE_RENAME) |
                               (1u << FX_FILE_OPEN_EXT))) && (info.operations & (1u << FX_FILE_SEEK)));
    atomic_store(&port_state.app_ready, ready);
}

static void test_stage(void) {
    const FxPlatform *platform=fx_z63_sdk_platform();
    FxModule descriptor;
    assert(fx_module_inspect(package,package_bytes,platform->module_identity,FX_Z63_SDK_CAPS,
        FX_MODULE_MEMORY_LIMIT,&descriptor)==FX_OK);
    uint32_t image_bytes=(descriptor.bytes+4095u)&~4095u;
    void *allocation=malloc(image_bytes+4095u);
    uint8_t *image=(uint8_t *)(((uintptr_t)allocation+4095u)&~(uintptr_t)4095u);
    uint8_t *buffer=malloc(package_bytes+1u);
    assert(allocation && buffer);
    close_error=0;
    uint8_t digest[32];
    fx_sha256(package,package_bytes,digest);
    static const char native[]="A:\\FENESTRA\\z63ultra.wlm",logical[]="FENESTRA/z63ultra.wlm";
    FxZ63ModuleStage stage={0};
    uint32_t old_opens=opens;
    assert(fx_z63_module_stage(&stage,native,"FENESTRA/other.wlm",package_bytes,digest,FX_Z63_SDK_CAPS,
        buffer,package_bytes+1u,buffer,package_bytes,image,image_bytes,1u)==FX_ARGUMENT && opens==old_opens);
    mounted=0;
    assert(fx_z63_module_stage(&stage,native,logical,package_bytes,digest,FX_Z63_SDK_CAPS,
        buffer,package_bytes+1u,buffer,package_bytes,image,image_bytes,1u)==FX_IO && opens==old_opens);
    mounted=1;
    stage=(FxZ63ModuleStage){0};
    assert(fx_z63_module_stage(&stage,native,logical,package_bytes,digest,FX_Z63_SDK_CAPS,
        buffer,package_bytes+1u,buffer,package_bytes,image,image_bytes,1u)==FX_OK);
    assert(stage.loader.module.prepared && stage.loader.module.entry_abi==FX_MODULE_ENTRY_SERVICES);
    stage=(FxZ63ModuleStage){0};
    digest[0]^=1u;
    assert(fx_z63_module_stage(&stage,native,logical,package_bytes,digest,FX_Z63_SDK_CAPS,
        buffer,package_bytes+1u,buffer,package_bytes,image,image_bytes,1u)==FX_INTEGRITY);
    stage=(FxZ63ModuleStage){0};
    close_error=1;
    assert(fx_z63_module_stage(&stage,native,logical,package_bytes,digest,FX_Z63_SDK_CAPS,
        buffer,package_bytes+1u,buffer,package_bytes,image,image_bytes,1u)==FX_CLOSE);
    free(buffer);
    free(allocation);
}

static void test_raw_quality(void) {
    static FxPlatformOwner owner, ungranted;
    FxServiceReply reply;
    static const char name[64] = FX_Z63_RAW_QUALITY_BINDING;
    assert(fx_platform_init(&ungranted, fx_z63_sdk_platform(), 3u, 1u, FX_SDK_QUERY) == FX_OK);
    assert(dispatch(&ungranted, FX_BIND_OPEN, FX_Z63_RAW_QUALITY_VERSION, 0, name, sizeof(name), &reply) == FX_CAPABILITY);
    assert(fx_platform_init(&owner, fx_z63_sdk_platform(), 4u, 1u, FX_SDK_BINDING) == FX_OK);
    assert(dispatch(&owner, FX_BIND_OPEN, FX_Z63_RAW_QUALITY_VERSION, 0, name, sizeof(name), &reply) == FX_OK);
    uint64_t binding = reply.value[0];
    assert(dispatch(&owner, FX_BIND_DESCRIBE, binding, 0, 0, 0, &reply) == FX_OK);
    assert(reply.bytes == 16u && reply.value[0] == FX_BIND_DEVICE && reply.value[2] == FX_Z63_RAW_QUALITY_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_GET, 0, 0, &reply) == FX_OK);
    FxZ63RawQuality status;
    memcpy(&status, reply.data, sizeof(status));
    assert(reply.bytes == sizeof(status) && status.index == 7u && status.quality_type == 3u && status.writable == 1u);

    FxZ63RawQualitySet change = {.expected_index = 7u, .index = 6u};
    assert(dispatch(&owner, FX_BIND_CALL, binding, UINT64_MAX, &change, sizeof(change), &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change) - 1u, &reply) == FX_ARGUMENT);
    change.index = 13u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_ARGUMENT);
    change.index = 6u;
    bad_read_preimage = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_GET, 0, 0, &reply) == FX_INTEGRITY);
    bad_read_preimage = 0;
    bad_write_preimage = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_CAPABILITY);
    bad_write_preimage = 0;
    bad_quality_type = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_BUSY);
    bad_quality_type = 0;
    atomic_store(&port_state.raw_quality_lock, 1u);
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_BUSY);
    atomic_store(&port_state.raw_quality_lock, 0u);
    for (release_mode = 3u; release_mode <= 6u; ++release_mode) {
        assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_GET, 0, 0, &reply) == FX_OK);
        memcpy(&status, reply.data, sizeof(status));
        assert(status.release_mode == release_mode && !status.writable);
        assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_CAPABILITY);
    }
    release_mode = 0u;
    quality_context = 0u;
    alternate_context = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_GET, 0, 0, &reply) == FX_OK);
    memcpy(&status, reply.data, sizeof(status));
    assert(status.writable == 1u);
    alternate_context = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_GET, 0, 0, &reply) == FX_OK);
    memcpy(&status, reply.data, sizeof(status));
    assert(status.writable == 1u);
    alternate_context = 0u;
    {
        FxZ63RawQualitySet noop = {.expected_index = quality_index, .index = quality_index};
        assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &noop, sizeof(noop), &reply) == FX_OK);
        assert(quality_writes == 0u);
    }
    quality_context = 1u;
    aborted = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_INTERRUPTED);
    aborted = 0;
    change.expected_index = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_STALE);
    assert(quality_writes == 0u);
    change.expected_index = 7u;
    blocked_write = 1;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_IO);
    blocked_write = 0;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_OK);
    memcpy(&status, reply.data, sizeof(status));
    assert(status.index == 6u && status.quality_type == 1u && status.writable == 1u);
    change.expected_index = 6u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_OK);
    assert(quality_writes == 2u);
    change.index = 7u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_OK);
    assert(quality_index == 7u && quality_writes == 3u);
    quality_context = 0u;
    alternate_context = 1u;
    change.expected_index = 7u;
    change.index = 6u;
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_SET, &change, sizeof(change), &reply) == FX_OK);
    assert(quality_index == 6u && quality_writes == 4u);
    quality_context = 1u;
    alternate_context = 0u;
    assert(dispatch(&owner, FX_BIND_CLOSE, binding, 0, 0, 0, &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, binding, FX_Z63_RAW_QUALITY_GET, 0, 0, &reply) == FX_STALE);
}

static uint32_t getter_calls, context, picture_control = 1u, mode, auto_type = 2u;
static uint32_t color_writes, color_write_result = 1u;
static int ready = 1, unreadable, bad_leaf, bad_setter, ignore_color_write;

int fx_test_z63_color_setting_groups_ready(void) { return ready; }
uint32_t fx_z63_color_read_setting(uint32_t key, uint32_t *value) {
    ++getter_calls;
    if (unreadable) return 0u;
    switch (key) {
    case UINT32_C(0x06000016): *value = context; break;
    case UINT32_C(0x07000f12): *value = picture_control; break;
    case UINT32_C(0x07000510): *value = mode; break;
    case UINT32_C(0x07000f0a): *value = auto_type; break;
    default: assert(0); return UINT32_MAX;
    }
    return 1u;
}
uint32_t fx_test_z63_color_movie_state = 0u;
uint32_t fx_test_z63_color_write_setting(uint32_t key, uint32_t value) {
    ++color_writes;
    if (bad_setter || color_write_result != 1u) return 0u;
    if (ignore_color_write) return 1u;
    switch (key) {
    case UINT32_C(0x07000f12): picture_control = value; break;
    case UINT32_C(0x07000510): mode = value; break;
    case UINT32_C(0x07000f0a): auto_type = value; break;
    default: assert(0); return 0u;
    }
    return 1u;
}
uint32_t fx_test_z63_color_stock_word(uint64_t address) {
    if (address == UINT64_C(0x41006700)) return bad_leaf ? 0u : UINT32_C(0x2a0003e8);
    if (address == UINT64_C(0x403ffcd4)) return bad_setter ? 0u : UINT32_C(0x14337dbf);
    assert(0);
    return 0u;
}

static FxResult color_resource(const FxNamedBinding *binding, uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    const FxPlatform *platform = fx_z63_sdk_platform();
    uint64_t cookie = 0u;
    return platform->io.resource(platform->io.context, op, binding, NULL, 1u, &cookie, q, a);
}

static void test_photo_color(void) {
    const FxPlatform *platform = fx_z63_sdk_platform();
    const FxNamedBinding *color = NULL;
    for (uint32_t i = 0u; i < platform->count; ++i) {
        const FxNamedBinding *binding = &platform->bindings[i];
        if (!strcmp(binding->name, "camera.photo.color")) color = binding;
    }
    assert(color && color->version == 1u && color->kind == FX_BIND_DEVICE &&
           color->abi == FX_CALL_DEVICE && color->capabilities == FX_SDK_BINDING);
    assert(color_resource(color, FX_RESOURCE_ATTACH, NULL, NULL) == FX_OK);
    FxServiceRequest q = {.operation = FX_S_PLATFORM, .arg = {FX_BIND_CALL, 1u, 0u, 0u}};
    FxServiceReply a = {0};
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_OK && a.bytes == 16u);
    uint32_t result[4];
    memcpy(result, a.data, sizeof(result));
    assert(result[0] == 1u && result[1] == 0u && result[2] == 2u && result[3] == 0u);
    assert(getter_calls == 4u);

    context = 1u;
    mode = 8u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_OK && a.bytes == 16u);
    memcpy(result, a.data, sizeof(result));
    assert(result[0] == 1u && result[1] == 8u && result[2] == UINT32_MAX && !result[3]);
    assert(getter_calls == 7u);

    /* Standard Picture Control and WB writes go through the stock setter. */
    context = 0u;
    picture_control = 1u;
    mode = 0u;
    auto_type = 2u;
    fx_test_z63_color_movie_state = 0u;
    q.arg[2] = 1u;
    q.bytes = 0u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_OK && a.bytes == 16u);
    memcpy(result, a.data, sizeof(result));
    assert(result[0] == 2u && result[1] == 0u && result[2] == 2u && result[3] == 0u);
    assert(color_writes == 1u);
    /* op 2 collides with legacy photo_presets COLOR_RESTORE: must not write WB. */
    q.arg[2] = 2u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_CAPABILITY && !a.bytes);
    assert(color_writes == 1u);
    q.arg[2] = 3u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_OK && a.bytes == 16u);
    memcpy(result, a.data, sizeof(result));
    assert(result[0] == 2u && result[2] == 0u);
    assert(color_writes == 2u);

    /* Former NEXT_NP3 now fails closed: 0x07000526 is a flash setting. */
    q.arg[2] = 4u;
    q.bytes = 4u;
    uint32_t mask = 1u;
    memcpy(q.data, &mask, sizeof(mask));
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_CAPABILITY);
    assert(color_writes == 2u);
    q.bytes = 0u;

    /* Recording and firmware changes keep the write path closed. */
    fx_test_z63_color_movie_state = 1u;
    q.arg[2] = 1u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_STATE);
    fx_test_z63_color_movie_state = 0u;
    bad_setter = 1;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_CAPABILITY);
    bad_setter = 0;
    color_write_result = 0u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_IO);
    color_write_result = 1u;
    ignore_color_write = 1;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_INTEGRITY);
    ignore_color_write = 0;
    atomic_store(&port_state.color_lock, 1u);
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_BUSY);
    atomic_store(&port_state.color_lock, 0u);

    q.arg[2] = 0u;
    q.bytes = 4u;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_ARGUMENT);
    q.bytes = 0u;
    bad_leaf = 1;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_INTEGRITY);
    bad_leaf = 0;
    ready = 0;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_STATE);
    ready = 1;
    aborted = 1;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_INTERRUPTED);
    aborted = 0;
    atomic_store(&port_state.settings, FX_Z63_SETTINGS_STOP);
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_INTERRUPTED);
    atomic_store(&port_state.settings, FX_Z63_SETTINGS_IDLE);
    unreadable = 1;
    assert(color_resource(color, FX_RESOURCE_CALL, &q, &a) == FX_STATE);
    unreadable = 0;
    assert(color_resource(color, FX_RESOURCE_DETACH, NULL, NULL) == FX_OK);
}

static FxResult named_open_result(FxPlatformOwner *owner, const char *name,
                                  uint32_t version, FxServiceReply *reply) {
    char copied[64] = {0};
    uint32_t n = 0u;
    while (n < 63u && name[n]) {
        copied[n] = name[n];
        ++n;
    }
    assert(n > 0u && !name[n]);
    return dispatch(owner, FX_BIND_OPEN, version, 0u, copied, sizeof(copied), reply);
}

static uint64_t named_open(FxPlatformOwner *owner, const char *name,
                           uint32_t version) {
    FxServiceReply reply;
    assert(named_open_result(owner, name, version, &reply) == FX_OK);
    return reply.value[0];
}

static int named_deny_feature(const z63_fenestra_adapter_t *adapter,
                              const char *feature) {
    (void)adapter;
    (void)feature;
    return 0;
}

static void test_named_service_bindings(void) {
    static FxPlatformOwner owner;
    FxServiceReply reply;
    memset(&port_state, 0, sizeof(port_state));
    atomic_store_explicit(&port_state.app_ready, 1u, memory_order_release);
    mounted = 1;
    aborted = 0;
    close_error = 0;
    named_gate_enabled = 1;
    assert(fx_platform_init(&owner, fx_z63_sdk_platform(), 9u, 1u,
                            FX_Z63_SDK_CAPS) == FX_OK);

    static const struct {
        const char *name;
        uint32_t version;
    } services[] = {
        {FX_Z63_TONE_BINDING, FX_Z63_TONE_VERSION},
        {FX_Z63_FILE_BINDING, FX_Z63_FILE_VERSION},
        {FX_Z63_LOG_CURVE_BINDING, FX_Z63_LOG_CURVE_VERSION},
        {FX_Z63_VIEW_ASSIST_BINDING, FX_Z63_VIEW_ASSIST_VERSION},
        {FX_Z63_VIDEO_COLOR_BINDING, FX_Z63_VIDEO_COLOR_VERSION},
        {FX_Z63_VIDEO_TONE_BINDING, FX_Z63_VIDEO_TONE_VERSION},
        {FX_Z63_VIDEO_PHOTO_LOG_BINDING, FX_Z63_VIDEO_PHOTO_LOG_VERSION},
        {FX_Z63_VIDEO_LOG_DISPLAY_BINDING, FX_Z63_VIDEO_LOG_DISPLAY_VERSION},
        {FX_Z63_CARD_CONFIG_BINDING, FX_Z63_CARD_CONFIG_VERSION},
        {FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION},
        {FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION},
        {FX_Z63_NRAW_BINDING, FX_Z63_NRAW_VERSION},
        {FX_Z63_PIXEL_SHIFT_BINDING, FX_Z63_PIXEL_SHIFT_VERSION},
        {FX_Z63_PHOTO_TOOLS_BINDING, FX_Z63_PHOTO_TOOLS_VERSION},
        {FX_Z63_PHOTO_ENHANCE_BINDING, FX_Z63_PHOTO_ENHANCE_VERSION},
    };
    for (size_t i = 0u; i < sizeof(services) / sizeof(services[0]); ++i) {
        const FxNamedBinding *binding = fx_platform_find(&owner, services[i].name);
        assert(binding && binding->kind == FX_BIND_DEVICE &&
               binding->abi == FX_CALL_DEVICE &&
               binding->version == services[i].version &&
               (binding->capabilities & FX_SDK_BINDING));
        assert(named_open_result(&owner, services[i].name,
                                 services[i].version + 1u, &reply) == FX_CAPABILITY);
    }
    assert(named_open_result(&owner, "z63.unknown", 1u, &reply) == FX_CAPABILITY);

    uint64_t token = named_open(&owner, FX_Z63_TONE_BINDING, FX_Z63_TONE_VERSION);
    uint32_t tone[2] = {FX_Z63_TONE_KEY_MONITOR_VOLUME, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_TONE_GET, tone,
                    sizeof(tone), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_TONE_GET, tone,
                    sizeof(tone) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_FILE_BINDING, FX_Z63_FILE_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_FILE_QUERY, 0, 0u, &reply) == FX_OK);
    FxFileRequest file;
    memset(&file, 0, sizeof(file));
    file.mode = FX_FILE_READ_ONLY;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_FILE_OPEN, &file,
                    sizeof(file) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_CAPABILITY);
    uint64_t shared_files = named_open(&owner, "card.files", 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_FILE_QUERY, 0, 0u, &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, shared_files, FX_FILE_QUERY, 0, 0u, &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, shared_files, FX_FILE_QUERY, 0, 0u, &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CLOSE, shared_files, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_LOG_CURVE_BINDING, FX_Z63_LOG_CURVE_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_LOG_CURVE_DETECT,
                    0, 0u, &reply) == FX_OK);
    assert(reply.value[0] == FX_Z63_LOG_CURVE_LOG3G10);
    const FxZ63LogCurveRequest log_request = {FX_Z63_LOG_CURVE_SLOG3, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_LOG_CURVE_APPLY,
                    &log_request, sizeof(log_request), &reply) == FX_OK);
    assert(named_log_apply_calls == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_LOG_CURVE_APPLY,
                    &log_request, sizeof(log_request) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_VIEW_ASSIST_BINDING,
                       FX_Z63_VIEW_ASSIST_VERSION);
    const FxZ63ViewAssistQuery va_query = {FX_Z63_VIEW_ASSIST_TABLE_MATRIX, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_VIEW_ASSIST_QUERY,
                    &va_query, sizeof(va_query), &reply) == FX_OK);
    assert(reply.value[0] == 1u && named_view_queries == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_VIEW_ASSIST_QUERY,
                    &va_query, sizeof(va_query) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_MENU_BINDING, FX_Z63_MENU_VERSION);
    const FxZ63MenuRegister menu_register = {Z63_FEATURE_CFGMENU, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_MENU_REGISTER,
                    &menu_register, sizeof(menu_register), &reply) == FX_OK);
    assert(reply.value[0] == 1u);
    const FxZ63MenuShow menu_show = {1u, 1u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_MENU_SHOW,
                    &menu_show, sizeof(menu_show), &reply) == FX_OK);
    assert(named_menu_show_calls == 1u);
    const FxZ63MenuDispatch menu_dispatch = {1u, 7u, 9u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_MENU_DISPATCH,
                    &menu_dispatch, sizeof(menu_dispatch), &reply) == FX_OK);
    assert(named_menu_dispatch_calls == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_MENU_SHOW,
                    &menu_show, sizeof(menu_show) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    const FxZ63MenuHandle menu_unregister = {1u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_MENU_UNREGISTER,
                    &menu_unregister, sizeof(menu_unregister), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION);
    FxZ63GateRequest gate_request = {Z63_FEATURE_CFGMENU, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_GATE_GET,
                    &gate_request, sizeof(gate_request), &reply) == FX_OK);
    assert(reply.value[0] == 1u);
    gate_request.value = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_GATE_SET,
                    &gate_request, sizeof(gate_request), &reply) == FX_OK);
    gate_request.value = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_GATE_SET,
                    &gate_request, sizeof(gate_request), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_GATE_SET,
                    &gate_request, sizeof(gate_request) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_NRAW_BINDING, FX_Z63_NRAW_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_NRAW_STATUS,
                    0, 0u, &reply) == FX_CAPABILITY);

    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_PIXEL_SHIFT_BINDING, FX_Z63_PIXEL_SHIFT_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PIXEL_SHIFT_STATUS,
                    0, 0u, &reply) == FX_OK);
    FxZ63PixelShiftStatus pixel_status;
    memcpy(&pixel_status, reply.data, sizeof(pixel_status));
    assert(reply.bytes == sizeof(pixel_status) && pixel_status.busy == 0u &&
           pixel_status.merge_state == FX_Z63_PIXEL_SHIFT_DONE &&
           pixel_status.progress_total == 8u &&
           pixel_status.completion_sequence == 4u &&
           pixel_status.scan_active == 1u && named_pixel_calls == 1u);
    FxZ63PixelShiftScanNext scan_next = {4u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PIXEL_SHIFT_SCAN_NEXT,
                    &scan_next, sizeof(scan_next), &reply) == FX_OK);
    scan_next.reserved = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PIXEL_SHIFT_SCAN_NEXT,
                    &scan_next, sizeof(scan_next), &reply) == FX_ARGUMENT);
    FxZ63PixelShiftSelection selection;
    memset(&selection, 0, sizeof(selection));
    selection.count = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PIXEL_SHIFT_SELECT,
                    &selection, sizeof(selection), &reply) == FX_OK);
    selection.reserved = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PIXEL_SHIFT_SELECT,
                    &selection, sizeof(selection), &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_PHOTO_TOOLS_BINDING, FX_Z63_PHOTO_TOOLS_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_STATUS,
                    0, 0u, &reply) == FX_OK);
    FxZ63PhotoToolsStatus tools_status;
    memcpy(&tools_status, reply.data, sizeof(tools_status));
    assert(reply.bytes == sizeof(tools_status) &&
           tools_status.flags == (FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE) &&
           tools_status.stock_area == FX_Z63_PHOTO_TOOLS_AREA_DX &&
           named_tools_status_calls == 1u);
    FxZ63PhotoToolsRequest tools_request = {FX_Z63_PHOTO_TOOLS_AREA_16_9, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_WRITE_AREA,
                    &tools_request, sizeof(tools_request), &reply) == FX_OK);
    assert(named_tools_area_calls == 1u && named_tools_area == FX_Z63_PHOTO_TOOLS_AREA_16_9);
    tools_request.value = FX_Z63_PHOTO_TOOLS_SDR_HEIF;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_WRITE_TONE,
                    &tools_request, sizeof(tools_request), &reply) == FX_OK);
    assert(named_tools_tone_calls == 1u && named_tools_sdr == FX_Z63_PHOTO_TOOLS_SDR_HEIF);
    FxZ63PhotoToolsReport tools_report = {FX_Z63_PT_R_RAW_UNCROPPED,
                                          FX_Z63_PHOTO_TOOLS_AREA_DX, 0u, 0u, 0u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_REPORT,
                    &tools_report, sizeof(tools_report), &reply) == FX_OK);
    assert(named_tools_report_calls == 1u &&
           named_tools_report.flags == FX_Z63_PT_R_RAW_UNCROPPED);
    FxZ63PhotoToolsRouteB tools_routeb = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,
                    &tools_routeb, sizeof(tools_routeb), &reply) == FX_OK);
    assert(named_tools_routeb_calls == 1u && named_tools_routeb.selector == 0u);
    FxZ63PhotoToolsXmpChunk tools_chunk;
    memset(&tools_chunk, 0, sizeof(tools_chunk));
    tools_chunk.total = 8u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP,
                    &tools_chunk, offsetof(FxZ63PhotoToolsXmpChunk, data) + 8u, &reply) == FX_OK);
    assert(named_tools_xmp_calls == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_XMP_COMMIT,
                    &tools_chunk, offsetof(FxZ63PhotoToolsXmpChunk, data), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_RESTORE,
                    0, 0u, &reply) == FX_OK);
    assert(named_tools_restore_calls == 1u);
    /* Argument checks: wrong sizes, reserved bytes and out-of-range values. */
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_WRITE_AREA,
                    &tools_request, sizeof(tools_request) - 1u, &reply) == FX_ARGUMENT);
    tools_request.reserved = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_WRITE_AREA,
                    &tools_request, sizeof(tools_request), &reply) == FX_ARGUMENT);
    tools_request.reserved = 0u;
    tools_request.value = FX_Z63_PHOTO_TOOLS_SDR_HEIF + 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_WRITE_TONE,
                    &tools_request, sizeof(tools_request), &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_TOOLS_REPORT,
                    &tools_report, sizeof(tools_report) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);


    token = named_open(&owner, FX_Z63_PHOTO_ENHANCE_BINDING,
                       FX_Z63_PHOTO_ENHANCE_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_STATUS,
                    0, 0u, &reply) == FX_OK);
    FxZ63PhotoEnhanceStatus enhance_status;
    memcpy(&enhance_status, reply.data, sizeof(enhance_status));
    assert(reply.bytes == sizeof(enhance_status) &&
           enhance_status.flags == (FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED |
                                    FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE) &&
           enhance_status.smoothing_stock == 0u &&
           enhance_status.lenr_stock == 1u &&
           named_enhance_status_calls == 1u);
    FxZ63PhotoEnhanceRequest enhance_request = {1u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING,
                    &enhance_request, sizeof(enhance_request), &reply) == FX_OK);
    assert(named_enhance_write_calls == 1u && named_enhance_write == 1u);
    FxZ63PhotoEnhanceReport enhance_report = {1u, 2u, 1u, 43u, 352u, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_REPORT,
                    &enhance_report, sizeof(enhance_report), &reply) == FX_OK);
    assert(named_enhance_report_calls == 1u &&
           named_enhance_report_active == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_CLEAR,
                    0, 0u, &reply) == FX_OK);
    assert(named_enhance_clear_calls == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING,
                    &enhance_request, sizeof(enhance_request) - 1u, &reply) == FX_ARGUMENT);
    enhance_request.reserved = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING,
                    &enhance_request, sizeof(enhance_request), &reply) == FX_ARGUMENT);
    enhance_request.reserved = 0u;
    enhance_request.level = 2u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING,
                    &enhance_request, sizeof(enhance_request), &reply) == FX_ARGUMENT);
    uint8_t enhance_config[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES] = {0};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_CONFIG_READ,
                    0, 0u, &reply) == FX_OK &&
           reply.bytes == FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE,
                    enhance_config, sizeof(enhance_config), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);


    atomic_store_explicit(&port_state.fenestra_gate_enforced, 1u, memory_order_release);
    port_state.fenestra_allowed_fn = named_deny_feature;
    static const char *const guarded[] = {
        FX_Z63_LOG_CURVE_BINDING, FX_Z63_VIEW_ASSIST_BINDING,
        FX_Z63_MENU_BINDING, FX_Z63_GATE_BINDING,
        FX_Z63_NRAW_BINDING,
        FX_Z63_PIXEL_SHIFT_BINDING, FX_Z63_PHOTO_TOOLS_BINDING,
        FX_Z63_PHOTO_ENHANCE_BINDING,
    };
    for (size_t i = 0u; i < sizeof(guarded) / sizeof(guarded[0]); ++i)
        assert(named_open_result(&owner, guarded[i], 1u, &reply) == FX_CAPABILITY);
    /* Main switch on, every feature off: a plugin can still turn its own
     * switch back on. */
    atomic_store_explicit(&port_state.fenestra_master_on, 1u, memory_order_release);
    port_state.fenestra_adapter.gate.master_on = 1;
    port_state.fenestra_adapter.gate.armed_mask = 0u;
    token = named_open(&owner, FX_Z63_GATE_BINDING, FX_Z63_GATE_VERSION);
    gate_request.value = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_GATE_SET,
                    &gate_request, sizeof(gate_request), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);
    port_state.fenestra_adapter.gate.master_on = 0;
    atomic_store_explicit(&port_state.fenestra_master_on, 0u, memory_order_release);
    atomic_store_explicit(&port_state.fenestra_gate_enforced, 0u, memory_order_release);
    port_state.fenestra_allowed_fn = 0;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    /* FAT32 SFN aliases are accepted when the stock directory record carries
     * no UTF-16 LFN; exFAT long names still arrive separately. */
    char sfn_name[32] = {0};
    memcpy(sfn_name, "debugb~1.wlm", 13u);
    assert(fx_service_name(sfn_name, 32u, 1));
    memset(sfn_name, 0, sizeof(sfn_name));
    memcpy(sfn_name, "debugb~1", 9u);
    assert(fx_service_name(sfn_name, 32u, 0));
    assert(!fx_service_name("..", 3u, 1));
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    package_bytes = (uint32_t)fread(package, 1u, sizeof(package), file);
    assert(package_bytes && package_bytes < sizeof(package) && !ferror(file));
    assert(fclose(file) == 0);
    uint32_t count = UINT32_MAX;
    assert(fx_z63_catalog_scan(&count) == FX_TIMEOUT && count == 0u && opens == 0u);
    mounted = 1;
    aborted = 1;
    assert(fx_z63_catalog_scan(&count) == FX_INTERRUPTED && opens == 0u);
    aborted = 0;
    assert(fx_z63_catalog_scan(&count) == FX_OK && count == 1u);
    /* V4 preflights the extensible header (up to 256 bytes); the worker
     * verifies the full package digest in one pass when loading it. */
    assert(opens == 1u && closes == 1u && dir_closes == 1u &&
           offset == FX_MODULE_HEADER_MAX);
    conflict = 1;
    assert(fx_z63_catalog_scan(&count) == FX_OK && count == 0u);
    /* Single-pass directory enum sees .disabled before opening any file. */
    assert(opens == 1u && closes == 1u && dir_closes == 2u);
    conflict = 0;
    close_error = 1;
    assert(fx_z63_catalog_scan(&count) == FX_CLOSE && count == 0u);
    assert(opens == 2u && closes == 2u && dir_closes == 3u &&
           offset == FX_MODULE_HEADER_MAX);
    test_sdk();
    test_card_write();
    test_video();
    test_video_nraw();
    test_stage();
    test_raw_quality();
    test_photo_color();
    test_named_service_bindings();
    return 0;
}
