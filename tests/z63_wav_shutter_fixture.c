#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/wav_shutter.h"
#include "../src/platform/z63_c201/sound_layout.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState host_port;
static int host_master, host_gate;
static const uint8_t *test_wav;
static uint32_t test_wav_bytes;
static uint32_t stock_play_calls;
static uint32_t sink_calls;
static int sink_result;
static wav_shutter_view sink_view;
static uint8_t sink_first_byte;
static int allocations;
static int releases;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }

int fx_z63_item51_master(const FxZ63Item51 *state) {
    return host_master && state &&
        atomic_load_explicit(&state->master, memory_order_acquire) == FX_Z63_MASTER_ON;
}

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port;
    return host_gate && id &&
        strcmp(id, FX_Z63_WAV_SHUTTER_FEATURE_ID) == 0;
}

void *fx_card_boot_allocate(void *ctx, uint32_t bytes) {
    (void)ctx;
    void *p = malloc(bytes);
    if (p)
        ++allocations;
    return p;
}

void fx_card_boot_release(void *ctx, void *pointer) {
    (void)ctx;
    if (pointer)
        ++releases;
    free(pointer);
}

int fx_test_z63_wav_read(uint32_t preset, uint8_t *buffer,
                         uint32_t capacity, uint32_t *out_bytes) {
    if (!preset || preset > FX_Z63_WAV_SHUTTER_PRESETS || !test_wav ||
        !buffer || !out_bytes || test_wav_bytes > capacity)
        return 0;
    memcpy(buffer, test_wav, test_wav_bytes);
    *out_bytes = test_wav_bytes;
    return 1;
}

uint64_t fx_z63_wav_stock_play(uint64_t a0, uint64_t a1, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_play_calls;
    return 0x99u;
}

void *fx_memset(void *dst, int value, size_t bytes) {
    return memset(dst, value, bytes);
}

void *fx_memcpy(void *dst, const void *src, size_t bytes) {
    return memcpy(dst, src, bytes);
}

void *fx_memmove(void *dst, const void *src, size_t bytes) {
    return memmove(dst, src, bytes);
}

int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes);
}

static int test_sink(const wav_shutter_view *view, uint32_t sound_id) {
    (void)sound_id;
    ++sink_calls;
    if (view) {
        sink_view = *view;
        if (view->pcm && view->pcm_bytes)
            sink_first_byte = view->pcm[0];
    }
    return sink_result;
}

static void put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t make_wav(uint8_t *buffer, uint32_t rate, uint16_t channels,
                         uint32_t frames) {
    uint32_t pcm_bytes = frames * channels * 2u;
    memcpy(buffer, "RIFF", 4u);
    put_le32(buffer + 4u, 36u + pcm_bytes);
    memcpy(buffer + 8u, "WAVEfmt ", 8u);
    put_le32(buffer + 16u, 16u);
    put_le16(buffer + 20u, 1u);
    put_le16(buffer + 22u, channels);
    put_le32(buffer + 24u, rate);
    put_le32(buffer + 28u, rate * channels * 2u);
    put_le16(buffer + 32u, (uint16_t)(channels * 2u));
    put_le16(buffer + 34u, 16u);
    memcpy(buffer + 36u, "data", 4u);
    put_le32(buffer + 40u, pcm_bytes);
    for (uint32_t i = 0u; i < pcm_bytes; i += 2u) {
        put_le16(buffer + 44u + i, (uint16_t)(i * 257u));
    }
    return 44u + pcm_bytes;
}

static void reset_state(void) {
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    fx_z63_wav_shutter_init(&host_port.wav_shutter);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    host_master = 1;
    host_gate = 1;
    stock_play_calls = sink_calls = 0u;
    sink_result = 1;
    allocations = releases = 0;
    memset(&sink_view, 0, sizeof(sink_view));
    sink_first_byte = 0u;
    fx_z63_wav_shutter_bind_sink(test_sink);
}

static void test_core(void) {
    static uint8_t wav[2048];
    wav_shutter_view view;
    uint32_t bytes = make_wav(wav, 16000u, 2u, 100u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_OK);
    assert(view.channels == 2u && view.sample_rate_hz == 16000u);
    assert(view.pcm_bytes == 400u && view.pcm == wav + 44u);
    assert(view.duration_ms_floor == 6u);
    assert(wav_shutter_parse(wav, 10u, &view) == WAV_SHUTTER_TRUNCATED);
    assert(view.pcm == NULL);
    wav[0] = 'X';
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_BAD_FORMAT);
    wav[0] = 'R';
    put_le16(wav + 34u, 8u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_UNSUPPORTED);
    put_le16(wav + 34u, 16u);
    put_le16(wav + 22u, 3u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_UNSUPPORTED);
    put_le16(wav + 22u, 2u);
    put_le32(wav + 24u, 4000u);
    assert(wav_shutter_parse(wav, bytes, &view) == WAV_SHUTTER_LIMIT);
    put_le32(wav + 24u, 16000u);
    put_le32(wav + 40u, 0u);
    put_le32(wav + 4u, 36u);
    assert(wav_shutter_parse(wav, 44u, &view) == WAV_SHUTTER_EMPTY);
}

