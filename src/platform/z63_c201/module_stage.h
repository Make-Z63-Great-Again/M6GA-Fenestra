#ifndef FX_Z63_C201_MODULE_STAGE_H
#define FX_Z63_C201_MODULE_STAGE_H
#include "fenestra_file_card.h"
#include "fenestra_loader.h"
/* One attempt per boot-owned module scope. Called by a normal Nikon worker,
 * never an IRQ, menu callback or private address-space operation. No heap-code
 * execution, table publication, firmware writes or native controller ownership.
 * Digest/capabilities come from copied boot-owned discovery records; digest may
 * be NULL for header-preflighted single-pass loads (SL-11), where
 * fx_loader_prepare_self_verified verifies the embedded body SHA-256 once. File and
 * package may be the exact same temporary buffer; partial overlap is rejected. */
typedef struct {
    FxLoader loader;FxFileCard file;
    uint32_t attempted;
    char module_path[48];
    /* Whole-package SHA-256 of the last successful load (pin or self-verified). */
    uint8_t digest[32];
    FxFileObserver file_observer;
} FxZ63ModuleStage;
FxResult fx_z63_module_stage(FxZ63ModuleStage *,const char *native_path,const char *module_path,
                          uint32_t bytes,const uint8_t digest[32],uint64_t capabilities,
                          uint8_t *file_buffer,uint32_t file_capacity,
                          uint8_t *package,uint32_t package_capacity,
                          uint8_t *image,uint32_t image_capacity,uint64_t now);
/* Zero-copy stage from an already-read immutable package slice (boot package
 * cache). No card I/O and no temporary load buffer. */
FxResult fx_z63_module_stage_memory(FxZ63ModuleStage *,const uint8_t *package_data,
                                    uint32_t bytes,const uint8_t expected_sha256[32],
                                    uint64_t capabilities,uint8_t *image,
                                    uint32_t image_capacity,uint64_t now);
#endif
