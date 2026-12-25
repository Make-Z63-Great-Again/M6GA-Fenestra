/* The services for portable modules: who may use one, what a request does, and
 * that the camera's own behaviour is back when the user goes away. */
#include "module_services/services.h"
#include "port_orientation.h"
#include "port_record_sound.h"
#include "services/record_sound.h"
#include "port_wav_shutter.h"
#include "services/shutter_sound.h"
#include "port_language.h"
#include "services/language.h"
#include "port_grid.h"
#include "port_photo_finish.h"
#include <assert.h>
#include <string.h>
#include <stdlib.h>

/* pieces of the firmware's memory that a test wants to be there */
static struct { uint64_t at; uint32_t bytes; uint8_t *data; } memory_map[40];
static uint32_t pieces;
static void *have(uint64_t at, uint32_t bytes)
{
    for (uint32_t i = 0; i < pieces; ++i) if (memory_map[i].at == at) return memory_map[i].data;
    assert(pieces < 40u);
    memory_map[pieces].at = at; memory_map[pieces].bytes = bytes;
    return memory_map[pieces++].data = calloc(1u, bytes);
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    for (uint32_t i = 0; i < pieces; ++i)
        if (at >= memory_map[i].at && at + bytes <= memory_map[i].at + memory_map[i].bytes) return memory_map[i].data + (at - memory_map[i].at);
    return 0;
}
static uint64_t now;
uint64_t fx_test_ticks(void) { return now; }
static void word(uint64_t at, uint32_t value) { *(uint32_t *)have(at, 4u) = value; }

/* the calling module: one buffer */
static uint8_t module[640u * 480u * 3u];
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t at, void *data, uint32_t bytes, uint32_t to_module)
{
    const uint64_t base = (uintptr_t)module;
    (void)o;
    if (at < base || at - base > sizeof module || bytes > sizeof module - (at - base)) return FX_BOUNDS;
    if (to_module) memcpy((void *)(uintptr_t)at, data, bytes); else memcpy(data, (void *)(uintptr_t)at, bytes);
    return FX_OK;
}
#define posture_is(v) word(0xa02f88f18, v)
#define SITE_IS(v) word(0x40cf15fc, v)
#define ORIENT_SITES(s, c, x) do { word(0x40ce5f54, s); word(0x40cf15fc, c); word(0x40cf0878, x); } while (0)
extern void fx_z63_orientation_sample(uint64_t writer);
extern uint64_t fx_z63_orientation_copy(uint64_t to, uint64_t from, uint64_t bytes, uint64_t writer);
extern uint64_t fx_z63_orientation_close(uint64_t writer);
uint64_t fx_z63_orientation_stock_copy(uint64_t to, uint64_t from, uint64_t bytes)
{
    memcpy((void *)(uintptr_t)to, (const void *)(uintptr_t)from, bytes);
    return to;
}
static uint32_t orient_closes;
uint64_t fx_z63_orientation_stock_close(uint64_t writer) { (void)writer; ++orient_closes; return 0u; }

static FxServiceRequest q;
static FxServiceReply a;
static FxResult ask(uint32_t service, uint64_t token, uint32_t op, const void *data, uint32_t bytes)
{
    memset(&q, 0, sizeof q); memset(&a, 0xee, sizeof a);
    q.arg[2] = op; q.bytes = bytes;
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_module_service(service, FX_RESOURCE_CALL, 0, token, 1, &q, &a);
}
static uint8_t own[40], out[40];
static uint64_t make_writer(uint64_t addr, uint32_t w, uint32_t h)
{
    uint8_t *p = have(addr, 0x560u);
    *(uint32_t *)(p + 0x518u) = w;
    *(uint32_t *)(p + 0x51cu) = h;
    have((uintptr_t)p, 1u);
    memory_map[pieces - 1u].data = p;
    memory_map[pieces - 1u].bytes = 0x560u;
    return (uint64_t)(uintptr_t)p;
}
static void set_identity(uint8_t m[36])
{
    memset(m, 0, 36u);
    m[1] = 1u; m[17] = 1u; m[32] = 0x40u;
}
static int copied_own_w(uint32_t bytes, uint64_t writer)
{
    memset(out, 0, sizeof out);
    assert(fx_z63_orientation_copy((uintptr_t)out, (uintptr_t)own, bytes, writer) == (uintptr_t)out);
    return !memcmp(out, own, bytes);
}
static int32_t part(uint32_t i) { const uint8_t *p = out + i * 4u; return (int32_t)((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]); }

