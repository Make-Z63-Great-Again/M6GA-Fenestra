/* camera.exposure.highlight v1 on the Z6III C2.01; the service itself is src/services/highlight_metering.c.
 *
 * One firmware place: the call at 0x40d82ddc. The metering takes over four fine-tuning values there for every frame
 * and brings each to 1/192 EV with the same function; this call is the one for highlight-weighted metering. The
 * function at 0x40d89458 subtracts the value from the measured brightness when that metering is selected, and
 * holds the sum of all shifts within 576/192 = 3 EV. Exposure mode 0x20 leaves this step out. */
#include "services.h"
#include "firmware.h"
#include "services/highlight_metering.h"

enum { UNIT = 192, PER_SIXTH = UNIT / 6, METERING_HIGHLIGHT = 3, METERINGS = 4 };

/* the camera's menu goes to 1 EV; the metering stops at 3 */
const FxHighlightLimits fx_highlight_limits = {.extra_max = 12, .total_max = 18};

uint32_t fx_highlight_place(void) { return fw_route(UINT64_C(0x40d82ddc), UINT32_C(0x97fbce00)); }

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
/* Runs in the metering's task instead of the call of the rescale function. */
uint32_t fx_z63_highlight_rescale(int32_t unit, Fraction *f)
{
    const uint32_t done = fx_z63_highlight_stock_rescale(unit, f);
    if ((done & 1u) && f->unit == UNIT) f->value = fx_highlight_value(f->value, PER_SIXTH);
    return done;
}

const FxZ63ModuleService fx_z63_highlight_service = {.call = fx_highlight_call, .stop = fx_highlight_stop};
