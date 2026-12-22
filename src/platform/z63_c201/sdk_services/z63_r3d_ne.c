#include "z63_r3d_ne.h"
#include "z63_menu_declare.h"

#include "../fenestra_gate.h"
#include "../item51.h"
#include "../port.h"
#include "../r3d_ne.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_set(uint32_t, uint32_t);
extern void fx_z63_r3d_ne_record_result(uint32_t result) __attribute__((weak));

static _Atomic uint32_t s_r3d_revision;

static void r3d_copy(void *dst, const void *src, size_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < bytes; ++i) d[i] = s[i];
}

static void r3d_record(uint32_t result)
{
    if (fx_z63_r3d_ne_record_result)
        fx_z63_r3d_ne_record_result(result);
}

static FxResult r3d_reply(FxZ63PortState *port, FxServiceReply *reply)
{
    if (!port || !reply)
        return FX_ARGUMENT;
    uint32_t type = 0u;
    if (fx_z63_video_native_get(FX_Z63_R3D_NE_FILE_TYPE_KEY, &type) != 1u)
        return FX_IO;
    int state = fx_z63_r3d_ne_state();
    FxZ63R3dNeStatus status = {
        .revision = atomic_load_explicit(&s_r3d_revision, memory_order_acquire),
        .state = (uint32_t)state,
        .enabled = type == FX_Z63_R3D_NE_FILE_TYPE_NEV ? 1u : 0u,
        .mode_id = state == FX_Z63_R3D_ARMED ? FX_Z63_R3D_NE_FILE_TYPE_NEV : type,
        .last_result = atomic_load_explicit(&port->r3d_last_result, memory_order_acquire),
        .flags = (uint32_t)(fx_z63_item51_record_busy() ? FX_Z63_R3D_NE_FLAG_BUSY : 0u) |
                 (port->app_ready ? FX_Z63_R3D_NE_FLAG_READY : 0u),
    };
    r3d_copy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

static int r3d_save_selector(FxZ63PortState *port)
{
    if (atomic_load_explicit(&port->r3d_saved_valid, memory_order_acquire))
        return 0;
    uint32_t type = 0u;
    if (fx_z63_video_native_get(FX_Z63_R3D_NE_FILE_TYPE_KEY, &type) != 1u)
        return -1;
    if (type > FX_Z63_R3D_NE_FILE_TYPE_NRAW)
        type = FX_Z63_R3D_NE_FILE_TYPE_NRAW;
    atomic_store_explicit(&port->r3d_saved_type, type, memory_order_release);
    atomic_store_explicit(&port->r3d_saved_valid, 1u, memory_order_release);
    return 0;
}

static FxResult r3d_enable(FxZ63PortState *port)
{
    if (fx_z63_item51_record_busy())
        return FX_BUSY;
    if (r3d_save_selector(port) != 0) {
        r3d_record(FX_STATE);
        return FX_STATE;
    }
    z63_mem_io_t io;
    if (!fx_z63_r3d_ne_io(&io)) {
        r3d_record(FX_CAPABILITY);
        return FX_CAPABILITY;
    }
    int before = fx_z63_r3d_ne_detect(&io);
    int installed = 0;
    if (before == FX_Z63_R3D_STOCK) {
        if (fx_z63_r3d_ne_apply(&io, 1) != 0 ||
            fx_z63_r3d_ne_detect(&io) != FX_Z63_R3D_ARMED) {
            r3d_record(FX_IO);
            return FX_IO;
        }
        installed = 1;
    } else if (before != FX_Z63_R3D_ARMED) {
        r3d_record(FX_CAPABILITY);
        return FX_CAPABILITY;
    }

    uint32_t original = 0u;
    if (fx_z63_video_native_get(FX_Z63_R3D_NE_FILE_TYPE_KEY, &original) != 1u) {
        if (installed)
            (void)fx_z63_r3d_ne_apply(&io, 0);
        r3d_record(FX_IO);
        return FX_IO;
    }
    uint32_t observed = 0u;
    if (fx_z63_video_native_set(FX_Z63_R3D_NE_FILE_TYPE_KEY,
                                FX_Z63_R3D_NE_FILE_TYPE_NEV) != 1u ||
        fx_z63_video_native_get(FX_Z63_R3D_NE_FILE_TYPE_KEY, &observed) != 1u ||
        observed != FX_Z63_R3D_NE_FILE_TYPE_NEV) {
        (void)fx_z63_video_native_set(FX_Z63_R3D_NE_FILE_TYPE_KEY, original);
        if (installed)
            (void)fx_z63_r3d_ne_apply(&io, 0);
        r3d_record(FX_IO);
        return FX_IO;
    }

    atomic_store_explicit(&port->r3d_written, 1u, memory_order_release);
    atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
    atomic_store_explicit(&port->r3d_state, FX_Z63_R3D_ARMED, memory_order_release);
    atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
    (void)atomic_fetch_add_explicit(&s_r3d_revision, 1u, memory_order_acq_rel);
    r3d_record(FX_OK);
    return FX_OK;
}

static FxResult r3d_clear(FxZ63PortState *port)
{
    int rc = fx_z63_fenestra_gate_r3d_restore(port);
    if (rc == Z63_GATE_ERR_STATE)
        return FX_BUSY;
    if (rc != Z63_GATE_OK)
        return FX_IO;
    atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
    (void)atomic_fetch_add_explicit(&s_r3d_revision, 1u, memory_order_acq_rel);
    r3d_record(FX_OK);
    return FX_OK;
}

static FxResult r3d_menu_apply_hook(FxZ63PortState *port, uint32_t value)
{
    (void)port;
    if (!value)
        return FX_OK;
    uint32_t before = 0u, after = 0u;
    if (fx_z63_video_native_get(FX_Z63_R3D_NE_FILE_TYPE_KEY, &before) != 1u)
        return FX_IO;
    if (fx_z63_video_native_set(FX_Z63_R3D_NE_FILE_TYPE_KEY,
                                FX_Z63_R3D_NE_FILE_TYPE_NEV) != 1u ||
        fx_z63_video_native_get(FX_Z63_R3D_NE_FILE_TYPE_KEY, &after) != 1u ||
        after != FX_Z63_R3D_NE_FILE_TYPE_NEV) {
        (void)fx_z63_video_native_set(FX_Z63_R3D_NE_FILE_TYPE_KEY, before);
        return FX_IO;
    }
    return FX_OK;
}

static const FxZ63Menu2PlaceHook k_r3d_menu_hook = {
    .apply = r3d_menu_apply_hook,
};

FxResult z63_svc_r3d_ne_resource(uint32_t op, FxPlatformOwner *owner,
                                 uint64_t token, uint64_t *cookie,
                                 const FxServiceRequest *request,
                                 FxServiceReply *reply)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !owner || !token || !cookie)
        return FX_ARGUMENT;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        z63_menu2_bind_place_hook(FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                  FX_Z63_MENU2_CONTROL_TOGGLE, 0);
        return FX_OK;
    }
    if (op == FX_RESOURCE_ATTACH) {
        if (!fx_z63_port_admits_modules())
            return FX_INTERRUPTED;
        z63_menu2_bind_place_hook(FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                  FX_Z63_MENU2_CONTROL_TOGGLE,
                                  &k_r3d_menu_hook);
        *cookie = token;
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !request || !reply ||
        request->arg[3] || request->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    if (*cookie != token)
        return FX_STALE;
    FxResult result;
    switch ((uint32_t)request->arg[2]) {
    case FX_Z63_R3D_NE_STATUS:
        if (request->bytes)
            return FX_ARGUMENT;
        result = r3d_reply(port, reply);
        break;
    case FX_Z63_R3D_NE_SET: {
        FxZ63R3dNeSet set;
        if (request->bytes != sizeof(set))
            return FX_ARGUMENT;
        r3d_copy(&set, request->data, sizeof(set));
        if (!set.enabled || set.mode_selector != FX_Z63_R3D_NE_FILE_TYPE_NEV ||
            set.flags != 0u)
            return FX_ARGUMENT;
        if (set.expected_revision !=
            atomic_load_explicit(&s_r3d_revision, memory_order_acquire))
            return FX_STALE;
        result = r3d_enable(port);
        if (result == FX_OK)
            result = r3d_reply(port, reply);
        break;
    }
    case FX_Z63_R3D_NE_CLEAR:
        if (request->bytes)
            return FX_ARGUMENT;
        result = r3d_clear(port);
        if (result == FX_OK)
            result = r3d_reply(port, reply);
        break;
    default:
        result = FX_ARGUMENT;
        break;
    }
    return result;
}

