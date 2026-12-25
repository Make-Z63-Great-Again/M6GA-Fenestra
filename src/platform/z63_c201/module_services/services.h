/* Services for portable modules that need little of the firmware each.
 *
 * A service has one user at a time, except those with `shared`. The Port owns all contact with the
 * firmware; when the module stops, faults or closes its binding, `stop` puts
 * the camera's own behaviour back. */
#ifndef FENESTRA_Z63_MODULE_SERVICES_H
#define FENESTRA_Z63_MODULE_SERVICES_H
#include "fenestra_platform.h"
#include "fenestra_weak.h"

enum { FX_Z63_MODULE_SERVICE_FIRST = 64u, FX_Z63_UI_THEME = 64u, FX_Z63_POWER_STATUS, FX_Z63_HIGHLIGHT,
       FX_Z63_ORIENTATION, FX_Z63_RECORD_SOUND, FX_Z63_SHUTTER_SOUND, FX_Z63_PHOTO_FINISH, FX_Z63_STABILIZER, FX_Z63_H265_RATE,
       FX_Z63_PRORES_GRADE,
       FX_Z63_PHOTO_LOG,
       FX_Z63_MODULE_MEMORY,
       FX_Z63_AF_SUBJECTS, FX_Z63_AF_PREFER,
       FX_Z63_LANGUAGE, FX_Z63_GRID,
       FX_Z63_MODULE_SERVICE_END };

typedef struct {
    /* op is q->arg[2]; a->bytes is 0 on entry. */
    FxResult (*call)(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
    void (*stop)(void);
    /* Several users: the service keeps them apart itself, `call` and `stop` are not used. op is FX_RESOURCE_ATTACH,
     * CALL (as above, the operation in q->arg[2]), DETACH or PANIC. */
    FxResult (*shared)(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a);
} FxZ63ModuleService;

extern const FxZ63ModuleService fx_z63_ui_theme_service;
extern const FxZ63ModuleService fx_z63_power_status_service;
extern const FxZ63ModuleService fx_z63_highlight_service;
extern const FxZ63ModuleService fx_z63_orientation_service, fx_z63_record_sound_service, fx_z63_shutter_sound_service,
    fx_z63_photo_finish_service, fx_z63_photo_log_service, fx_z63_stabilizer_service,
    fx_z63_h265_rate_service, fx_z63_prores_grade_service,
    fx_z63_module_memory_service,
    fx_z63_subjects_service, fx_z63_prefer_service,
    fx_z63_language_service, fx_z63_grid_service;

/* allowed: the Fenestra master switch is on and the caller is a live module. */
FX_WEAK_DECL(FxResult, fx_z63_module_service, (uint32_t service, uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                               int allowed, const FxServiceRequest *q, FxServiceReply *a));
FX_WEAK_DECL(int, fx_z63_port_master_on, (void));
static inline int fx_z63_service_master_allowed(void) {
    return !FX_WEAK_HOOK_PRESENT(fx_z63_port_master_on) || fx_z63_port_master_on();
}
#endif
