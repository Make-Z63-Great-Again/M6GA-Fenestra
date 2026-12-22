/* Services for portable modules that need little of the firmware each.
 *
 * A service has one user at a time, except those with `shared`. The Port owns all contact with the
 * firmware; when the module stops, faults or closes its binding, `stop` puts
 * the camera's own behaviour back. */
#ifndef FENESTRA_Z63_MODULE_SERVICES_H
#define FENESTRA_Z63_MODULE_SERVICES_H
#include "fenestra_platform.h"
#include "fenestra_weak.h"

enum { FX_Z63_MODULE_SERVICE_FIRST = 64u, FX_Z63_UI_THEME = 64u, FX_Z63_POWER_STATUS, FX_Z63_HIGHLIGHT, FX_Z63_MODULE_SERVICE_END };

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

/* allowed: the Fenestra master switch is on and the caller is a live module. */
FX_WEAK_DECL(FxResult, fx_z63_module_service, (uint32_t service, uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                               int allowed, const FxServiceRequest *q, FxServiceReply *a));
#endif
