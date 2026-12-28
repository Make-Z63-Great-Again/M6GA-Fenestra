#ifndef FENESTRA_PORT_WORKER_H
#define FENESTRA_PORT_WORKER_H
#include "port_common.h"
#include "fenestra_api.h"
#include "fenestra_exec.h"
#include "fenestra_accounting.h"
#include "fenestra_services.h"
#include "fenestra_worker_wait.h"

/* --- Owned EL0 module session --- */
FxResult fx_port_session_layout(uint32_t package_bytes,uint32_t image_bytes,FxExecLayout *);
FxResult fx_port_session_layout_stacks(uint32_t package_bytes,uint32_t image_bytes,FxModuleStacks,FxExecLayout *);
typedef struct FxPortModuleSession FxPortModuleSession;
FxResult fx_port_session_account(FxPortModuleSession *,FxAccountRow *);
FxResult fx_port_session_file_observer(FxPortModuleSession *,FxFileObserver);
typedef struct {
    void *api,*exchange,*kernel_stack;uint32_t exchange_bytes,stack_bytes;
    const FxModule *module;void *image;uint32_t image_bytes;
} FxPortSessionBuffers;
FxResult fx_port_session_init(void *allocation,uint32_t bytes,uint32_t package_bytes,uint32_t image_bytes,
                              FxPortModuleSession **,FxPortSessionBuffers *);
FxResult fx_port_session_init_stacks(void *allocation,uint32_t bytes,uint32_t package_bytes,uint32_t image_bytes,
                                     FxModuleStacks,FxPortModuleSession **,FxPortSessionBuffers *);
FxResult fx_port_split_layout(uint32_t package,uint32_t image,FxModuleStacks,FxExecLayout *);
FxResult fx_port_split_init(void *,uint32_t,const FxDiscoveredModule *,void *stack,FxPortModuleSession **,FxPortSessionBuffers *);
int fx_port_session_releasable(const FxPortModuleSession *);
FxResult fx_port_session_load(FxPortModuleSession *,const char *native_path,const char *logical_path,
                              uint32_t module_bytes,const uint8_t *digest,uint64_t capabilities);
FxResult fx_port_session_load_mem(FxPortModuleSession *,const char *native_path,const char *logical_path,
                                  const uint8_t *mem_bytes,uint32_t module_bytes,const uint8_t *digest,
                                  uint64_t capabilities);
FxResult fx_port_session_invoke(FxPortModuleSession *,uint32_t budget_ms,int *module_result);
FxResult fx_port_session_invoke_grace(FxPortModuleSession *,uint64_t deadline_ms,int *module_result);
int fx_port_session_pending(const FxPortModuleSession *);
FxResult fx_port_session_close(FxPortModuleSession *);
FxResult fx_port_session_reopen(FxPortModuleSession *, FxPortSessionBuffers *);
const FxPortExecDiagnostics *fx_port_session_diagnostics(const FxPortModuleSession *);

/* --- Native module worker lifecycle --- */
typedef struct FxPortModuleWorker FxPortModuleWorker;
enum {FX_PORT_WORKER_EMPTY,FX_PORT_WORKER_LOADING,FX_PORT_WORKER_ACTIVE,
      FX_PORT_WORKER_STOPPING,FX_PORT_WORKER_QUIESCED,FX_PORT_WORKER_FAULT,FX_PORT_WORKER_FINISHED};
uint32_t fx_port_worker_bytes(void);
FxResult fx_port_worker_start(void *worker_allocation,uint32_t worker_bytes,
                              void *session_allocation,uint32_t session_bytes,
                              const FxDiscoveredModule *,uint32_t owner,uint32_t generation,
                              uint32_t verified_capabilities,FxServiceBackend,
                              FxPortModuleWorker **out);
FxResult fx_port_worker_start_wait(void *worker_allocation,uint32_t worker_bytes,
                                   void *session_allocation,uint32_t session_bytes,
                                   const FxDiscoveredModule *,uint32_t owner,uint32_t generation,
                                   uint32_t verified_capabilities,FxServiceBackend,
                                   FxWorkerWait *ready_wait,FxPortModuleWorker **out);
FxResult fx_port_worker_start_wait_mem(void *worker_allocation,uint32_t worker_bytes,
                                       void *session_allocation,uint32_t session_bytes,
                                       const FxDiscoveredModule *,uint32_t owner,uint32_t generation,
                                       uint32_t verified_capabilities,FxServiceBackend,
                                       FxWorkerWait *ready_wait,
                                       const uint8_t *pkg_data,uint32_t pkg_bytes,void *stack,int sync_stop,
                                       FxPortModuleWorker **out);
FxResult fx_port_worker_action(FxPortModuleWorker *,uint32_t action);
FxResult fx_port_worker_restart(FxPortModuleWorker *, const FxDiscoveredModule *, uint32_t generation,
                                const uint8_t *pkg_data);
FxResult fx_port_worker_reclaim(FxPortModuleWorker *,uint32_t *released);
void fx_port_worker_park(FxPortModuleWorker *, int paused);
void fx_port_worker_shutdown(FxPortModuleWorker *);
void fx_port_worker_unload(FxPortModuleWorker *);
int fx_port_worker_quiesced(const FxPortModuleWorker *);
uint32_t fx_port_worker_phase(const FxPortModuleWorker *);
int fx_port_worker_responded(const FxPortModuleWorker *);
uint32_t fx_port_worker_error(const FxPortModuleWorker *);
const char *fx_port_worker_identity(const FxPortModuleWorker *);
#endif
