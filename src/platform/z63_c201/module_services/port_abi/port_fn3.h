/* "camera.controls.fn3" version 1 wire ABI for Nikon Z6III C2.01.
 *
 * The input-only Port returns the compiled report size and verified route
 * ID in REPORT_SIZE values 0 and 1. SET_REPORT(0) releases held assignments.
 * Legacy code/table op numbers remain reserved, unavailable to this route.
 * Configuration and setting access require APP_READY and the live lease.
 *
 * All wire records are integer-only, little-endian, and pointer-free. */
#ifndef PORT_FN3_H
#define PORT_FN3_H

#include <stdint.h>

#define FX_Z63_FN3_BINDING        "camera.controls.fn3"
#define FX_Z63_FN3_VERSION        1u
/* Opaque v1 input contract. Only REPORT_SIZE on a verified live route may
 * advertise it. Older length-only responses leave value[1] zero. */
#define FX_Z63_FN3_INPUT_ROUTE_V1 UINT32_C(0x67928301)
/* REPORT_SIZE[2] advertises native picker v1. ASSIGN accepts three
 * registered list handles, never an arbitrary setting or a value. */
#define FX_Z63_FN3_PICKER_V1      1u
#define FX_Z63_FN3_WORD_READ_MAX  128u
#define FX_Z63_FN3_BATCH_MAX      32u
#define FX_Z63_FN3_CODE_CHUNK_MAX 512u
#define FX_Z63_FN3_CFG_MAX_BYTES  64u

enum {
    FX_Z63_FN3_READ           = 0u,
    FX_Z63_FN3_CODE_WRITABLE  = 1u,
    FX_Z63_FN3_CODE_WRITE     = 2u,
    FX_Z63_FN3_INSTALL_REPORT = 3u,
    FX_Z63_FN3_STORE_WORDS    = 4u,
    FX_Z63_FN3_PATCH_MANY     = 5u,
    FX_Z63_FN3_SET_REPORT     = 6u,
    FX_Z63_FN3_CFG_LOAD       = 7u,
    FX_Z63_FN3_CFG_STORE      = 8u,
    FX_Z63_FN3_SETTINGS_GET   = 9u,
    FX_Z63_FN3_SETTINGS_SET   = 10u,
    FX_Z63_FN3_PUBLISH_STATUS = 11u,
    FX_Z63_FN3_REPORT_SIZE    = 12u,
    FX_Z63_FN3_REPORT_STATE   = 13u,
    FX_Z63_FN3_BLOCK_STATE    = 14u,
    FX_Z63_FN3_ASSIGN         = 15u,
};

typedef struct {
    uint64_t va;
    uint32_t count;
    uint32_t reserved;
} FxZ63Fn3Range;

typedef struct {
    uint64_t va;
    uint32_t value;
    uint32_t reserved;
} FxZ63Fn3Word;

typedef struct {
    uint64_t va;
    uint32_t expected;
    uint32_t target;
} FxZ63Fn3Patch;

typedef struct {
    uint64_t va;
    uint32_t offset;
    uint32_t size;
} FxZ63Fn3Block;

typedef struct {
    uint32_t key;
    uint32_t value;
} FxZ63Fn3Setting;

typedef struct {
    uint32_t enabled;
    uint32_t latch;
    uint32_t reserved[2];
} FxZ63Fn3ReportState;

typedef struct {
    int32_t state;
    uint32_t applied;
    uint32_t cfg_enabled;
    uint32_t cfg_valid_mask;
    uint32_t cfg_values[3];
    uint32_t cfg_save_rc;
    uint32_t cfg_save_count;
    uint32_t cfg_ready;
    uint32_t cfg_restoring;
    uint32_t diag_step;
    uint32_t diag_rc;
    uint32_t diag_bytes;
    uint32_t reserved;
} FxZ63Fn3Status;

typedef struct {
    uint32_t step;
    uint32_t rc;
    uint32_t bytes;
    uint32_t age_ms;
} FxZ63Fn3SaveDiag;

/* Optional Port/host primitive overrides. Any NULL callback falls back to
 * the freestanding AArch64 implementation (or fails closed when unwired). */
typedef struct {
    void *ctx;
    int (*app_ready)(void *ctx);
    int (*boot_aborted)(void *ctx);
    int (*code_writable)(void *ctx, uint64_t va, uint32_t bytes);
    int32_t (*code_write)(void *ctx, uint64_t va, const void *data, uint32_t bytes);
    int (*cfg_load)(void *ctx, uint8_t *out, uint32_t cap, uint32_t *out_bytes);
    int (*cfg_store)(void *ctx, const uint8_t *data, uint32_t bytes, FxZ63Fn3SaveDiag *diag);
    uint32_t (*setting_get)(void *ctx, uint32_t key);
    uint32_t (*setting_set)(void *ctx, uint32_t key, uint32_t value);
} FxZ63Fn3Ops;

_Static_assert(sizeof(FxZ63Fn3Range) == 16u, "Z63 Fn3 range ABI");
_Static_assert(sizeof(FxZ63Fn3Word) == 16u, "Z63 Fn3 word ABI");
_Static_assert(sizeof(FxZ63Fn3Patch) == 16u, "Z63 Fn3 patch ABI");
_Static_assert(sizeof(FxZ63Fn3Block) == 16u, "Z63 Fn3 block ABI");
_Static_assert(sizeof(FxZ63Fn3Setting) == 8u, "Z63 Fn3 setting ABI");
_Static_assert(sizeof(FxZ63Fn3ReportState) == 16u, "Z63 Fn3 report state ABI");
_Static_assert(sizeof(FxZ63Fn3Status) == 60u, "Z63 Fn3 status ABI");

void fx_z63_fn3_tick(void);
void fx_z63_fn3_set_ops(const FxZ63Fn3Ops *ops);
const FxZ63Fn3SaveDiag *fx_z63_fn3_save_diag(void);
void fx_z63_fn3_status_snapshot(FxZ63Fn3Status *out);
uint32_t fx_z63_fn3_sites_present(void);
uint32_t *fx_z63_fn3_report_slot(void);

#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
void fx_z63_fn3_test_reset(void);
#endif

#endif
