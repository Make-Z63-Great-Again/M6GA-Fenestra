/* camera.display.scene on the Z6III: what is refused, where the pixels go, that only empty places are painted and that
 * every one comes back. The screen is three buffers of plain memory here. */
#include "module_services/display_scene.h"
#include "port_scene_view.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

enum { W = 1024, H = 682, BUFFERS = 3 };
#define REAR UINT64_C(0x15484000)
#define FRONT UINT64_C(0x15480000)
#define COLOUR(n) (UINT64_C(0xa1e800000) + (n) * UINT64_C(0x400000))
#define ALPHA(n) (COLOUR(n) + UINT64_C(0x200000))
static struct { uint64_t at; uint64_t bytes; uint8_t *data; } map[24];
static uint32_t maps, unmapped;
static uint64_t ticks;
static uint8_t *have(uint64_t at, uint64_t bytes)
{
    assert(maps < 24u);
    map[maps].at = at; map[maps].bytes = bytes; map[maps].data = calloc(1u, bytes);
    return map[maps++].data;
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    for (uint32_t i = 0u; i < maps; ++i)
        if (at >= map[i].at && at + bytes <= map[i].at + map[i].bytes) return map[i].data + (at - map[i].at);
    ++unmapped;
    return 0;
}
uint64_t fx_test_ticks(void) { return ticks += 24u; }
static void put32(uint64_t at, uint32_t v) { memcpy((void *)(uintptr_t)fx_test_view(at, 4u), &v, 4u); }
static FxSceneCommand module[64];
static uint32_t meanwhile;
static void flip(void);
static FxResult detach(uint32_t op);
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t at, void *data, uint32_t bytes, uint32_t to_module)
{
    (void)o; assert(!to_module);
    if (at < (uintptr_t)module || at + bytes > (uintptr_t)module + sizeof module) return FX_BOUNDS;
    memcpy(data, (void *)(uintptr_t)at, bytes);
    if (meanwhile & 1u) flip();                      /* the display task comes while the service is at work */
    if (meanwhile & 2u) assert(detach(FX_RESOURCE_PANIC) == FX_OK);
    meanwhile = 0u;
    return FX_OK;
}
typedef struct { uint64_t x[19], lr, flags, spare; } Frame;
void fx_z63_layer_switched(const Frame *);

/* ---- the camera ---- */
static uint8_t *colour[BUFFERS], *alpha[BUFFERS], *clean_c[BUFFERS], *clean_a[BUFFERS];
static uint32_t shown_buffer;
static void unit(uint64_t u, uint32_t on)
{
    put32(u + 0x1200u, on ? 0x13u : 0u); put32(u + 0x2100u, on ? 3u : 0u); put32(u + 0x3100u, on ? 3u : 0u);
    put32(u + 0x2200u, 0x30026u); put32(u + 0x2204u, W | H << 16); put32(u + 0x2400u, W | H << 16);
    put32(u + 0x2580u, W * 2u); put32(u + 0x25c0u, W); put32(u + 0x2640u, 1u); put32(u + 0x2600u, 0u);
}
static void show(uint64_t u, uint32_t n)
{
    const uint64_t c = COLOUR(n) + UINT64_C(0x400000000), a = ALPHA(n) + UINT64_C(0x400000000);
    put32(u + 0x2440u, (uint32_t)c); put32(u + 0x2444u, (uint32_t)(c >> 32));
    put32(u + 0x2500u, (uint32_t)a); put32(u + 0x2504u, (uint32_t)(a >> 32));
    shown_buffer = n;
}
/* the firmware draws a buffer in full: empty, with an icon in the middle of the top and one at the centre */
static void redraw(uint32_t n)
{
    for (uint32_t i = 0u; i < W * H; ++i) { colour[n][2u * i] = 0u; colour[n][2u * i + 1u] = 0x80u; alpha[n][i] = 0u; }
    for (uint32_t i = 0u; i < W * H; i += 2u) { colour[n][2u * i] = 0u; colour[n][2u * i + 1u] = 0u; colour[n][2u * i + 2u] = colour[n][2u * i + 3u] = 0x80u; }
    for (uint32_t y = 50u; y < 80u; ++y) for (uint32_t x = 301u; x < 340u; ++x) { alpha[n][y * W + x] = 0xf3u; colour[n][(y * W + x) * 2u] = 0x91u; }
    memcpy(clean_c[n], colour[n], W * H * 2u); memcpy(clean_a[n], alpha[n], W * H);
}
static uint64_t object[2];
static void flip_on(uint64_t u)
{
    const uint32_t n = (shown_buffer + 1u) % BUFFERS;
    redraw(n);
    show(u, n);
    object[1] = u;
    Frame f = {.x = {UINT64_C(0xa02000000), 0u}};
    memcpy((void *)(uintptr_t)fx_test_view(f.x[0], 16u), object, 16u);
    fx_z63_layer_switched(&f);
}
static void flip(void) { flip_on(REAR); }
static int clean(uint32_t n) { return !memcmp(clean_c[n], colour[n], W * H * 2u) && !memcmp(clean_a[n], alpha[n], W * H); }
static uint32_t painted(uint32_t n)
{
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < W * H; ++i) {
        if (alpha[n][i] == clean_a[n][i]) { assert(colour[n][2u * i] == clean_c[n][2u * i]); continue; }
        assert(!clean_a[n][i] && alpha[n][i] == 0xf3u);          /* nothing of the camera's is touched */
        ++count;
    }
    return count;
}
static void live(uint32_t screen, uint32_t pipe) { *(uint8_t *)(uintptr_t)fx_test_view(UINT64_C(0xa03f28edc), 1u) = (uint8_t)screen; put32(UINT64_C(0xa03d42100), pipe); }
static void window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    const uint16_t w[4] = {x0, y0, x1, y1};
    memcpy((void *)(uintptr_t)fx_test_view(UINT64_C(0xa03d75e78), 8u), w, 8u);
}

