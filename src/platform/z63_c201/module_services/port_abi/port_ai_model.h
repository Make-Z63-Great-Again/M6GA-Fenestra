/* camera.ai.model v1: plugin-owned subject/variant policy backed by the
 * Port's privileged IPU detect/apply/restore primitives. Wire ABI matches
 * M6GA-Plugins plugins/ai_model_switch/include/fenestra_z63_sdk.h byte-for-byte. */
#ifndef FENESTRA_PORT_AI_MODEL_H
#define FENESTRA_PORT_AI_MODEL_H

#include <stdint.h>

#define FX_Z63_AI_MODEL_BINDING "camera.ai.model"
#define FX_Z63_AI_MODEL_VERSION 1u

enum {
    FX_Z63_AI_STATUS      = 0u,
    FX_Z63_AI_DETECT      = 1u,
    FX_Z63_AI_APPLY       = 2u,
    FX_Z63_AI_RESTORE     = 3u,
    FX_Z63_AI_RESTORE_ALL = 4u,
    FX_Z63_AI_PUBLISH     = 5u
};

enum {
    FX_Z63_AI_AUTO = 0u,
    FX_Z63_AI_PEOPLE,
    FX_Z63_AI_ANIMAL,
    FX_Z63_AI_BIRD,
    FX_Z63_AI_VEHICLE,
    FX_Z63_AI_AIRPLANE,
    FX_Z63_AI_OFF,
    FX_Z63_AI_SUBJECT_COUNT
};

enum {
    FX_Z63_AI_SLOT_PEOPLE = 0u,
    FX_Z63_AI_SLOT_ANIMAL,
    FX_Z63_AI_SLOT_BIRD,
    FX_Z63_AI_SLOT_VEHICLE,
    FX_Z63_AI_SLOT_AIRPLANE,
    FX_Z63_AI_SLOT_COUNT
};

enum {
    FX_Z63_AI_VARIANT_STOCK = 0u,
    FX_Z63_AI_VARIANT_OPT,
    FX_Z63_AI_VARIANT_BIRD_V2,
    FX_Z63_AI_VARIANT_BIRD_V3,
    FX_Z63_AI_VARIANT_BIRD_V3_CAL,
    FX_Z63_AI_VARIANT_BIRD_V4,
    FX_Z63_AI_VARIANT_COUNT
};

typedef struct {
    uint64_t stock_va;
    uint32_t slot, model_id, hoff, plen;
    uint32_t stock_crc, opt_crc, alt_crc, v3_cal_crc, v4_crc, reserved;
} FxZ63AiSpec;

typedef struct {
    FxZ63AiSpec spec;
    uint32_t variant, version, payload_crc, reserved;
    char path[64];
} FxZ63AiApply;

typedef struct {
    uint32_t count, reserved;
    FxZ63AiSpec specs[FX_Z63_AI_SLOT_COUNT];
} FxZ63AiRestoreAll;

typedef struct {
    uint32_t subject, variants[FX_Z63_AI_SLOT_COUNT];
    uint32_t active_mask, last_result, last_detail, reserved;
} FxZ63AiMirror;

typedef struct {
    uint32_t revision, pool_id, pool_bytes, used_bytes;
    uint32_t active_slot, state, last_result, detail;
} FxZ63AiStatus;

_Static_assert(sizeof(FxZ63AiSpec) == 48u, "Z63 AI spec ABI");
_Static_assert(sizeof(FxZ63AiApply) == 128u, "Z63 AI apply ABI");
_Static_assert(sizeof(FxZ63AiRestoreAll) == 248u, "Z63 AI restore-all ABI");
_Static_assert(sizeof(FxZ63AiMirror) == 40u, "Z63 AI mirror ABI");
_Static_assert(sizeof(FxZ63AiStatus) == 32u, "Z63 AI status ABI");

/* Z8M1 / PCNNP format and IPU pool validation constants. */
#define Z63_AI_MODEL_DIR         "A:\\FENESTRA\\MODELS\\"
#define Z63_AI_DETAIL_MODEL_BASE UINT32_C(0x4D4F4400) /* "MOD" + (-z63_ipu_err) */

