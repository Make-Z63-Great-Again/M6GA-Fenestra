#ifndef HEIF_BOX_CORE_H
#define HEIF_BOX_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HEIF_BOX_OK = 0,
    HEIF_BOX_INVALID,       /* bad argument, dimensions, pointer/length, or overlap */
    HEIF_BOX_UNSUPPORTED,   /* no supported representation for this variant */
    HEIF_BOX_MALFORMED,     /* inconsistent or structurally invalid HEVC */
    HEIF_BOX_LIMIT,         /* 32-bit container or bounded configuration exceeded */
    HEIF_BOX_NO_SPACE
} heif_box_status;

typedef enum {
    HEIF_BOX_SRGB = 1,      /* CICP primaries 1, transfer 13 */
    HEIF_BOX_BT709 = 2,     /* CICP primaries 1, transfer 1 */
    HEIF_BOX_ADOBE_RGB = 3  /* deliberately unsupported; no ICC is synthesized */
} heif_box_profile;

/* H.273 matrix coefficients for the actual encoded Y'CbCr transport. */
typedef enum {
    HEIF_BOX_MATRIX_BT709 = 1,
    HEIF_BOX_MATRIX_BT470BG = 5,
    HEIF_BOX_MATRIX_SMPTE170M = 6,
    HEIF_BOX_MATRIX_BT2020_NCL = 9
} heif_box_matrix;

typedef struct {
    const uint8_t *hvcc;
    size_t hvcc_size;
    const uint8_t *sample;
    size_t sample_size;
    uint32_t width;
    uint32_t height;
    heif_box_profile profile;
    heif_box_matrix matrix;
    uint8_t full_range;
} heif_box_image;

/*
 * Input: genuine 10-bit 4:2:0 HEVC Main 10, independent still image, single layer,
 * one VPS/SPS/PPS in a complete hvcC record (box payload only), and one IRAP access
 * unit with four-byte big-endian NAL lengths and no in-band VPS/SPS/PPS.
 * width/height are visible SPS dimensions after conformance cropping. Profile,
 * matrix and range must match the producer's signal and any explicit HEVC VUI.
 * This is not an encoder, colour converter, or full HEVC stream validator.
 *
 * Pass NULL for an absent thumbnail. The thumbnail must fit within the primary
 * and be smaller in at least one dimension. Any rejected input aborts the file.
 * Buffers provided by the caller must cover their declared lengths and stay
 * immutable throughout a call. Inputs may share read-only storage. For measure,
 * required must point to a separate size_t. Measure changes it only on success.
 *
 * Write puts exactly the measured number of bytes in dst; the rest is untouched.
 * No destination bytes are changed on any returned error. The output region
 * must not overlap input buffers or descriptors. There is no heap, I/O, or
 * global mutable state. The stream uses classic 32-bit sizes/absolute offsets.
 */
heif_box_status heif_box_measure(const heif_box_image *primary,
                                 const heif_box_image *thumbnail,
                                 size_t *required);
heif_box_status heif_box_write(const heif_box_image *primary,
                               const heif_box_image *thumbnail,
                               uint8_t *dst, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