/* ---- the module ---- */
static FxPlatformOwner *const owner = (FxPlatformOwner *)(uintptr_t)0x1000u;
static uint64_t cookie;
static FxServiceRequest q;
static FxServiceReply a;
static FxResult ask(uint32_t op, const void *data, size_t bytes)
{
    memset(&q, 0, sizeof q); memset(&a, 0, sizeof a);
    q.arg[2] = op; q.bytes = (uint32_t)bytes;
    if (bytes) memcpy(q.data, data, bytes);
    return fx_z63_display_scene_resource(FX_RESOURCE_CALL, owner, 7u, &cookie, &q, &a);
}
static FxResult submit(uint32_t width, uint32_t height, uint32_t count)
{
    const FxSceneSubmission s = {FX_SCENE_ABI, sizeof s, FX_SCENE_GLOBAL_PAGE, width, height, count, (uintptr_t)module};
    return ask(FX_SCENE_SUBMIT, &s, sizeof s);
}
static FxSceneView view(void)
{
    FxSceneView v;
    assert(ask(FX_SCENE_VIEW, 0, 0) == FX_OK && a.bytes == sizeof v);
    memcpy(&v, a.data, sizeof v);
    return v;
}
static uint32_t lines(void)                     /* two bars, a cross with a dark edge */
{
    module[0] = (FxSceneCommand){FX_SCENE_CLEAR, 0u, 0u, 0u, FX_SCENE_CLEAR_TRANSPARENT, 0u};
    module[1] = fx_scene_rectangle(0u, 60u, W, 2u, 0xffffffu);
    module[2] = fx_scene_rectangle(0u, 600u, W, 2u, 0xff0000u);
    module[3] = fx_scene_rectangle(510u, 320u, 6u, 42u, 0u);
    module[4] = fx_scene_rectangle(512u, 321u, 2u, 40u, 0xffffffu);
    return 5u;
}
static FxResult attach(void) { cookie = 0u; return fx_z63_display_scene_resource(FX_RESOURCE_ATTACH, owner, 7u, &cookie, 0, 0); }
static FxResult detach(uint32_t op) { return fx_z63_display_scene_resource(op, owner, 7u, &cookie, 0, 0); }

