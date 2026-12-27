/* camera.display.scene v1 on Z6III C2.01; core logic in core/display_scene.c. */
#include "display_scene.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "core/display_scene.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

enum { WIDTH = 1024u, HEIGHT = 682u, SHAPES = 5u, OUTPUTS = 3u };
const uint16_t ds_cam_width = WIDTH, ds_cam_height = HEIGHT;
static _Atomic uint64_t s_active_cookies[DS_CLIENTS];

static uint32_t reg(uint64_t at) { return FW_AT(uint32_t, at); }
static uint8_t *plane(uint64_t at, uint32_t bytes)
{
    static uint64_t good[12];
    static uint32_t next;
    if (at < Z63_DS_DRAM_MIN || (at & 63u)) return 0;
    uint32_t i = 0u;
    while (i < 12u && good[i] != at) ++i;
    if (i == 12u) {
        if (!fw_view(at, bytes) || !fw_writable(at, bytes)) return 0;
        good[next++ % 12u] = at;
    }
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return (uint8_t *)(uintptr_t)at;
#else
    return (uint8_t *)(uintptr_t)fw_view(at, bytes);
#endif
}
static int layer_of(uint64_t u, DsLayer *l)
{
    const uint32_t size = WIDTH | (HEIGHT << 16);
    if (!fw_register(u + 0x2200u) || !fw_register(u + 0x2600u)) return 0;
    if ((reg(u + 0x2200u) & 7u) != 6u || reg(u + 0x2204u) != size || reg(u + 0x2400u) != size) return 0;
    if (!(reg(u + 0x2640u) & 1u) || reg(u + 0x2600u)) return 0;
    if ((reg(u + 0x2580u) & 0xffffu) != WIDTH * 2u || (reg(u + 0x25c0u) & 0xffffu) != WIDTH) return 0;
    const uint64_t c = reg(u + 0x2440u) | ((uint64_t)(reg(u + 0x2444u) & 15u) << 32);
    const uint64_t a = reg(u + 0x2500u) | ((uint64_t)(reg(u + 0x2504u) & 15u) << 32);
    if (c < Z63_DS_BUS || a < Z63_DS_BUS) return 0;
    *l = (DsLayer){plane(c - Z63_DS_BUS, WIDTH * 2u * HEIGHT), plane(a - Z63_DS_BUS, WIDTH * HEIGHT), WIDTH * 2u, WIDTH};
    return l->colour && l->alpha;
}
static int shooting_screen(void)
{
    return FW_AT(uint8_t, Z63_DS_SHOOTING_SCREEN) == 1u && FW_AT(uint32_t, Z63_DS_PIPE_STATE) == 2u;
}
static int grid_visible(void)
{
    const volatile uint8_t *evf = fw_view(Z63_DS_EVF_SELECTED, 1u);
    if (!evf) return 0;
    const volatile uint8_t *grid = fw_view(*evf ? Z63_DS_EVF_GRID : Z63_DS_LCD_GRID, 1u);
    return grid && *grid;
}
int ds_cam_layer(uint64_t unit, DsLayer *l)
{
    /* Defer erasing old boxes while menus or playback own the same OSD memory. */
    if (!shooting_screen()) return 0;
    if (unit) return (unit == Z63_DS_REAR || unit == Z63_DS_FRONT) && layer_of(unit, l);
    static const uint64_t units[2] = {Z63_DS_REAR, Z63_DS_FRONT};
    for (uint32_t i = 0u; i < 2u; ++i) {
        const uint64_t u = units[i];
        if (fw_register(u + 0x1200u) && (reg(u + 0x1200u) & 3u) == 3u &&
            (reg(u + 0x2100u) & 3u) == 3u && layer_of(u, l)) return 1;
    }
    return 0;
}

