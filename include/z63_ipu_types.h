#ifndef Z63_IPU_TYPES_H
#define Z63_IPU_TYPES_H
#include <stdint.h>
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
typedef enum z63_ipu_slot {
    Z63_IPU_SLOT_PEOPLE = 0, Z63_IPU_SLOT_ANIMAL, Z63_IPU_SLOT_BIRD,
    Z63_IPU_SLOT_VEHICLE, Z63_IPU_SLOT_AIRPLANE, Z63_IPU_SLOT_COUNT
} z63_ipu_slot_t;
typedef enum z63_ipu_state {
    Z63_IPU_STATE_ERR = -1, Z63_IPU_STATE_STOCK = 0, Z63_IPU_STATE_OPT = 1,
    Z63_IPU_STATE_BIRD_V2 = 2, Z63_IPU_STATE_BIRD_V3 = 3,
    Z63_IPU_STATE_CUSTOM = 4, Z63_IPU_STATE_BIRD_V3_CAL = 5,
    Z63_IPU_STATE_BIRD_V4 = 6
} z63_ipu_state_t;
typedef enum z63_ipu_variant {
    Z63_IPU_VARIANT_STOCK = 0, Z63_IPU_VARIANT_OPT = 1,
    Z63_IPU_VARIANT_BIRD_V2 = 2, Z63_IPU_VARIANT_BIRD_V3 = 3,
    Z63_IPU_VARIANT_BIRD_V3_CAL = 4, Z63_IPU_VARIANT_BIRD_V4 = 5,
    Z63_IPU_VARIANT_COUNT = 6
} z63_ipu_variant_t;
enum z63_ipu_err {
    Z63_IPU_OK = 0, Z63_IPU_ERR_INVALID = -1, Z63_IPU_ERR_NOT_READY = -2,
    Z63_IPU_ERR_BAD_POOL = -3, Z63_IPU_ERR_IO = -4, Z63_IPU_ERR_BAD_HDR = -5,
    Z63_IPU_ERR_BAD_CRC = -6, Z63_IPU_ERR_CMD_MISMATCH = -7,
    Z63_IPU_ERR_BUSY = -8, Z63_IPU_ERR_SHORT_READ = -9,
    Z63_IPU_ERR_POOL_RANGE = -10, Z63_IPU_ERR_DESC_RANGE = -11,
    Z63_IPU_ERR_ENTRY_COUNT = -12, Z63_IPU_ERR_PCNNP_OFF = -13,
    Z63_IPU_ERR_ENTRY_TABLE = -14, Z63_IPU_ERR_ROM_HDR = -15,
    Z63_IPU_ERR_SLOT_RANGE = -16, Z63_IPU_ERR_SLOT_HDR = -17,
    Z63_IPU_ERR_ENTRY_MISS = -18
};
typedef struct z63_ipu_spec {
    z63_ipu_slot_t slot;
    uint32_t model_id;
    uint64_t stock_va;
    uint32_t hoff, plen;
    uint32_t stock_crc32, opt_crc32, alt_crc32, v3_cal_crc32, v4_crc32;
} z63_ipu_spec_t;
typedef struct z63_ipu_ops {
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
} z63_ipu_ops_t;
#endif
