/* camera.display.scene on the Z6III, firmware C2.01: where the screen layer and the live picture are. The rest of the
 * service is src/services/display_scene.c, the entry code display_scene_gates.S. The registers are those of the
 * handheld guide (camera.stabilizer.guide), which draws into the same layer in the same way. */
#include "display_scene.h"
#include "firmware.h"
#include "../../../services/display_scene.h"

enum { WIDTH = 1024u, HEIGHT = 682u };
const uint16_t ds_cam_width = WIDTH, ds_cam_height = HEIGHT;

/* ---- the layer ---- */
#define REAR  UINT64_C(0x15484000)              /* display unit of the rear monitor */
#define FRONT UINT64_C(0x15480000)              /* and of the finder */
#define BUS   UINT64_C(0x400000000)             /* the display's addresses are this much above the CPU's */
#define SWITCH_SITE UINT64_C(0x402b39c4)
#define SWITCH_STOCK 0xf9400408u
static uint32_t reg(uint64_t at) { return FW_AT(uint32_t, at); }
static uint8_t *plane(uint64_t at, uint32_t bytes)
{
    static uint64_t good[12];                   /* asking the MMU for every page takes longer than the drawing */
    static uint32_t next;
    if (at < UINT64_C(0xa00000000) || (at & 63u)) return 0;
    uint32_t i = 0u;
    while (i < 12u && good[i] != at) ++i;
    if (i == 12u) {
        if (!fw_view(at, bytes) || !fw_writable(at, bytes)) return 0;
        good[next++ % 12u] = at;
    }
    return (uint8_t *)(uintptr_t)
#if defined(__aarch64__)
        at;
#else
        fw_view(at, bytes);
#endif
}
static int layer_of(uint64_t u, DsLayer *l)
{
    const uint32_t size = WIDTH | HEIGHT << 16;
    if (!fw_register(u + 0x2200u) || !fw_register(u + 0x2600u)) return 0;
    if ((reg(u + 0x2200u) & 7u) != 6u || reg(u + 0x2204u) != size || reg(u + 0x2400u) != size) return 0;
    if (!(reg(u + 0x2640u) & 1u) || reg(u + 0x2600u)) return 0;
    if ((reg(u + 0x2580u) & 0xffffu) != WIDTH * 2u || (reg(u + 0x25c0u) & 0xffffu) != WIDTH) return 0;
    const uint64_t c = reg(u + 0x2440u) | (uint64_t)(reg(u + 0x2444u) & 15u) << 32, a = reg(u + 0x2500u) | (uint64_t)(reg(u + 0x2504u) & 15u) << 32;
    if (c < BUS || a < BUS) return 0;
    *l = (DsLayer){plane(c - BUS, WIDTH * 2u * HEIGHT), plane(a - BUS, WIDTH * HEIGHT), WIDTH * 2u, WIDTH};
    return l->colour && l->alpha;
}
int ds_cam_layer(uint64_t unit, DsLayer *l)
{
    if (unit) return (unit == REAR || unit == FRONT) && layer_of(unit, l);
    static const uint64_t units[2] = {REAR, FRONT};
    for (uint32_t i = 0u; i < 2u; ++i) {
        const uint64_t u = units[i];            /* the output and the layer are running */
        if (fw_register(u + 0x1200u) && (reg(u + 0x1200u) & 3u) == 3u && (reg(u + 0x2100u) & 3u) == 3u && layer_of(u, l)) return 1;
    }
    return 0;
}

/* ---- live view ---- */
#define SHOOTING_SCREEN UINT64_C(0xa03f28edc)   /* byte: 1 while the shooting screen is up; 0 in menus and playback */
#define PIPE_STATE UINT64_C(0xa03d42100)        /* live-view pipeline: 2 running */
#define LV_WINDOW  UINT64_C(0xa03d75e78)        /* 16 bits each: x0, y0, x1, y1 of the picture on the output in use */
#define WINDOWS    UINT64_C(0x44b18bdc)         /* the firmware's table: per output five of them, one per picture shape */
enum { SHAPES = 5u, OUTPUTS = 3u };             /* rear monitor 1024x682, finder 1600x1200, finder reduced */
typedef struct { uint16_t x0, y0, x1, y1; } Window;
static Window window_at(uint64_t at)
{
    return (Window){FW_AT(uint16_t, at), FW_AT(uint16_t, at + 2u), FW_AT(uint16_t, at + 4u), FW_AT(uint16_t, at + 6u)};
}
/* The third layer has the camera's own marks: focus frames, level. The camera stops it for the i menu and the information
 * screen, which the two values above call shooting too. Seen on the monitor only, so the finder is not asked. */
