#include "z63_log_curve.h"
#include "h265_log3g10.h"

int z63_svc_log_curve_detect(const z63_mem_io_t *io)
{
    return z63_log_type_detect_io(io);
}

int z63_svc_log_curve_apply(const z63_mem_io_t *io, uint32_t type)
{
    return z63_log_type_apply_io(io, type);
}

int z63_svc_log_curve_apply_custom(const z63_mem_io_t *io, uint32_t type,
                                   const uint16_t curve[229])
{
    return z63_log_type_apply_custom_curve_for_type_io(io, type, curve);
}

int z63_svc_log_curve_restore(const z63_mem_io_t *io, uint32_t type)
{
    return z63_log_type_restore_custom_io(io, type);
}
