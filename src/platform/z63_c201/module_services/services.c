#include "services.h"
#include <stdatomic.h>

enum { COUNT = FX_Z63_MODULE_SERVICE_END - FX_Z63_MODULE_SERVICE_FIRST };
static const FxZ63ModuleService *const services[COUNT] = {
    [FX_Z63_UI_THEME - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_ui_theme_service,
    [FX_Z63_POWER_STATUS - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_power_status_service,
    [FX_Z63_HIGHLIGHT - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_highlight_service,
    [FX_Z63_ORIENTATION - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_orientation_service,
    [FX_Z63_RECORD_SOUND - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_record_sound_service,
    [FX_Z63_SHUTTER_SOUND - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_shutter_sound_service,
    [FX_Z63_PHOTO_FINISH - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_photo_finish_service,
    [FX_Z63_PHOTO_LOG - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_photo_log_service,
    [FX_Z63_STABILIZER - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_stabilizer_service,
    [FX_Z63_H265_RATE - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_h265_rate_service,
    [FX_Z63_PRORES_GRADE - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_prores_grade_service,
    [FX_Z63_MODULE_MEMORY - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_module_memory_service,
    [FX_Z63_AF_SUBJECTS - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_subjects_service,
    [FX_Z63_AF_PREFER - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_prefer_service,
    [FX_Z63_LANGUAGE - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_language_service,
    [FX_Z63_GRID - FX_Z63_MODULE_SERVICE_FIRST] = &fx_z63_grid_service,
};
/* The binding that uses the service now; tokens are never 0. */
static _Atomic uint64_t users[COUNT];

FxResult fx_z63_module_service(uint32_t service, uint32_t op, FxPlatformOwner *owner, uint64_t token, int allowed,
                               const FxServiceRequest *q, FxServiceReply *a)
{
    const uint32_t i = service - FX_Z63_MODULE_SERVICE_FIRST;
    if (i >= COUNT || !services[i] || !token) return FX_ARGUMENT;
    FxResult (*const shared)(uint32_t, FxPlatformOwner *, uint64_t, const FxServiceRequest *, FxServiceReply *) = services[i]->shared;
    uint64_t user = atomic_load_explicit(&users[i], memory_order_acquire);
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (shared) return shared(op, owner, token, 0, 0);
        if (user == token) {
            services[i]->stop();
            atomic_store_explicit(&users[i], 0u, memory_order_release);
        }
        return FX_OK;
    }
    if (!allowed) return FX_INTERRUPTED;
    if (op == FX_RESOURCE_ATTACH) {
        if (shared) return shared(op, owner, token, 0, 0);
        user = 0u;
        return atomic_compare_exchange_strong_explicit(&users[i], &user, token,
                   memory_order_acq_rel, memory_order_acquire) || user == token ? FX_OK : FX_BUSY;
    }
    if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
    if (!shared && user != token) return FX_STALE;
    if (!q || !a || q->arg[3] || q->arg[2] > UINT32_MAX) return FX_ARGUMENT;
    a->bytes = 0u;
    if (shared) return shared(op, owner, token, q, a);
    return services[i]->call(owner, (uint32_t)q->arg[2], q, a);
}