static void test_selection_and_playback(void) {
    static uint8_t wav[1024];
    reset_state();
    uint32_t bytes = make_wav(wav, 8000u, 1u, 80u);
    test_wav = wav;
    test_wav_bytes = bytes;
    assert(fx_z63_wav_shutter_select(&host_port, 1u) == 1);
    assert(fx_z63_wav_shutter_selected(&host_port) == 1u);
    assert(fx_z63_wav_shutter_play(7u, 0x123u, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(stock_play_calls == 0u && sink_calls == 1u);
    assert(sink_view.pcm_bytes == 160u && sink_view.sample_rate_hz == 8000u);
    assert(sink_first_byte == 0u);

    assert(fx_z63_wav_shutter_play(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x99u);
    assert(stock_play_calls == 1u && sink_calls == 1u);
    sink_result = 0;
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x99u);
    assert(stock_play_calls == 2u);
    sink_result = 1;
    atomic_store_explicit(&host_port.wav_shutter.lock, 1u, memory_order_release);
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x99u);
    atomic_store_explicit(&host_port.wav_shutter.lock, 0u, memory_order_release);
    assert(stock_play_calls == 3u);

    host_master = 0;
    assert(fx_z63_wav_shutter_selected(&host_port) == 0u);
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x99u);
    host_master = 1;
    host_gate = 0;
    assert(fx_z63_wav_shutter_select(&host_port, 0u) == 0);
    host_gate = 1;
    assert(fx_z63_wav_shutter_select(&host_port, 0u) == 1);
    assert(fx_z63_wav_shutter_selected(&host_port) == 0u);
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 0x99u);

    memset(wav, 0, 12u);
    assert(fx_z63_wav_shutter_select(&host_port, 1u) == 0);
    assert(fx_z63_wav_shutter_selected(&host_port) == 0u);
    assert(allocations == 1 && releases == 0);
    fx_z63_wav_shutter_rollback(&host_port);
    assert(allocations == 1 && releases == 1);
    assert(host_port.wav_shutter.file == NULL);
}

static void test_sound_layout(void) {
    FxNativeRow stock_rows[FX_Z63_SOUND_STOCK_ROWS];
    uintptr_t stock_events[FX_Z63_SOUND_STOCK_ROWS];
    FxNativeRow rows[FX_Z63_SOUND_ROWS];
    uintptr_t events[FX_Z63_SOUND_ROWS];
    FxNativeEvent extra[FX_NATIVE_EVENTS];
    FxNativeEvent source[FX_NATIVE_EVENTS];
    memset(stock_rows, 0, sizeof(stock_rows));
    memset(stock_events, 0, sizeof(stock_events));
    memset(source, 0, sizeof(source));
    stock_rows[2].word[4] = 0x10104du;
    stock_rows[2].word[6] = 0x3be1u;
    source[0].event = 0x2b3u;
    source[1].event = 0x2b8u;
    source[2].event = 0x2ccu;
    source[3].event = 0x2dbu;
    source[4].event = 0x3f2u;
    stock_events[2] = (uintptr_t)source;
    const FxZ63SoundLayout layout = {
        .row_text = 9000u, .row_id = 0x7f50u,
        .action = (uintptr_t)0x1234u, .page = 0x7008u,
    };
    assert(fx_z63_sound_layout(rows, events, extra, stock_rows, stock_events,
                               FX_Z63_SOUND_STOCK_ROWS, &layout) == FX_OK);
    assert(rows[6].word[0] == 9000u && rows[6].word[6] == 0x7f50u);
    assert((rows[6].word[4] & UINT32_C(0x221d)) == 0u);
    assert((rows[6].word[4] & UINT32_C(0x40)) == UINT32_C(0x40));
    assert(rows[6].word[5] == 0xffffu);
    assert(events[6] == (uintptr_t)extra);
    for (uint32_t i = 0u; i < 4u; ++i) {
        assert(extra[i].callback == layout.action && extra[i].next == layout.page);
    }
    assert(extra[4].event == 0x3f2u);
    stock_rows[2].word[6] = 0u;
    assert(fx_z63_sound_layout(rows, events, extra, stock_rows, stock_events,
                               FX_Z63_SOUND_STOCK_ROWS, &layout) == FX_ARGUMENT);
}

int main(void) {
    test_core();
    test_selection_and_playback();
    test_sound_layout();
    printf("ALL CARD WAV SHUTTER HOST TESTS PASSED!\n");
    return 0;
}
