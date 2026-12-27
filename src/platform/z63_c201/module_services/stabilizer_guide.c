/* camera.stabilizer.guide v1 on Z6III C2.01; core logic in core/stabilizer_guide*.c. */
#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "core/stabilizer_guide.h"
#include "core/display_scene.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef struct { uint64_t x[19], lr, flags, spare; } Frame;
_Static_assert(sizeof(Frame) == 176u, "as in stabilizer_guide_gates.S");

/* Typed NOR stock function wrappers (PIE-safe, zero --defsym). */
static uint32_t stock_push(uint32_t cmd, uint32_t bytes, const void *data, void (*done)(uint32_t, const uint32_t *))
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(uint32_t, uint32_t, const void *, void (*)(uint32_t, const uint32_t *)))(uintptr_t)Z63_SG_FN_PUSH)(cmd, bytes, data, done);
#else
    (void)cmd; (void)bytes; (void)data; (void)done; return 0u;
#endif
}
static uint32_t stock_request(const void *req, void (*done)(uint32_t, const uint32_t *))
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(const void *, void (*)(uint32_t, const uint32_t *)))(uintptr_t)Z63_SG_FN_REQUEST)(req, done);
#else
    (void)req; (void)done; return 0u;
#endif
}
static void stock_mute(uint32_t blank)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(uint32_t))(uintptr_t)Z63_SG_FN_MUTE)(blank);
#else
    (void)blank;
#endif
}
static void stock_flag_set(uint64_t flags, uint32_t bits)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(uint64_t, uint32_t))(uintptr_t)Z63_SG_FN_FLAG_SET)(flags, bits);
#else
    (void)flags; (void)bits;
#endif
}
static void stock_flag_clear(uint64_t flags, uint32_t bits)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(uint64_t, uint32_t))(uintptr_t)Z63_SG_FN_FLAG_CLEAR)(flags, bits);
#else
    (void)flags; (void)bits;
#endif
}
static uint32_t stock_flag_wait(uint64_t flags, uint32_t bits, uint32_t *got, uint32_t ms)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(uint64_t, uint32_t, uint32_t *, uint32_t))(uintptr_t)Z63_SG_FN_FLAG_WAIT)(flags, bits, got, ms);
#else
    (void)flags; (void)bits; (void)got; (void)ms; return 0u;
#endif
}
static void stock_delay(uint32_t ms)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(uint32_t))(uintptr_t)Z63_SG_FN_DELAY)(ms);
#else
    (void)ms;
#endif
}
#if defined(__aarch64__) && defined(FX_FREESTANDING)
extern void fx_z63_stabilizer_stock_monitor_off(uint64_t request);
extern void fx_z63_stabilizer_stock_stop(uint64_t unit, uint32_t parts);
#else
static void fx_z63_stabilizer_stock_monitor_off(uint64_t request) { (void)request; }
static void fx_z63_stabilizer_stock_stop(uint64_t unit, uint32_t parts) { (void)unit; (void)parts; }
#endif

static const struct { uint64_t at; uint32_t stock; } site[] = {
    {Z63_SG_REPORT_SITE, Z63_SG_REPORT_STOCK},
    {Z63_SG_QUEUE_SITE, Z63_SG_QUEUE_STOCK},
    {Z63_SG_ACCEPT0_SITE, Z63_SG_ACCEPT_STOCK},
    {Z63_SG_ACCEPT1_SITE, Z63_SG_ACCEPT_STOCK},
    {Z63_SG_CORR_SITE, Z63_SG_CORR_STOCK},
    {Z63_SG_SHIFT_SITE, Z63_SG_SHIFT_STOCK},
    {Z63_LAYER_SWITCH_SITE, Z63_LAYER_SWITCH_STOCK},
    {Z63_SG_STOP_SITE, Z63_SG_STOP_STOCK},
    {Z63_SG_START_SITE, Z63_SG_START_STOCK},
    {Z63_SG_BLANK_SITE, Z63_SG_BLANK_STOCK},
    {Z63_SG_MON_OFF_SITE, Z63_SG_MON_OFF_STOCK},
    {Z63_SG_MON_ON_SITE, Z63_SG_MON_ON_STOCK},
    {Z63_SG_DISP_SETUP_SITE, Z63_SG_DISP_SETUP_STOCK},
    {Z63_SG_DISPS_START_SITE, Z63_SG_DISPS_START_STOCK},
};
uint32_t sg_cam_routes(int32_t *detail)
{
    for (uint32_t i = 0u; i < sizeof site / sizeof *site; ++i) {
        const uint32_t r = fw_route(site[i].at, site[i].stock);
        if (r == FW_ROUTE_READY) continue;
        *detail = (int32_t)i + 1;
        return r == FW_ROUTE_TAKEN ? SG_WHY_IN_USE : SG_WHY_HOOKS;
    }
    return SG_FINE;
}

