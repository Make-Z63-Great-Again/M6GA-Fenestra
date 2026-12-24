/* camera.video.quality and camera.video.prores as a plugin sees them, with recordings, a closed binding and a
 * power-off in between. The camera's memory is a few made-up places. */
#include "fenestra.h"
#include "../src/platform/z63_c201/module_services/services.h"
#include "../src/platform/z63_c201/recording_state.h"
#include "../src/platform/z63_c201/rewrite_port.h"
#include "../src/platform/z63_c201/rewrite/h265_quality/src/h265_quality_firmware.h"
#include "../src/platform/z63_c201/rewrite/h265_quality/src/h265_quality_port.h"
#include "../src/platform/z63_c201/rewrite/h265_quality/src/h265_quality_rule.h"
#include "../src/platform/z63_c201/rewrite/log_view_assist/src/log_view_assist_port.h"
#include "../src/platform/z63_c201/rewrite/prores_grades/src/prores_grades_firmware.h"
#include "../src/platform/z63_c201/rewrite/prores_grades/src/prores_grades_port.h"
#include "../src/platform/z63_c201/rewrite/prores_grades/src/prores_grades_writer.h"
#include "port_video_rates.h"
#include <assert.h>
#include <string.h>

static uint32_t session, phase, table[RWHQ_FW_ROWS][9], words[8];
static uint8_t template[96], buffer[256];
static uint64_t object[0x50];
uint32_t fx_test_template_crc;

void *rw_at(uint64_t address, uint32_t bytes)
{
    static const uint64_t place[] = {RWPR_START_SITE, RWPR_START_RESUME, RWPR_DESCRIBE_CALL, RWPR_DESCRIBE_FUNCTION,
                                     RWPR_ENCODER_GRADE_FIELD, RWPR_ENCODER_GRADE_COPY, RWHQ_FW_BUFFER_CALL, 0xa028104d0u};
    static uint8_t index[2];
    for (uint32_t i = 0; i < 8u; ++i) if (address == place[i]) return &words[i];
    if (address == 0xa02fa4f9eu) return &index[0];
    if (address == 0xa02fa4fa1u) return &index[1];
    if (address == RWHQ_FW_TABLE) return table;
    if (address == RWPR_TEMPLATE) return template;
    if (address == (uint64_t)(uintptr_t)object + RWPR_DESCRIBE_BUFFER) return (uint8_t *)object + RWPR_DESCRIBE_BUFFER;
    assert(address == (uint64_t)(uintptr_t)buffer && bytes <= sizeof buffer);
    return buffer;
}
enum { FIELD = 4, COPY = 5 };
uint64_t fx_test_entry(uint64_t handler)
{
    return handler == (uint64_t)(uintptr_t)&rwpr_start_stub ? RWPR_START_SITE + 0x1000u : RWPR_DESCRIBE_CALL + 0x1000u;
}
void rwpr_start_stub(void) { assert(0); }
void *fx_stock_memory_copy(void *to, const void *from, uint64_t bytes) { return memcpy(to, from, (size_t)bytes); }
uint32_t fx_stock_prores422_describe(uint64_t at) { (void)at; memcpy(buffer, template, 86); return 5u; }

uint32_t fx_z63_recording_session(void) { return session; }
uint32_t fx_z63_recording_phase(void) { return phase; }
uint32_t rwhq_port_recording_session(void) { return session; }
uint32_t rwhq_port_hook_installed(void) { return 1u; }
RwprPhase rwpr_port_recording_phase(void) { return (RwprPhase)phase; }
uint32_t rwva_port_log_type(void) { return 0u; }
uint32_t rwva_port_scene(void) { return RWVA_SCENE_VIDEO; }
FxResult rwva_port_view_assist(uint32_t *v) { *v = 1u; return FX_OK; }
RwvaUserLut rwva_port_user_lut(void) { return (RwvaUserLut){0, 0u}; }
int fx_z63_rewrite_user_lut_shown(void) { return 0; }

