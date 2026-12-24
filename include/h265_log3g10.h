#ifndef Z63_H265_LOG3G10_H
#define Z63_H265_LOG3G10_H

#include <stdint.h>
#include "z63_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z63_LOG3G10_CAVE_SIZE 0x800u
#define Z63_LOG_SLOT_COUNT 3u
#define Z63_LOG3G10_ERR_PREIMAGE (-1)
#define Z63_LOG3G10_ERR_MAPPING  (-2)
#define Z63_LOG3G10_ERR_IO       (-3)
#define Z63_LOG3G10_ERR_ROLLBACK (-4)
#define Z63_LOG_TYPE_NLOG 0u
#define Z63_LOG_TYPE_SLOG3 1u
#define Z63_LOG_TYPE_LOG3G10 2u
#define Z63_LOG_TYPE_COUNT 3u
#define Z63_LOG_GAMUT_ROWS 4u
#define Z63_LOG_CCT_ROWS 11u
#define Z63_LOG_GAIN_ENTRIES 7u

/* Read-only snapshot of the M1 colour-matrix producer (0x4111CD60).
 * gamut[i] is the stock gamut row i at 0xA029E8E06 + i*0x12 (idx 2 = N-Log),
 * cct is the row the last probe hit selected at 0xA029E8D40 + idx*0x12 and
 * gain[] the scalar table at 0xA029E8E4E. rsum/csum are the row and column
 * sums of the stored row-major arrays; nothing here writes firmware memory. */
typedef struct z63_log_gamut_probe {
    uint32_t hits;
    uint32_t nlog_flag;
    uint32_t gamut_idx;
    uint32_t cct_idx;
    uint32_t cct_scale;   /* cfg[+0x126] */
    uint32_t gain_idx;    /* cfg[+0xbc] */
    uint64_t cfg_va;
    int16_t gamut[Z63_LOG_GAMUT_ROWS][9];
    int32_t gamut_rsum[Z63_LOG_GAMUT_ROWS][3];
    int32_t gamut_csum[Z63_LOG_GAMUT_ROWS][3];
    int16_t cct[9];
    int32_t cct_rsum[3];
    int32_t cct_csum[3];
    int16_t gain[Z63_LOG_GAIN_ENTRIES];
} z63_log_gamut_probe_t;

/*
 * Inspect the C2.01 Log slots and the W2 caves [0x416F1000..0x416F2000).
 * Both custom Logs ride the stock N-Log carrier (tone 2) with three
 * bl-memcpy call-site swaps: 0x411272D0 swaps all six rows inside
 * 0x41127250 when x1 == stock N-Log row 0 (0xA029E93CC), and the two caller
 * memcpys (0x411216B4 / 0x411258D4) swap the seventh slot (+0x16a2) when
 * x1 == stock N-Log row 1 (0xA029EA808). The stock N-Log template, PCID,
 * and colr box stay untouched. No gamut matrix is applied by these hooks.
 * Returns:
 *   0 = stock (OFF)
 *   1 = armed (229-pt rows in the six + seventh slots)
 *  -1 = foreign/corrupted words or cave collision
 */
int z63_log3g10_detect_io(const z63_mem_io_t *io);

/*
 * Apply (enable != 0) or disarm back to stock (enable == 0) H.265 Log3G10
 * on Nikon Z6III C2.01.
 * Returns 0 on success, -1 on pre-flight mismatch/invalid args, or negative io error.
 */
int z63_log3g10_apply_io(const z63_mem_io_t *io, int enable);

/*
 * Generalized H.265 Log type state:
 *   0 = N-Log / stock, 1 = S-Log3, 2 = Log3G10, or -1 on mismatch.
 */
int z63_log_type_detect_io(const z63_mem_io_t *io);

