#ifndef Z63_PLATFORM_H
#define Z63_PLATFORM_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Loader-agnostic platform abstraction for Z63-Ultra core modules.
 * Implemented by adapters/nloader/ (.nlb, ABI 5..9) and later adapters/fenestra/ (.wlm).
 */

/* Platform capability flags discovered at runtime from the loader ABI. */
#define Z63_CAP_FS_WRITE     (1u << 0)
#define Z63_CAP_CODE_PATCH   (1u << 1)
#define Z63_CAP_CODE_HOOK    (1u << 2)
#define Z63_CAP_UI_LIST      (1u << 3)
#define Z63_CAP_UI_ROWS      (1u << 4)
#define Z63_CAP_UI_CAUTION   (1u << 5)
#define Z63_CAP_EVENT_QUEUE  (1u << 6)
#define Z63_CAP_INPUT_POLL   (1u << 7)
#define Z63_CAP_TIMER        (1u << 8)

/* File open modes matching NLoader ABI 5 (NLR_OPEN_*). */
#define Z63_FS_READ   0u
#define Z63_FS_WRITE  1u
#define Z63_FS_UPDATE 2u

typedef uint16_t (*z63_read16_fn)(void *ctx, uint64_t addr);
typedef void     (*z63_write16_fn)(void *ctx, uint64_t addr, uint16_t val);
typedef uint32_t (*z63_read32_fn)(void *ctx, uint64_t addr);
typedef void     (*z63_write32_fn)(void *ctx, uint64_t addr, uint32_t val);
typedef int32_t  (*z63_patch32_fn)(void *ctx, uint64_t addr, uint32_t insn);
typedef int32_t  (*z63_patch_block_fn)(void *ctx, uint64_t addr, const void *bytes, uint32_t len);
typedef uint64_t (*z63_read64_fn)(void *ctx, uint64_t addr);
typedef void     (*z63_write64_fn)(void *ctx, uint64_t addr, uint64_t val);
typedef int      (*z63_writable_fn)(void *ctx, uint64_t addr, uint32_t len);

typedef struct z63_mem_io {
    z63_read16_fn      read16;
    z63_write16_fn     write16;
    z63_read32_fn      read32;
    z63_write32_fn     write32;
    z63_patch32_fn     patch32;
    z63_patch_block_fn patch_block;
    z63_read64_fn      read64;
    z63_write64_fn     write64;
    void              *ctx;
    /* Optional write preflight: 1 = the range can be written (directly or via
     * the verified read-only alias path), 0 = refuse before the first write. */
    z63_writable_fn    writable;
} z63_mem_io_t;

typedef struct z63_platform {
    const char  *loader_name; /* e.g. "nloader", "fenestra" */
    uint32_t     loader_abi;  /* runtime ABI version reported by loader */
    uint32_t     fw_version;  /* 200 (C2.00) or 201 (C2.01) */
    uint32_t     caps;        /* bitmask of Z63_CAP_* */
    z63_mem_io_t mem;

    void (*log)(const char *fmt, ...);
    int  (*fs_open)(const char *path, uint32_t flags);
    int  (*fs_write)(int fd, const void *buf, uint32_t len);
    int  (*fs_close)(int fd);

    int  (*ui_draw_text)(int x, int y, const char *text);
    int  (*ui_present)(void);
    int32_t (*ui_list)(const char *title, const char *const *rows,
                       uint32_t count, uint32_t selected);

    uint32_t (*time_ms)(void);
    void (*sleep_ms)(uint32_t ms);
} z63_platform_t;

#ifdef __cplusplus
}
#endif

#endif /* Z63_PLATFORM_H */