static FxServiceRequest q;
static FxServiceReply a;
static FxResult rate(uint32_t op, uint64_t token, uint32_t call, const void *data, uint32_t bytes)
{
    q.arg[2] = call; q.bytes = bytes; a.bytes = 0u;
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_h265_rate_service.shared(op, 0, token, &q, &a);
}
static RwhqStatus rate_status(uint64_t token)
{
    RwhqStatus s;
    assert(rate(FX_RESOURCE_CALL, token, RWHQ_OP_STATUS, 0, 0u) == FX_OK && a.bytes == sizeof s);
    memcpy(&s, a.data, sizeof s);
    return s;
}
static FxResult rate_set(uint64_t token, uint32_t percent)
{
    const RwhqRequest r = {sizeof r, RWHQ_VERSION, rate_status(token).revision, percent, RWHQ_FORMATS_ALL, 0u};
    return rate(FX_RESOURCE_CALL, token, RWHQ_OP_SET, &r, sizeof r);
}
static uint32_t row_rate(void)
{
    uint32_t row[9];
    (void)rwhq_copy_row_for(row, table[1], sizeof row, 0u);
    return row[7];
}

static void name(uint8_t field[32], const char *text)
{
    memset(field, 0, 32); field[0] = (uint8_t)strlen(text); memcpy(field + 1, text, strlen(text));
}
static ProresGradeSet grade_request(uint32_t grade)
{
    static const char last[] = "hnso";
    static const char *const names[] = {"Apple ProRes 422 HQ", "Apple ProRes 422", "Apple ProRes 422 LT", "Apple ProRes 422 Proxy"};
    RwprPolicyRecord p = {.magic = RWPR_POLICY_MAGIC, .version = RWPR_POLICY_VERSION, .bytes = sizeof p, .grades = 15u};
    for (uint32_t i = 0; i < 4u; ++i) {
        p.row[i].encoder_value = i; p.row[i].rate_weight = 100u - i * 20u;
        memcpy(p.row[i].format, "apc", 3); p.row[i].format[3] = (uint8_t)last[i]; name(p.row[i].compressor, names[i]);
    }
    p.check = rwpr_crc32(&p, offsetof(RwprPolicyRecord, check));
    ProresGradeSet r = {.grade = grade};
    memcpy(r.policy, &p, sizeof p);
    return r;
}
static ProresGradeStatus grade_status;
static FxResult grade(uint32_t op, const void *data, uint32_t bytes)
{
    q.bytes = bytes; a.bytes = 0u;
    if (bytes) memcpy(q.data, data, bytes);
    const FxResult r = fx_z63_prores_grade_service.call(0, op, &q, &a);
    if (a.bytes) { assert(a.bytes == sizeof grade_status); memcpy(&grade_status, a.data, sizeof grade_status); }
    return r;
}
static uint32_t encoder_start(void)
{
    RwRegs r = {.x[8] = 0u, .x[9] = RWPR_ENCODER_GRADE_FIELD};
    rwpr_on_encoder_start(&r);
    return words[FIELD] = words[COPY] = (uint32_t)r.x[8];
}
static const uint8_t *label(void)
{
    object[RWPR_DESCRIBE_BUFFER / 8u] = (uint64_t)(uintptr_t)buffer;
    assert(rwpr_on_describe((uint64_t)(uintptr_t)object) == 5u);
    return buffer + 4;
}
static void ticks(void) { for (int i = 0; i < 3; ++i) fx_z63_rewrite_tick(); }

