/* Host checks for the capture filter service: lease, refusal, arithmetic. */
#include "audio_capture_filter.h"
#include "fenestra_memory.h"
#include "item51.h"
#include "port.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState *port;
static int allowed = 1;
FxZ63PortState *fx_z63_port_state(void) { return port; }
int fx_z63_item51_master(const FxZ63Item51 *state) { (void)state; return allowed; }
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *p, const char *id) {
    return p && !strcmp(id, "noiseflt") && allowed;
}

static const int32_t cascade[5][5] = {
    {1072055197, -2144110394, 1072055197, -2144105104, 1070373860},
    {1072578741, -2145142226, 1072578741, -2145142226, 1071415658},
    {1073165085, -2146210610, 1073165085, -2146210610, 1072588346},
    {1072065380, -2143686310, 1072065380, -2143686310, 1070388937},
    {1065785425, -2082141309, 1065785425, -2082141309, 1057829025},
};

typedef struct { uint32_t index, pad; uint64_t block; uint32_t bytes, tail; } Payload;
static int32_t pcm[480];
static uint32_t block_bytes = 1920u;
static void run_block(void) {
    Payload payload = {.block = (uint64_t)(uintptr_t)pcm, .bytes = block_bytes};
    uint64_t message[8] = {0};
    message[5] = (uint64_t)(uintptr_t)&payload;
    fx_z63_audio_filter_block((uint64_t)(uintptr_t)message);
}

static FxPlatformOwner owner = {.owner = 7u, .generation = 3u, .capabilities = FX_SDK_BINDING};
static uint64_t cookie;
static FxServiceRequest request;
static FxServiceReply reply;
static FxResult call(uint32_t op, const void *data, uint32_t bytes) {
    memset(&request, 0, sizeof(request));
    memset(&reply, 0, sizeof(reply));
    request.arg[2] = op;
    request.bytes = bytes;
    if (bytes) memcpy(request.data, data, bytes);
    return fx_z63_audio_filter_resource(FX_RESOURCE_CALL, &owner, 9u, &cookie, &request, &reply);
}
static FxZ63AudioFilterStatus status(void) {
    FxZ63AudioFilterStatus s;
    assert(call(FX_Z63_AUDIO_FILTER_STATUS, 0, 0u) == FX_OK && reply.bytes == sizeof(s));
    memcpy(&s, reply.data, sizeof(s));
    return s;
}
static FxZ63AudioFilterSet preset(uint32_t stages) {
    FxZ63AudioFilterSet set;
    memset(&set, 0, sizeof(set));
    set.revision = status().revision;
    set.active = 1u;
    set.stages = stages;
    memcpy(set.coefficients, cascade, sizeof(cascade));
    return set;
}

/* Peak level of a tone after the filter settled, relative to the input. */
static double gain(double hz, double level) {
    FxZ63AudioFilterSet set = preset(5u);
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_OK);
    double peak = 0.0;
    for (uint32_t b = 0u, n = 0u; b < 2000u; ++b) {
        for (uint32_t i = 0u; i < 240u; ++i, ++n)
            pcm[2u * i] = pcm[2u * i + 1u] = (int32_t)(level * sin(2.0 * 3.14159265358979 * hz * n / 48000.0));
        run_block();
        for (uint32_t i = 0u; b > 1600u && i < 240u; ++i) {
            assert(pcm[2u * i] == pcm[2u * i + 1u]);
            if (fabs((double)pcm[2u * i]) > peak) peak = fabs((double)pcm[2u * i]);
        }
    }
    return peak / level;
}

