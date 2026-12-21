#ifndef FENESTRA_Z63_MODULE_WORKER_H
#define FENESTRA_Z63_MODULE_WORKER_H

#include "fenestra_services.h"
#include "z63_debug_bridge.h"

typedef struct FxZ63ModuleWorker FxZ63ModuleWorker;
enum {FX_Z63_WORKER_LOADING, FX_Z63_WORKER_ACTIVE, FX_Z63_WORKER_FINISHED, FX_Z63_WORKER_STOPPED, FX_Z63_WORKER_FAULT};

/* If the RTOS owns a task after a failed resume, *out remains owned until reboot. */
FxResult fx_z63_worker_start(const FxDiscoveredModule *,uint32_t owner,uint32_t generation,FxZ63ModuleWorker **out);
void fx_z63_worker_request_stop(FxZ63ModuleWorker *);
uint32_t fx_z63_worker_phase(const FxZ63ModuleWorker *);
/* Result recorded by finish(); meaningful once the phase is FAULT/STOPPED. */
FxResult fx_z63_worker_result(const FxZ63ModuleWorker *);
/* Package file name copied from the catalog; "" when there is no worker. */
const char *fx_z63_worker_name(const FxZ63ModuleWorker *);
int fx_z63_worker_entered(const FxZ63ModuleWorker *);
uint32_t fx_z63_worker_ui_receipts(const FxZ63ModuleWorker *);
/* Milliseconds the worker spent reading, hashing and mapping its package. */
uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *);
int fx_z63_worker_snapshot(const FxZ63ModuleWorker *, FxZ63DebugModule *);
int fx_z63_worker_set_runtime_enabled(FxZ63ModuleWorker *, uint32_t enabled);
uint32_t fx_z63_worker_runtime_enabled(const FxZ63ModuleWorker *);

#endif