enum { AXIS = 0x180u, HOLD_AT = 0x12eu, HOLD_BYTES = 22u, DRIFT_AT = 0x46u, DRIFT_BYTES = 36u, CENTRE_AT = 0xaf0u, ID_AT = 0xaf8u };
static const SgPiece piece_of[] = {
    {HOLD_AT, HOLD_BYTES, SG_HOLD_CENTER}, {HOLD_AT + AXIS, HOLD_BYTES, SG_HOLD_CENTER}, {HOLD_AT + 2u * AXIS, HOLD_BYTES, SG_HOLD_CENTER},
    {CENTRE_AT, 2u, SG_HOLD_CENTER}, {DRIFT_AT, DRIFT_BYTES, SG_SLOW_DRIFT}, {DRIFT_AT + AXIS, DRIFT_BYTES, SG_SLOW_DRIFT}
};
enum { BLOCK = 0xb00u, LAYER_WIDTH = 1024u, LAYER_HEIGHT = 682u };
const SgCamera sg_camera = {
    .block_bytes = BLOCK, .piece_count = sizeof piece_of / sizeof *piece_of, .piece = piece_of,
    .layer_width = LAYER_WIDTH, .layer_height = LAYER_HEIGHT
};
SgKept sg_cam_kept;
uint64_t sg_cam_ticks(void) { return fw_ticks(); }
uint64_t sg_cam_tick_rate(void) { return fw_rate(); }
void sg_cam_flush(const void *memory, uint32_t bytes) { fw_flush((uintptr_t)memory, bytes); }

_Atomic uint32_t fx_z63_stabilizer_accept, fx_z63_stabilizer_steady;
void sg_cam_accept(int on) { atomic_store(&fx_z63_stabilizer_accept, on ? 1u : 0u); }
void sg_cam_steady(int on) { atomic_store(&fx_z63_stabilizer_steady, on ? 1u : 0u); }

static const struct { uint8_t at; int16_t own, ours; } drift[] = {
    {0x46u, 1400, 1150}, {0x62u, 100, 60}, {0x64u, 100, 86}, {0x66u, -350, -345}, {0x68u, 400, 400}
};
int sg_cam_block_known(const uint8_t *block)
{
    static const uint8_t id[8] = {0x20, 0x24, 0x01, 0x15, 0x45, 0x4d, 0x44, 0x4d};
    return !memcmp(block + ID_AT, id, sizeof id);
}
static int16_t word(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | (uint32_t)p[1] << 8); }
static void set_word(uint8_t *p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)((uint32_t)v >> 8); }
int sg_cam_ours(uint32_t piece, const uint8_t *own, uint8_t *ours)
{
    const SgPiece *p = &piece_of[piece];
    memcpy(ours, own, p->bytes);
    if (p->at == CENTRE_AT) {
        const int w = word(own);
        set_word(ours, 0);
        return w == 0x0100 ? SG_OWN_GOOD : w ? SG_OWN_UNKNOWN : SG_OWN_CHANGED;
    }
    if (p->setting == SG_HOLD_CENTER) {
        static const uint8_t at[3] = {0u, 6u, 20u};
        int e = SG_OWN_GOOD;
        for (uint32_t i = 0u; i < 3u; ++i) {
            const int w = word(own + at[i]);
            if (!w) e = SG_OWN_CHANGED;
            else if (w < 0 || w > 1000) return SG_OWN_UNKNOWN;
            set_word(ours + at[i], 0);
        }
        return e;
    }
    uint32_t mine = 0u;
    for (uint32_t i = 0u; i < sizeof drift / sizeof *drift; ++i) {
        const int w = word(own + drift[i].at - DRIFT_AT);
        if (w != drift[i].own && w != drift[i].ours) return SG_OWN_UNKNOWN;
        if (w != drift[i].own) ++mine;
        set_word(ours + drift[i].at - DRIFT_AT, drift[i].ours);
    }
    return mine ? SG_OWN_CHANGED : SG_OWN_GOOD;
}