typedef struct { uint16_t x0, y0, x1, y1; } Window;
static Window window_at(uint64_t at)
{
    return (Window){FW_AT(uint16_t, at), FW_AT(uint16_t, at + 2u), FW_AT(uint16_t, at + 4u), FW_AT(uint16_t, at + 6u)};
}
static int marks_hidden(void)
{
    return fw_register(Z63_DS_REAR + 0x1200u) && (reg(Z63_DS_REAR + 0x1200u) & 3u) == 3u &&
           (reg(Z63_DS_REAR + 0x2100u) & 3u) == 3u && (reg(Z63_DS_REAR + 0x3100u) & 3u) != 3u;
}
int ds_cam_live(DsArea *picture)
{
    if (!shooting_screen() || marks_hidden()) return 0;
    Window w = window_at(Z63_DS_LV_WINDOW);
    for (uint32_t i = SHAPES; i < SHAPES * OUTPUTS; ++i) {
        const Window t = window_at(Z63_DS_WINDOWS + i * 8u);
        if (t.x1 <= t.x0 || t.x0 != w.x0 || t.y0 != w.y0 || t.x1 != w.x1 || t.y1 != w.y1) continue;
        w = window_at(Z63_DS_WINDOWS + (i % SHAPES) * 8u);
        break;
    }
    if (w.x0 >= w.x1 || w.y0 >= w.y1 || w.x1 > WIDTH || w.y1 > HEIGHT ||
        w.x0 + 128u > w.x1 || w.y0 + 128u > w.y1) return 0;
    *picture = (DsArea){w.x0, w.y0, (uint16_t)(w.x1 - w.x0), (uint16_t)(w.y1 - w.y0)};
    return 1;
}

static void lines(const uint8_t *from, uint32_t bytes)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    for (uintptr_t a = (uintptr_t)from & ~(uintptr_t)63; a < (uintptr_t)from + bytes; a += 64u)
        __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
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
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    __asm__ volatile("dsb sy" : : : "memory");
#endif
}
uint64_t ds_cam_ticks(void) { return fw_ticks(); }
uint64_t ds_cam_tick_rate(void) { return fw_rate(); }

FxResult fx_z63_display_scene_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                       const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_RESOURCE_ATTACH && fw_route(Z63_LAYER_SWITCH_SITE, Z63_LAYER_SWITCH_STOCK) != FW_ROUTE_READY)
        return FX_CAPABILITY;
    const uint64_t prev_cookie = cookie ? *cookie : 0u;
    FxResult r = ds_resource(op, owner, token, cookie, q, a);
    /* Keep the v1 view flags intact for clients testing them for equality. */
    if (r == FX_OK && op == FX_RESOURCE_CALL && q->arg[2] == FX_SCENE_VIEW) {
        FxSceneView view;
        memcpy(&view, a->data, sizeof view);
        a->value[0] = (view.flags & FX_SCENE_VIEW_LIVE) && grid_visible();
    }
    if (r == FX_OK && cookie) {
        if (op == FX_RESOURCE_ATTACH) {
            const uint64_t c = *cookie;
            if (c) {
                for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
                    uint64_t empty = 0u;
                    if (atomic_compare_exchange_strong_explicit(&s_active_cookies[i], &empty, c,
                            memory_order_acq_rel, memory_order_acquire) || empty == c)
                        break;
                }
            }
        } else if ((op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) && prev_cookie == token) {
            for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
                uint64_t expected = prev_cookie;
                if (atomic_compare_exchange_strong_explicit(&s_active_cookies[i], &expected, 0u,
                        memory_order_acq_rel, memory_order_acquire))
                    break;
            }
        }
    }
    return r;
}
void fx_z63_display_scene_off(const uint64_t *cookie)
{
    if (cookie) ds_hide(*cookie);
}
void fx_z63_display_scene_stop_all(void)
{
    for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
        uint64_t c = atomic_exchange_explicit(&s_active_cookies[i], 0u, memory_order_acq_rel);
        if (c) ds_hide(c);
    }
}

typedef struct { uint64_t x[19], lr, flags, spare; } Frame;
_Static_assert(sizeof(Frame) == 176u, "as in display_scene_gates.S");
extern void fx_z63_stabilizer_layer(const Frame *);
void fx_z63_layer_switched(const Frame *f);
void fx_z63_layer_switched(const Frame *f)
{
    fx_z63_stabilizer_layer(f);
    if (!ds_active() || (f->x[1] & 0xffu)) return;
    const volatile uint8_t *p = fw_view(f->x[0] + 8u, 8u);
    const uint64_t u = p ? *(const volatile uint64_t *)(const volatile void *)p : 0u;
    if (u == Z63_DS_REAR || u == Z63_DS_FRONT) ds_layer_switch(u);
}
