#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "highlight_metering.h"

enum { UNIT = 192, PER_SIXTH = UNIT / 6, METERING_HIGHLIGHT = 3, METERINGS = 4 };

const FxHighlightLimits fx_highlight_limits = {.extra_max = 12, .total_max = 18};

uint32_t fx_highlight_place(void) {
    const uint32_t live = fw_route(Z63_HL_LIVE_SITE, Z63_HL_LIVE_STOCK);
    const uint32_t shot = fw_route(Z63_HL_SHOT_SITE, Z63_HL_SHOT_STOCK);
    const uint32_t program = fw_route(Z63_HL_PROG_SITE, Z63_HL_PROG_STOCK);
    return live != FW_ROUTE_READY ? live : shot != FW_ROUTE_READY ? shot : program;
}

static uint32_t selected(uint64_t setting) {
    const uint32_t value = FW_AT(uint32_t, setting);
    return value >= METERINGS ? HIGHLIGHT_UNKNOWN : value == METERING_HIGHLIGHT ? HIGHLIGHT_YES : HIGHLIGHT_NO;
}

void fx_highlight_selected(uint32_t *photo, uint32_t *video) {
    *photo = selected(Z63_HL_PHOTO_SETTING);
    *video = selected(Z63_HL_VIDEO_SETTING);
}

typedef struct { int32_t unit, value; } Fraction;

static uint32_t stock_rescale(int32_t unit, Fraction *f) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(int32_t, Fraction *))(uintptr_t)Z63_HL_STOCK_RESCALE)(unit, f);
#else
    (void)unit; (void)f;
    return 0u;
#endif
}

uint32_t fx_z63_highlight_rescale(int32_t unit, Fraction *f) {
    const uint32_t done = stock_rescale(unit, f);
    if ((done & 1u) && f->unit == UNIT) f->value = fx_highlight_value(f->value, PER_SIXTH);
    return done;
}

uint32_t fx_z63_highlight_program(int32_t unit, Fraction *f, uint32_t metering) {
    return metering == METERING_HIGHLIGHT ? fx_z63_highlight_rescale(unit, f) : stock_rescale(unit, f);
}

const FxZ63ModuleService fx_z63_highlight_service = {.call = fx_highlight_call, .stop = fx_highlight_stop};
