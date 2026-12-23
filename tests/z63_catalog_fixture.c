#define _CRT_SECURE_NO_WARNINGS
#include "catalog.h"
#include "module_stage.h"
#include "port.h"
#include "sdk.h"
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
#include "sdk_services/z63_nlog_nr.h"
#include "sdk_services/z63_raw_precapture.h"
#include "sdk_services/z63_pixel_shift.h"
#include "sdk_services/z63_photo_tools.h"
#include "sdk_services/z63_photo_enhance.h"
#include "sdk_services/z63_opengate.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FxResult fx_z63_record_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                const FxServiceRequest *q, FxServiceReply *a) {
    (void)op; (void)owner; (void)token; (void)cookie; (void)q; (void)a;
    return FX_CAPABILITY;
}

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
/* No opengate.c in this fixture: the ProRes rate row keeps its stock values. */
int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num, uint64_t *den)
{
    (void)row; (void)num; (void)den;
    return 0;
}
/* The stock ProRes geometry table is the only opengate.c part the service
 * reads; the plan latch stays off so STATUS reports no latched plan. */
int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height) {
    if (file_type == FX_Z63_OG_FILE_PRORES_422 && kind == FX_Z63_OG_KIND_6K) {
        *stock_width = 5376u; *stock_height = 3024u; *open_height = 3584u;
        return 1;
    }
    if (file_type == FX_Z63_OG_FILE_PRORES_422 && kind == FX_Z63_OG_KIND_4K) {
        *stock_width = 3840u; *stock_height = 2160u; *open_height = 2560u;
        return 1;
    }
    if (file_type == FX_Z63_OG_FILE_PRORES_RAW && kind == FX_Z63_OG_KIND_6K) {
        *stock_width = 6060u; *stock_height = 3410u; *open_height = 4040u;
        return 1;
    }
    if (file_type == FX_Z63_OG_FILE_PRORES_RAW && kind == FX_Z63_OG_KIND_4K) {
        *stock_width = 4040u; *stock_height = 2276u; *open_height = 2692u;
        return 1;
    }
    return 0;
}
uint32_t fx_z63_opengate_plan_kind(void) { return 0u; }
uint32_t fx_z63_opengate_latched_file_type(void) { return 0u; }
uint32_t fx_z63_opengate_policy_revision(FxZ63PortState *port) { (void)port; return 0u; }
FxResult fx_z63_opengate_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                  uint64_t *cookie, const FxServiceRequest *q,
                                  FxServiceReply *a) {
    (void)owner; (void)token; (void)cookie; (void)q; (void)a;
    return (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) ? FX_OK : FX_CAPABILITY;
}
int fx_z63_port_admits_modules(void) { return mounted && !aborted; }
int fx_z63_data_service_guard_active(void) { return 1; }
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *done, void *arg) {
    (void)fd; (void)data; (void)bytes; (void)done; (void)arg;
    return UINT32_C(0x80000001);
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
        FX_Z63_RECORD_ARMED, FX_Z63_RECORD_ACTIVE, FX_Z63_RECORD_STOPPING, FX_Z63_RECORD_FAULT,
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
static uint32_t named_prores_apply_calls, named_prores_restore_calls;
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

int z63_svc_file_path_allowed(const char *name, uint32_t name_bytes) {
    return name && name_bytes && name[0] && strstr(name, "..") == 0;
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

static uint64_t named_prores_token;

int fx_z63_prores_bridge_read(FxZ63PortState *port, uint32_t *value,
                              uint32_t *readable, uint32_t *writable,
                              uint32_t movie) {
    (void)port;
    (void)movie;
    if (value) *value = 0u;
    if (readable) *readable = 0u;
    if (writable) *writable = 0u;
    return 0;
}

void fx_z63_prores_service_locked(FxZ63PortState *port) { (void)port; }

FxResult fx_z63_prores_resource(uint32_t resource_op, FxPlatformOwner *owner,
                                uint64_t token, uint64_t *cookie,
                                const FxServiceRequest *q, FxServiceReply *a) {
    assert(owner != 0 && cookie != 0);
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (*cookie || named_prores_token)
            return FX_BUSY;
        named_prores_token = token;
        *cookie = token;
        return FX_OK;
    }
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC) {
        if (*cookie != token || token != named_prores_token)
            return FX_STALE;
        if (port_state.prores_captured || port_state.prores_pending)
            named_prores_restore_calls++;
        port_state.prores_captured = 0u;
        port_state.prores_pending = 0u;
        named_prores_token = 0u;
        if (resource_op == FX_RESOURCE_DETACH)
            *cookie = 0u;
        return FX_OK;
    }
    if (resource_op != FX_RESOURCE_CALL || !q || !a || token != named_prores_token)
        return FX_ARGUMENT;
    if (q->arg[2] == FX_Z63_PRO_RES_APPLY) {
        FxZ63ProResApply request;
        if (q->bytes != (uint32_t)sizeof(request))
            return FX_ARGUMENT;
        memcpy(&request, q->data, sizeof(request));
        assert(request.grade == FX_Z63_PRO_RES_GRADE_HQ);
        named_prores_apply_calls++;
        port_state.prores_captured = 1u;
        a->value[0] = request.expected_revision + 1u;
        return FX_OK;
    }
    if (q->arg[2] == FX_Z63_PRO_RES_RESTORE) {
        FxZ63ProResRestore request;
        if (q->bytes != (uint32_t)sizeof(request))
            return FX_ARGUMENT;
        memcpy(&request, q->data, sizeof(request));
        named_prores_restore_calls++;
        port_state.prores_captured = 0u;
        port_state.prores_pending = 0u;
        a->value[0] = request.expected_revision + 1u;
        return FX_OK;
    }
    if (q->arg[2] == FX_Z63_PRO_RES_STATUS) {
        FxZ63ProResStatus status;
        if (q->bytes)
            return FX_ARGUMENT;
        memset(&status, 0, sizeof(status));
        status.revision = 1u;
        status.bound = 1u;
        status.active = 1u;
        status.writer_slot = FX_Z63_PRO_RES_SLOT_STOCK;
        status.writer_ready = 1u;
        memcpy(a->data, &status, sizeof(status));
        a->bytes = sizeof(status);
        return FX_OK;
    }
    if (q->arg[2] == FX_Z63_PRO_RES_POLICY) {
        return q->bytes == (uint32_t)sizeof(FxZ63ProResPolicySet)
                   ? FX_OK : FX_ARGUMENT;
    }
    return FX_ARGUMENT;
}