enum { READ_RUNNING = 0xf040u, WRITE_RUNNING = 0xf041u, ANSWERED = 0x04290023u, QUEUE_READ = 5u, QUEUE_WRITE = 6u };
typedef struct { uint32_t id, at, bytes, none[3]; uint64_t from, to; uint32_t rest[2]; } Request;
_Static_assert(sizeof(Request) == 0x30u && offsetof(Request, from) == 0x18u && offsetof(Request, to) == 0x20u, "firmware layout");

int sg_cam_chip_ready(void)
{
    const uint32_t state = FW_AT(uint32_t, Z63_SG_TASK_STATE);
    return (state == 2u || state == 3u) && (FW_AT(uint32_t, Z63_SG_QUEUE_PUT) - FW_AT(uint32_t, Z63_SG_QUEUE_GOT) <= 8u);
}
static int good(uint32_t code, const uint32_t *result)
{
    const volatile uint8_t *r = code == ANSWERED ? fw_view((uintptr_t)result, 4u) : 0;
    return r && !*(const volatile uint32_t *)(const volatile void *)r;
}
static void answered(uint32_t code, const uint32_t *result) { sg_chip_answered(good(code, result)); }
static void not_awaited(uint32_t code, const uint32_t *result) { (void)code; (void)result; }

static int send(uint32_t id, uint32_t at, uint32_t bytes, uintptr_t memory, int hook, Request *q, void (*done)(uint32_t, const uint32_t *))
{
    if (!bytes || bytes > SG_CHUNK || at >= BLOCK || bytes > BLOCK - at) return 0;
    memset(q, 0, sizeof *q);
    q->id = id; q->at = at; q->bytes = bytes;
    if (id == WRITE_RUNNING) q->from = memory; else q->to = memory;
    atomic_thread_fence(memory_order_seq_cst);
    return (int)((hook ? stock_push(id == WRITE_RUNNING ? QUEUE_WRITE : QUEUE_READ, sizeof *q, q, done)
                       : stock_request(q, done)) & 1u);
}
static Request request;
int sg_cam_read(uint32_t at, uint32_t bytes, uint8_t *to, int hook) { return send(READ_RUNNING, at, bytes, (uintptr_t)to, hook, &request, answered); }
int sg_cam_write(uint32_t at, uint32_t bytes, const uint8_t *from, int hook) { return send(WRITE_RUNNING, at, bytes, (uintptr_t)from, hook, &request, answered); }
int sg_cam_write_ahead(uint32_t piece, const uint8_t *from)
{
    static Request ahead;
    return send(WRITE_RUNNING, piece_of[piece].at, piece_of[piece].bytes, (uintptr_t)from, 1, &ahead, not_awaited);
}

int sg_cam_pixel_shift(void) { return FW_AT(uint32_t, Z63_SG_PIXEL_SHIFT_ITEM) != 0u; }

