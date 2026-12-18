#ifndef Z63_C201_HEIF_NEFX_PORT_H
#define Z63_C201_HEIF_NEFX_PORT_H

#include <stddef.h>
#include <stdint.h>

#include "../../core/heif_box/heif_box_core.h"
#include "../../core/nefx_merge/nefx_merge_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z63_C201_PORT_BUF_BYTES (72u * 1024u)
#define Z63_C201_STAGE6_SAFE_BEGIN UINT64_C(0x41800000)
#define Z63_C201_STAGE6_SAFE_END UINT64_C(0x451f9000)
#define Z63_C201_PREIMAGE_DEFERRED 1u
#define Z63_C201_PREIMAGE_HOST_VERIFIED 2u
#define Z63_C201_PREIMAGE_FLAGS_UNMAPPED \
    (Z63_C201_PREIMAGE_DEFERRED | Z63_C201_PREIMAGE_HOST_VERIFIED)
#define Z63_C201_MAX_PREIMAGES 16u

typedef enum {
    Z63_PORT_OK = 0,
    Z63_PORT_INVALID,
    Z63_PORT_INTEGRITY,
    Z63_PORT_NO_SPACE,
    Z63_PORT_UNSUPPORTED,
    Z63_PORT_HEIF_ERROR,
    Z63_PORT_NEFX_ERROR,
    Z63_PORT_CANCELLED,
    Z63_PORT_IO_ERROR,
    Z63_PORT_BUSY
} z63_c201_port_status;

typedef struct {
    uint64_t address;
    uint32_t bytes;
    uint32_t flags;
    uint8_t sha256[32];
} z63_c201_preimage;

typedef struct {
    z63_c201_preimage entries[Z63_C201_MAX_PREIMAGES];
    uint32_t count;
} z63_c201_preimage_table;

/* Read-only memory reader used by the preimage verifier. */
typedef int (*z63_c201_read_fn)(void *ctx, uint64_t address, uint8_t *dst, size_t bytes);

/* Stock C2.01 op 0x33 single-frame submit contract:
 * desc[0] = frame address (16-byte aligned), desc[1] = byte length (in) /
 * actual encoded bytes (out), desc[2] = 0x18 or 0x1c, desc[3] = 1. */
typedef struct {
    uint64_t frame_addr;
    uint32_t byte_len;
    uint32_t flags; /* 0x18 or 0x1c */
    uint32_t count; /* 1 */
} z63_c201_hevc_submit_desc;

typedef struct {
    uint8_t storage[Z63_C201_PORT_BUF_BYTES];
    size_t capacity;
    size_t used;
    uint32_t active;
    uint32_t cancelled;
    /* NEFX streaming transaction staging inside the same 72 KiB buffer. */
    uint64_t expected_len;
    uint64_t staged_len;
    uint8_t *published;
    size_t published_len;
} z63_c201_port_ctx;

void z63_c201_port_init(z63_c201_port_ctx *ctx);
int z63_c201_window_flags(uint64_t address, uint32_t bytes);
int z63_c201_stage6_mapped(uint64_t address, uint32_t bytes);

z63_c201_port_status z63_c201_preimage_verify(
    const z63_c201_preimage_table *table,
    z63_c201_read_fn read, void *read_ctx);

/* HEVC Still submit validation + SHA-256 preimage gate before any MMIO op. */
z63_c201_port_status z63_c201_hevc_submit_validate(
    z63_c201_port_ctx *ctx,
    const z63_c201_preimage_table *preimages,
    z63_c201_read_fn read, void *read_ctx,
    const z63_c201_hevc_submit_desc *desc);

/* Package a validated 10-bit Main 10 HEVC primary (+ optional thumbnail)
 * into the caller's 72 KiB fixed buffer. Adobe RGB / ICC synthesis is
 * fail-closed. Returns Z63_PORT_NO_SPACE if the file exceeds 72 KiB. */
z63_c201_port_status z63_c201_heif_package(
    z63_c201_port_ctx *ctx,
    const z63_c201_preimage_table *preimages,
    z63_c201_read_fn read, void *read_ctx,
    const heif_box_image *primary,
    const heif_box_image *thumbnail,
    const uint8_t **out_data, size_t *out_size);

/* Stream a registered 4/8/16/32-frame NEFX Bayer/RGB merge into the same
 * 72 KiB fixed buffer with begin/stage/commit/abort transactional semantics. */
z63_c201_port_status z63_c201_nefx_stream(
    z63_c201_port_ctx *ctx,
    const z63_c201_preimage_table *preimages,
    z63_c201_read_fn read, void *read_ctx,
    const nefx_job *job,
    const nefx_source *source,
    const nefx_observer *observer,
    const uint8_t **out_data, size_t *out_size,
    nefx_status *merge_status);

#ifdef __cplusplus
}
#endif
#endif