int main(void)
{
    static const uint16_t rows[3][5][4] = {
        {{0, 0, 1024, 682}, {0, 54, 1024, 630}, {0, 0, 0, 0}, {0, 0, 0, 0}, {172, 0, 854, 682}},
        {{0, 66, 1600, 1132}, {0, 150, 1600, 1050}, {0, 0, 0, 0}, {0, 0, 0, 0}, {268, 66, 1334, 1132}},
        {{100, 100, 1500, 1033}, {100, 172, 1500, 960}, {0, 0, 0, 0}, {0, 0, 0, 0}, {334, 100, 1267, 1033}}};
    for (uint32_t i = 0u; i < BUFFERS; ++i) {
        colour[i] = have(COLOUR(i), W * H * 2u); alpha[i] = have(ALPHA(i), W * H);
        clean_c[i] = malloc(W * H * 2u); clean_a[i] = malloc(W * H);
        redraw(i);
    }
    have(FRONT, 0x8000u); have(UINT64_C(0xa02000000), 32u); have(UINT64_C(0xa03f28edc), 1u); have(UINT64_C(0xa03d42100), 4u);
    have(UINT64_C(0xa03d75e78), 8u); have(UINT64_C(0x402b39c4), 4u);
    memcpy(have(UINT64_C(0x44b18bdc), sizeof rows), rows, sizeof rows);
    unit(REAR, 1u); unit(FRONT, 0u); show(REAR, 0u); live(1u, 2u); window(0u, 0u, W, H);

    /* without the branch at the layer switch there is no service; the camera's own word or another tool's is not it */
    put32(UINT64_C(0x402b39c4), 0xf9400408u); assert(attach() == FX_CAPABILITY);
    put32(UINT64_C(0x402b39c4), 0xd503201fu); assert(attach() == FX_CAPABILITY);
    put32(UINT64_C(0x402b39c4), 0x14000100u); assert(attach() == FX_OK && cookie == 7u);
    uint64_t second = 0u;
    assert(fx_z63_display_scene_resource(FX_RESOURCE_ATTACH, owner, 8u, &second, 0, 0) == FX_BUSY && !second);
    second = 8u;
    memset(&q, 0, sizeof q);
    assert(fx_z63_display_scene_resource(FX_RESOURCE_CALL, owner, 8u, &second, &q, &a) == FX_STALE);

    /* says what it can do and refuses the rest */
    FxSceneInfo info;
    assert(ask(FX_SCENE_QUERY, 0, 0) == FX_OK && a.bytes == sizeof info);
    memcpy(&info, a.data, sizeof info);
    assert(info.abi == FX_SCENE_ABI && info.max_commands == 32u && info.commands == (1u << FX_SCENE_CLEAR | 1u << FX_SCENE_RECT));
    assert(info.capabilities == (FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW));
    assert(ask(FX_SCENE_CAPACITY, 0, 0) == FX_CAPABILITY && ask(FX_SCENE_SET_ZORDER, 0, 0) == FX_CAPABILITY && ask(99u, 0, 0) == FX_ARGUMENT);
    FxSceneView v = view();
    assert(v.abi == FX_SCENE_ABI && v.bytes == sizeof v && v.flags == FX_SCENE_VIEW_LIVE && v.width == W && v.height == H && !v.x && !v.y && v.w == W && v.h == H);
    lines(); module[0].scale = 0u; assert(submit(W, H, 5u) == FX_CAPABILITY);                 /* a solid background */
    lines(); module[0].kind = FX_SCENE_RECT; assert(submit(W, H, 5u) == FX_INTEGRITY);
    lines(); module[2].kind = FX_SCENE_CLEAR; assert(submit(W, H, 5u) == FX_INTEGRITY);
    lines(); module[2] = fx_scene_glyph(4u, 4u, 'A', 1u, 0u); assert(submit(W, H, 5u) == FX_CAPABILITY);
    lines(); module[2].kind = FX_SCENE_IMAGE; assert(submit(W, H, 5u) == FX_CAPABILITY);
    lines(); module[2].kind = FX_SCENE_TEXT_UTF8; assert(submit(W, H, 5u) == FX_CAPABILITY);
    lines(); module[2].kind = 9u; assert(submit(W, H, 5u) == FX_ARGUMENT);
    lines(); module[2].x = 1u; assert(submit(W, H, 5u) == FX_BOUNDS);
    lines(); module[2].scale = UINT32_MAX; assert(submit(W, H, 5u) == FX_BOUNDS);
    lines(); module[2].glyph = 0u; assert(submit(W, H, 5u) == FX_BOUNDS);
    lines(); module[2].rgb = 0x1000000u; assert(submit(W, H, 5u) == FX_BOUNDS);
    lines(); module[2] = fx_scene_rectangle(0u, 0u, W, 100u, 0u); assert(submit(W, H, 5u) == FX_BUDGET);
    lines(); assert(submit(W, H, 33u) == FX_BUDGET && submit(W, H, 0u) == FX_BOUNDS && submit(0u, H, 5u) == FX_BOUNDS && submit(8193u, H, 5u) == FX_BOUNDS);
    FxSceneSubmission s = {FX_SCENE_ABI, sizeof s, 1u, W, H, 5u, (uintptr_t)module};
    assert(ask(FX_SCENE_SUBMIT, &s, sizeof s) == FX_CAPABILITY);                             /* a page of its own */
    s.page = FX_SCENE_GLOBAL_PAGE; s.commands = 64u; assert(ask(FX_SCENE_SUBMIT, &s, sizeof s) == FX_BOUNDS);
    FxSceneImageSubmission im = {s, 0u, 0u, 0u}; assert(ask(FX_SCENE_SUBMIT, &im, sizeof im) == FX_CAPABILITY);
    assert(ask(FX_SCENE_SUBMIT, &s, 8u) == FX_ARGUMENT);
    for (uint32_t i = 0u; i < BUFFERS; ++i) assert(clean(i));

    /* at once in the buffer that is shown, and only there; around the icon, the top rectangle above the others */
    assert(submit(W, H, lines()) == FX_OK && a.value[0] == 1u);
    const uint32_t all = 2u * (W + W) + 6u * 42u;
    assert(painted(0u) == all - 2u * 40u && clean(1u) && clean(2u));     /* 301..339 is 39 wide: whole pairs only */
    const uint8_t *p = colour[0] + (330u * W + 510u) * 2u;
    assert(p[0] == 0u && p[2] == 128u && p[4] == 255u && p[5] == 255u && p[6] == 128u && p[7] == 128u && p[8] == 0u);
    p = colour[0] + 600u * W * 2u;
    assert(p[0] == 77u && p[1] == 77u && p[2] == 85u && p[3] == 255u);
    /* buffer after buffer, also the ones that have an old picture */
    for (uint32_t i = 0u; i < 7u; ++i) { flip(); assert(painted(shown_buffer) == all - 80u); }
    v = view(); assert(v.draws == 8u && !v.refused && !v.missed && v.last_us && v.max_us >= v.last_us);
    /* nothing to do: nothing is done */
    const uint64_t before = ticks; (void)view(); assert(ticks == before);

    /* another scene of another size: the old one goes, also in the buffers that come later */
    module[1] = fx_scene_rectangle(100u, 100u, 50u, 10u, 0x00ff00u);
    assert(submit(2048u, 1364u, 2u) == FX_OK && painted(shown_buffer) == 26u * 5u);        /* 50..75 becomes 50..76 */
    for (uint32_t i = 0u; i < 4u; ++i) { flip(); assert(painted(shown_buffer) == 26u * 5u); }
    module[1] = fx_scene_rectangle(8191u, 8191u, 1u, 1u, 0u); assert(submit(8192u, 8192u, 2u) == FX_OK && painted(shown_buffer) == 2u);
    assert(submit(W, H, lines()) == FX_OK);

    /* a menu: nothing is painted into it, and nothing is left of what was there */
    live(0u, 0u); flip(); assert(clean(shown_buffer)); v = view(); assert(!v.flags && !v.w);
    assert(submit(W, H, 5u) == FX_STATE);
    live(1u, 3u); flip(); assert(clean(shown_buffer));                   /* live view is only starting */
    /* it starts without another flip: the module's next call paints */
    live(1u, 2u); (void)view(); assert(painted(shown_buffer) == all - 80u);
    /* the i menu: the camera hides its own marks, so are ours */
    put32(REAR + 0x3100u, 2u); (void)view(); assert(clean(shown_buffer)); put32(REAR + 0x3100u, 3u);
    /* the picture changes its shape: the scene waits for the module */
    window(0u, 54u, W, 630u); flip(); assert(clean(shown_buffer));
    v = view(); assert(v.y == 54u && v.h == 576u);
    assert(submit(W, H, 5u) == FX_OK && painted(shown_buffer) == all - 80u);
    window(0u, 0u, W, H); (void)view(); assert(clean(shown_buffer));
    /* a picture without sense is no picture */
    window(10u, 10u, 10u, 600u); assert(!view().flags); window(0u, 0u, 2000u, 682u); assert(!view().flags);

    /* the finder: its windows are in its own pixels, the layer is the same */
    window(0u, 0u, W, H); assert(submit(W, H, 5u) == FX_OK);
    unit(REAR, 0u); unit(FRONT, 1u); show(FRONT, shown_buffer); window(0u, 66u, 1600u, 1132u);
    flip_on(FRONT); assert(painted(shown_buffer) == all - 80u);
    window(268u, 66u, 1334u, 1132u); v = view(); assert(v.x == 172u && !v.y && v.w == 682u && v.h == 682u && clean(shown_buffer));
    unit(FRONT, 0u); unit(REAR, 1u); show(REAR, shown_buffer); window(0u, 0u, W, H); flip(); assert(painted(shown_buffer) == all - 80u);

    /* a layer that is not as expected is left alone */
    put32(REAR + 0x2204u, 640u | 480u << 16); flip(); assert(clean(shown_buffer) && view().refused);
    put32(REAR + 0x2204u, W | H << 16); (void)view(); assert(painted(shown_buffer) == all - 80u);
    put32(REAR + 0x2580u, 4096u); flip(); assert(clean(shown_buffer)); put32(REAR + 0x2580u, W * 2u);
    uint32_t n = shown_buffer; put32(REAR + 0x2440u, 0x100u); (void)view(); /* memory that is not there */
    show(REAR, n); (void)view(); assert(painted(n) == all - 80u);

    /* the display task never waits: a flip in the middle of a call is made up for, a fault in the middle of one also ends */
    n = view().missed; meanwhile = 1u; assert(submit(W, H, lines()) == FX_OK && painted(shown_buffer) == all - 80u && view().missed == n + 1u);
    for (uint32_t i = 0u; i < 3u; ++i) flip();
    meanwhile = 3u; assert(submit(W, H, lines()) == FX_OK && clean(shown_buffer) && !cookie);
    assert(ask(FX_SCENE_VIEW, 0, 0) == FX_STALE); flip(); flip(); assert(clean(shown_buffer));
    assert(attach() == FX_OK && submit(W, H, lines()) == FX_OK);

    /* hidden, stopped, faulted, switched off: the shown buffer at once, the others when they come */
    static const uint32_t ends[3] = {FX_RESOURCE_DETACH, FX_RESOURCE_PANIC, FX_RESOURCE_CALL};
    for (uint32_t k = 0u; k < 3u; ++k) {
        for (uint32_t i = 0u; i < 3u; ++i) flip();
        assert(painted(0u) && painted(1u) && painted(2u));
        if (k < 2u) assert(detach(ends[k]) == FX_OK && !cookie);
        else assert(ask(FX_SCENE_HIDE, 0, 0) == FX_OK);
        assert(clean(shown_buffer));
        for (uint32_t i = 0u; i < 2u; ++i) {                              /* the firmware does not draw this one anew */
            show(REAR, (shown_buffer + 1u) % BUFFERS);
            object[1] = REAR;
            Frame f = {.x = {UINT64_C(0xa02000000), 0u}};
            memcpy((void *)(uintptr_t)fx_test_view(f.x[0], 16u), object, 16u);
            fx_z63_layer_switched(&f);
            assert(clean(shown_buffer));
        }
        const uint64_t t = ticks; flip(); assert(ticks == t);            /* and then it costs nothing */
        if (k < 2u) {
            assert(ask(FX_SCENE_VIEW, 0, 0) == FX_STALE && detach(FX_RESOURCE_DETACH) == FX_OK && attach() == FX_OK);
            assert(!view().draws);
        }
        assert(submit(W, H, lines()) == FX_OK);
    }
    fx_z63_display_scene_off(&(uint64_t){9u}); assert(painted(shown_buffer));                 /* somebody else's */
    fx_z63_display_scene_off(&cookie); assert(clean(shown_buffer));
    assert(submit(W, H, 5u) == FX_OK && detach(FX_RESOURCE_PANIC) == FX_OK && clean(shown_buffer));
    /* other layers of the unit, and objects that are not a display unit */
    assert(attach() == FX_OK && submit(W, H, 5u) == FX_OK);
    redraw(shown_buffer);
    Frame f = {.x = {UINT64_C(0xa02000000), 1u}}; fx_z63_layer_switched(&f); assert(clean(shown_buffer));
    f.x[1] = 0u; f.x[0] = 0x10u; fx_z63_layer_switched(&f); assert(clean(shown_buffer));
    f.x[0] = UINT64_C(0xa02000000); fx_z63_layer_switched(&f); assert(painted(shown_buffer) == all - 80u);
    return 0;
}
