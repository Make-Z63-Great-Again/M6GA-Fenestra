#include "services.h"
#include <stdatomic.h>

enum { MS_COUNT = FX_Z63_MS_END - 1u };

static const FxZ63ModuleService *const k_services[MS_COUNT] = {
    [FX_Z63_MS_LANGUAGE - 1u] = &fx_z63_language_service,
    [FX_Z63_MS_GRID - 1u] = &fx_z63_grid_service,
    [FX_Z63_MS_SHUTTER_SOUND - 1u] = &fx_z63_shutter_sound_service,
    [FX_Z63_MS_ORIENTATION - 1u] = &fx_z63_orientation_service,
    [FX_Z63_MS_POWER_STATUS - 1u] = &fx_z63_power_status_service,
    [FX_Z63_MS_HIGHLIGHT - 1u] = &fx_z63_highlight_service,
    [FX_Z63_MS_AF_SUBJECTS - 1u] = &fx_z63_subjects_service,
    [FX_Z63_MS_AF_PREFER - 1u] = &fx_z63_prefer_service,
};

static _Atomic uint64_t s_users[MS_COUNT];

FxResult fx_z63_module_service_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                        FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                        const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx;
    if (!b || !cookie || !token) return FX_ARGUMENT;
    uint32_t service = b->bytes;
    if (service < 1u || service >= FX_Z63_MS_END) return FX_ARGUMENT;
    uint32_t i = service - 1u;
    const FxZ63ModuleService *svc = k_services[i];
    if (!svc) return FX_CAPABILITY;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (svc->shared) {
            FxResult r = svc->shared(op, owner, token, 0, 0);
            *cookie = 0u;
            return r;
        }
        uint64_t expected = token;
        if (atomic_compare_exchange_strong_explicit(&s_users[i], &expected, 0u,
                memory_order_acq_rel, memory_order_acquire))
            svc->stop();
        *cookie = 0u;
        return FX_OK;
    }
    if (!fx_z63_port_master_on()) return FX_INTERRUPTED;
    if (op == FX_RESOURCE_ATTACH) {
        if (svc->shared) {
            FxResult r = svc->shared(op, owner, token, 0, 0);
            if (r == FX_OK) *cookie = token;
            return r;
        }
        uint64_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&s_users[i], &expected, token,
                memory_order_acq_rel, memory_order_acquire) || expected == token) {
            *cookie = token;
            return FX_OK;
        }
        return FX_BUSY;
    }
    if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
    if (!svc->shared && atomic_load_explicit(&s_users[i], memory_order_acquire) != token)
        return FX_STALE;
    if (!q || !a || q->arg[3] || q->arg[2] > UINT32_MAX) return FX_ARGUMENT;
    a->bytes = 0u;
    if (svc->shared) return svc->shared(op, owner, token, q, a);
    return svc->call(owner, (uint32_t)q->arg[2], q, a);
}

void fx_z63_module_services_stop_all(void) {
    for (uint32_t i = 0u; i < MS_COUNT; ++i) {
        const FxZ63ModuleService *svc = k_services[i];
        if (!svc) continue;
        uint64_t prev = atomic_exchange_explicit(&s_users[i], 0u, memory_order_acq_rel);
        if (svc->stop && prev)
            svc->stop();
    }
}