static void orientation(void)
{
    enum { S = FX_Z63_ORIENTATION };
    OrientationStatus st;
    set_identity(own);
    const uint64_t w_main = make_writer(0x50000000u, 3840u, 2160u);
    const uint64_t w_proxy = make_writer(0x50001000u, 1920u, 1080u);
    *(uint8_t *)have(0xa02f88e70, 1u) = 1u;
    ORIENT_SITES(0x14000001u, 0x94123456u, 0x94123457u);
    posture_is(POSTURE_LEVEL);
    assert(fx_z63_module_service(S, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK);
    assert(ask(S, 7u, ORIENTATION_STATUS, 0, 0u) == FX_OK && a.bytes == sizeof st);
    memcpy(&st, a.data, sizeof st);
    assert(st.direction == ORIENTATION_OFF && st.reason == ORIENTATION_READY && st.posture == POSTURE_LEVEL && copied_own_w(36u, w_main));
    /* Fixed directions: rotation + (tx, ty) translation for 3840x2160. */
    static const int32_t want[4][6] = {
        {0},
        {0, 0x10000, -0x10000, 0, 2160 << 16, 0},
        {0, -0x10000, 0x10000, 0, 0, 3840 << 16},
        {-0x10000, 0, 0, -0x10000, 3840 << 16, 2160 << 16},
    };
    for (uint32_t d = ORIENTATION_CW90; d <= ORIENTATION_180; ++d) {
        assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){d, 0u}, 8u) == FX_OK);
        assert(!copied_own_w(36u, w_main) && part(0) == want[d][0] && part(1) == want[d][1] &&
               part(3) == want[d][2] && part(4) == want[d][3] && part(6) == want[d][4] && part(7) == want[d][5]);
        assert(!part(2) && !part(5) && part(8) == 0x40000000);
        assert(copied_own_w(32u, w_main)); /* anything but a matrix passes unchanged */
    }
    /* Fail-closed: non-identity input matrix or invalid dimensions untouched. */
    own[24] = 1u;
    assert(copied_own_w(36u, w_main));
    set_identity(own);
    const uint64_t w_bad = make_writer(0x50002000u, 0u, 2160u);
    assert(copied_own_w(36u, w_bad));
    /* Auto mode: recording-start lock per writer (main vs proxy independent). */
    assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){ORIENTATION_AUTO, 0u}, 8u) == FX_OK);
    posture_is(POSTURE_NEEDS_CCW90);
    fx_z63_orientation_sample(w_main);
    posture_is(POSTURE_NEEDS_CW90);
    fx_z63_orientation_sample(w_proxy);
    posture_is(POSTURE_LEVEL); /* rotate level before stop: locked values win */
    assert(!copied_own_w(36u, w_main) && part(1) == -0x10000 && part(7) == (3840 << 16));
    assert(!copied_own_w(36u, w_proxy) && part(1) == 0x10000 && part(6) == (1080 << 16));
    assert(fx_z63_orientation_close(w_main) == 0u && fx_z63_orientation_close(w_proxy) == 0u && orient_closes == 2u);
    /* After close, unseen writer follows live posture. */
    assert(copied_own_w(36u, w_main));
    posture_is(POSTURE_NEEDS_CCW90); assert(!copied_own_w(36u, w_main) && part(1) == -0x10000);
    posture_is(POSTURE_NEEDS_CW90); assert(!copied_own_w(36u, w_main) && part(1) == 0x10000);
    posture_is(POSTURE_UPSIDE_DOWN); assert(!copied_own_w(36u, w_main) && part(0) == -0x10000);
    posture_is(POSTURE_UNKNOWN); assert(copied_own_w(36u, w_main));
    assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){5u, 0u}, 8u) == FX_ARGUMENT);
    assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){1u, 1u}, 8u) == FX_ARGUMENT);
    assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){1u, 0u}, 4u) == FX_ARGUMENT);
    assert(ask(S, 7u, 9u, 0, 0u) == FX_ARGUMENT);
    SITE_IS(0x97ffd199u);                   /* the camera's instruction: no route */
    assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){1u, 0u}, 8u) == FX_STATE);
    SITE_IS(0xd503201fu);
    assert(ask(S, 7u, ORIENTATION_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st); assert(st.reason == ORIENTATION_TAKEN);
    SITE_IS(0x94123456u);
    assert(ask(S, 7u, ORIENTATION_SET, &(OrientationSet){1u, 0u}, 8u) == FX_OK && !copied_own_w(36u, w_main));
    assert(fx_z63_module_service(S, FX_RESOURCE_DETACH, 0, 7u, 0, 0, 0) == FX_OK && copied_own_w(36u, w_main));
}

static void users(void)
{
    for (uint32_t s = FX_Z63_MODULE_SERVICE_FIRST; s < FX_Z63_MODULE_SERVICE_END; ++s) {
        assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 1u, 0, 0, 0) == FX_INTERRUPTED);
        assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 0u, 1, 0, 0) == FX_ARGUMENT);
        assert(ask(s, 1u, 1u, 0, 0u) == FX_STALE);
        if (s == FX_Z63_PHOTO_FINISH) continue;           /* several users */
        assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 1u, 1, 0, 0) == FX_OK);
        assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 2u, 1, 0, 0) == FX_BUSY);
        assert(ask(s, 2u, 1u, 0, 0u) == FX_STALE);
        assert(fx_z63_module_service(s, FX_RESOURCE_DETACH, 0, 2u, 1, 0, 0) == FX_OK);
        assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 2u, 1, 0, 0) == FX_BUSY);
        assert(fx_z63_module_service(s, FX_RESOURCE_PANIC, 0, 1u, 0, 0, 0) == FX_OK);
        assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 2u, 1, 0, 0) == FX_OK);
        assert(fx_z63_module_service(s, FX_RESOURCE_DETACH, 0, 2u, 1, 0, 0) == FX_OK);
    }
    assert(fx_z63_module_service(FX_Z63_MODULE_SERVICE_END, FX_RESOURCE_ATTACH, 0, 1u, 1, 0, 0) == FX_ARGUMENT);
}

#define OPEN(s) assert(fx_z63_module_service(s, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK)
#define CLOSE(s) assert(fx_z63_module_service(s, FX_RESOURCE_DETACH, 0, 7u, 1, 0, 0) == FX_OK)