enum { EXPOSURE = 0x0bu, EXPOSURE_WORDS = 10u, KIND = 2u, LENGTH = 5u, CORRECTION = 7u, ALL_CORRECTED = 0x0f0fu };
uint32_t fx_z63_stabilizer_queue(Frame *f)
{
    static uint32_t changed[EXPOSURE_WORDS], correction;
    if (((uint32_t)f->x[0] & 0xffu) != EXPOSURE) return 0u;
    uint32_t w[EXPOSURE_WORDS] = {0};
    const volatile uint8_t *d = ((uint32_t)f->x[1] == sizeof w && !(f->x[2] & 3u)) ? fw_view(f->x[2], sizeof w) : 0;
    for (uint32_t i = 0u; i < EXPOSURE_WORDS && d; ++i) w[i] = ((const volatile uint32_t *)(const volatile void *)d)[i];
    sg_exposure(w[LENGTH]);
    const uint32_t live = sg_live();
    if (!d || !(live & SG_HOLD_CENTER)) return 0u;
    const int shift = sg_cam_pixel_shift();
    if (!shift && w[KIND] && w[CORRECTION]) correction = w[CORRECTION];
    if (w[KIND] == 2u) ++sg_counts.sport_as_normal;
    else if (!w[KIND] && shift && (live & SG_STEADY_PIXEL_SHIFT)) ++sg_counts.shift_as_normal;
    else return 0u;
    memcpy(changed, w, sizeof w);
    changed[KIND] = 1u;
    if (!changed[CORRECTION]) changed[CORRECTION] = correction ? correction : ALL_CORRECTED;
    f->x[2] = (uintptr_t)changed;
    return 0u;
}
uint32_t fx_z63_stabilizer_report(Frame *f)
{
    static const uint8_t position_at[3] = {0x14, 0x2c, 0x44}, motion_at[3] = {0x22, 0x3a, 0x52};
    if (!(sg_live() & SG_ENABLE)) return 0u;
    const volatile uint8_t *r = fw_view(f->x[0], 0x54u);
    if (!r) return 0u;
    int16_t motion[3], position[3];
    for (uint32_t i = 0u; i < 3u; ++i) {
        motion[i] = (int16_t)(uint16_t)(r[motion_at[i]] | ((uint32_t)r[motion_at[i] + 1u] << 8));
        position[i] = (int16_t)(uint16_t)(r[position_at[i]] | ((uint32_t)r[position_at[i] + 1u] << 8));
    }
    sg_report(motion, position);
    return 0u;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t reg(uint64_t at) { return *(const volatile uint32_t *)(uintptr_t)at; }
static int answers(uint64_t at, int write)
{
    uint64_t par, daif;
    if (write) __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1w, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(at) : "memory");
    else __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(at) : "memory");
    return !(par & 1u);
}
#else
static uint32_t reg(uint64_t at) { return FW_AT(uint32_t, at); }
static int answers(uint64_t at, int write) { return write ? fw_writable(at, 4u) : fw_register(at); }
#endif
static uint8_t *plane(uint64_t bus, uint32_t stride, uint32_t pixel, const SgOverlay *o)
{
    if (bus < Z63_DS_BUS_MIN) return 0;
    const uint64_t at = bus - Z63_DS_BUS, first = at + (uint64_t)o->y * stride + (uint64_t)o->x * pixel;
    const uint64_t bytes = (uint64_t)(o->height - 1u) * stride + (uint64_t)o->width * pixel;
    if (!fw_view(first, bytes)) return 0;
    for (uint64_t p = first & ~UINT64_C(4095); p < first + bytes; p += 4096u) if (!answers(p, 1)) return 0;
    return (uint8_t *)(uintptr_t)fw_view(first, bytes) - (first - at);
}
int sg_cam_layer(uint64_t unit, const SgOverlay *o, SgLayer *l)
{
    /* Reports can outlive live view. Never paint or erase a layer now owned by the menu. */
    DsArea picture;
    if (!ds_cam_live(&picture)) return 0;
    const uint64_t u = unit ? unit : Z63_DS_REAR;
    const uint32_t size = LAYER_WIDTH | (LAYER_HEIGHT << 16);
    if ((u != Z63_DS_REAR && u != Z63_DS_FRONT) || !answers(u + 0x2200u, 0) || !answers(u + 0x2600u, 0)) return 0;
    if ((reg(u + 0x2200u) & 7u) != 6u || reg(u + 0x2204u) != size || reg(u + 0x2400u) != size) return 0;
    if (!(reg(u + 0x2640u) & 1u) || reg(u + 0x2600u)) return 0;
    if ((reg(u + 0x2580u) & 0xffffu) != LAYER_WIDTH * 2u || (reg(u + 0x25c0u) & 0xffffu) != LAYER_WIDTH) return 0;
    const uint64_t c = reg(u + 0x2440u) | ((uint64_t)(reg(u + 0x2444u) & 0xfu) << 32);
    const uint64_t a = reg(u + 0x2500u) | ((uint64_t)(reg(u + 0x2504u) & 0xfu) << 32);
    if (c & 3u) return 0;
    *l = (SgLayer){plane(c, LAYER_WIDTH * 2u, 2u, o), plane(a, LAYER_WIDTH, 1u, o), LAYER_WIDTH * 2u, LAYER_WIDTH};
    return l->colour && l->alpha;
}
static uint64_t unit_of(uint64_t object)
{
    const volatile uint8_t *p = fw_view(object + 8u, 8u);
    return p ? *(const volatile uint64_t *)(const volatile void *)p : 0u;
}
void fx_z63_stabilizer_layer(const Frame *f);
void fx_z63_stabilizer_layer(const Frame *f)
{
    if (!(sg_live() & SG_ENABLE) || (f->x[1] & 0xffu)) return;
    const uint64_t u = unit_of(f->x[0]);
    if (u == Z63_DS_REAR || u == Z63_DS_FRONT) sg_layer_switch(u);
}
int sg_cam_mark(const uint8_t *colour, const uint8_t *alpha) { return ds_mark(colour, alpha); }
void sg_cam_painted(void) { ds_disturbed(); }

