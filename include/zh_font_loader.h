#ifndef Z63_ZH_FONT_LOADER_H
#define Z63_ZH_FONT_LOADER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    Z63_FONT_TABLE_ENTRIES = 24u,
    Z63_FONT_FID_ZH_CN = 2u,
    Z63_FONT_CACHE_MAX = 24u,
    Z63_FONT_CACHE_SAFE_LIMIT = 23u,
    Z63_FONT_HIF_MIN_BYTES = 52u,
    Z63_FONT_HIF_MAX_BYTES = 4u * 1024u * 1024u,
    Z63_FONT_BLOCK_MAGIC = 0x5A48464Eu, /* "ZHFN" */
    Z63_FONT_READ_CHUNK = 32768u
};

#define Z63_FONT_DEFAULT_PATH "FONTS/ZH_CN.HIF"

/* Nikon Z6III C2.01 live RAM addresses for runtime font table / cache swap. */
#define Z63_C201_FONT_PTRS_SLOT  0x0A0305F958ULL
#define Z63_C201_FONT_SIZES_SLOT 0x0A0305F960ULL
#define Z63_C201_STOCK_FONT_PTRS 0x42E99C88ULL
#define Z63_C201_STOCK_FONT_SIZES 0x42E99D48ULL
#define Z63_C201_FONT_CACHE_BASE 0x0A02FC0D80ULL

enum z63_font_status {
    Z63_FONT_OK = 0,
    Z63_FONT_OK_ALREADY_ACTIVE = 1,
    Z63_FONT_OK_REUSED_CACHE = 2,
    Z63_FONT_ERR_INVALID_ARG = -1,
    Z63_FONT_ERR_NOT_ACTIVE = -2,
    Z63_FONT_ERR_CACHE_FULL = -3,
    Z63_FONT_ERR_OPEN = -4,
    Z63_FONT_ERR_SIZE = -5,
    Z63_FONT_ERR_ALLOC = -6,
    Z63_FONT_ERR_READ = -7,
    Z63_FONT_ERR_FORMAT = -8,
    Z63_FONT_ERR_CORRUPT = -9
};

/*
 * Single persistent 64-byte-aligned block header placed immediately before the
 * loaded HIF bytes in memory. Total size is strictly 0x140 (320) bytes so that
 * `(uint8_t *)(hdr + 1)` remains 64-byte cache-line aligned.
 */
struct z63_font_block_hdr {
    uint64_t ram_ptrs[Z63_FONT_TABLE_ENTRIES];   /* +0x000 (192 B) */
    uint32_t ram_sizes[Z63_FONT_TABLE_ENTRIES];  /* +0x0C0 ( 96 B) */
    uint32_t magic;                              /* +0x120 (  4 B) */
    uint32_t hif_size;                           /* +0x124 (  4 B) */
    uint64_t stock_ptrs_va;                      /* +0x128 (  8 B) */
    uint64_t stock_sizes_va;                     /* +0x130 (  8 B) */
    void *raw_alloc;                             /* +0x138 (  8 B) */
};

_Static_assert(sizeof(void *) == 8u, "Z63 font loader requires 64-bit pointers");
_Static_assert(offsetof(struct z63_font_block_hdr, ram_ptrs) == 0x000u, "ram_ptrs offset");
_Static_assert(offsetof(struct z63_font_block_hdr, ram_sizes) == 0x0C0u, "ram_sizes offset");
_Static_assert(offsetof(struct z63_font_block_hdr, magic) == 0x120u, "magic offset");
_Static_assert(offsetof(struct z63_font_block_hdr, hif_size) == 0x124u, "hif_size offset");
_Static_assert(offsetof(struct z63_font_block_hdr, stock_ptrs_va) == 0x128u, "stock_ptrs offset");
_Static_assert(offsetof(struct z63_font_block_hdr, stock_sizes_va) == 0x130u, "stock_sizes offset");
_Static_assert(offsetof(struct z63_font_block_hdr, raw_alloc) == 0x138u, "raw_alloc offset");
_Static_assert(sizeof(struct z63_font_block_hdr) == 0x140u, "block header must be 320 B");