extern void fx_z63_record_sound(uint64_t, uint32_t, uint64_t, uint64_t);
static void record_sound(void)
{
    enum { S = FX_Z63_RECORD_SOUND, AAC = 0x402bb9d8, PCM = 0x40ca0840, MAIN = 0x40d082c8, BUFFER = 0x70000000 };
    RecordStatus st;
    RecordTake t;
    int16_t *p = have(BUFFER, 0x1000u), before[2048];
    now = 48000000u;
    word(0x402bb9d4, 0x94000001u); word(0x40ca083c, 0x94000001u); word(0xa02e7f238, 0u); word(0xa02fcc108, 0u);
    OPEN(S);
    for (int i = 0; i < 2048; ++i) before[i] = p[i] = (int16_t)(i & 1 ? 3000 : -500);
    fx_z63_record_sound(BUFFER, 0x1000u, MAIN, AAC);
    assert(!memcmp(p, before, 4096u));                               /* nothing set, nothing done */
    assert(ask(S, 7u, RECORD_SET, &(RecordSet){RECORD_RIGHT, 0u, 0u, 0u}, 16u) == FX_OK);
    /* the service reads and writes the buffer at its address, so give it the real one through the view */
    have((uintptr_t)p, 1u); memory_map[pieces - 1u].data = (uint8_t *)p; memory_map[pieces - 1u].bytes = 0x1000u;
    fx_z63_record_sound((uintptr_t)p, 0x1000u, MAIN + 4, AAC); assert(!memcmp(p, before, 4096u));     /* a movie being played */
    fx_z63_record_sound((uintptr_t)p, 0x1000u, MAIN, AAC);
    for (int i = 0; i < 2048; ++i) assert(p[i] == 3000);
    assert(ask(S, 7u, RECORD_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st);
    assert(st.set.channels == RECORD_RIGHT && !st.reason && st.takes == 1u && st.recording == 1u && !st.refused);
    fx_z63_record_sound((uintptr_t)p, 0x800u, MAIN, AAC);            /* another size: left alone and reported */
    assert(ask(S, 7u, RECORD_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st); assert(st.refused == 1u && st.takes == 1u);
    assert(ask(S, 7u, RECORD_TAKE, (uint32_t[2]){1u, 0u}, 8u) == FX_OK); memcpy(&t, a.data, sizeof t);
    assert(t.number == 1u && t.encoder == 1u && t.recorder == 1u && t.portion_bytes == 4096u && t.portions == 1u && t.sample_bits == 16u);
    assert(t.head[0] == -500 && t.head[1] == 3000 && t.mean[0] == 500u && t.mean[1] == 3000u && t.set.channels == RECORD_RIGHT);
    assert(ask(S, 7u, RECORD_TAKE, (uint32_t[2]){2u, 0u}, 8u) == FX_EMPTY && ask(S, 7u, RECORD_TAKE, (uint32_t[2]){0u, 0u}, 8u) == FX_EMPTY);
    for (uint32_t i = 0; i < 9u; ++i) { now += 48000000u; fx_z63_record_sound((uintptr_t)p, 0x1000u, MAIN, PCM); }
    assert(ask(S, 7u, RECORD_TAKE, (uint32_t[2]){2u, 0u}, 8u) == FX_EMPTY && ask(S, 7u, RECORD_TAKE, (uint32_t[2]){10u, 0u}, 8u) == FX_OK);
    memcpy(&t, a.data, sizeof t); assert(t.encoder == 2u && t.sample_bits == 32u);
    now += 60000000u;
    assert(ask(S, 7u, RECORD_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st); assert(!st.recording && st.takes == 10u);
    assert(ask(S, 7u, RECORD_SET, &(RecordSet){0u, 100u, 0u, 0u}, 16u) == FX_ARGUMENT && ask(S, 7u, RECORD_SET, &(RecordSet){5u, 0u, 0u, 0u}, 16u) == FX_ARGUMENT);
    assert(ask(S, 7u, RECORD_SET, &(RecordSet){0u, 200u, 18u, 0u}, 16u) == FX_OK); memcpy(&st, a.data, sizeof st); assert(st.set.low_cut_hz == 200u && st.set.gain_db == 18u);
    /* what another camera's Port may describe: only two channels at 48 kHz are changed */
    memcpy(p, before, 4096u);
    const FxSoundPortion good = {.samples = p, .bytes = 4096u, .encoder = FX_SOUND_AAC, .recorder = 1u, .sample_bits = 16u, .channels = 2u, .rate_hz = 48000u};
    FxSoundPortion odd[6]; for (uint32_t i = 0; i < 6u; ++i) odd[i] = good;
    odd[0].channels = 4u; odd[1].rate_hz = 96000u; odd[2].sample_bits = 24u; odd[3].recorder = 3u; odd[4].recorder = 0u; odd[5].bytes = 4094u;
    for (uint32_t i = 0; i < 6u; ++i) {
        now += 48000000u; fx_record_sound_portion(&good); memcpy(p, before, 4096u);          /* a good one clears `refused` */
        ask(S, 7u, RECORD_STATUS, 0, 0u); memcpy(&st, a.data, sizeof st); assert(!st.refused);
        fx_record_sound_portion(&odd[i]); assert(!memcmp(p, before, 4096u));
        ask(S, 7u, RECORD_STATUS, 0, 0u); memcpy(&st, a.data, sizeof st); assert(st.refused == 1u);
    }
    /* the sound of an MP4 proxy: 1024 samples of 2 x 32 bit for each AAC frame, and 16 bit data in that mode is refused */
    {
        _Alignas(16) static int32_t wide[2048];
        have((uintptr_t)wide, 1u); memory_map[pieces - 1u].data = (uint8_t *)wide; memory_map[pieces - 1u].bytes = 0x2000u;
        for (int i = 0; i < 2048; ++i) wide[i] = i & 1 ? 0x12345600 : -0x00765400;
        assert(ask(S, 7u, RECORD_SET, &(RecordSet){RECORD_RIGHT, 0u, 0u, 0u}, 16u) == FX_OK);
        word(0xa02e7f238, 1u); now += 60000000u;
        fx_z63_record_sound((uintptr_t)wide, 0x2000u, MAIN, AAC);
        for (int i = 0; i < 2048; ++i) assert(wide[i] == 0x12345600);
        assert(ask(S, 7u, RECORD_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st); assert(!st.refused);
        assert(ask(S, 7u, RECORD_TAKE, (uint32_t[2]){st.takes, 0u}, 8u) == FX_OK); memcpy(&t, a.data, sizeof t);
        assert(t.encoder == 1u && t.sample_bits == 32u && t.portion_bytes == 0x2000u);
        memcpy(p, before, 4096u); fx_z63_record_sound((uintptr_t)p, 0x1000u, MAIN, AAC); assert(!memcmp(p, before, 4096u));
        assert(ask(S, 7u, RECORD_STATUS, 0, 0u) == FX_OK); memcpy(&st, a.data, sizeof st); assert(st.refused == 1u);
        word(0xa02e7f238, 0u);
    }
    CLOSE(S);
    memcpy(p, before, 4096u); fx_z63_record_sound((uintptr_t)p, 0x1000u, MAIN, AAC); assert(!memcmp(p, before, 4096u));
    word(0x40ca083c, 0xd63f0100u);
    OPEN(S); assert(ask(S, 7u, RECORD_SET, &(RecordSet){1u, 0u, 0u, 0u}, 16u) == FX_STATE); CLOSE(S);
}

typedef struct { uint64_t x[9], lr; } Frame;
extern void fx_z63_shutter_request(Frame *);
extern void fx_z63_shutter_submit(Frame *);
static uint32_t stops, pool_room, allocations;
void fx_z63_shutter_stock_stop(void) { ++stops; }
uint32_t fx_z63_shutter_pool_size(uint32_t pool) { return pool ? pool_room : 100u; }
void *fx_z63_shutter_pool_alloc(uint32_t bytes, uint32_t pool) { assert(pool == 1u); ++allocations; return malloc(bytes); }
static uint8_t *played_from;
/* one piece of the camera's sound: 4800 bytes; what the sound output gets */
static Frame piece(uint32_t w0, uint64_t from)
{
    Frame r = {.x = {w0, 0u, 0u, 0x40f89678u}, .lr = from}, f = {.x = {0x1234u, 4800u, 1u, 9u, 8u}};
    fx_z63_shutter_request(&r);
    fx_z63_shutter_submit(&f);
    assert(f.x[3] == 9u && f.x[4] == 8u);
    return f;
}
static int is_stock(Frame f) { return f.x[0] == 0x1234u && f.x[1] == 4800u && f.x[2] == 1u; }
static int is_silent(Frame f)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)f.x[0];
    if (f.x[1] != 4800u || f.x[2] != 1u || f.x[0] == 0x1234u) return 0;
    for (uint32_t i = 0; i < 4800u; ++i) if (p[i]) return 0;
    return 1;
}
static FxResult publish(uint32_t bytes, uint32_t mode)
{
    const FxZ63WavPublish p = {(uintptr_t)module, 1u, 48000u, 2u, 4u, bytes / 4u, bytes / 192u, bytes, mode};
    return ask(FX_Z63_SHUTTER_SOUND, 7u, FX_Z63_WAV_OP_PUBLISH, &p, sizeof p);
}
static void shutter_sound(void)
{
    enum { S = FX_Z63_SHUTTER_SOUND, PIECE = 0x40e40408, PLAY = 0x40e405a4, BURST = 0x40e40608 };
    WavsStatus st;
    Frame f;
    for (uint32_t i = 0; i < sizeof module; ++i) module[i] = (uint8_t)(i % 251u + 1u);
    word(0x40e4043c, 0x14000001u); word(0x40d28024, 0x14000001u); word(0x40f88fb4, 0x14000001u);
    now = 1u; pool_room = 1000u;
    OPEN(S);
    assert(is_stock(piece(1u, PIECE)));
    assert(publish(96000u, WAVS_AFTER_GAP) == FX_BUDGET && is_stock(piece(1u, PIECE)));
    pool_room = 400000u;
    assert(publish(96000u, 3u) == FX_ARGUMENT && publish(96004u, 0u) == FX_ARGUMENT && publish(288008u, 0u) == FX_ARGUMENT);
    assert(publish(96000u, WAVS_AFTER_GAP) == FX_OK);                 /* half a second */
    assert(atomic_load(&fx_shutter_split_single) == 0u);
    assert(is_silent(piece(1u, PIECE)));
    f = piece(2u, PIECE); played_from = (uint8_t *)(uintptr_t)f.x[0];
    assert(f.x[1] == 96000u && f.x[2] == 1u && !memcmp(played_from, module, 96000u));
    /* Type B-E W1 IDs: phase 1 silenced, phase 2 plays full clip in WAVS_AFTER_GAP. */
    static const uint32_t w1_p1[4] = {11u, 15u, 19u, 23u};
    static const uint32_t w1_p2[4] = {12u, 16u, 20u, 24u};
    for (unsigned i = 0u; i < 4u; ++i) {
        assert(is_silent(piece(w1_p1[i], PIECE)));
        f = piece(w1_p2[i], PIECE);
        assert(f.x[1] == 96000u && f.x[2] == 1u);
    }
    f = (Frame){.x = {0x1234u, 4800u, 1u}}; fx_z63_shutter_submit(&f); assert(is_stock(f));   /* another sound of the camera */
    f = (Frame){.x = {1u, 0u, 0u, 0x1111u}, .lr = PIECE}; fx_z63_shutter_request(&f);
    f = (Frame){.x = {0x1234u, 4800u, 1u}}; fx_z63_shutter_submit(&f); assert(is_stock(f));   /* not from the shutter engine */
    now += 24000000u / 4u;
    assert(!stops); f = piece(0u, PIECE); assert(stops == 1u && f.x[0] == (uintptr_t)played_from && f.x[1] == 96000u);    /* a burst cuts */
    now += 24000000u; f = piece(0u, PIECE); assert(stops == 1u && f.x[1] == 96000u);
    f = piece(0u, BURST); assert(f.x[1] == 96000u);
    f = piece(0u, PLAY); assert(f.x[1] == 96000u);
    /* at once: split-single active, full 1.5 s clip keeps dedicated 19200 B silence tail */
    assert(publish(288000u, WAVS_AT_ONCE) == FX_OK && allocations == 1u);
    assert(atomic_load(&fx_shutter_split_single) == 1u);
    f = piece(1u, PIECE); assert(f.x[0] == (uintptr_t)played_from && f.x[1] * f.x[2] == 288000u && f.x[2] == 2u);
    now += 24000000u / 20u; f = piece(2u, PIECE); assert(f.x[0] == (uintptr_t)played_from + 9600u && f.x[1] * f.x[2] == 278400u);
    now += 24000000u * 2u; assert(is_silent(piece(2u, PIECE)));
    assert(publish(96000u, WAVS_AT_ONCE) == FX_OK); (void)piece(1u, PIECE); now += 24000000u; assert(is_silent(piece(2u, PIECE)));
    /* the camera's lengths */
    assert(publish(96000u, WAVS_STOCK_LENGTH) == FX_OK);
    assert(atomic_load(&fx_shutter_split_single) == 0u);
    f = piece(1u, PIECE); assert(f.x[0] == (uintptr_t)played_from && f.x[1] == 4800u); f = piece(2u, PIECE); assert(f.x[0] == (uintptr_t)played_from + 4800u);
    assert(ask(S, 7u, FX_Z63_WAV_OP_QUERY, 0, 0u) == FX_OK && a.bytes == sizeof st); memcpy(&st, a.data, sizeof st);
    assert(st.v1.configured && st.v1.active && st.play == WAVS_STOCK_LENGTH && !st.reason && st.left == 0u && st.replaced && st.requests);
    assert(ask(S, 7u, FX_Z63_WAV_OP_CLEAR, 0, 0u) == FX_OK && is_stock(piece(1u, PIECE)));
    assert(publish(96000u, WAVS_AFTER_GAP) == FX_OK);
    CLOSE(S); assert(is_stock(piece(1u, PIECE)) && atomic_load(&fx_shutter_split_single) == 0u);
    word(0x40d28024, 0xd10243ffu); OPEN(S); assert(publish(96000u, WAVS_AFTER_GAP) == FX_STATE); CLOSE(S);
}

/* ---- photos ---- */
static uint32_t ms, release_mode;
uint32_t fx_z63_photo_tools_release_mode(void) { return release_mode; }
static void (*meanwhile)(void);                          /* what the modules do while the photo task sleeps */
uint64_t fx_card_boot_clock_ms(void *c) { (void)c; return ms; }
FxResult fx_card_boot_wait_ms(void *c, uint32_t n) { (void)c; ms += n; if (meanwhile) meanwhile(); return FX_OK; }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t at, uint32_t bytes, uint32_t write)
{
    const uint64_t base = (uintptr_t)module;
    (void)o; (void)write;
    return at < base || at - base > sizeof module || bytes > sizeof module - (at - base) ? FX_BOUNDS : FX_OK;
}
extern void fx_z63_photo_finished(uint64_t, uint64_t, uint64_t);
extern uint32_t fx_z63_photo_tone(uint64_t, uint32_t);
enum { P = FX_Z63_PHOTO_FINISH, PW = 64, PH = 40, STRIDE = 80 };
static struct { uint32_t type, format; uint16_t ys, cs, w, h, iw, ih, ix, iy; uint64_t y, c; } desc;
static uint8_t *luma, *chroma;
static FxPhotoPicture seen[3];
static uint32_t turns[8], turn_count, lease_of[3], stay;
static FxResult reg(uint64_t t, uint32_t order, uint32_t limit) { return ask(P, t, FX_PHOTO_REGISTER, &(FxPhotoRegister){.order = order, .limit_ms = limit}, 16u); }
static FxResult copy(uint64_t t, uint32_t op, FxPhotoRows r) { return ask(P, t, op, &r, sizeof r); }
static FxResult finished(uint64_t t, uint32_t lease, uint32_t changed) { return ask(P, t, FX_PHOTO_DONE, &(FxPhotoDone){lease, changed}, 8u); }
static void shoot(uint32_t step) { fx_z63_photo_finished((uintptr_t)&desc, 0x1000u, step); }
/* three modules, tokens 11..13: take, add their number to the usable rows, done */
static void workers(void)
{
    for (uint32_t i = 0; i < 3u; ++i) {
        if (stay >> i & 1u) continue;
        const uint64_t t = 11u + i;
        if (ask(P, t, FX_PHOTO_TAKE, 0, 0u) != FX_OK) continue;
        memcpy(&seen[i], a.data, sizeof seen[i]);
        if (!seen[i].lease) continue;
        turns[turn_count++ & 7u] = i;
        const FxPhotoRows r = {.lease = seen[i].lease, .rows = seen[i].height, .every = 1u, .stride = PW,
                               .y = (uintptr_t)module, .c = (uintptr_t)module + 8192u};
        assert(copy(t, FX_PHOTO_READ, r) == FX_OK);
        for (uint32_t k = 0; k < PW * PH; ++k) module[k] = (uint8_t)(module[k] + i + 1u);
        assert(copy(t, FX_PHOTO_WRITE, r) == FX_OK);
        assert(finished(t, seen[i].lease, i == 1u) == FX_OK && finished(t, seen[i].lease, 0u) == FX_STALE);
        assert(copy(t, FX_PHOTO_READ, r) == FX_STALE);
    }
}
static uint32_t limit_seen;
static void holds(void)                                   /* 11 takes the picture and never says it is done */
{
    const FxResult e = ask(P, 11u, FX_PHOTO_TAKE, 0, 0u);
    if (e == FX_OK) { memcpy(&seen[0], a.data, sizeof seen[0]); lease_of[0] = seen[0].lease; ++limit_seen; assert(reg(11u, 1u, 1u) == FX_BUSY); }
}
static void leaves(void) { if (ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_OK) assert(fx_z63_module_service(P, FX_RESOURCE_PANIC, 0, 11u, 0, 0, 0) == FX_OK); }

static void photo(void)
{
    const uint32_t last = 0x40e8dc1cu, first = 0x40e8b7d8u, other = 0x40e95774u;
    luma = calloc(1u, STRIDE * PH); chroma = calloc(1u, STRIDE * PH);
    memory_map[pieces].at = (uintptr_t)luma; memory_map[pieces].bytes = STRIDE * PH; memory_map[pieces++].data = luma;
    memory_map[pieces].at = (uintptr_t)chroma; memory_map[pieces].bytes = STRIDE * PH; memory_map[pieces++].data = chroma;
    assert(pieces <= 40u);
    desc.type = 1u; desc.ys = desc.cs = STRIDE; desc.w = PW; desc.h = PH; desc.y = (uintptr_t)luma; desc.c = (uintptr_t)chroma;
    word(0x41057aec, 0xaa0103e3u); word(0x4104bc5c, 0xb9599828u); posture_is(1u);
    for (uint64_t t = 11u; t < 19u; ++t) assert(fx_z63_module_service(P, FX_RESOURCE_ATTACH, 0, t, 1, 0, 0) == FX_OK);
    assert(fx_z63_module_service(P, FX_RESOURCE_ATTACH, 0, 19u, 1, 0, 0) == FX_BUDGET);
    for (uint64_t t = 14u; t < 19u; ++t) assert(fx_z63_module_service(P, FX_RESOURCE_DETACH, 0, t, 1, 0, 0) == FX_OK);
    assert(reg(11u, 300u, 5000u) == FX_STALE && ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_STATE);
    word(0x41057aec, 0x14000123u); word(0x4104bc5c, 0x94000123u);
    meanwhile = workers;
    shoot(other); assert(!ms && !turn_count);             /* nobody registered: no waiting */
    assert(ask(P, 11u, FX_PHOTO_REGISTER, &(FxPhotoRegister){.reserved = {1u, 0u}}, 16u) == FX_ARGUMENT);
    assert(ask(P, 11u, 9u, 0, 0u) == FX_ARGUMENT && ask(P, 11u, FX_PHOTO_UNREGISTER, 0, 0u) == FX_OK);
    assert(reg(11u, 300u, 1u) == FX_OK && a.value[0] == FX_PHOTO_LIMIT_MIN_MS);
    assert(reg(12u, 100u, 99999u) == FX_OK && a.value[0] == FX_PHOTO_LIMIT_MAX_MS);
    assert(reg(13u, 100u, 5000u) == FX_OK && a.value[0] == 5000u && ask(P, 13u, FX_PHOTO_TAKE, 0, 0u) == FX_EMPTY);
    shoot(0x40e8b000u); assert(!ms);                      /* another caller of that function */

    /* order 100 (first registered), 100, 300; only what 12 says it changed is told to the next */
    shoot(last);
    assert(turn_count == 3u && turns[0] == 1u && turns[1] == 2u && turns[2] == 0u);
    assert(!(seen[1].flags & FX_PHOTO_CHANGED) && (seen[2].flags & FX_PHOTO_CHANGED) && seen[0].sequence == seen[1].sequence);
    assert(seen[0].width == PW && seen[0].height == PH && seen[0].step == 2u && seen[0].posture == 1u && !seen[0].refused);
    assert(luma[0] == 6u && luma[PW - 1] == 6u && !luma[PW] && luma[STRIDE * (PH - 1)] == 6u && !chroma[0]);
    shoot(first); assert(turn_count == 3u);               /* the same photo again */
    shoot(first); assert(turn_count == 6u && luma[0] == 12u);
    /* inside black borders, chroma pairs whole */
    desc.iw = 33u; desc.ih = 20u; desc.ix = 3u; desc.iy = 10u;
    stay = 6u; assert(ask(P, 12u, FX_PHOTO_UNREGISTER, 0, 0u) == FX_OK && ask(P, 13u, FX_PHOTO_UNREGISTER, 0, 0u) == FX_OK);
    shoot(other);
    assert(seen[0].width == 32u && seen[0].height == 20u && luma[10 * STRIDE + 3] == 12u && luma[10 * STRIDE + 4] == 13u &&
           luma[10 * STRIDE + 35] == 13u && luma[10 * STRIDE + 36] == 12u && luma[9 * STRIDE + 4] == 12u && luma[30 * STRIDE + 4] == 12u);
    desc.iw = 0u;
    /* a picture that cannot be offered: told once, no waiting */
    uint32_t before = ms;
    meanwhile = 0; desc.format = 2u; shoot(other); desc.format = 0u;
    assert(ms == before && ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_OK);
    memcpy(&seen[0], a.data, sizeof seen[0]);
    assert(!seen[0].lease && seen[0].refused == FX_PHOTO_FORMAT && seen[0].format == 2u && !seen[0].width);
    assert(ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_EMPTY);
    desc.y = 64u; shoot(other); desc.y = (uintptr_t)luma;
    assert(ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_OK); memcpy(&seen[0], a.data, sizeof seen[0]); assert(seen[0].refused == FX_PHOTO_MEMORY);

    /* not taken: 2 s, then the registration is gone */
    before = ms; shoot(other);
    assert(ms - before == FX_PHOTO_TAKE_MS && ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_STATE);
    before = ms; shoot(other); assert(ms == before);
    /* taken and never done: the limit */
    assert(reg(11u, 1u, 3000u) == FX_OK); meanwhile = holds; before = ms; shoot(other);
    assert(ms - before == 3000u && limit_seen > 2u && finished(11u, lease_of[0], 0u) == FX_STALE);
    /* what a request may ask for; the picture is held by calling from inside the wait */
    assert(reg(11u, 1u, 1000u) == FX_OK);
    extern void bad_requests(void); meanwhile = bad_requests; shoot(other);
    /* removed while it has the picture: the photo goes on at once */
    assert(reg(11u, 1u, 30000u) == FX_OK); meanwhile = leaves; before = ms; shoot(other);
    assert(ms - before <= 2u && ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_STALE);
    meanwhile = 0; stay = 0u;

    /* a series is never held, in the single and self-timer modes a photo is */
    assert(fx_z63_module_service(P, FX_RESOURCE_ATTACH, 0, 11u, 1, 0, 0) == FX_OK);
    ms += 1000u; assert(reg(11u, 1u, 30000u) == FX_OK); meanwhile = workers; turn_count = 0u;
    for (release_mode = 1u; release_mode <= 6u; ++release_mode) {
        before = ms; shoot(other); assert(ms == before && !turn_count);
        assert(ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) == FX_OK); memcpy(&seen[0], a.data, sizeof seen[0]);
        assert(!seen[0].lease && seen[0].refused == FX_PHOTO_BURST);
    }
    release_mode = 7u; shoot(other); assert(turn_count == 1u);
    release_mode = 0u; shoot(other); assert(turn_count == 2u);
    /* single photos that wait behind each other: after ten seconds the rest passes, after a pause they are held again */
    ms += 1000u; meanwhile = holds; assert(reg(11u, 1u, 6000u) == FX_OK); before = ms; shoot(other); assert(ms - before == 6000u);
    assert(reg(11u, 1u, 6000u) == FX_OK); shoot(other); assert(ms - before == 12000u);
    assert(reg(11u, 1u, 6000u) == FX_OK); shoot(other); assert(ms - before == 12000u);
    ms += 499u; shoot(other); assert(ms - before == 12499u);
    ms += 1u; shoot(other); assert(ms - before == 18500u);
    ms += 1000u; meanwhile = 0;

    /* N-Log: only ordinary photos, told to the modules, gone with the module */
    assert(fx_z63_photo_tone(0x1000u, 0u) == 0u);
    assert(fx_z63_module_service(FX_Z63_PHOTO_LOG, FX_RESOURCE_ATTACH, 0, 7u, 1, 0, 0) == FX_OK);
    assert(ask(FX_Z63_PHOTO_LOG, 7u, FX_PHOTO_LOG_SET, &(FxPhotoLog){2u, 0u}, 8u) == FX_ARGUMENT);
    assert(ask(FX_Z63_PHOTO_LOG, 7u, FX_PHOTO_LOG_SET, &(FxPhotoLog){1u, 0u}, 8u) == FX_OK);
    assert(fx_z63_photo_tone(0x1000u, 0u) == 1u && fx_z63_photo_tone(0x2000u, 2u) == 2u);
    assert(reg(12u, 1u, 1000u) == FX_OK); meanwhile = workers;
    release_mode = 2u; assert(fx_z63_photo_tone(0x1000u, 0u) == 0u);      /* its module will not get it */
    release_mode = 0u; assert(fx_z63_photo_tone(0x1000u, 0u) == 1u);
    shoot(other); assert(seen[1].flags & FX_PHOTO_LOG);
    ms += 60000u; shoot(other); assert(!(seen[1].flags & FX_PHOTO_LOG));
    assert(fx_z63_module_service(FX_Z63_PHOTO_LOG, FX_RESOURCE_DETACH, 0, 7u, 1, 0, 0) == FX_OK);
    assert(fx_z63_photo_tone(0x1000u, 0u) == 0u);
    shoot(other); assert(!(seen[1].flags & FX_PHOTO_LOG));
    for (uint64_t t = 12u; t < 14u; ++t) assert(fx_z63_module_service(P, FX_RESOURCE_DETACH, 0, t, 1, 0, 0) == FX_OK);
    meanwhile = 0;
}
void bad_requests(void)
{
    if (ask(P, 11u, FX_PHOTO_TAKE, 0, 0u) != FX_OK) return;
    memcpy(&seen[0], a.data, sizeof seen[0]);
    const FxPhotoRows good = {.lease = seen[0].lease, .first = 3u, .rows = 5u, .every = 8u, .stride = PW, .y = (uintptr_t)module};
    FxPhotoRows r = good; assert(copy(11u, FX_PHOTO_READ, r) == FX_OK && module[4 * PW] == luma[35 * STRIDE]);
    r = good; r.rows = 6u; assert(copy(11u, FX_PHOTO_READ, r) == FX_BOUNDS);
    r = good; r.every = UINT32_MAX; assert(copy(11u, FX_PHOTO_READ, r) == FX_BOUNDS);
    r = good; r.stride = UINT32_MAX; assert(copy(11u, FX_PHOTO_WRITE, r) == FX_BOUNDS);
    r = good; r.y = 4096u; assert(copy(11u, FX_PHOTO_WRITE, r) == FX_BOUNDS);
    r = good; r.c = (uintptr_t)module + sizeof module - 8u; assert(copy(11u, FX_PHOTO_READ, r) == FX_BOUNDS);
    r = good; ++r.lease; assert(copy(11u, FX_PHOTO_READ, r) == FX_STALE);
    r = good; r.stride = PW - 1u; assert(copy(11u, FX_PHOTO_READ, r) == FX_ARGUMENT);
    r = good; r.y = 0u; assert(copy(11u, FX_PHOTO_READ, r) == FX_ARGUMENT);
    r = good; r.rows = 257u; assert(copy(11u, FX_PHOTO_READ, r) == FX_ARGUMENT);
    r = good; r.every = 0u; assert(copy(11u, FX_PHOTO_READ, r) == FX_ARGUMENT);
    assert(copy(12u, FX_PHOTO_READ, good) == FX_STALE);   /* not this module's picture */
    assert(finished(11u, good.lease, 0u) == FX_OK);
}