static uint32_t named_nlog_configure_calls, named_nlog_take_calls;
static FxZ63NlogNrPlan named_nlog_plan;

FxResult z63_svc_nlog_nr_configure(FxZ63PortState *port,
                                   const FxZ63NlogNrPlan *plan) {
    assert(port == &port_state && plan);
    named_nlog_plan = *plan;
    named_nlog_configure_calls++;
    return plan->active == 1u ? FX_OK : FX_ARGUMENT;
}

FxResult z63_svc_nlog_nr_take_request(FxZ63PortState *port, uint32_t *level) {
    assert(port == &port_state && level);
    named_nlog_take_calls++;
    return FX_EMPTY;
}

FxResult z63_svc_raw_precapture_status(FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status) {
    assert(port == &port_state && status);
    memset(status, 0, sizeof(*status));
    status->allowed = 1u;
    status->release = 6u;
    status->quality = 0u;
    status->compression = 4u;
    status->frame_mode = FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG;
    status->hsfc = 0u;
    status->ring_used = 2u;
    status->ring_rejected = 1u;
    status->admitted = 9u;
    status->kept = 8u;
    status->published = 7u;
    status->refused = 3u;
    status->last_refused = 5u;
    return FX_OK;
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

static uint32_t named_og_select_calls, named_og_file_type, named_og_kind, named_og_rate;
static uint32_t named_og_clear_calls, named_og_status_calls, named_og_allow_value = 1u;
static uint32_t named_og_height;
static uint64_t named_og_bps;
static FxResult named_og_select_result = FX_OK;

int z63_svc_opengate_file_allowed(FxZ63PortState *port, uint32_t file_type,
                                  uint32_t kind, uint32_t rate) {
    assert(port == &port_state);
    named_og_file_type = file_type; named_og_kind = kind; named_og_rate = rate;
    return (int)named_og_allow_value;
}

uint64_t z63_svc_opengate_prores_row_bps(FxZ63PortState *port, uint32_t file_type,
                                         uint32_t kind, uint64_t stock_bps) {
    assert(port == &port_state);
    named_og_file_type = file_type; named_og_kind = kind; named_og_bps = stock_bps;
    return stock_bps * 2u;
}

uint32_t z63_svc_opengate_record_height(FxZ63PortState *port, uint32_t file_type,
                                        uint32_t kind) {
    assert(port == &port_state);
    named_og_file_type = file_type; named_og_kind = kind;
    return named_og_height;
}

FxResult z63_svc_opengate_select(FxZ63PortState *port, uint32_t file_type,
                                 uint32_t kind, uint32_t rate) {
    assert(port == &port_state);
    named_og_select_calls++;
    named_og_file_type = file_type; named_og_kind = kind; named_og_rate = rate;
    return named_og_select_result;
}

FxResult z63_svc_opengate_clear(FxZ63PortState *port) {
    assert(port == &port_state);
    named_og_clear_calls++;
    return FX_OK;
}

FxResult z63_svc_opengate_status(FxZ63PortState *port, uint32_t file_type,
                                 FxZ63OpenGateStatus *status) {
    assert(port == &port_state && status);
    named_og_status_calls++;
    status->file_type = file_type;
    status->allowed = named_og_allow_value;
    status->kind = named_og_kind;
    status->rate = named_og_rate;
    status->plan_kind = 0u;
    status->latched_file_type = 0u;
    status->reserved = 0u;
    status->revision = 0u;
    return FX_OK;
}

static uint32_t named_raw_snapshot_calls, named_raw_configure_calls;
static uint32_t named_raw_clear_calls;

FxResult z63_svc_raw_precapture_snapshot(FxZ63PortState *port,
                                         FxZ63RawPrecaptureInputs *inputs) {
    assert(port == &port_state && inputs);
    memset(inputs, 0, sizeof(*inputs));
    inputs->control_on = 1u;
    inputs->hdr_mode = 1u;
    inputs->release = 6u;
    inputs->compression = 4u;
    named_raw_snapshot_calls++;
    return FX_OK;
}

FxResult z63_svc_raw_precapture_configure(FxZ63PortState *port,
                                          const FxZ63RawPrecapturePlan *plan) {
    assert(port == &port_state && plan && plan->valid == 1u);
    named_raw_configure_calls++;
    return FX_OK;
}

FxResult z63_svc_raw_precapture_clear(FxZ63PortState *port) {
    assert(port == &port_state);
    named_raw_clear_calls++;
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
    assert(info.operations == ((1u << FX_FILE_OPEN) | (1u << FX_FILE_READ) |
                               (1u << FX_FILE_CLOSE) | (1u << FX_FILE_QUERY) |
                               (1u << FX_FILE_DIRECTORY_OPEN) |
                               (1u << FX_FILE_DIRECTORY_NEXT) |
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
        {FX_Z63_PRO_RES_BINDING, FX_Z63_PRO_RES_VERSION},
        {FX_Z63_NRAW_BINDING, FX_Z63_NRAW_VERSION},
        {FX_Z63_NLOG_NR_BINDING, FX_Z63_NLOG_NR_VERSION},
        {FX_Z63_RAW_PRECAPTURE_BINDING, FX_Z63_RAW_PRECAPTURE_VERSION},
        {FX_Z63_PIXEL_SHIFT_BINDING, FX_Z63_PIXEL_SHIFT_VERSION},
        {FX_Z63_PHOTO_TOOLS_BINDING, FX_Z63_PHOTO_TOOLS_VERSION},
        {FX_Z63_PHOTO_ENHANCE_BINDING, FX_Z63_PHOTO_ENHANCE_VERSION},
        {FX_Z63_OPENGATE_BINDING, FX_Z63_OPENGATE_VERSION},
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

    token = named_open(&owner, FX_Z63_NLOG_NR_BINDING, FX_Z63_NLOG_NR_VERSION);
    FxZ63NlogNrPlan nlog_plan;
    memset(&nlog_plan, 0, sizeof(nlog_plan));
    nlog_plan.active = 1u;
    nlog_plan.r115_stock_result = 2u;
    nlog_plan.r115_key0 = 0x6000f3eu;
    nlog_plan.r115_key1 = 0x6000f3du;
    nlog_plan.frame_tone = 2u;
    nlog_plan.file_type_key = 0x6000f06u;
    nlog_plan.file_type0 = 3u;
    nlog_plan.file_type1 = 4u;
    nlog_plan.level_key = 0x40000301u;
    nlog_plan.level_count = 4u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_NLOG_NR_CONFIGURE,
                    &nlog_plan, sizeof(nlog_plan), &reply) == FX_OK);
    assert(named_nlog_configure_calls == 1u &&
           named_nlog_plan.active == 1u &&
           named_nlog_plan.level_count == 4u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_NLOG_NR_TAKE_REQUEST,
                    0, 0u, &reply) == FX_EMPTY);
    assert(named_nlog_take_calls == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_NLOG_NR_CONFIGURE,
                    &nlog_plan, sizeof(nlog_plan) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_RAW_PRECAPTURE_BINDING,
                       FX_Z63_RAW_PRECAPTURE_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_RAW_PRECAPTURE_SNAPSHOT,
                    0, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63RawPrecaptureInputs));
    FxZ63RawPrecaptureInputs pc_inputs;
    memcpy(&pc_inputs, reply.data, sizeof(pc_inputs));
    assert(pc_inputs.control_on == 1u && pc_inputs.release == 6u &&
           named_raw_snapshot_calls == 1u);
    FxZ63RawPrecapturePlan raw_plan;
    memset(&raw_plan, 0, sizeof(raw_plan));
    raw_plan.valid = 1u;
    raw_plan.control_on = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_RAW_PRECAPTURE_CONFIGURE,
                    &raw_plan, sizeof(raw_plan), &reply) == FX_OK);
    assert(named_raw_configure_calls == 1u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_RAW_PRECAPTURE_STATUS,
                    0, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63RawPrecaptureStatus));
    FxZ63RawPrecaptureStatus pc_status;
    memcpy(&pc_status, reply.data, sizeof(pc_status));
    assert(pc_status.allowed == 1u && pc_status.release == 6u &&
           pc_status.ring_used == 2u && pc_status.admitted == 9u);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_RAW_PRECAPTURE_STATUS,
                    &pc_status, 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);
    assert(named_raw_clear_calls == 1u);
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

    token = named_open(&owner, FX_Z63_PRO_RES_BINDING, FX_Z63_PRO_RES_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_STATUS,
                    0, 0u, &reply) == FX_OK);
    assert(reply.bytes == (uint32_t)sizeof(FxZ63ProResStatus));
    FxZ63ProResPolicySet prores_policy;
    memset(&prores_policy, 0, sizeof(prores_policy));
    prores_policy.expected_revision = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_POLICY,
                    &prores_policy, sizeof(prores_policy), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_POLICY,
                    &prores_policy, sizeof(prores_policy) - 1u, &reply) == FX_ARGUMENT);
    const FxZ63ProResApply prores_apply = {
        1u, FX_Z63_PRO_RES_GRADE_HQ, FX_Z63_PRO_RES_APPLY_WRITER_RESTORE, 2u, 0u,
    };
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_APPLY,
                    &prores_apply, sizeof(prores_apply), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_APPLY,
                    &prores_apply, sizeof(prores_apply) - 1u, &reply) == FX_ARGUMENT);
    const FxZ63ProResRestore prores_restore = {
        2u, FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE |
            FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
            FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
            FX_Z63_PRO_RES_RESTORE_RESET_GRADE, 2u, 0u,
    };
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_RESTORE,
                    &prores_restore, sizeof(prores_restore), &reply) == FX_OK);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_PRO_RES_RESTORE,
                    &prores_restore, sizeof(prores_restore) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);
    assert(named_prores_apply_calls == 1u && named_prores_restore_calls == 1u);

    token = named_open(&owner, FX_Z63_NRAW_BINDING, FX_Z63_NRAW_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_NRAW_STATUS,
                    0, 0u, &reply) == FX_CAPABILITY);

    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0, 0u, &reply) == FX_OK);

    token = named_open(&owner, FX_Z63_RAW_PRECAPTURE_BINDING,
                       FX_Z63_RAW_PRECAPTURE_VERSION);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_RAW_PRECAPTURE_STATUS,
                    0, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63RawPrecaptureStatus));
    FxZ63RawPrecaptureStatus raw_status;
    memcpy(&raw_status, reply.data, sizeof(raw_status));
    assert(raw_status.allowed == 1u && raw_status.release == 6u &&
           raw_status.frame_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG &&
           raw_status.ring_used == 2u && raw_status.published == 7u &&
           raw_status.last_refused == 5u);
    uint32_t extra = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_RAW_PRECAPTURE_STATUS,
                    &extra, sizeof(extra), &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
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


    /* z63.opengate: fixed 16-byte requests, numeric-only replies, reserved
     * words refused, unknown ops refused, and the binding itself refused
     * while the default-off nraw_opengate switch is off. */
    token = named_open(&owner, FX_Z63_OPENGATE_BINDING, FX_Z63_OPENGATE_VERSION);
    FxZ63OpenGateSelect og_request = {FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K,
                                      FX_Z63_OG_RATE_25, 0u};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_STATUS,
                    &og_request, sizeof(og_request), &reply) == FX_OK);
    FxZ63OpenGateStatus og_status;
    memcpy(&og_status, reply.data, sizeof(og_status));
    assert(reply.bytes == sizeof(og_status) && named_og_status_calls == 1u &&
           og_status.file_type == FX_Z63_OG_FILE_NRAW && og_status.allowed == 1u &&
           og_status.kind == 0u && og_status.rate == 0u);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_FILE_ALLOWED,
                    &og_request, sizeof(og_request), &reply) == FX_OK);
    assert(reply.value[0] == 1u && named_og_file_type == FX_Z63_OG_FILE_NRAW &&
           named_og_kind == FX_Z63_OG_KIND_6K && named_og_rate == FX_Z63_OG_RATE_25);
    named_og_allow_value = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_FILE_ALLOWED,
                    &og_request, sizeof(og_request), &reply) == FX_OK);
    assert(reply.value[0] == 0u);
    named_og_allow_value = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_SELECT,
                    &og_request, sizeof(og_request), &reply) == FX_OK);
    assert(named_og_select_calls == 1u && named_og_kind == FX_Z63_OG_KIND_6K);
    named_og_select_result = FX_BUSY;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_SELECT,
                    &og_request, sizeof(og_request), &reply) == FX_BUSY);
    named_og_select_result = FX_OK;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_CLEAR,
                    0, 0u, &reply) == FX_OK && named_og_clear_calls == 1u);
    FxZ63OpenGateHeight og_height = {FX_Z63_OG_FILE_PRORES_422, FX_Z63_OG_KIND_6K, 0u, 0u};
    named_og_height = 3584u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_RECORD_HEIGHT,
                    &og_height, sizeof(og_height), &reply) == FX_OK);
    assert(reply.value[0] == 3584u && named_og_file_type == FX_Z63_OG_FILE_PRORES_422);
    FxZ63OpenGateRowBps og_row = {FX_Z63_OG_FILE_PRORES_422, FX_Z63_OG_KIND_6K,
                                  {0x12345678u, 0x9u}};
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_PRORES_ROW_BPS,
                    &og_row, sizeof(og_row), &reply) == FX_OK);
    assert(named_og_bps == (UINT64_C(0x9) << 32 | 0x12345678u) &&
           reply.value[0] == named_og_bps * 2u);
    /* Wrong size, reserved word, unknown op: refused before the service. */
    uint32_t calls_before = named_og_select_calls;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_SELECT,
                    &og_request, sizeof(og_request) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_SELECT,
                    &og_request, sizeof(og_request) + 1u, &reply) == FX_ARGUMENT);
    og_request.reserved = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_SELECT,
                    &og_request, sizeof(og_request), &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_STATUS,
                    &og_request, sizeof(og_request), &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_FILE_ALLOWED,
                    &og_request, sizeof(og_request), &reply) == FX_ARGUMENT);
    og_request.reserved = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_CLEAR,
                    &og_request, 4u, &reply) == FX_ARGUMENT);
    og_height.reserved = 1u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_RECORD_HEIGHT,
                    &og_height, sizeof(og_height), &reply) == FX_ARGUMENT);
    og_height.reserved = 0u;
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_RECORD_HEIGHT,
                    &og_height, sizeof(og_height) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, FX_Z63_OPENGATE_PRORES_ROW_BPS,
                    &og_row, sizeof(og_row) - 1u, &reply) == FX_ARGUMENT);
    assert(dispatch(&owner, FX_BIND_CALL, token, 99u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(named_og_select_calls == calls_before);
    /* Wrong version: the binding refuses before any op. */
    assert(named_open_result(&owner, FX_Z63_OPENGATE_BINDING,
                             FX_Z63_OPENGATE_VERSION + 1u, &reply) == FX_CAPABILITY);
    assert(dispatch(&owner, FX_BIND_CLOSE, token, 0u, 0u, 0u, &reply) == FX_OK);

    atomic_store_explicit(&port_state.fenestra_gate_enforced, 1u, memory_order_release);
    port_state.fenestra_allowed_fn = named_deny_feature;
    static const char *const guarded[] = {
        FX_Z63_LOG_CURVE_BINDING, FX_Z63_VIEW_ASSIST_BINDING,
        FX_Z63_MENU_BINDING, FX_Z63_GATE_BINDING,
        FX_Z63_PRO_RES_BINDING, FX_Z63_NRAW_BINDING,
        FX_Z63_NLOG_NR_BINDING, FX_Z63_RAW_PRECAPTURE_BINDING,
        FX_Z63_PIXEL_SHIFT_BINDING, FX_Z63_PHOTO_TOOLS_BINDING,
        FX_Z63_PHOTO_ENHANCE_BINDING, FX_Z63_OPENGATE_BINDING,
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
    test_video();
    test_video_nraw();
    test_stage();
    test_raw_quality();
    test_photo_color();
    test_named_service_bindings();
    return 0;
}