/*
 * Apply type 1 (S-Log3) or 2 (Log3G10) in the inactive cave, then switch the
 * three verified bl-memcpy slots (0x411272D0, 0x411216B4, 0x411258D4). All
 * three sites are patched with `bl` (never `b`) so x30 returns cleanly after
 * the tail-branch to memcpy. The former record-only M1 probe stays stock:
 * the executable cave is RX, so its trampoline cannot store a record there.
 * Type 0 restores all stock slots and zero caves. Both caves and every slot
 * are snapshotted and rollback is verified.
 */
int z63_log_type_apply_io(const z63_mem_io_t *io, uint32_t type);
int z63_log_type_apply_custom_curve_io(const z63_mem_io_t *io,
                                       const uint16_t curve[229]);
int z63_log_type_apply_custom_curve_for_type_io(const z63_mem_io_t *io,
                                               uint32_t type,
                                               const uint16_t curve[229]);
int z63_log_type_restore_custom_io(const z63_mem_io_t *io, uint32_t type);
/* Camera-side transaction helpers: apply a plugin-supplied 229-point curve
 * with the built-in or a caller-provided name, snapshot both caves and the
 * three slot words, verify the active slot set, and restore the snapshot. */
int z63_log_type_apply_custom_named_io(const z63_mem_io_t *io, uint32_t type,
                                       const uint16_t curve[229],
                                       const char *name);
typedef struct z63_log_snapshot {
    uint32_t slot[Z63_LOG_SLOT_COUNT];
    uint8_t cave[2][Z63_LOG3G10_CAVE_SIZE];
} z63_log_snapshot_t;
int z63_log_type_snapshot_io(const z63_mem_io_t *io, z63_log_snapshot_t *out);
int z63_log_type_rollback_io(const z63_mem_io_t *io,
                             const z63_log_snapshot_t *snapshot);
/* Returns 0 when the three slot words match the requested type's active set
 * (stock words for type 0). Unlike detect, it does not rebuild the cave. */
int z63_log_type_verify_slots_io(const z63_mem_io_t *io, uint32_t type);

#ifndef FX_Z63_DEV_DIAG
#if defined(__aarch64__)
#define FX_Z63_DEV_DIAG 0
#else
#define FX_Z63_DEV_DIAG 1
#endif
#endif

/* Runtime evidence written by the injected Log curve cave. */
#if FX_Z63_DEV_DIAG
uint32_t fx_z63_log_curve_hits(uint32_t type);
uint32_t fx_z63_log_curve_copies(uint32_t type);
uint32_t fx_z63_log_colr_len_hits(uint32_t type);
uint32_t fx_z63_log_colr_payload_writes(uint32_t type);
void fx_z63_log_curve_reset(void);

/*
 * Host reader for the former record-only M1 probe and the three RAM tables.
 * The live patch leaves slot 10 stock, so DIAG reports none until the record
 * is moved to a writable buffer. Returns -1 when hits == 0 or the recorded
 * cfg pointer is not a DDR address.
 */
int z63_log_gamut_probe_io(const z63_mem_io_t *io, z63_log_gamut_probe_t *out);
#else
static inline uint32_t fx_z63_log_curve_hits(uint32_t type) { (void)type; return 0u; }
static inline uint32_t fx_z63_log_curve_copies(uint32_t type) { (void)type; return 0u; }
static inline uint32_t fx_z63_log_colr_len_hits(uint32_t type) { (void)type; return 0u; }
static inline uint32_t fx_z63_log_colr_payload_writes(uint32_t type) { (void)type; return 0u; }
static inline void fx_z63_log_curve_reset(void) {}
static inline int z63_log_gamut_probe_io(const z63_mem_io_t *io, z63_log_gamut_probe_t *out)
{
    (void)io; (void)out;
    return -1;
}
#endif

/* 229-point Log curve (scene light -> Q15 Log code) a LUT is applied on. */
const uint16_t *fx_z63_log_curve_base(uint32_t type);

#ifdef __cplusplus
}
#endif

#endif /* Z63_H265_LOG3G10_H */