enum {
    Z63_IPU_Z8M1_MAGIC      = 0x314D385Au,
    Z63_IPU_Z8M1_VERSION    = 1u,
    Z63_IPU_Z8M1_HDR_BYTES  = 64u,
    Z63_IPU_PCNNP_MIN_BYTES = 48u,
    Z63_IPU_CMD_HEAD_BYTES  = 16u,
    Z63_IPU_MIN_LOAD_COUNT  = 15u,
    Z63_IPU_MIN_ENTRIES     = 10u,
    Z63_IPU_MAX_ENTRIES     = 32u,
    Z63_IPU_LOCK_RETRIES    = 20u,
    Z63_IPU_LOCK_WAIT_MS    = 10u,
    Z63_IPU_DMA_BUF_BYTES   = 32768u
};

enum {
    Z63_IPU_STATE_ERR         = -1,
    Z63_IPU_STATE_STOCK       = 0,
    Z63_IPU_STATE_OPT         = 1,
    Z63_IPU_STATE_BIRD_V2     = 2,
    Z63_IPU_STATE_BIRD_V3     = 3,
    Z63_IPU_STATE_CUSTOM      = 4,
    Z63_IPU_STATE_BIRD_V3_CAL = 5,
    Z63_IPU_STATE_BIRD_V4     = 6
};

enum {
    Z63_IPU_OK              = 0,
    Z63_IPU_ERR_INVALID     = -1,
    Z63_IPU_ERR_NOT_READY   = -2,
    Z63_IPU_ERR_BAD_POOL    = -3,
    Z63_IPU_ERR_IO          = -4,
    Z63_IPU_ERR_BAD_HDR     = -5,
    Z63_IPU_ERR_BAD_CRC     = -6,
    Z63_IPU_ERR_CMD_MISMATCH = -7,
    Z63_IPU_ERR_BUSY        = -8,
    Z63_IPU_ERR_SHORT_READ  = -9,
    Z63_IPU_ERR_POOL_RANGE  = -10,
    Z63_IPU_ERR_DESC_RANGE  = -11,
    Z63_IPU_ERR_ENTRY_COUNT = -12,
    Z63_IPU_ERR_PCNNP_OFF   = -13,
    Z63_IPU_ERR_ENTRY_TABLE = -14,
    Z63_IPU_ERR_ROM_HDR     = -15,
    Z63_IPU_ERR_SLOT_RANGE  = -16,
    Z63_IPU_ERR_SLOT_HDR    = -17,
    Z63_IPU_ERR_ENTRY_MISS  = -18
};

/* Backend primitive hooks (wired to C2.01 hardware on AArch64 freestanding,
 * injectable on host unit tests). */
typedef struct {
    uint64_t pool_base_ptr_va, desc_ptr_va, load_cnt_va;
    uint64_t pool_lo, pool_hi;
    uint32_t pool_bytes;
    uint64_t (*read_u64)(void *ctx, uint64_t va);
    uint32_t (*read_u32)(void *ctx, uint64_t va);
    void (*read_bytes)(void *ctx, uint64_t va, void *dst, uint32_t len);
    void (*write_bytes)(void *ctx, uint64_t va, const void *src, uint32_t len);
    void (*dcache_clean)(void *ctx, uint64_t va, uint32_t len);
    int (*mtx_trylock)(void *ctx);
    void (*mtx_unlock)(void *ctx);
    void (*sleep_ms)(void *ctx, uint32_t ms);
    int (*fs_open)(void *ctx, const char *path);
    int (*fs_seek_set)(void *ctx, int fd, uint32_t off);
    int (*fs_read)(void *ctx, int fd, void *buf, uint32_t len);
    void (*fs_close)(void *ctx, int fd);
    void *(*alloc_tmp)(void *ctx, uint32_t bytes);
    void (*free_tmp)(void *ctx, void *ptr);
    void *ctx;
} FxZ63AiOps;

void fx_z63_ai_model_tick(void);

#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
void fx_z63_ai_test_set_ops(const FxZ63AiOps *ops);
void fx_z63_ai_test_reset(void);
#endif

#endif /* FENESTRA_PORT_AI_MODEL_H */