static int marks_hidden(void)
{
    return fw_register(REAR + 0x1200u) && (reg(REAR + 0x1200u) & 3u) == 3u && (reg(REAR + 0x2100u) & 3u) == 3u && (reg(REAR + 0x3100u) & 3u) != 3u;
}
int ds_cam_live(DsArea *picture)
{
    if (FW_AT(uint8_t, SHOOTING_SCREEN) != 1u || FW_AT(uint32_t, PIPE_STATE) != 2u || marks_hidden()) return 0;
    Window w = window_at(LV_WINDOW);
    /* The finder shows the same layer as the monitor, 3:2 of its rows. Its picture windows are the monitor's in its
     * own pixels, so the monitor's window of the same shape is the place in the layer. */
    for (uint32_t i = SHAPES; i < SHAPES * OUTPUTS; ++i) {
        const Window t = window_at(WINDOWS + i * 8u);
        if (t.x1 <= t.x0 || t.x0 != w.x0 || t.y0 != w.y0 || t.x1 != w.x1 || t.y1 != w.y1) continue;
        w = window_at(WINDOWS + i % SHAPES * 8u);
        break;
    }
    if (w.x0 >= w.x1 || w.y0 >= w.y1 || w.x1 > WIDTH || w.y1 > HEIGHT || w.x0 + 128u > w.x1 || w.y0 + 128u > w.y1) return 0;
    *picture = (DsArea){w.x0, w.y0, (uint16_t)(w.x1 - w.x0), (uint16_t)(w.y1 - w.y0)};
    return 1;
}

/* ---- cache and clock ---- */
static void lines(const uint8_t *from, uint32_t bytes)
{
#if defined(__aarch64__)
    for (uintptr_t a = (uintptr_t)from & ~(uintptr_t)63; a < (uintptr_t)from + bytes; a += 64u) __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
#else
    (void)from; (void)bytes;
#endif
}
void ds_cam_cache(const DsLayer *l, const DsArea *r)
{
    for (uint32_t y = r->y; y < (uint32_t)r->y + r->h; ++y) {
        lines(l->colour + (size_t)y * l->colour_stride + (size_t)r->x * 2u, r->w * 2u);
        lines(l->alpha + (size_t)y * l->alpha_stride + r->x, r->w);
    }
}
void ds_cam_barrier(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dsb sy" : : : "memory");
#endif
}
uint64_t ds_cam_ticks(void) { return fw_ticks(); }
uint64_t ds_cam_tick_rate(void) { return fw_rate(); }

/* ---- the Port's side ---- */
FxResult fx_z63_display_scene_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                       const FxServiceRequest *q, FxServiceReply *a)
{
    /* without the branch at the layer switch every buffer after the first would come without the scene */
    if (op == FX_RESOURCE_ATTACH && fw_route(SWITCH_SITE, SWITCH_STOCK) != FW_ROUTE_READY) return FX_CAPABILITY;
    return ds_resource(op, owner, token, cookie, q, a);
}
void fx_z63_display_scene_off(const uint64_t *cookie) { if (cookie) ds_hide(*cookie); }
/* The layer switch of a display unit, after the new buffer's addresses are in its registers: x0 the unit's object with
 * the registers' address at +8, w1 the layer, 0 for the screens' own. camera.stabilizer.guide draws at the same place
 * and comes first: the scene only takes what is still clear. */
typedef struct { uint64_t x[19], lr, flags, spare; } Frame;
_Static_assert(sizeof(Frame) == 176u, "as in display_scene_gates.S");
FX_WEAK_DECL(void, fx_z63_stabilizer_layer, (const Frame *));
void fx_z63_layer_switched(const Frame *f);
void fx_z63_layer_switched(const Frame *f)
{
    if (FX_WEAK_HOOK_PRESENT(fx_z63_stabilizer_layer)) fx_z63_stabilizer_layer(f);
    if (!ds_active() || (f->x[1] & 0xffu)) return;
    const volatile uint8_t *p = fw_view(f->x[0] + 8u, 8u);
    const uint64_t u = p ? *(const volatile uint64_t *)(const volatile void *)p : 0u;
    if (u == REAR || u == FRONT) ds_layer_switch(u);
}
