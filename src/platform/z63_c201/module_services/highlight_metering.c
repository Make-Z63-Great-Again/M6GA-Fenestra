/* camera.exposure.highlight v1 on the Z6III C2.01; the service itself is src/services/highlight_metering.c.
 *
 * The camera works out an exposure three times from its own copy of the four fine-tuning values, each brought to
 * 1/192 EV with the same function. The call for highlight-weighted metering is replaced in all three, as if the
 * camera's menu went further:
 *   0x40d82ddc  the live metering, for every frame;
 *   0x40d88578  the same table filled again from a shot's own settings when the shutter is released;
 *   0x40d80364  the exposure program of a shot: one value, already picked by the selected metering.
 * With only the first one a photo kept the camera's own value. The function at 0x40d89458 subtracts the value from
 * the measured brightness and holds the sum of all shifts within 576/192 = 3 EV. Exposure mode 0x20 leaves this out. */
#include "services.h"
#include "firmware.h"
#include "services/highlight_metering.h"

enum { UNIT = 192, PER_SIXTH = UNIT / 6, METERING_HIGHLIGHT = 3, METERINGS = 4 };

/* the camera's menu goes to 1 EV; the metering stops at 3 */
const FxHighlightLimits fx_highlight_limits = {.extra_max = 12, .total_max = 18};

/* All places or none: a live picture that the photo does not follow would mislead. */
uint32_t fx_highlight_place(void)
{
    const uint32_t live = fw_route(UINT64_C(0x40d82ddc), UINT32_C(0x97fbce00));
    const uint32_t shot = fw_route(UINT64_C(0x40d88578), UINT32_C(0x97fbb819));
    const uint32_t program = fw_route(UINT64_C(0x40d80364), UINT32_C(0x97fbd89e));
    return live != FW_ROUTE_READY ? live : shot != FW_ROUTE_READY ? shot : program;
}

static uint32_t selected(uint64_t setting)
{
    const uint32_t value = FW_AT(uint32_t, setting);
    return value >= METERINGS ? HIGHLIGHT_UNKNOWN : value == METERING_HIGHLIGHT ? HIGHLIGHT_YES : HIGHLIGHT_NO;
}
void fx_highlight_selected(uint32_t *photo, uint32_t *video)
{
    *photo = selected(UINT64_C(0xa03f09dac));      /* setting 0x0700052f */
    *video = selected(UINT64_C(0xa03f0ef64));      /* setting 0x07000f27 */
}

/* a value as value / unit EV */
typedef struct { int32_t unit, value; } Fraction;
extern uint32_t fx_z63_highlight_stock_rescale(int32_t unit, Fraction *f);
/* Runs in the metering's tasks instead of the call of the rescale function. */
uint32_t fx_z63_highlight_rescale(int32_t unit, Fraction *f)
{
    const uint32_t done = fx_z63_highlight_stock_rescale(unit, f);
    if ((done & 1u) && f->unit == UNIT) f->value = fx_highlight_value(f->value, PER_SIXTH);
    return done;
}
/* The exposure program: the gate adds the metering this shot uses. */
uint32_t fx_z63_highlight_program(int32_t unit, Fraction *f, uint32_t metering)
{
    return metering == METERING_HIGHLIGHT ? fx_z63_highlight_rescale(unit, f) : fx_z63_highlight_stock_rescale(unit, f);
}

const FxZ63ModuleService fx_z63_highlight_service = {.call = fx_highlight_call, .stop = fx_highlight_stop};
