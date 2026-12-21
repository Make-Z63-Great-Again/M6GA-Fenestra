#include "z63_pixel_shift.h"

#include "../pixel_shift.h"
#include "../port.h"

static FxResult selection_result(const struct FxZ63PortState *port, int ok)
{
    if (ok)
        return FX_OK;
    if (!fx_z63_pixel_shift_allowed(port))
        return FX_CAPABILITY;
    return atomic_load_explicit(&port->pixel_shift.busy, memory_order_acquire)
        ? FX_BUSY : FX_ARGUMENT;
}

FxResult z63_svc_pixel_shift_status(struct FxZ63PortState *port,
                                    FxZ63PixelShiftStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;
    const FxZ63PixelShift *state = &port->pixel_shift;
    status->allowed = fx_z63_pixel_shift_allowed(port) ? 1u : 0u;
    status->group_size = fx_z63_pixel_shift_size(port);
    status->frame_count = state->frame_count;
    status->selected = fx_z63_pixel_shift_selected(port);
    status->busy = atomic_load_explicit(&state->busy, memory_order_acquire);
    status->merge_state = atomic_load_explicit(&state->merge_state, memory_order_acquire);
    status->last_result = atomic_load_explicit(&state->last_result, memory_order_acquire);
    status->progress_staged = atomic_load_explicit(&state->progress_staged, memory_order_acquire);
    status->progress_total = atomic_load_explicit(&state->progress_total, memory_order_acquire);
    return FX_OK;
}

FxResult z63_svc_pixel_shift_cycle_size(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return selection_result(port, fx_z63_pixel_shift_cycle_size(port));
}

FxResult z63_svc_pixel_shift_clear(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return selection_result(port, fx_z63_pixel_shift_clear(port));
}

FxResult z63_svc_pixel_shift_toggle(struct FxZ63PortState *port, uint32_t index)
{
    if (!port || index >= FX_Z63_PIXEL_SHIFT_MAX_FRAMES)
        return FX_ARGUMENT;
    return selection_result(port, fx_z63_pixel_shift_toggle(port, index));
}
