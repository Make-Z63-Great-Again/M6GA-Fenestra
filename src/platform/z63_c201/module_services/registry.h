#ifndef FENESTRA_Z63_SERVICE_REGISTRY_H
#define FENESTRA_Z63_SERVICE_REGISTRY_H

#include <stdint.h>

#ifndef FX_Z63_SERVICE_COUNT
#define FX_Z63_SERVICE_COUNT 0u
#endif

typedef struct {
    const char *name;
    uint32_t version;
    const struct FxZ63ModuleService *service;
    void (*tick)(void);
} FxZ63ServiceRegistration;

extern const FxZ63ServiceRegistration fx_z63_service_registry[];

/* The manifest supplies the wire identity. Each directory contributes one RX record. */
#define FX_Z63_REGISTER_SERVICE(implementation, tick_fn) \
    static const FxZ63ServiceRegistration fx_z63_registration \
    __attribute__((used, aligned(8), section(".fx_z63_services"))) = { \
        FX_Z63_SERVICE_BINDING, FX_Z63_SERVICE_VERSION, &(implementation), tick_fn \
    }

#endif
