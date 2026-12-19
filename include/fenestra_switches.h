#ifndef FENESTRA_SWITCHES_H
#define FENESTRA_SWITCHES_H
#include <stdint.h>
#include <stddef.h>

typedef struct { const char *id; uint8_t enabled; uint8_t default_enabled; } FxModuleSwitch;
typedef struct { FxModuleSwitch *items; size_t count; size_t capacity; } FxModuleSwitches;
void fx_module_switches_init(FxModuleSwitches *, FxModuleSwitch *, size_t);
int fx_module_switches_set(FxModuleSwitches *, const char *, int);
int fx_module_switches_enabled(const FxModuleSwitches *, const char *, int);
/* Convert legacy bit positions once. Unknown IDs stay disabled. */
size_t fx_module_switches_migrate_mask(FxModuleSwitches *, uint32_t, const char *const *, size_t);
#endif
