#include "z63_prores.h"
#include "../prores.h"

FxResult z63_svc_prores_apply(struct FxZ63PortState *port, uint32_t value,
                              uint32_t movie, int admitted)
{
    if (!port || value > (uint32_t)FX_Z63_PRO_RES_PROXY)
        return FX_ARGUMENT;
    return fx_z63_prores_apply(port, value, movie ? 1u : 0u, admitted ? 1 : 0);
}

FxResult z63_svc_prores_restore(struct FxZ63PortState *port, uint32_t movie)
{
    if (!port)
        return FX_ARGUMENT;
    return fx_z63_prores_restore(port, movie ? 1u : 0u);
}

uint64_t z63_svc_prores_row_bps(uint64_t row_key0, uint64_t row_key1,
                                uint64_t stock_bps)
{
    if (!stock_bps || !row_key0 || !row_key1)
        return stock_bps;
    uint64_t row[3] = {row_key0, row_key1, stock_bps};
    return fx_z63_prores_row_bps(row, stock_bps);
}