int main(void)
{
    for (uint32_t i = 0; i < RWHQ_FW_ROWS; ++i) {
        const uint32_t row[9] = {0};
        memcpy(table[i], row, sizeof row);
    }
    /* 3840x2160, 10 bit, 30 fps, 190 Mbit/s: stays below both class limits at every tier */
    RwhqRow *const r = (RwhqRow *)table[1];
    r->valid = 1u; r->width_bits = 3840u << 16 | 10u; r->height = 2160u; r->fps_num = 30000u; r->fps_den = 1001u; r->bps = 190000000u;
    words[6] = RWHQ_FW_BUFFER_CALL_WORD;
    words[0] = 0x14000400u; words[1] = RWPR_START_RESUME_WORD; words[2] = 0x94000400u; words[3] = RWPR_DESCRIBE_ENTRY_WORD;
    template[3] = 86u; memcpy(template + 4, "apch", 4); name(template + 50, "Apple ProRes 422 HQ");
    template[15] = 1u; template[83] = 24u; template[84] = template[85] = 0xffu;
    fx_test_template_crc = rwpr_crc32(template, 86u);

    /* H.265 */
    assert(rate(FX_RESOURCE_ATTACH, 7u, 0u, 0, 0u) == FX_OK && rate(FX_RESOURCE_ATTACH, 8u, 0u, 0, 0u) == FX_BUSY);
    assert(row_rate() == 190000000u);
#ifndef FX_Z63_REWRITE_CAMERA_TEST
    /* The delivered default: both services say so and nothing changes, also during a recording. */
    assert(!rate_status(7u).available && rate_set(7u, 45u) != FX_OK);
    ProresGradeSet locked = grade_request(3u);
    assert(grade(PRORES_GRADE_SET, &locked, sizeof locked) != FX_OK && !grade_status.ready && !grade_status.active);
    session = 1u; phase = 1u;
    assert(row_rate() == 190000000u && encoder_start() == 0u && !memcmp(label(), "apch", 4));
    ticks(); assert(rwva_stock_shown());
    return 0;
#endif
    RwhqStatus s = rate_status(7u);
    assert(s.available && s.percent == 100u);
    assert(rate_set(7u, 45u) == FX_OK);
    assert(row_rate() == 190000000u);      /* no recording: playback may be reading this row */
    session = 1u; phase = 2u;
    assert(row_rate() == 85500000u);
    assert(rate_set(7u, 30u) == FX_BUSY && row_rate() == 85500000u);
    /* the plugin goes away during the recording: the setting serves it to its end, and is gone after it */
    assert(rate(FX_RESOURCE_DETACH, 8u, 0u, 0, 0u) == FX_OK && rate(FX_RESOURCE_DETACH, 7u, 0u, 0, 0u) == FX_OK);
    assert(row_rate() == 85500000u && rate(FX_RESOURCE_ATTACH, 9u, 0u, 0, 0u) == FX_BUSY);
    session = 0u; phase = 0u;
    assert(row_rate() == 190000000u);
    ticks();
    assert(rate(FX_RESOURCE_ATTACH, 9u, 0u, 0, 0u) == FX_OK && rate_status(9u).percent == 100u);

    /* ProRes 422 */
    assert(grade(PRORES_GRADE_STATUS, 0, 0u) == FX_OK && grade_status.ready && !grade_status.active && !grade_status.reason);
    ProresGradeSet g = grade_request(3u);
    g.reserved = 1u; assert(grade(PRORES_GRADE_SET, &g, sizeof g) == FX_ARGUMENT);
    g = grade_request(3u); g.policy[8] ^= 1u; assert(grade(PRORES_GRADE_SET, &g, sizeof g) == FX_ARGUMENT);
    g = grade_request(3u); assert(grade(PRORES_GRADE_SET, &g, sizeof g) == FX_OK && grade_status.active && grade_status.grade == 3u);
    session = 2u; phase = 1u;
    assert(encoder_start() == 3u);
    phase = 2u;
    assert(!memcmp(label(), "apco", 4) && !memcmp(buffer + 51, "Apple ProRes 422 Proxy", 22));
    g = grade_request(1u); assert(grade(PRORES_GRADE_SET, &g, sizeof g) == FX_BUSY && grade_status.grade == 3u);
    fx_z63_prores_grade_service.stop();
    assert(!memcmp(label(), "apco", 4) && words[FIELD] == 3u);
    session = 0u; phase = 0u;
    ticks();
    assert(words[FIELD] == 0u && grade(PRORES_GRADE_STATUS, 0, 0u) == FX_OK && !grade_status.active && grade_status.grade == 0u);
    assert(encoder_start() == 0u && !memcmp(label(), "apch", 4));

    /* An encoder that did not take the grade: the file keeps the camera's label and the grade is refused from then on. */
    g = grade_request(2u); assert(grade(PRORES_GRADE_SET, &g, sizeof g) == FX_OK);
    session = 3u; phase = 2u;
    assert(encoder_start() == 2u);
    words[COPY] = 0u;
    assert(!memcmp(label(), "apch", 4));
    session = 0u; phase = 0u;
    ticks();
    assert(grade(PRORES_GRADE_STATUS, 0, 0u) == FX_OK && !grade_status.ready && grade_status.reason == FX_STATE);

    /* Power-off: everything is stock and stays so. */
    fx_z63_rewrite_shutdown();
    assert(rate_set(9u, 45u) == FX_STATE && row_rate() == 190000000u && words[FIELD] == 0u);
    assert(rwva_stock_shown());
    return 0;
}