static uint64_t field(uint64_t object, uint32_t at)
{
    const volatile uint8_t *p = object ? fw_view(object + at, 8u) : 0;
    return p ? *(const volatile uint64_t *)(const volatile void *)p : 0u;
}
static void tell(uint64_t object)
{
    void (*const done)(uint32_t, uint64_t) = (void (*)(uint32_t, uint64_t))(uintptr_t)field(object, 0x18u);
    if (done) done((uint32_t)field(object, 0x20u), field(object, 0x30u));
}
static void set_byte(uint64_t at)
{
    const volatile uint8_t *p = at ? fw_view(at, 1u) : 0;
    if (p) *(volatile uint8_t *)(uintptr_t)p = 1u;
}
uint32_t fx_z63_stabilizer_blank(Frame *f)
{
    const uint64_t parameters = field(f->x[0], 0x28u);
    const volatile uint8_t *p = parameters ? fw_view(parameters, 8u) : 0;
    if (!p) return 0u;
    if (*(const volatile uint32_t *)(const volatile void *)p) { sg_show(); return 0u; }
    if (!sg_blank()) return 0u;
    set_byte(parameters + 4u);
    tell(f->x[0]);
    f->x[0] = 1u;
    return 1u;
}
static _Atomic uint32_t planes_left;
uint32_t fx_z63_stabilizer_stop(Frame *f)
{
    const uint32_t planes = (uint32_t)f->x[1] & 7u;
    if (!planes || unit_of(f->x[0]) != Z63_DS_REAR) return 0u;
    if (!sg_keep_planes()) { atomic_fetch_and(&planes_left, ~planes); return 0u; }
    atomic_fetch_or(&planes_left, planes);
    f->x[1] &= ~UINT64_C(7);
    return 0u;
}
static int running(uint32_t planes)
{
    return ((planes & 1u) && (reg(Z63_DS_REAR + 0x100u) & 3u) == 3u) ||
           ((planes & 2u) && (reg(Z63_DS_REAR + 0x2100u) & 3u) == 3u) ||
           ((planes & 4u) && (reg(Z63_DS_REAR + 0x3100u) & 3u) == 3u);
}
uint32_t fx_z63_stabilizer_start(Frame *f)
{
    const uint32_t planes = (uint32_t)f->x[1] & 7u;
    if (!planes || !atomic_load(&planes_left) || unit_of(f->x[0]) != Z63_DS_REAR) return 0u;
    const uint32_t late = atomic_fetch_and(&planes_left, ~planes) & planes;
    if (!late) return 0u;
    fx_z63_stabilizer_stock_stop(f->x[0], late);
    for (uint32_t i = 0u; i < 50u && running(late); ++i) stock_delay(1u);
    return 0u;
}
static _Atomic uint32_t off_left;
uint32_t fx_z63_stabilizer_monitor_off(Frame *f)
{
    if (!(sg_live() & SG_SCREEN_PIXEL_SHIFT) || f->lr != Z63_SG_OFF_FROM_BURST || !sg_cam_pixel_shift()) {
        atomic_store(&off_left, 0u);
        return 0u;
    }
    atomic_store(&off_left, 1u);
    ++sg_counts.shift_screen_kept;
    stock_mute(0u);
    if (field(f->x[0], 0x18u)) { set_byte(field(f->x[0], 0x28u)); tell(f->x[0]); }
    stock_flag_set(Z63_SG_MONITOR_FLAGS, 2u);
    stock_flag_set(Z63_SG_MONITOR_FLAGS, 1u);
    return 1u;
}
static void off_now(int blank)
{
    if (!atomic_exchange(&off_left, 0u)) return;
    if (blank) stock_mute(1u);
    if (!answers(Z63_DS_REAR + 0x1200u, 0) || (reg(Z63_DS_REAR + 0x1200u) & 3u) != 3u) return;
    uint32_t got = 0u;
    stock_flag_clear(Z63_SG_MONITOR_FLAGS, 3u);
    fx_z63_stabilizer_stock_monitor_off(0u);
    (void)stock_flag_wait(Z63_SG_MONITOR_FLAGS, 1u, &got, 500u);
    stock_delay(100u);
}
uint32_t fx_z63_stabilizer_displays_start(Frame *f) { (void)f; off_now(1); return 0u; }
uint32_t fx_z63_stabilizer_display_setup(Frame *f) { (void)f; off_now(0); return 0u; }
uint32_t fx_z63_stabilizer_monitor_on(Frame *f) { (void)f; off_now(0); return 0u; }

void fx_z63_stabilizer_tick(void);
void fx_z63_stabilizer_tick(void) { sg_tick(); }
const FxZ63ModuleService fx_z63_stabilizer_service = {.call = sg_call, .stop = sg_stop};
