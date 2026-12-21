#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/sdk_services/z63_wav_shutter.h"
#include "../src/platform/z63_c201/sdk_services/z63_plugin_text.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef memset
#undef memcpy
#undef memmove
#undef memcmp

static FxZ63PortState host_port;
static int host_master = 1, host_gate = 1;
static uint32_t stock_calls, sink_calls;
static uint64_t stock_result = 0x99u;
static int sink_result = 1;
static FxZ63WavPcmView sink_view;
static uint32_t allocations, releases;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
int fx_z63_item51_master(const FxZ63Item51 *state)
{
    (void)state;
    return host_master;
}
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    (void)port;
    return host_gate && id && strcmp(id, "wav_shutter") == 0;
}
void *fx_card_boot_allocate(void *ctx, uint32_t bytes)
{
    (void)ctx;
    void *p = malloc(bytes ? bytes : 1u);
    if (p) ++allocations;
    return p;
}
void fx_card_boot_release(void *ctx, void *p)
{
    (void)ctx;
    if (p) ++releases;
    free(p);
}
uint64_t fx_z63_wav_stock_play(uint64_t a0, uint64_t a1, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7)
{
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_calls;
    return stock_result;
}
void *fx_memset(void *dst, int v, size_t n) { return memset(dst, v, n); }
void *fx_memcpy(void *dst, const void *src, size_t n) { return memcpy(dst, src, n); }
void *fx_memmove(void *dst, const void *src, size_t n) { return memmove(dst, src, n); }
int fx_memcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
void *fx_ram_copy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void fx_ram_zero(void *d, size_t n) { memset(d, 0, n); }
int fx_ram_equal(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static int test_sink(const FxZ63WavPcmView *view, uint32_t sound_id)
{
    (void)sound_id;
    ++sink_calls;
    if (view) sink_view = *view;
    return sink_result;
}

static void make_config(FxZ63WavConfig *c)
{
    memset(c, 0, sizeof(*c));
    c->sound_id = 7u;
    c->row_id = 0x7f50u;
    c->row_text_id = 3328u;
    c->page_id = 0x7008u;
    c->title_text_id = 3327u;
    c->option_row_base = 0x7f60u;
    c->option_text_base = 3329u;
}

static FxResult call(FxPlatformOwner *owner, uint32_t op,
                     const void *data, uint32_t bytes, FxServiceReply *reply)
{
    FxServiceRequest q;
    memset(&q, 0, sizeof(q));
    q.bytes = bytes;
    q.arg[2] = op;
    if (data && bytes) memcpy(q.data, data, bytes);
    return z63_svc_wav_call(&host_port, owner, &q, reply);
}

static void reset_host(void)
{
    memset(&host_port, 0, sizeof(host_port));
    atomic_init(&host_port.item51.master, FX_Z63_MASTER_ON);
    atomic_init(&host_port.app_ready, 1u);
    host_master = 1;
    host_gate = 1;
    stock_calls = sink_calls = 0u;
    sink_result = 1;
    stock_result = 0x99u;
    allocations = releases = 0u;
    memset(&sink_view, 0, sizeof(sink_view));
    z63_svc_wav_detach(0);
    fx_z63_wav_shutter_bind_sink(test_sink);
}

static void test_service_and_playback(void)
{
    static uint8_t pcm[400];
    FxPlatformOwner owner = {0};
    FxServiceReply reply;
    FxZ63WavConfig config;
    FxZ63WavPublish publish;
    FxZ63FeatureTextBatch batch;
    for (uint32_t i = 0u; i < sizeof(pcm); ++i) pcm[i] = (uint8_t)i;
    reset_host();
    owner.owner = 7u; owner.generation = 3u;
    make_config(&config);
    assert(call(&owner, FX_Z63_WAV_OP_CONFIGURE, &config, sizeof(config), &reply) == FX_OK);
    assert(call(&owner, FX_Z63_WAV_OP_QUERY, 0, 0u, &reply) == FX_OK);
    FxZ63WavStatus status;
    memcpy(&status, reply.data, sizeof(status));
    assert(status.configured == 1u && status.allowed == 1u && !status.active);

    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == stock_result);
    publish.preset = 1u; publish.sample_rate_hz = 16000u; publish.channels = 2u;
    publish.bytes_per_frame = 4u; publish.frame_count = 100u;
    publish.duration_ms_floor = 6u; publish.pcm_bytes = sizeof(pcm); publish.reserved = 0u;
    publish.module_address = (uintptr_t)pcm;
    owner.module_image = pcm; owner.module_bytes = sizeof(pcm);
    assert(call(&owner, FX_Z63_WAV_OP_PUBLISH, &publish, sizeof(publish), &reply) == FX_OK);
    assert(fx_z63_wav_shutter_selected_port(&host_port) == 1u);
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 1u);
    assert(sink_calls == 1u && stock_calls == 1u);
    assert(sink_view.pcm_bytes == sizeof(pcm) && sink_view.sample_rate_hz == 16000u);
    assert(sink_view.pcm && sink_view.pcm[3] == 3u);
    assert(fx_z63_wav_shutter_play(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == stock_result);
    sink_result = 0;
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == stock_result);
    sink_result = 1;
    host_gate = 0;
    assert(fx_z63_wav_shutter_selected_port(&host_port) == 0u);
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == stock_result);
    host_gate = 1;
    assert(fx_z63_wav_shutter_request(&host_port, 3u) == 1);
    assert(call(&owner, FX_Z63_WAV_OP_NEXT_EVENT, 0, 0u, &reply) == FX_OK);
    FxZ63FeatureEvent event;
    memcpy(&event, reply.data, sizeof(event));
    assert(event.kind == FX_Z63_WAV_EVENT_SELECT && event.value == 3u);
    assert(call(&owner, FX_Z63_WAV_OP_NEXT_EVENT, 0, 0u, &reply) == FX_EMPTY);
    fx_z63_wav_shutter_port_reset(&host_port);
    assert(fx_z63_wav_shutter_selected_port(&host_port) == 0u);
    assert(fx_z63_wav_shutter_play(7u, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == stock_result);

    memset(&batch, 0, sizeof(batch));
    batch.first_slot = 0u; batch.slot_count = 1u; batch.language = 0u;
    batch.units = 5u;
    batch.text[0] = 'T'; batch.text[1] = 'e'; batch.text[2] = 's';
    batch.text[3] = 't'; batch.text[4] = 0u;
    assert(call(&owner, FX_Z63_WAV_OP_TEXT, &batch, sizeof(batch), &reply) == FX_OK);
    uint32_t text_bytes = 0u;
    const uint16_t *text = fx_z63_wav_shutter_text(0u, 0u, &text_bytes);
    assert(text && text_bytes == 8u && text[0] == 'T' && text[3] == 't');
    batch.language = 2u;
    assert(call(&owner, FX_Z63_WAV_OP_TEXT, &batch, sizeof(batch), &reply) == FX_ARGUMENT);
    z63_svc_wav_detach(0);
    fx_z63_wav_shutter_bind_sink(0);
    assert(allocations == releases);
}

