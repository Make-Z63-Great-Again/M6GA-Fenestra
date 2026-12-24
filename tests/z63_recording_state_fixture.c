/* The recording state over whole recordings, and what the rewritten features read. */
#include "../src/platform/z63_c201/recording_state.h"
#include "../include/fenestra_z63_sdk.h"
#include "../src/platform/z63_c201/rewrite_port.h"
#include "../src/platform/z63_c201/rewrite/h265_quality/src/h265_quality_port.h"
#include "../src/platform/z63_c201/rewrite/log_view_assist/src/log_view_assist_port.h"
#include "../src/platform/z63_c201/rewrite/prores_grades/src/prores_grades_port.h"
#include <assert.h>
#include <string.h>

static int file_open;
int fx_z63_item51_movie_file_open(void) { return file_open; }

static uint32_t log_type, assist = 1u, variant, kind, side = 1u;
static uint8_t index_byte;
static uint8_t lut[FX_Z63_VIDEO_COLOR_VA_BYTES];
static int have_lut;
uint32_t z63_svc_video_color_pure_log_type(void) { return log_type; }
const uint8_t *z63_svc_video_color_view_assist_record(uint32_t *bytes, uint32_t *generation) {
    *bytes = FX_Z63_VIDEO_COLOR_VA_BYTES;
    *generation = 7u;
    return have_lut ? lut : 0;
}
uint32_t fx_test_rewrite_ram32(uint64_t address) {
    switch (address) {
    case UINT64_C(0xa03d42108): return kind;
    case UINT64_C(0xa03f118a8): return assist;
    case UINT64_C(0xa03f20f04): return side;
    case UINT64_C(0xa028104d0): return variant;
    default: assert(0); return 0u;
    }
}
uint8_t fx_test_rewrite_ram8(uint64_t address) {
    switch (address) {
    case UINT64_C(0xa02fa4f9e): return index_byte;
    default: assert(0); return 0u;
    }
}

static void expect(uint32_t phase, uint32_t session) {
    assert((uint32_t)rwpr_port_recording_phase() == phase);
    assert(rwhq_port_recording_session() == session);
}

static uint32_t record(void) {
    fx_z63_recording_begin();
    const uint32_t id = rwhq_port_recording_session();
    assert(id && (id & 0x7fffu));
    expect(1u, id);
    fx_z63_recording_files_changed(); /* another file */
    expect(1u, id);
    file_open = 1;
    fx_z63_recording_files_changed();
    expect(2u, id);
    file_open = 0; /* between two parts of a long clip */
    fx_z63_recording_files_changed();
    expect(2u, id);
    file_open = 1;
    fx_z63_recording_files_changed();
    fx_z63_recording_stopping();
    expect(3u, id);
    file_open = 0;
    fx_z63_recording_files_changed(); /* closed while the stock stop still runs */
    expect(3u, id);
    fx_z63_recording_stopped();
    expect(0u, 0u);
    return id;
}

int main(void) {
    /* Events without a recording change nothing. */
    fx_z63_recording_stopping();
    fx_z63_recording_stopped();
    fx_z63_recording_files_changed();
    expect(0u, 0u);

    const uint32_t first = record(), second = record();
    assert(first != second);

    /* The stop came back, the last file is still open. */
    fx_z63_recording_begin();
    const uint32_t third = rwhq_port_recording_session();
    file_open = 1;
    fx_z63_recording_files_changed();
    fx_z63_recording_stopping();
    fx_z63_recording_stopped();
    expect(3u, third);
    file_open = 0;
    fx_z63_recording_files_changed();
    expect(0u, 0u);

    /* A start that failed: stopped without any file. */
    fx_z63_recording_begin();
    fx_z63_recording_stopping();
    fx_z63_recording_stopped();
    expect(0u, 0u);

    /* An end that was never seen is replaced by the next start. */
    fx_z63_recording_begin();
    const uint32_t lost = rwhq_port_recording_session();
    fx_z63_recording_begin();
    assert(rwhq_port_recording_session() != lost);
    expect(1u, rwhq_port_recording_session());
    fx_z63_recording_stopped();
    expect(0u, 0u);

    /* Neighbours always differ in the low 15 bits, and those are never 0. */
    uint32_t last = 0u;
    for (uint32_t i = 0u; i < 70000u; ++i) {
        fx_z63_recording_begin();
        const uint32_t id = rwhq_port_recording_session() & 0x7fffu;
        assert(id && id != last);
        last = id;
    }
    fx_z63_recording_stopped();

    for (log_type = 0u; log_type < 3u; ++log_type) assert(rwva_port_log_type() == log_type);
    for (kind = 0u; kind < 24u; ++kind)
        assert(rwva_port_scene() == (kind == 5u ? (uint32_t)RWVA_SCENE_PHOTO :
               kind >= 6u && kind <= 11u ? (uint32_t)RWVA_SCENE_VIDEO : (uint32_t)RWVA_SCENE_OTHER));
    side = 0u; kind = 10u; assert(rwva_port_scene() == (uint32_t)RWVA_SCENE_PHOTO);
    side = 1u;
    uint32_t value = 9u;
    assert(rwva_port_view_assist(0) == FX_ARGUMENT);
    assert(rwva_port_view_assist(&value) == FX_OK && value == 1u);
    /* The feature is never told of the user LUT: the Port shows that before the feature is asked. */
    have_lut = 1;
    assert(!rwva_port_user_lut().record);
    assert(fx_z63_rewrite_user_lut_shown());
    assist = 0u; assert(!fx_z63_rewrite_user_lut_shown());
    assist = 1u; index_byte = 2u; assert(!fx_z63_rewrite_user_lut_shown());
    index_byte = 1u; variant = 2u; assert(!fx_z63_rewrite_user_lut_shown());
    variant = 1u; assert(fx_z63_rewrite_user_lut_shown());
    have_lut = 0; assert(!fx_z63_rewrite_user_lut_shown());
    assert(!rwhq_port_hook_installed());
    return 0;
}
