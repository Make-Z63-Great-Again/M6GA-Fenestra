/* Milestone 2B PIE-linked module services for Nikon Z6III C2.01.
 * Compiled solely in build_card_fenestra.py PIE Port link (never in Core). */
#ifndef FENESTRA_Z63_MODULE_SERVICES_H
#define FENESTRA_Z63_MODULE_SERVICES_H

#include "fenestra_platform.h"

enum {
    FX_Z63_MS_LANGUAGE = 1u,
    FX_Z63_MS_GRID,
    FX_Z63_MS_SHUTTER_SOUND,
    FX_Z63_MS_ORIENTATION,
    FX_Z63_MS_POWER_STATUS,
    FX_Z63_MS_HIGHLIGHT,
    FX_Z63_MS_AF_SUBJECTS,
    FX_Z63_MS_AF_PREFER,
    FX_Z63_MS_END
};

typedef struct {
    FxResult (*call)(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
    void (*stop)(void);
    FxResult (*shared)(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                       const FxServiceRequest *q, FxServiceReply *a);
} FxZ63ModuleService;

extern const FxZ63ModuleService fx_z63_language_service;
extern const FxZ63ModuleService fx_z63_grid_service;
extern const FxZ63ModuleService fx_z63_shutter_sound_service;
extern const FxZ63ModuleService fx_z63_orientation_service;
extern const FxZ63ModuleService fx_z63_power_status_service;
extern const FxZ63ModuleService fx_z63_highlight_service;
extern const FxZ63ModuleService fx_z63_subjects_service;
extern const FxZ63ModuleService fx_z63_prefer_service;

extern int fx_z63_port_master_on(void);

static inline int fx_z63_service_master_allowed(void) {
    return fx_z63_port_master_on();
}

FxResult fx_z63_module_service_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                        FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                        const FxServiceRequest *q, FxServiceReply *a);
void fx_z63_module_services_stop_all(void);

#endif