/* these have programs of their own */
static FxResult elsewhere(FxPlatformOwner *o, uint32_t op, const FxServiceRequest *r, FxServiceReply *e) { (void)o; (void)op; (void)r; (void)e; abort(); }
static void nothing(void) { }
const FxZ63ModuleService fx_z63_h265_rate_service = {.call = elsewhere, .stop = nothing}, fx_z63_prores_grade_service = {.call = elsewhere, .stop = nothing};
const FxZ63ModuleService fx_z63_ui_theme_service = {.call = elsewhere, .stop = nothing};
const FxZ63ModuleService fx_z63_power_status_service = {.call = elsewhere, .stop = nothing};
const FxZ63ModuleService fx_z63_stabilizer_service = {.call = elsewhere, .stop = nothing};
const FxZ63ModuleService fx_z63_highlight_service = {.call = elsewhere, .stop = nothing};
const FxZ63ModuleService fx_z63_module_memory_service = {.call = elsewhere, .stop = nothing};
const FxZ63ModuleService fx_z63_subjects_service = {.call = elsewhere, .stop = nothing}, fx_z63_prefer_service = {.call = elsewhere, .stop = nothing};

static uint32_t lang_refreshes;
void fx_z63_lang_stock_refresh(void) { ++lang_refreshes; }
extern uint32_t fx_z63_grid_property(uint32_t id);
uint32_t fx_z63_grid_stock_property(uint32_t id) { return 0xaa00u + (id & 0xffu); }

