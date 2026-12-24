#ifndef FX_Z63_C201_MODULE_SESSION_H
#define FX_Z63_C201_MODULE_SESSION_H
#include "module_stage.h"
#include "address_space.h"
#include "exec_context.h"
#include "fenestra_api.h"
#include "fenestra_exec.h"
#include "fenestra_accounting.h"
/* v1/v2 wrappers carry no stack fields, so the worker picks their runtime
 * defaults. Explicit v3 must match its declared stacks at load time. */
FxResult fx_z63_session_layout(uint32_t package_bytes,uint32_t image_bytes,FxExecLayout *);
FxResult fx_z63_session_layout_stacks(uint32_t package_bytes,uint32_t image_bytes,FxModuleStacks,FxExecLayout *);
typedef struct FxZ63ModuleSession FxZ63ModuleSession;
FxResult fx_z63_session_account(FxZ63ModuleSession *,FxAccountRow *);
FxResult fx_z63_session_file_observer(FxZ63ModuleSession *,FxFileObserver);
/* The caller owns this normal Nikon heap allocation and the native task that
 * uses it. Init/load/invoke are serialized by that worker, after Activate.
 * No native task, translation table or exception vector is edited by init.
 * The original task stack MUST be the returned kernel_stack/stack_bytes.
 * Normal file IO uses original tables. Only validated private execution uses
 * the owned views. No module-supplied pointer may reach a native GUI/service.
 * Load scratch is separate and released on original tables before private
 * publication; uncertain cleanup retains it. Close retains the execution
 * allocation/image/continuation ownership until reboot. */
typedef struct {
    void *api,*exchange,*kernel_stack;uint32_t exchange_bytes,stack_bytes;
    const FxModule *module;void *image;uint32_t image_bytes;
} FxZ63SessionBuffers;
FxResult fx_z63_session_init(void *allocation,uint32_t bytes,uint32_t package_bytes,uint32_t image_bytes,
                             FxZ63ModuleSession **,FxZ63SessionBuffers *);
FxResult fx_z63_session_init_stacks(void *allocation,uint32_t bytes,uint32_t package_bytes,uint32_t image_bytes,
                             FxModuleStacks,FxZ63ModuleSession **,FxZ63SessionBuffers *);
FxResult fx_z63_session_load(FxZ63ModuleSession *,const char *native_path,const char *logical_path,
                           uint32_t module_bytes,const uint8_t digest[32],uint64_t capabilities);
/* Zero-copy load from an already-read immutable package slice (boot package cache). */
FxResult fx_z63_session_load_memory(FxZ63ModuleSession *,const uint8_t *package_data,
                                  uint32_t module_bytes,const uint8_t expected_sha256[32],
                                  uint64_t capabilities);
/* Safe single retry before bind/invoke when load returned FX_TIMEOUT. */
FxResult fx_z63_session_retry_load(FxZ63ModuleSession *);
/* Caller writes the fixed read-only API page only before a NEW invocation.
 * Pointers inside it may address the fixed exchange page; other user pointers
 * fault. INTERRUPTED means retain API/exchange and yield on ORIGINAL tables,
 * then invoke again. The native counter charges EL0 residence across IRQ
 * resumes; time spent descheduled on original tables does not consume that
 * execution budget. Counter totals saturate at the invocation limit.
 * Backend services/rendering run only after a completed return, on original
 * tables, after validating/copying fixed exchange storage. */
FxResult fx_z63_session_invoke(FxZ63ModuleSession *,uint32_t budget_ms,int *module_result);
/* Cooperative shutdown notice: bounded by an absolute millisecond deadline.
 * FX_TIMEOUT means the deadline expired (or was already reached) without
 * latching a panic/close; a completed invocation with no continuation releases
 * its lease so shutdown can proceed. Caller still owns service stop/close. */
FxResult fx_z63_session_invoke_grace(FxZ63ModuleSession *,uint64_t deadline_ms,int *module_result);
int fx_z63_session_pending(const FxZ63ModuleSession *);
/* Whole-package SHA-256 verified by the last successful load; NULL before one. */
const uint8_t *fx_z63_session_package_digest(const FxZ63ModuleSession *);
FxResult fx_z63_session_close(FxZ63ModuleSession *);
/* Adds whole pages of ordinary memory to what the module sees, or takes them
 * away. Only between two invocations, on original tables. */
FxResult fx_z63_session_lend(FxZ63ModuleSession *,uintptr_t address,uint32_t bytes,int add);
const FxZ63ExecDiagnostics *fx_z63_session_diagnostics(const FxZ63ModuleSession *);
/* Read-only bring-up diagnostics; no retirement or success inference. */
uint64_t fx_z63_session_source_error(const FxZ63ModuleSession *);
/* Read-only stack high-water estimate in bytes (0 before the stack is used). */
void fx_z63_session_stack_water(const FxZ63ModuleSession *,uint32_t *native_used,uint32_t *user_used);
#endif