/* Gate lifecycle helpers owned by camera.video.r3d_ne (moved out of fenestra_gate.c). */
#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

extern int fx_card_port_boot_aborted(void);

void fx_z63_r3d_ne_record_result(uint32_t result)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (port)
        atomic_store_explicit(&port->r3d_last_result, result, memory_order_release);
}

static int r3d_type_get(uint32_t *type)
{
    return type && fx_z63_video_native_get(UINT32_C(0x06000f06), type) == 1u &&
           *type <= 15u;
}

static int r3d_restore_selector(FxZ63PortState *port)
{
    if (!port) return -1;
    uint32_t current = 0u;
    if (!r3d_type_get(&current)) {
        atomic_store_explicit(&port->r3d_last_result, FX_IO, memory_order_release);
        return -1;
    }
    uint32_t saved = atomic_load_explicit(&port->r3d_saved_type, memory_order_acquire);
    int have_saved = atomic_load_explicit(&port->r3d_saved_valid, memory_order_acquire) != 0u;
    if (!have_saved && current != 7u) return 0;
    if (!have_saved) saved = 6u;
    uint32_t observed = 0u;
    if (fx_z63_video_native_set(UINT32_C(0x06000f06), saved) != 1u ||
        fx_z63_video_native_get(UINT32_C(0x06000f06), &observed) != 1u ||
        observed != saved) {
        atomic_store_explicit(&port->r3d_last_result, FX_IO, memory_order_release);
        return -1;
    }
    return 0;
}