static void language(void)
{
    enum { S = FX_Z63_LANGUAGE };
    LanguageStatus st;
    word(0x405c6248, 0x14000001u); word(0x410e9abc, 0x14000001u); word(0x410ea3b4, 0x14000001u);
    word(0xa03f14210, 0x04u); word(0xa0305f8b0, 1u); /* stock English */
    lang_refreshes = 0u;
    OPEN(S);
    assert(ask(S, 7u, LANG_STATUS, 0, 0u) == FX_OK && a.bytes == sizeof st);
    memcpy(&st, a.data, sizeof st);
    assert(st.reason == LANG_READY && st.preset == LANG_PRESET_OFF && !st.unlocked && st.prop == 0x04u && st.locale == 1u);
    assert(ask(S, 7u, LANG_SET, &(LanguageSet){LANG_PRESET_ZHCN, 0u}, 8u) == FX_OK);
    memcpy(&st, a.data, sizeof st);
    assert(st.preset == LANG_PRESET_ZHCN && st.unlocked == 1u && st.prop == 0x1au && st.locale == 8u);
    assert(atomic_load(&fx_lang_unlock_active) == 1u && lang_refreshes == 1u);
    /* UNLOCK_ONLY restores original locale while keeping unlock flag active. */
    assert(ask(S, 7u, LANG_SET, &(LanguageSet){LANG_PRESET_UNLOCK_ONLY, 0u}, 8u) == FX_OK);
    memcpy(&st, a.data, sizeof st);
    assert(st.preset == LANG_PRESET_UNLOCK_ONLY && st.unlocked == 1u && st.prop == 0x04u && st.locale == 1u);
    assert(atomic_load(&fx_lang_unlock_active) == 1u && lang_refreshes == 2u);
    /* Switch to Japanese then detach: must restore original English and clear unlock. */
    assert(ask(S, 7u, LANG_SET, &(LanguageSet){LANG_PRESET_JA, 0u}, 8u) == FX_OK);
    memcpy(&st, a.data, sizeof st);
    assert(st.prop == 0x1du && st.locale == 0u);
    assert(ask(S, 7u, LANG_SET, &(LanguageSet){6u, 0u}, 8u) == FX_ARGUMENT);
    CLOSE(S);
    assert(atomic_load(&fx_lang_unlock_active) == 0u);
    assert(*(uint32_t *)have(0xa03f14210, 4u) == 0x04u && *(uint32_t *)have(0xa0305f8b0, 4u) == 1u);
    /* Site mismatch fails closed on SET. */
    word(0x410e9abc, 0x54000061u);
    OPEN(S);
    assert(ask(S, 7u, LANG_SET, &(LanguageSet){LANG_PRESET_ZHCN, 0u}, 8u) == FX_STATE);
    CLOSE(S);
}

