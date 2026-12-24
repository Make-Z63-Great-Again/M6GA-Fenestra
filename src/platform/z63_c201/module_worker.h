#ifndef FENESTRA_Z63_MODULE_WORKER_H
#define FENESTRA_Z63_MODULE_WORKER_H

#include "fenestra_platform.h"
#include "fenestra_services.h"
#include "z63_debug_bridge.h"
#include "boot_package_cache.h"

typedef struct FxZ63ModuleWorker FxZ63ModuleWorker;
enum {FX_Z63_WORKER_LOADING, FX_Z63_WORKER_ACTIVE, FX_Z63_WORKER_FINISHED, FX_Z63_WORKER_STOPPED, FX_Z63_WORKER_FAULT};

/* Which step of fx_z63_worker_start failed, for a CREATE_FAILED plugin. */
enum {
    FX_Z63_PLUGIN_FAIL_NONE = 0u,
    FX_Z63_PLUGIN_FAIL_SCOPE_MEMORY,   /* package scope block was NULL */
    FX_Z63_PLUGIN_FAIL_WORKER_MEMORY,  /* worker record was NULL */
    FX_Z63_PLUGIN_FAIL_TASK_CREATE,    /* stock task create returned <= 0 */
    FX_Z63_PLUGIN_FAIL_TASK_RESUME,    /* stock task resume returned non-zero */
    FX_Z63_PLUGIN_FAIL_BUDGET,         /* stock-heap reserve would be crossed */
    FX_Z63_PLUGIN_FAIL_OTHER,          /* argument, admission, session init */
};
/* The stock allocation or RTOS call that failed; native is the raw stock
 * value (task id or resume code, 0 for a NULL allocation). */
typedef struct {
    uint32_t kind, requested, native, created;
} FxZ63PluginFail;
/* Stock-heap reserve. The stock allocator exposes no "bytes left" call, so
 * workers stop being created once this boot's running total would cross the
 * budget. The pool ('General') has 11 MiB, of which the stock firmware used
 * 1.0 to 1.6 MiB in the emulator. The stock tasks that allocate after us must
 * still get memory: a worker is also refused unless FX_Z63_STOCK_HEAP_RESERVE
 * can be had in one piece after its own memory was taken. */
enum { FX_Z63_PLUGIN_HEAP_BUDGET = 7u * 1024u * 1024u, FX_Z63_STOCK_HEAP_RESERVE = 2u * 1024u * 1024u };

/* If the RTOS owns a task after a failed resume, *out remains owned until reboot. */
/* *fail (optional) says which stock call failed and with what value. */
FxResult fx_z63_worker_start(const FxDiscoveredModule *,uint32_t owner,uint32_t generation,FxZ63ModuleWorker **out,
                             FxZ63PluginFail *fail);
/* Same as fx_z63_worker_start, but loads from a borrowed immutable boot
 * package slice and releases the holder reference as soon as load completes. */
FxResult fx_z63_worker_start_pkg(const FxDiscoveredModule *,uint32_t owner,uint32_t generation,
                                 FxZ63BootPkgHolder *holder,const uint8_t *pkg_data,
                                 uint32_t pkg_bytes,const uint8_t pkg_sha256[32],
                                 FxZ63ModuleWorker **out,FxZ63PluginFail *fail);
void fx_z63_worker_request_stop(FxZ63ModuleWorker *);
/* Settings worker only. Gives a stopped plugin's memory back to the heap; its
 * thread and record stay for the next plugin. FX_BUSY: call again later.
 * FX_STATE: a provider did not let go, so the memory stays until a restart.
 * After FX_OK the pointer names no plugin and must be dropped. */
FxResult fx_z63_worker_unload(FxZ63ModuleWorker *);
/* Before the stop: sets aside what the unload needs, so that it cannot fail for
 * lack of memory once the plugin is down. FX_STATE: this one cannot be unloaded. */
FxResult fx_z63_worker_unload_prepare(FxZ63ModuleWorker *);
/* What was started; digest is the SHA-256 of the whole package file. */
const FxDiscoveredModule *fx_z63_worker_entry(const FxZ63ModuleWorker *);
uint32_t fx_z63_worker_phase(const FxZ63ModuleWorker *);
/* Result recorded by finish(); meaningful once the phase is FAULT/STOPPED. */
FxResult fx_z63_worker_result(const FxZ63ModuleWorker *);
/* Package file name copied from the catalog; "" when there is no worker. */
const char *fx_z63_worker_name(const FxZ63ModuleWorker *);
/* Id of the module a platform owner belongs to; 0 when it is no running worker's. */
const char *fx_z63_worker_owner_id(const FxPlatformOwner *);
/* Whole pages of ordinary memory for one module (add 1), or no longer (0). For services, on the module's own task. */
FxResult fx_z63_worker_lend(FxPlatformOwner *,uintptr_t address,uint32_t bytes,int add);
int fx_z63_worker_entered(const FxZ63ModuleWorker *);
uint32_t fx_z63_worker_ui_receipts(const FxZ63ModuleWorker *);
/* Milliseconds the worker spent reading, hashing and mapping its package. */
uint64_t fx_z63_worker_load_ms(const FxZ63ModuleWorker *);
/* Read-only stack high-water estimate in bytes (0 before the stack is used). */
void fx_z63_worker_stack_water(const FxZ63ModuleWorker *,uint32_t *native_used,uint32_t *user_used);
int fx_z63_worker_snapshot(const FxZ63ModuleWorker *, FxZ63DebugModule *);
int fx_z63_worker_set_runtime_enabled(FxZ63ModuleWorker *, uint32_t enabled);
uint32_t fx_z63_worker_runtime_enabled(const FxZ63ModuleWorker *);
/* Read-only snapshot of plugin stock-heap reserve claimed during this boot. */
uint32_t fx_z63_worker_heap_reserved(void);

/* Menu event return path. A Port menu callback cannot call into EL0, so it
 * posts an FX_EVENT_ACTION to the worker that registered the catalog feature.
 * The registry is static and keyed by the owner id, so no FxZ63PortState
 * layout changes. Both return 1 when a worker accepted the event. */
int fx_z63_worker_bind_menu(uint32_t owner, uint32_t feature_id);
int fx_z63_worker_action_feature(uint32_t feature_id, uint32_t action);

#endif