static int r3d_set(FxZ63PortState *port, int enable)
{
    if (!port) return -1;
    if (fx_card_port_boot_aborted()) {
        atomic_store_explicit(&port->r3d_last_result, FX_INTERRUPTED, memory_order_release);
        return -1;
    }
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return -1;
    }
    z63_mem_io_t io;
    if (!fx_z63_r3d_ne_io(&io)) {
        atomic_store_explicit(&port->r3d_last_result, FX_CAPABILITY, memory_order_release);
        return -1;
    }
    if (enable && !atomic_load_explicit(&port->r3d_saved_valid, memory_order_acquire)) {
        uint32_t type = 0u;
        if (!r3d_type_get(&type)) {
            atomic_store_explicit(&port->r3d_last_result, FX_STATE, memory_order_release);
            return -1;
        }
        if (type > 6u) type = 6u;
        atomic_store_explicit(&port->r3d_saved_type, type, memory_order_release);
        atomic_store_explicit(&port->r3d_saved_valid, 1u, memory_order_release);
    }
    if (enable && atomic_load_explicit(&port->r3d_written, memory_order_acquire) &&
        fx_z63_r3d_ne_detect(&io) == FX_Z63_R3D_ARMED) {
        atomic_store_explicit(&port->r3d_state, FX_Z63_R3D_ARMED, memory_order_release);
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
        return 0;
    }
    if (!enable && r3d_restore_selector(port) != 0) return -1;
    int rc = fx_z63_r3d_ne_apply(&io, enable);
    int state = fx_z63_r3d_ne_detect(&io);
    atomic_store_explicit(&port->r3d_state, (uint32_t)state, memory_order_release);
    if (rc == 0) {
        atomic_store_explicit(&port->r3d_written, enable ? 1u : 0u, memory_order_release);
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        if (!enable) atomic_store_explicit(&port->r3d_saved_valid, 0u, memory_order_release);
        atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
    } else {
        atomic_store_explicit(&port->r3d_last_result,
                              state == FX_Z63_R3D_FOREIGN ? FX_CAPABILITY : FX_IO,
                              memory_order_release);
    }
    return rc;
}

int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire)) return 0;
    if (!fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_R3D_NE)) {
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        return 0;
    }
    if (!atomic_load_explicit(&port->r3d_pending, memory_order_acquire)) return 0;
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return -1;
    }
    if (r3d_set(port, 1) == 0) {
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        return 0;
    }
    return -1;
}

int fx_z63_fenestra_gate_r3d_clear(FxZ63PortState *port)
{
    if (!port) return Z63_GATE_ERR_INVALID;
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return Z63_GATE_ERR_STATE;
    }
    atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
    return r3d_set(port, 0) == 0 ? Z63_GATE_OK : Z63_GATE_ERR_ROLLBACK;
}

int fx_z63_fenestra_gate_r3d_restore(FxZ63PortState *port)
{
    if (!port) return Z63_GATE_ERR_INVALID;
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return Z63_GATE_ERR_STATE;
    }
    if (r3d_restore_selector(port) != 0) return Z63_GATE_ERR_ROLLBACK;
    atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
    return Z63_GATE_OK;
}

static int r3d_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        if (!atomic_load_explicit(&port->app_ready, memory_order_acquire)) {
            atomic_store_explicit(&port->r3d_pending, 1u, memory_order_release);
            atomic_store_explicit(&port->r3d_state, (uint32_t)fx_z63_r3d_ne_state(),
                                  memory_order_release);
            atomic_store_explicit(&port->r3d_last_result, FX_STATE, memory_order_release);
        } else if (r3d_set(port, 1) != 0) {
            /* Keep a failed idle-time install retryable from maintenance. */
            atomic_store_explicit(&port->r3d_pending, 1u, memory_order_release);
        }
        return 0;
    }
    if (op == Z63_GATE_OP_ROLLBACK) {
        if (fx_z63_fenestra_gate_r3d_clear(port) != Z63_GATE_OK)
            return -1;
        if (!atomic_load_explicit(&port->r3d_written, memory_order_acquire))
            atomic_store_explicit(&port->r3d_saved_valid, 0u, memory_order_release);
        return 0;
    }
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && atomic_load_explicit(&port->r3d_written, memory_order_acquire) != 0u;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(r3d_ne, {
    .id_code = Z63_FEATURE_R3D_NE,
    .flags = Z63_GATE_FF_BUSY_BLOCK_OFF_IF_ACTIVE,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_IS_ENABLED,
    .control = r3d_gate_ctrl,
});
