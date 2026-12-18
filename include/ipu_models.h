#ifndef Z63_IPU_MODELS_H
#define Z63_IPU_MODELS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    Z63_IPU_Z8M1_MAGIC      = 0x314D385AU, /* "Z8M1" */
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
    Z63_IPU_SLOT_PEOPLE   = 0,
    Z63_IPU_SLOT_ANIMAL   = 1,
    Z63_IPU_SLOT_BIRD     = 2,
    Z63_IPU_SLOT_VEHICLE  = 3,
    Z63_IPU_SLOT_AIRPLANE = 4,
    Z63_IPU_SLOT_COUNT    = 5
} z63_ipu_slot_t;

typedef enum z63_ipu_state {
    Z63_IPU_STATE_ERR     = -1,
    Z63_IPU_STATE_STOCK   = 0,
    Z63_IPU_STATE_OPT     = 1,
    Z63_IPU_STATE_BIRD_V2 = 2,
    Z63_IPU_STATE_BIRD_V3 = 3,
    Z63_IPU_STATE_CUSTOM  = 4,
    Z63_IPU_STATE_BIRD_V3_CAL = 5,
    Z63_IPU_STATE_BIRD_V4 = 6
} z63_ipu_state_t;

typedef enum z63_ipu_variant {
    Z63_IPU_VARIANT_STOCK       = 0,
    Z63_IPU_VARIANT_OPT         = 1,
    Z63_IPU_VARIANT_BIRD_V2     = 2,
    Z63_IPU_VARIANT_BIRD_V3     = 3,
    Z63_IPU_VARIANT_BIRD_V3_CAL = 4,
    Z63_IPU_VARIANT_BIRD_V4     = 5,
    Z63_IPU_VARIANT_COUNT       = 6
} z63_ipu_variant_t;

enum z63_ipu_err {
    Z63_IPU_OK               = 0,
    Z63_IPU_ERR_INVALID      = -1,
    Z63_IPU_ERR_NOT_READY    = -2,
    Z63_IPU_ERR_BAD_POOL     = -3,
    Z63_IPU_ERR_IO           = -4,
    Z63_IPU_ERR_BAD_HDR      = -5,
    Z63_IPU_ERR_BAD_CRC      = -6,
    Z63_IPU_ERR_CMD_MISMATCH = -7,
    Z63_IPU_ERR_BUSY         = -8,
    Z63_IPU_ERR_SHORT_READ   = -9,
    Z63_IPU_ERR_POOL_RANGE   = -10,
    Z63_IPU_ERR_DESC_RANGE   = -11,
    Z63_IPU_ERR_ENTRY_COUNT  = -12,
    Z63_IPU_ERR_PCNNP_OFF    = -13,
    Z63_IPU_ERR_ENTRY_TABLE  = -14,
    Z63_IPU_ERR_ROM_HDR      = -15,
    Z63_IPU_ERR_SLOT_RANGE   = -16,
    Z63_IPU_ERR_SLOT_HDR     = -17,
    Z63_IPU_ERR_ENTRY_MISS   = -18
};

typedef struct z63_ipu_spec {
    z63_ipu_slot_t slot;
    uint32_t       model_id;
    uint64_t       stock_va;
    uint32_t       hoff;
    uint32_t       plen;
    uint32_t       stock_crc32;
    uint32_t       opt_crc32;
    uint32_t       alt_crc32; /* Bird V3 CRC32 (0 for non-bird slots) */
    uint32_t       v3_cal_crc32; /* Bird V3_CAL CRC32 (0 for non-bird slots) */
    uint32_t       v4_crc32;     /* Bird V4 CRC32 (0 for non-bird slots) */
} z63_ipu_spec_t;

typedef struct z63_z8m1_hdr {
    uint32_t magic;
    uint32_t version;
    uint32_t arch_slot;
    uint32_t payload_len;
    uint32_t payload_crc32;
    uint32_t pcnnp_hoff;
    uint32_t model_id_or_ver;
    uint32_t header_crc32;
} z63_z8m1_hdr_t;

typedef struct z63_ipu_ops {
    uint64_t pool_base_ptr_va;
    uint64_t desc_ptr_va;
    uint64_t load_cnt_va;
    uint64_t pool_lo;
    uint64_t pool_hi;
    uint32_t pool_bytes;

    uint64_t (*read_u64)(void *ctx, uint64_t va);
    uint32_t (*read_u32)(void *ctx, uint64_t va);
    void     (*read_bytes)(void *ctx, uint64_t va, void *dst, uint32_t len);
    void     (*write_bytes)(void *ctx, uint64_t va, const void *src, uint32_t len);
    void     (*dcache_clean)(void *ctx, uint64_t va, uint32_t len);

    int      (*mtx_trylock)(void *ctx); /* optional; returns 1 on lock, 0 if busy */
    void     (*mtx_unlock)(void *ctx);  /* optional */
    void     (*sleep_ms)(void *ctx, uint32_t ms);

    int      (*fs_open)(void *ctx, const char *path);
    int      (*fs_seek_set)(void *ctx, int fd, uint32_t off);
    int      (*fs_read)(void *ctx, int fd, void *buf, uint32_t len);
    void     (*fs_close)(void *ctx, int fd);

    void    *(*alloc_tmp)(void *ctx, uint32_t bytes);
    void     (*free_tmp)(void *ctx, void *ptr);

    void     *ctx;
} z63_ipu_ops_t;

uint32_t z63_ipu_crc32_update(uint32_t crc, const uint8_t *buf, uint32_t len);

const z63_ipu_spec_t *z63_ipu_get_spec(z63_ipu_slot_t slot);

int z63_ipu_variant_valid(z63_ipu_slot_t slot, z63_ipu_variant_t variant);

int z63_ipu_variant_meta(z63_ipu_slot_t slot, z63_ipu_variant_t variant,
                         uint32_t *out_version, uint32_t *out_payload_crc);

const char *z63_ipu_variant_filename(z63_ipu_slot_t slot,
                                     z63_ipu_variant_t variant);

int z63_ipu_validate_z8m1_hdr(const uint8_t hdr[Z63_IPU_Z8M1_HDR_BYTES],
                              const z63_ipu_spec_t *spec,
                              z63_z8m1_hdr_t *out);

int z63_ipu_resolve_slot(const z63_ipu_ops_t *ops,
                         z63_ipu_slot_t slot,
                         uint64_t *out_slot_va);

int z63_ipu_detect_slot(const z63_ipu_ops_t *ops,
                        z63_ipu_slot_t slot,
                        uint32_t *out_crc);

int z63_ipu_apply_file(const z63_ipu_ops_t *ops,
                       z63_ipu_slot_t slot,
                       const char *path);

int z63_ipu_apply_variant_file(const z63_ipu_ops_t *ops,
                               z63_ipu_slot_t slot,
                               z63_ipu_variant_t variant,
                               const char *path);

int z63_ipu_restore_stock(const z63_ipu_ops_t *ops, z63_ipu_slot_t slot);

int z63_ipu_restore_all_stock(const z63_ipu_ops_t *ops);

#ifdef __cplusplus
}
#endif

#endif /* Z63_IPU_MODELS_H */