/* Layout matching C2.01 0x0A02FC0D90 + i * 0x28. */
struct z63_font_cache_entry {
    uint64_t handle;     /* +0x00 */
    uint32_t fid;        /* +0x08 */
    uint32_t _pad0;      /* +0x0C */
    uint64_t font_ptr;   /* +0x10 */
    uint32_t font_size;  /* +0x18 */
    uint32_t _pad1[3];   /* +0x1C */
};

_Static_assert(offsetof(struct z63_font_cache_entry, handle) == 0x00u, "entry.handle");
_Static_assert(offsetof(struct z63_font_cache_entry, fid) == 0x08u, "entry.fid");
_Static_assert(offsetof(struct z63_font_cache_entry, font_ptr) == 0x10u, "entry.font_ptr");
_Static_assert(offsetof(struct z63_font_cache_entry, font_size) == 0x18u, "entry.font_size");
_Static_assert(sizeof(struct z63_font_cache_entry) == 0x28u, "entry must be 40 B");

/* Layout matching C2.01 0x0A02FC0D80. */
struct z63_font_cache {
    uint32_t count;      /* +0x00 */
    uint32_t _pad[3];    /* +0x04 */
    struct z63_font_cache_entry entries[Z63_FONT_CACHE_MAX]; /* +0x10 */
};

_Static_assert(offsetof(struct z63_font_cache, entries) == 0x10u, "cache.entries");

struct z63_font_ops {
    volatile uint64_t *ptrs_slot;
    volatile uint64_t *sizes_slot;
    uint64_t stock_ptrs_va;
    uint64_t stock_sizes_va;
    volatile const struct z63_font_cache *cache;

    int (*fs_open)(void *ctx, const char *path);
    int64_t (*fs_seek_end)(void *ctx, int fd);
    int (*fs_seek_set)(void *ctx, int fd, uint32_t off);
    int (*fs_read)(void *ctx, int fd, void *buf, uint32_t len);
    void (*fs_close)(void *ctx, int fd);

    void *(*alloc_persist)(void *ctx, uint32_t bytes);
    void (*free_persist)(void *ctx, void *ptr);

    /* Optional short-lived DMA bounce buffer (Z63_FONT_READ_CHUNK + 64 bytes).
     * When both are set, fs_read lands in the bounce buffer, then the bytes
     * are copied into the persistent block; the bounce buffer is freed before
     * the font tables are published. */
    void *(*alloc_dma_tmp)(void *ctx, uint32_t bytes);
    void (*free_dma_tmp)(void *ctx, void *ptr);

    void (*dcache_inv_pre)(void *addr, uint32_t len);
    void (*dcache_inv_post)(void *addr, uint32_t len);
    void (*dcache_clean)(void *addr, uint32_t len);
    void (*mem_barrier)(void);

    void *ctx;
};

struct z63_font_status_info {
    int active;
    uint32_t cache_count;
    int has_cached_custom;
    uint64_t active_fid2_ptr;
    uint32_t active_fid2_size;
};

/** Validate the structural integrity of a loaded HIF binary buffer. */
int z63_font_validate_hif(const uint8_t *buf, uint32_t size);

/** Return 1 if the custom Simplified Chinese font table is currently active, else 0. */
int z63_font_is_active(const struct z63_font_ops *ops);

/**
 * Return 1 when `cp` is renderable with the font that is live right now:
 * the active custom fid=2 HIF cmap when the custom font is active, otherwise
 * 1 (stock font, outside this loader's knowledge). 0 only for a missing
 * glyph in the active custom font.
 */
int z63_font_glyph_present(const struct z63_font_ops *ops, uint32_t cp);

/** Query live font table & cache status without modifying firmware state. */
int z63_font_query(const struct z63_font_ops *ops, struct z63_font_status_info *out);

/**
 * Enable custom ZH_CN.HIF for fid=0x02, reusing any valid cached resident block
 * when available or loading `path` into persistent memory otherwise.
 */
int z63_font_enable(const struct z63_font_ops *ops, const char *path);

/**
 * Restore Nikon stock font table pointers for fid=0x02. Never frees a custom
 * font buffer if Nikon's live font cache already retains a handle pointing into it.
 */
int z63_font_restore_stock(const struct z63_font_ops *ops);

#ifdef __cplusplus
}
#endif

#endif /* Z63_ZH_FONT_LOADER_H */
