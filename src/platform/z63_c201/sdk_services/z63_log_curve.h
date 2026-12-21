#ifndef FENESTRA_Z63_SDK_LOG_CURVE_H
#define FENESTRA_Z63_SDK_LOG_CURVE_H

#include <stdint.h>
#include "z63_platform.h"
#include "h265_log3g10.h"

/*
 * z63.log_curve SDK service: the single write path for the H.265 Log
 * type caves. Domain code calls these entry points instead of the
 * *_io primitives declared in h265_log3g10.h; the caller supplies an
 * authorized io backend, so no raw address write capability is ever
 * exposed to EL0 modules. detect/apply/restore snapshot and rollback
 * semantics of the underlying primitives are preserved unchanged.
 */
int z63_svc_log_curve_detect(const z63_mem_io_t *io);
int z63_svc_log_curve_apply(const z63_mem_io_t *io, uint32_t type);
int z63_svc_log_curve_apply_custom(const z63_mem_io_t *io, uint32_t type,
                                   const uint16_t curve[229]);
int z63_svc_log_curve_restore(const z63_mem_io_t *io, uint32_t type);
/* Apply a caller-supplied 229-point curve. name may be NULL to use the
 * built-in name for type, or a NUL-terminated string of at most 11 chars. */
int z63_svc_log_curve_apply_named(const z63_mem_io_t *io, uint32_t type,
                                  const uint16_t curve[229], const char *name);
int z63_svc_log_curve_snapshot(const z63_mem_io_t *io,
                               z63_log_snapshot_t *out);
int z63_svc_log_curve_rollback(const z63_mem_io_t *io,
                               const z63_log_snapshot_t *snapshot);
int z63_svc_log_curve_verify_slots(const z63_mem_io_t *io, uint32_t type);

#endif