static void test_layout_hook(void)
{
    FxNativeRow stock_rows[FX_Z63_SOUND_STOCK_ROWS];
    uintptr_t stock_events[FX_Z63_SOUND_STOCK_ROWS];
    FxNativeEvent source[FX_NATIVE_EVENTS];
    FxNativeRow rows[FX_Z63_SOUND_ROWS];
    uintptr_t events[FX_Z63_SOUND_ROWS];
    FxNativeEvent extra[FX_NATIVE_EVENTS];
    FxPlatformOwner owner = {0};
    FxServiceReply reply;
    FxZ63WavConfig config;
    memset(stock_rows, 0, sizeof(stock_rows));
    memset(stock_events, 0, sizeof(stock_events));
    memset(source, 0, sizeof(source));
    stock_rows[2].word[4] = 0x10104du;
    stock_rows[2].word[6] = 0x3be1u;
    source[0].event = 0x2b3u; source[1].event = 0x2b8u;
    source[2].event = 0x2ccu; source[3].event = 0x2dbu;
    source[4].event = 0x3f2u;
    stock_events[2] = (uintptr_t)source;
    reset_host();
    owner.owner = 7u; owner.generation = 4u;
    make_config(&config);
    assert(call(&owner, FX_Z63_WAV_OP_CONFIGURE, &config, sizeof(config), &reply) == FX_OK);
    assert(fx_z63_wav_shutter_sound_layout_hook(
        rows, events, extra, stock_rows, stock_events, 6u, 0x1234u) == FX_OK);
    assert(rows[6].word[0] == config.row_text_id && rows[6].word[6] == config.row_id);
    assert((rows[6].word[4] & 0x221du) == 0u);
    assert((rows[6].word[4] & 0x40u) == 0x40u && rows[6].word[5] == 0xffffu);
    assert(events[6] == (uintptr_t)extra);
    assert(extra[4].event == 0x3f2u);
    stock_rows[2].word[6] = 0u;
    assert(fx_z63_wav_shutter_sound_layout_hook(
        rows, events, extra, stock_rows, stock_events, 6u, 0x1234u) == FX_ARGUMENT);
    z63_svc_wav_detach(0);
    fx_z63_wav_shutter_bind_sink(0);
}

int main(void)
{
    test_service_and_playback();
    test_layout_hook();
    printf("ALL WAV PORT SERVICE TESTS PASSED!\n");
    return 0;
}
