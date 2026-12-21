#ifndef Z63_H265_LOG3G10_H
#define Z63_H265_LOG3G10_H

#include <stdint.h>
#include "z63_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z63_LOG3G10_CAVE_SIZE 0x800u
#define Z63_LOG3G10_ERR_PREIMAGE (-1)
#define Z63_LOG3G10_ERR_MAPPING  (-2)
#define Z63_LOG3G10_ERR_IO       (-3)
#define Z63_LOG3G10_ERR_ROLLBACK (-4)
#define Z63_LOG_TYPE_NLOG 0u
#define Z63_LOG_TYPE_SLOG3 1u
#define Z63_LOG_TYPE_LOG3G10 2u
#define Z63_LOG_TYPE_COUNT 3u

/*
 * Inspect the C2.01 Log slots and the W2 caves [0x416F1000..0x416F2000).
 * Both custom Logs ride the stock N-Log carrier (tone 2): the curve producer
 * 0x41127250 swaps its six rows and the two caller memcpys swap the seventh
 * (+0x16a2) when cfg[+0x31] == 1; nothing is written into the MOV colour
 * boxes. The tone/ PictureControl slots only pass stock through.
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
 * ten verified slots; type 0 restores all stock slots and zero caves.  Both
 * caves and every slot are snapshotted and rollback is verified.
 */
int z63_log_type_apply_io(const z63_mem_io_t *io, uint32_t type);
int z63_log_type_apply_custom_curve_io(const z63_mem_io_t *io,
                                       const uint16_t curve[229]);
int z63_log_type_apply_custom_curve_for_type_io(const z63_mem_io_t *io,
                                               uint32_t type,
                                               const uint16_t curve[229]);
int z63_log_type_restore_custom_io(const z63_mem_io_t *io, uint32_t type);

#ifdef __cplusplus
}
#endif

#endif /* Z63_H265_LOG3G10_H */