int main(void) {
    port = calloc(1u, sizeof(*port));
    assert(port);
    atomic_store(&port->app_ready, 1u);

    /* No owner: the block is untouched. */
    for (uint32_t i = 0u; i < 480u; ++i) pcm[i] = (int32_t)i * 1000003;
    int32_t before[480];
    memcpy(before, pcm, sizeof(pcm));
    run_block();
    assert(!memcmp(before, pcm, sizeof(pcm)));

    assert(fx_z63_audio_filter_resource(FX_RESOURCE_ATTACH, &owner, 9u, &cookie, 0, 0) == FX_OK);
    uint64_t other = 0u;
    assert(fx_z63_audio_filter_resource(FX_RESOURCE_ATTACH, &owner, 10u, &other, 0, 0) == FX_BUSY);
    run_block();
    assert(!memcmp(before, pcm, sizeof(pcm)));

    /* Refusals. */
    FxZ63AudioFilterSet set = preset(5u);
    set.revision++;
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_STALE);
    set = preset(5u);
    set.coefficients[2][4] = 1 << 30;
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    set = preset(5u);
    set.coefficients[0][3] = INT32_MIN;
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    set = preset(7u);
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, 8u) == FX_ARGUMENT);
    assert(!status().active);

    /* The hum lines go, the voice band stays, loud and quiet. */
    const double k24 = 8388607.0 * 256.0;
    const double notches[] = {28.812, 80.635, 155.55, 1648.4};
    for (uint32_t i = 0u; i < 4u; ++i) {
        const double g = gain(notches[i], k24 / 8.0);
        printf("notch %.1f Hz: %.1f dB\n", notches[i], 20.0 * log10(g));
        assert(g < 0.05);
    }
    const double g1k = gain(1000.0, k24 / 8.0), g5k = gain(5000.0, k24 / 8.0);
    printf("1 kHz %.2f dB, 5 kHz %.2f dB\n", 20.0 * log10(g1k), 20.0 * log10(g5k));
    assert(g1k > 0.97 && g1k < 1.03 && g5k > 0.97 && g5k < 1.03);

    /* Full scale clips, it never wraps to the other sign. */
    set = preset(5u);
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_OK);
    for (uint32_t b = 0u, n = 0u; b < 400u; ++b) {
        int32_t in[240];
        for (uint32_t i = 0u; i < 240u; ++i, ++n) {
            in[i] = (n / 24u) & 1u ? INT32_MIN : INT32_MAX;
            pcm[2u * i] = pcm[2u * i + 1u] = in[i];
        }
        run_block();
        for (uint32_t i = 0u; b > 200u && i < 240u; ++i) {
            const uint32_t phase = (n - 240u + i) % 24u;
            if (phase > 1u && phase < 22u) assert((pcm[2u * i] < 0) == (in[i] < 0));
        }
    }

    /* Silence after sound decays to zero, without a rounding offset. */
    memset(pcm, 0, sizeof(pcm));
    for (uint32_t b = 0u; b < 4000u; ++b) { memset(pcm, 0, sizeof(pcm)); run_block(); }
    int32_t worst = 0;
    for (uint32_t i = 0u; i < 480u; ++i) if (abs(pcm[i]) > worst) worst = abs(pcm[i]);
    printf("silence residue %d of 2^31\n", worst);
    assert(worst < 4096);

    /* Odd sizes are refused, the switch stops the filter at once. */
    memcpy(pcm, before, sizeof(pcm));
    const uint32_t refused = status().refused;
    block_bytes = 1924u; run_block();
    block_bytes = 12u; run_block();
    block_bytes = 1920u;
    assert(status().refused == refused + 2u);
    allowed = 0;
    run_block();
    assert(!status().writable);
    allowed = 1;
    assert(call(FX_Z63_AUDIO_FILTER_CLEAR, 0, 0u) == FX_OK);
    run_block();
    assert(!memcmp(before, pcm, sizeof(pcm)));

    set = preset(5u);
    assert(call(FX_Z63_AUDIO_FILTER_SET, &set, sizeof(set)) == FX_OK);
    assert(fx_z63_audio_filter_resource(FX_RESOURCE_DETACH, &owner, 9u, &cookie, 0, 0) == FX_OK && !cookie);
    run_block();
    assert(!memcmp(before, pcm, sizeof(pcm)));
    puts("PASS audio capture filter");
    return 0;
}
