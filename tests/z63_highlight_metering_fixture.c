/* camera.exposure.highlight with a made-up metering: every amount, what is refused, and that the camera's own value
 * is back when the user goes away. */
#include "z63_other_services.h"
#include "port_highlight_metering.h"
#undef NDEBUG
#include <assert.h>
#include <string.h>

static struct { uint64_t at; uint32_t value; } words[6];
static void word(uint64_t at, uint32_t value)
{
    for (unsigned i = 0u; i < 6u; ++i)
        if (!words[i].at || words[i].at == at) { words[i].at = at; words[i].value = value; return; }
    assert(0);
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes);
uint64_t fx_test_ticks(void);
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    for (unsigned i = 0u; i < 6u; ++i)
        if (words[i].at == at && bytes == 4u) return (const volatile uint8_t *)&words[i].value;
    assert(0);
    return 0;
}
uint64_t fx_test_ticks(void) { return 0u; }
/* The other rows of the service table; not used here. */
const FxZ63ModuleService fx_z63_h265_rate_service = {0}, fx_z63_prores_grade_service = {0};
const FxZ63ModuleService fx_z63_ui_theme_service = {0}, fx_z63_power_status_service = {0};

static FxServiceReply a;
static FxResult ask(uint32_t service, uint64_t token, uint32_t op, const void *data, uint32_t bytes)
{
    FxServiceRequest q;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = op; q.bytes = bytes;
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_module_service(service, FX_RESOURCE_CALL, 0, token, 1, &q, &a);
}

/* the firmware's function: {unit, value} to another unit; unit -1 or above 1024 stays as it is */
typedef struct { int32_t unit, value; } Fraction;
extern uint32_t fx_z63_highlight_rescale(int32_t unit, Fraction *f);
uint32_t fx_z63_highlight_stock_rescale(int32_t unit, Fraction *f)
{
    if (unit > 1024 || unit == -1 || f->unit == -1 || f->unit > 1024) return 0u;
    if (f->unit != unit) { f->value = f->value * unit / f->unit; f->unit = unit; }
    return 1u;
}
static int32_t metered(int32_t unit, int32_t value)
{
    Fraction f = {unit, value};
    const uint32_t done = fx_z63_highlight_rescale(192, &f);
    assert(done == (unit != -1) && f.unit == (done ? 192 : unit));
    return f.value;
}
/* the exposure program of a shot, with the metering it uses */
extern uint32_t fx_z63_highlight_program(int32_t unit, Fraction *f, uint32_t metering);
static int32_t program(int32_t value, uint32_t metering)
{
    Fraction f = {6, value};
    assert(fx_z63_highlight_program(192, &f, metering) == 1u && f.unit == 192);
    return f.value;
}
static void highlight(void)
{
    enum { S = FX_Z63_HIGHLIGHT };
    HighlightStatus st;
    word(0x40d82ddc, 0x94123456u); word(0x40d88578, 0x94123456u); word(0x40d80364, 0x94123456u); word(0xa03f09dac, 3u); word(0xa03f0ef64, 0u);
    assert(metered(6, -6) == -192 && metered(6, 1) == 32);
    assert(fx_z63_module_service(S, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK);
    assert(ask(S, 7u, HIGHLIGHT_STATUS, 0, 0u) == FX_OK && a.bytes == sizeof st); memcpy(&st, a.data, sizeof st);
    assert(!st.extra && st.extra_max == 12 && st.total_max == 18 && st.camera == 1 && st.total == 1 && st.updates == 2u);
    assert(st.photo == HIGHLIGHT_YES && st.video == HIGHLIGHT_NO && st.reason == HIGHLIGHT_READY && !st.reserved);
    for (int32_t extra = -12; extra <= 12; ++extra) {
        assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){extra, 0u}, 8u) == FX_OK);
        for (int32_t own_value = -6; own_value <= 6; ++own_value) assert(metered(6, own_value) == (own_value + extra) * 32);
        assert(metered(192, 5) == 5 + extra * 32);
        assert(program(-2, 3u) == (extra - 2) * 32);
        for (uint32_t other = 0u; other < 3u; ++other) assert(program(-2, other) == -64);
    }
    assert(metered(6, 12) == 576);                /* held at 3 EV */
    assert(metered(-1, 4) == 4 && metered(6, 19) == 19 * 32);
    assert(metered(6, -2) == 320 && ask(S, 7u, HIGHLIGHT_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st);
    assert(st.extra == 12 && st.camera == -2 && st.total == 10);
    assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){13, 0u}, 8u) == FX_ARGUMENT);
    assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){-13, 0u}, 8u) == FX_ARGUMENT);
    assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){INT32_MIN, 0u}, 8u) == FX_ARGUMENT);
    assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){1, 1u}, 8u) == FX_ARGUMENT);
    assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){1, 0u}, 4u) == FX_ARGUMENT);
    assert(ask(S, 7u, HIGHLIGHT_STATUS, &(HighlightSet){1, 0u}, 8u) == FX_ARGUMENT && ask(S, 7u, 9u, 0, 0u) == FX_ARGUMENT);
    assert(metered(6, 0) == 384);                 /* a refused request changes nothing */
    word(0x40d82ddc, 0x97fbce00u); assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){1, 0u}, 8u) == FX_STATE);
    word(0x40d82ddc, 0xd503201fu); word(0xa03f09dac, 9u);
    assert(ask(S, 7u, HIGHLIGHT_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st);
    assert(st.reason == HIGHLIGHT_TAKEN && st.photo == HIGHLIGHT_UNKNOWN);
    word(0x40d82ddc, 0x94123456u);
    /* the live metering alone is not enough: the photo would not follow */
    word(0x40d88578, 0x97fbb819u); assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){1, 0u}, 8u) == FX_STATE);
    word(0x40d88578, 0x94123456u); word(0x40d80364, 0xd503201fu);
    assert(ask(S, 7u, HIGHLIGHT_SET, &(HighlightSet){1, 0u}, 8u) == FX_STATE);
    word(0x40d80364, 0x94123456u);
    assert(fx_z63_module_service(S, FX_RESOURCE_PANIC, 0, 7u, 0, 0, 0) == FX_OK && metered(6, 6) == 192 && program(6, 3u) == 192);
}

int main(void) { highlight(); return 0; }