static void grid(void)
{
    enum { S = FX_Z63_GRID, PHOTO_PROP = 0x2001801u, VIDEO_PROP = 0x2001869u };
    GridStatus st;
    word(0x404388bc, 0x94000001u); word(0x40438eac, 0x94000001u);
    *(uint8_t *)have(0xa0343bdb0, 1u) = 0u; /* photo mode */
    OPEN(S);
    assert(ask(S, 7u, GRID_STATUS, 0, 0u) == FX_OK && a.bytes == sizeof st);
    memcpy(&st, a.data, sizeof st);
    assert(st.reason == GRID_READY && st.photo == GRID_OFF && st.video == GRID_OFF);
    assert(fx_z63_grid_property(PHOTO_PROP) == 0xaa01u);
    assert(ask(S, 7u, GRID_SET, &(GridSet){2u, 6u}, 8u) == FX_OK); /* 2.35:1 photo, 1:1 video */
    assert(fx_z63_grid_property(PHOTO_PROP) == 2u);
    assert(fx_z63_grid_property(VIDEO_PROP) == 0xaa69u); /* wrong mode ignored */
    assert(fx_z63_grid_property(0x2001999u) == 0xaa99u); /* non-grid prop untouched */
    *(uint8_t *)have(0xa0343bdb0, 1u) = 1u; /* video mode */
    assert(fx_z63_grid_property(VIDEO_PROP) == 6u);
    assert(fx_z63_grid_property(PHOTO_PROP) == 0xaa01u);
    assert(ask(S, 7u, GRID_SET, &(GridSet){9u, 0u}, 8u) == FX_ARGUMENT);
    CLOSE(S);
    assert(fx_z63_grid_property(VIDEO_PROP) == 0xaa69u);
    word(0x40438eac, 0x97ff1b89u);
    OPEN(S);
    assert(ask(S, 7u, GRID_SET, &(GridSet){1u, 1u}, 8u) == FX_STATE);
    CLOSE(S);
}

int main(void) { users(); orientation(); record_sound(); shutter_sound(); photo(); language(); grid(); return 0; }
