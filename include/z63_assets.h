#ifndef FX_Z63_ASSETS_H
#define FX_Z63_ASSETS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FX_Z63_ASSETS_BINDING "z63.c201.assets"
#define FX_Z63_ASSETS_VERSION 1u

enum {
    Z63_ASSETS_LOG = 0,
    Z63_ASSETS_FONT = 1,
    Z63_ASSETS_MODEL = 2,
    Z63_ASSETS_GROUPS = 3
};

enum {
    Z63_ASSETS_GET = 0,
    Z63_ASSETS_SET = 1
};

enum {
    Z63_ASSETS_REFRESH = 0,
    Z63_ASSETS_APPLY = 1,
    Z63_ASSETS_RESTORE = 2,
    Z63_ASSETS_LOCK_HOLD = 3,
    Z63_ASSETS_LOCK_RELEASE = 4,
    Z63_ASSETS_UNLOAD = 5
};

enum {
    Z63_ASSETS_SLOT_ANY = 0xffu
};

enum {
    Z63_ASSETS_STATE_ERR = 0xffffffffu,
    Z63_ASSETS_MAGIC = 0x5a415354u /* "ZAST" */
};

enum {
    Z63_ASSETS_DETAIL_LOG_MAPPING  = 0x4c4f4732u, /* "LOG2": no writable cave/slot mapping */
    Z63_ASSETS_DETAIL_LOG_PREIMAGE = 0x4c4f4731u, /* "LOG1": slot/cave preimage mismatch */
    Z63_ASSETS_DETAIL_LOG_IO       = 0x4c4f4733u, /* "LOG3": post-preflight write failure */
    Z63_ASSETS_DETAIL_MODEL_BASE   = 0x4d4f4400u  /* "MOD" + (-z63_ipu_err) */
};

typedef struct {
    uint32_t action;
    uint32_t slot;
    uint32_t mode;
    uint32_t reserved;
} z63_assets_change_t;

_Static_assert(sizeof(z63_assets_change_t) == 16u, "assets change v1");

typedef struct {
    uint32_t magic;
    uint32_t group;
    uint32_t status;
    uint32_t state;
    uint32_t detail;
    uint32_t reserved;
    uint64_t a;
    uint64_t b;
    uint64_t c;
    uint64_t d;
} z63_assets_state_t;

_Static_assert(sizeof(z63_assets_state_t) == 56u, "assets state v1");

enum { Z63_ASSETS_STEPS = 24u };

typedef struct {
    uint32_t group;
    uint32_t action;
    uint32_t slot;
    uint32_t result;
    uint32_t state;
    uint32_t detail;
} z63_assets_step_t;

typedef struct {
    uint32_t magic;
    uint32_t sequence;
    uint32_t count;
    uint32_t done;
    z63_assets_step_t step[Z63_ASSETS_STEPS];
} z63_assets_result_t;

_Static_assert(sizeof(z63_assets_step_t) == 24u, "assets step v1");

/* Diagnostic self-test is gated by a card file. The product menu never
 * creates it; QEMU probes and host fixtures do. */
#define Z63_ASSETS_SELFTEST_PATH "A:\\FENESTRA\\ASSETS.SELFTEST"
#define Z63_ASSETS_FONT_PATH "A:\\FENESTRA\\FONTS\\ZH_CN.HIF"
#define Z63_ASSETS_MODEL_DIR "A:\\FENESTRA\\MODELS\\"

/* Backend hooks shared by the Port and its host fixture. */
#include "z63_ipu_types.h"
#include "zh_font_loader.h"
#include "z63_platform.h"

typedef struct {
    int (*open)(void *ctx, const char *path);
    int (*size)(void *ctx, int fd, uint32_t *bytes);
    int (*seek_set)(void *ctx, int fd, uint32_t off);
    int (*read)(void *ctx, int fd, void *buf, uint32_t len);
    void (*close)(void *ctx, int fd);
    void *ctx;
} z63_assets_files_t;

typedef struct {
    z63_mem_io_t log;
    struct z63_font_ops font;
    z63_ipu_ops_t model;
    z63_assets_files_t files;
    int (*selftest)(void);
    int (*mtx_hold)(void);
    void (*mtx_release)(void);
    void *ctx;
} z63_assets_backend_t;

/* Native Port checklist used by the C2.01 service and by host fixtures. */
void fx_z63_assets_backend_init(z63_assets_backend_t *backend);

#ifndef __aarch64__
/* A host fixture supplies the complete backend and the Port state. */
void fx_test_z63_assets_backend(z63_assets_backend_t *backend);
#endif

#ifdef __cplusplus
}
#endif

#endif /* FX_Z63_ASSETS_H */
