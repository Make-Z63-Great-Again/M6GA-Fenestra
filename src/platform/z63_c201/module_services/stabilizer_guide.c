/* camera.stabilizer.guide on the Z6III, firmware C2.01: where things are and what the values mean. The rest of the
 * service is src/services/stabilizer_guide.c, the entry code stabilizer_guide_gates.S. The values and the order of
 * the steps come from the native version of the handheld guide, which was tried on a camera. */
#include "services.h"
#include "firmware.h"
#include "../../../services/stabilizer_guide.h"
#include "../../../services/display_scene.h"
#include "../hot_resume.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

/* x0..x18, x30 and the flags as the firmware passed them; the entry code loads them again afterwards. A handler
 * answers 1 to leave the firmware's function out; x[0] is then what the caller gets. */
typedef struct { uint64_t x[19], lr, flags, spare; } Frame;
_Static_assert(sizeof(Frame) == 176u, "as in stabilizer_guide_gates.S");

/* the firmware's own functions; the two `stock_` ones are entered past the Port's branch */
extern uint32_t fx_z63_stabilizer_push(uint32_t command, uint32_t bytes, const void *data, void (*done)(uint32_t, const uint32_t *));
extern uint32_t fx_z63_stabilizer_request(const void *request, void (*done)(uint32_t, const uint32_t *));
extern void fx_z63_stabilizer_mute(uint32_t blank);
extern void fx_z63_stabilizer_flag_set(uint64_t flags, uint32_t bits);
extern void fx_z63_stabilizer_flag_clear(uint64_t flags, uint32_t bits);
extern uint32_t fx_z63_stabilizer_flag_wait(uint64_t flags, uint32_t bits, uint32_t *got, uint32_t ms);
extern void fx_z63_stabilizer_delay(uint32_t ms);
extern void fx_z63_stabilizer_stock_monitor_off(uint64_t request);
extern void fx_z63_stabilizer_stock_stop(uint64_t unit, uint32_t parts);

/* ---- places the Port's branches are at ---- */
static const struct { uint32_t at, stock; } site[] = {
    {0x40e9dc04u, 0xd2829708u},     /* a report from the chip is filed (x0 the record) */
    {0x40e9eef0u, 0xf81b0ffeu},     /* a command for the chip is queued (w0 command, w1 bytes, x2 data) */
    {0x40e9f134u, 0x71000b5fu}, {0x40e9f194u, 0x71000b5fu},     /* commands refused while a service request runs */
    {0x40ea1954u, 0x54000121u}, {0x40ea3558u, 0x5280040au},     /* a pixel-shift exposure's packet, a shift's flag byte */
    {0x402b39c4u, 0xf9400408u},     /* layer switch (x0 unit, w1 layer) */
    {0x402b0928u, 0xf81f0ffeu}, {0x402b0814u, 0xf81f0ffeu},     /* stop and start planes (x0 unit, w1 which) */
    {0x402dc1f4u, 0xf81d0ffeu},     /* the display task blanks the screen for an exposure, or shows it again */
    {0x402dd768u, 0xd10103ffu}, {0x402de9d8u, 0xf81e0ffeu},     /* rear monitor off, on */
    {0x402da66cu, 0xd101c3ffu}, {0x402da020u, 0xf81d0ffeu},     /* set the display up, start the displays */
};
uint32_t sg_cam_routes(int32_t *detail)
{
    for (uint32_t i = 0; i < sizeof site / sizeof *site; ++i) {
        const uint32_t r = fw_route(site[i].at, site[i].stock);
        if (r == FW_ROUTE_READY) continue;
        *detail = (int32_t)i + 1;
        return r == FW_ROUTE_TAKEN ? SG_WHY_IN_USE : SG_WHY_HOOKS;
    }
    return SG_FINE;
}

/* ---- the chip's parameters ---- */
/* Three axes, 0x180 bytes each. The chip loads the block from its flash when it starts; only the running copy is
 * ever changed.
 *   hold     In an exposure every step takes K/65536 of the way back to the centre. With the words at +0, +6 and
 *            +20 of this piece at 0, K is 0 in an exposure of the Normal kind.
 *   centre   Bit 0 of byte 0xaf1 makes the fast loop's target 0 in one motion state: the sensor glides back while the
 *            shutter is open.
 *   drift    The filter that takes a slow sway for the gyro's own offset: motion limit at +0x46, low-pass in mHz at
 *            +0x62, the way down to it after a start at +0x68, +0x66 t, +0x64 t^2. */
enum { AXIS = 0x180u, HOLD_AT = 0x12eu, HOLD_BYTES = 22u, DRIFT_AT = 0x46u, DRIFT_BYTES = 36u, CENTRE_AT = 0xaf0u, ID_AT = 0xaf8u };
static const SgPiece piece_of[] = {
    {HOLD_AT, HOLD_BYTES, SG_HOLD_CENTER}, {HOLD_AT + AXIS, HOLD_BYTES, SG_HOLD_CENTER}, {HOLD_AT + 2u * AXIS, HOLD_BYTES, SG_HOLD_CENTER},
    {CENTRE_AT, 2u, SG_HOLD_CENTER}, {DRIFT_AT, DRIFT_BYTES, SG_SLOW_DRIFT}, {DRIFT_AT + AXIS, DRIFT_BYTES, SG_SLOW_DRIFT}};
enum { BLOCK = 0xb00u, LAYER_WIDTH = 1024u, LAYER_HEIGHT = 682u };
const SgCamera sg_camera = {.block_bytes = BLOCK, .piece_count = sizeof piece_of / sizeof *piece_of, .piece = piece_of,
                            .layer_width = LAYER_WIDTH, .layer_height = LAYER_HEIGHT};
FX_HOT_KEEP SgKept sg_cam_kept;                 /* a cancelled power-off resets the Port, not the chip */
uint64_t sg_cam_ticks(void) { return fw_ticks(); }
uint64_t sg_cam_tick_rate(void) { return fw_rate(); }
void sg_cam_flush(const void *memory, uint32_t bytes) { fw_flush((uintptr_t)memory, bytes); }

extern _Atomic uint32_t fx_z63_stabilizer_accept, fx_z63_stabilizer_steady;
_Atomic uint32_t fx_z63_stabilizer_accept, fx_z63_stabilizer_steady;            /* read by the entry code */
void sg_cam_accept(int on) { atomic_store(&fx_z63_stabilizer_accept, on ? 1u : 0u); }
void sg_cam_steady(int on) { atomic_store(&fx_z63_stabilizer_steady, on ? 1u : 0u); }
static const struct { uint8_t at; int16_t own, ours; } drift[] = {
    {0x46u, 1400, 1150}, {0x62u, 100, 60}, {0x64u, 100, 86}, {0x66u, -350, -345}, {0x68u, 400, 400}};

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
        for (uint32_t i = 0; i < 3u; ++i) {
            const int w = word(own + at[i]);
            if (!w) e = SG_OWN_CHANGED;                     /* the chip's own table has 51, 93 or 72, and 13 there */
            else if (w < 0 || w > 1000) return SG_OWN_UNKNOWN;
            set_word(ours + at[i], 0);
        }
        return e;
    }
    uint32_t mine = 0u;
    for (uint32_t i = 0; i < sizeof drift / sizeof *drift; ++i) {
        const int w = word(own + drift[i].at - DRIFT_AT);
        if (w != drift[i].own && w != drift[i].ours) return SG_OWN_UNKNOWN;
        if (w != drift[i].own) ++mine;
        set_word(ours + drift[i].at - DRIFT_AT, drift[i].ours);
    }
    return mine ? SG_OWN_CHANGED : SG_OWN_GOOD;
}

/* The firmware's service request. These two numbers, inside the parameter block, are all that this file can send. */
enum { READ_RUNNING = 0xf040u, WRITE_RUNNING = 0xf041u, ANSWERED = 0x04290023u, QUEUE_READ = 5u, QUEUE_WRITE = 6u };
typedef struct { uint32_t id, at, bytes, none[3]; uint64_t from, to; uint32_t rest[2]; } Request;
_Static_assert(sizeof(Request) == 0x30u && offsetof(Request, from) == 0x18u && offsetof(Request, to) == 0x20u, "firmware layout");
#define TASK_STATE  UINT64_C(0xa03d51f78)       /* 2 idle, 3 a camera command in flight, 4 a service request in flight */
#define QUEUE_GOT   UINT64_C(0xa03d51f48)
#define QUEUE_PUT   UINT64_C(0xa03d51f4c)

int sg_cam_chip_ready(void)
{
    const uint32_t state = FW_AT(uint32_t, TASK_STATE);
    return (state == 2u || state == 3u) && FW_AT(uint32_t, QUEUE_PUT) - FW_AT(uint32_t, QUEUE_GOT) <= 8u;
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
    /* the stabiliser task holds the lock that the wrapper takes, so from there it goes into the queue directly */
    return (int)((hook ? fx_z63_stabilizer_push(id == WRITE_RUNNING ? QUEUE_WRITE : QUEUE_READ, sizeof *q, q, done)
                       : fx_z63_stabilizer_request(q, done)) & 1u);
}
static Request request;                         /* one at a time; the queue copies it */
int sg_cam_read(uint32_t at, uint32_t bytes, uint8_t *to, int hook) { return send(READ_RUNNING, at, bytes, (uintptr_t)to, hook, &request, answered); }
int sg_cam_write(uint32_t at, uint32_t bytes, const uint8_t *from, int hook) { return send(WRITE_RUNNING, at, bytes, (uintptr_t)from, hook, &request, answered); }
int sg_cam_write_ahead(uint32_t piece, const uint8_t *from)
{
    static Request ahead;
    return send(WRITE_RUNNING, piece_of[piece].at, piece_of[piece].bytes, (uintptr_t)from, 1, &ahead, not_awaited);
}

/* ---- exposure commands and reports ---- */
#define PIXEL_SHIFT_ITEM UINT64_C(0xa03f0ac50)
int sg_cam_pixel_shift(void) { return FW_AT(uint32_t, PIXEL_SHIFT_ITEM) != 0u; }

/* An exposure command, 40 bytes: time (8), kind (0 none, 1 Normal, 2 Sport), ..., word 5 the exposure in us, word 7 how
 * much of the motion is corrected, a byte per axis, 0x0f all of it. A pixel-shift frame has 0 for both. */
enum { EXPOSURE = 0x0bu, EXPOSURE_WORDS = 10u, KIND = 2u, LENGTH = 5u, CORRECTION = 7u, ALL_CORRECTED = 0x0f0fu };
uint32_t fx_z63_stabilizer_queue(Frame *f)
{
    static uint32_t changed[EXPOSURE_WORDS], correction;
    if (((uint32_t)f->x[0] & 0xffu) != EXPOSURE) return 0u;
    uint32_t w[EXPOSURE_WORDS] = {0};
    const volatile uint8_t *d = (uint32_t)f->x[1] == sizeof w && !(f->x[2] & 3u) ? fw_view(f->x[2], sizeof w) : 0;
    for (uint32_t i = 0; i < EXPOSURE_WORDS && d; ++i) w[i] = ((const volatile uint32_t *)(const volatile void *)d)[i];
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
    f->x[2] = (uintptr_t)changed;                           /* the queue copies it before the next command can come */
    return 0u;
}
uint32_t fx_z63_stabilizer_report(Frame *f)
{
    /* per axis (left-right, up-down, rotation) five samples of the position, then the motion; the first ones */
    static const uint8_t position_at[3] = {0x14, 0x2c, 0x44}, motion_at[3] = {0x22, 0x3a, 0x52};
    if (!(sg_live() & SG_ENABLE)) return 0u;
    const volatile uint8_t *r = fw_view(f->x[0], 0x54u);
    if (!r) return 0u;
    int16_t motion[3], position[3];
    for (uint32_t i = 0; i < 3u; ++i) {
        motion[i] = (int16_t)(uint16_t)(r[motion_at[i]] | (uint32_t)r[motion_at[i] + 1u] << 8);
        position[i] = (int16_t)(uint16_t)(r[position_at[i]] | (uint32_t)r[position_at[i] + 1u] << 8);
    }
    sg_report(motion, position);
    return 0u;
}

/* ---- the screen layer ---- */
#define REAR  UINT64_C(0x15484000)              /* display unit of the rear screen */
#define FRONT UINT64_C(0x15480000)
#define BUS   UINT64_C(0x400000000)             /* the display's addresses are this much above the CPU's */
#if defined(__aarch64__)
static uint32_t reg(uint64_t at) { return *(const volatile uint32_t *)(uintptr_t)at; }
static int answers(uint64_t at, int write)      /* may this address be read, or written? */
{
    uint64_t par, daif;
    if (write) __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1w, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(at) : "memory");
    else __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(at) : "memory");
    return !(par & 1u);
}
#else
uint32_t fx_test_register(uint64_t at);
int fx_test_writable(uint64_t at);
static uint32_t reg(uint64_t at) { return fx_test_register(at); }
static int answers(uint64_t at, int write) { (void)at; return !write || fx_test_writable(at); }
#endif
static uint8_t *plane(uint64_t bus, uint32_t stride, uint32_t pixel, const SgOverlay *o)
{
    if (bus < UINT64_C(0xe00000000)) return 0;
    const uint64_t at = bus - BUS, first = at + (uint64_t)o->y * stride + (uint64_t)o->x * pixel;
    const uint64_t bytes = (uint64_t)(o->height - 1u) * stride + (uint64_t)o->width * pixel;
    if (!fw_view(first, bytes)) return 0;
    for (uint64_t p = first & ~UINT64_C(4095); p < first + bytes; p += 4096u) if (!answers(p, 1)) return 0;
    /* only arithmetic with the area's offsets follows, so the start of the plane itself need not be mapped */
    return (uint8_t *)(uintptr_t)fw_view(first, bytes) - (first - at);
}
int sg_cam_layer(uint64_t unit, const SgOverlay *o, SgLayer *l)
{
    const uint64_t u = unit ? unit : REAR;
    const uint32_t size = LAYER_WIDTH | LAYER_HEIGHT << 16;
    if ((u != REAR && u != FRONT) || !answers(u + 0x2200u, 0) || !answers(u + 0x2600u, 0)) return 0;
    if ((reg(u + 0x2200u) & 7u) != 6u || reg(u + 0x2204u) != size || reg(u + 0x2400u) != size) return 0;
    if (!(reg(u + 0x2640u) & 1u) || reg(u + 0x2600u)) return 0;
    if ((reg(u + 0x2580u) & 0xffffu) != LAYER_WIDTH * 2u || (reg(u + 0x25c0u) & 0xffffu) != LAYER_WIDTH) return 0;
    const uint64_t c = reg(u + 0x2440u) | (uint64_t)(reg(u + 0x2444u) & 0xfu) << 32, a = reg(u + 0x2500u) | (uint64_t)(reg(u + 0x2504u) & 0xfu) << 32;
    if (c & 3u) return 0;
    *l = (SgLayer){plane(c, LAYER_WIDTH * 2u, 2u, o), plane(a, LAYER_WIDTH, 1u, o), LAYER_WIDTH * 2u, LAYER_WIDTH};
    return l->colour && l->alpha;
}
/* a display unit object has its registers' address at +8 */
static uint64_t unit_of(uint64_t object)
{
    const volatile uint8_t *p = fw_view(object + 8u, 8u);
    return p ? *(const volatile uint64_t *)(const volatile void *)p : 0u;
}
/* From the layer switch, which camera.display.scene uses too (display_scene.c). */
void fx_z63_stabilizer_layer(const Frame *f);
void fx_z63_stabilizer_layer(const Frame *f)
{
    if (!(sg_live() & SG_ENABLE) || (f->x[1] & 0xffu)) return;
    const uint64_t u = unit_of(f->x[0]);
    if (u == REAR || u == FRONT) sg_layer_switch(u);
}
int sg_cam_mark(const uint8_t *colour, const uint8_t *alpha) { return ds_mark(colour, alpha); }
void sg_cam_painted(void) { ds_disturbed(); }

/* ---- the screen during a long exposure ---- */
/* The display task's requests: +0x18 callback, +0x20 its code, +0x28 parameters, +0x30 its argument. */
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
    if (at && fw_view(at, 1u)) *(volatile uint8_t *)(uintptr_t)fw_view(at, 1u) = 1u;
}
/* Parameter word 0 is 0: dark; else show the picture again. A request that is left out is answered as done. */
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
/* 44 ms after the exposure command the driver stops the planes of the rear unit (bits 0 to 2) as well and starts them
 * again when live view is back. Left out too, and run just before that start, which expects them stopped. */
static _Atomic uint32_t planes_left;
uint32_t fx_z63_stabilizer_stop(Frame *f)
{
    const uint32_t planes = (uint32_t)f->x[1] & 7u;
    if (!planes || unit_of(f->x[0]) != REAR) return 0u;
    if (!sg_keep_planes()) { atomic_fetch_and(&planes_left, ~planes); return 0u; }
    atomic_fetch_or(&planes_left, planes);
    f->x[1] &= ~UINT64_C(7);
    return 0u;
}
static int running(uint32_t planes)
{
    return ((planes & 1u) && (reg(REAR + 0x100u) & 3u) == 3u) || ((planes & 2u) && (reg(REAR + 0x2100u) & 3u) == 3u) ||
           ((planes & 4u) && (reg(REAR + 0x3100u) & 3u) == 3u);
}
uint32_t fx_z63_stabilizer_start(Frame *f)
{
    const uint32_t planes = (uint32_t)f->x[1] & 7u;
    if (!planes || !atomic_load(&planes_left) || unit_of(f->x[0]) != REAR) return 0u;
    const uint32_t late = atomic_fetch_and(&planes_left, ~planes) & planes;
    if (!late) return 0u;
    fx_z63_stabilizer_stock_stop(f->x[0], late);
    for (uint32_t i = 0; i < 50u && running(late); ++i) fx_z63_stabilizer_delay(1u);
    return 0u;
}

/* ---- the screen during a pixel-shift burst ---- */
/* The camera switches the rear monitor off 73 ms before the first frame and on after the last. The switch-off is left
 * out as a whole and its requester told what it would have been told. What follows the burst has to run in full, and it
 * expects the monitor off: the switch-off is made up for as soon as that sequence begins. This does not depend on
 * the settings, so that it also happens when the module has gone in between. */
#define OFF_FROM_BURST UINT64_C(0x402db29c)
#define MONITOR_FLAGS  UINT64_C(0xa02fa2d0c)     /* bit 0: done, bit 1: begun */
static _Atomic uint32_t off_left;
uint32_t fx_z63_stabilizer_monitor_off(Frame *f)
{
    if (!(sg_live() & SG_SCREEN_PIXEL_SHIFT) || f->lr != OFF_FROM_BURST || !sg_cam_pixel_shift()) { atomic_store(&off_left, 0u); return 0u; }
    atomic_store(&off_left, 1u);
    ++sg_counts.shift_screen_kept;
    fx_z63_stabilizer_mute(0u);                             /* the picture was blanked just before */
    if (field(f->x[0], 0x18u)) { set_byte(field(f->x[0], 0x28u)); tell(f->x[0]); }
    fx_z63_stabilizer_flag_set(MONITOR_FLAGS, 2u);
    fx_z63_stabilizer_flag_set(MONITOR_FLAGS, 1u);
    return 1u;
}
static void off_now(int blank)
{
    if (!atomic_exchange(&off_left, 0u)) return;
    if (blank) fx_z63_stabilizer_mute(1u);
    if (!answers(REAR + 0x1200u, 0) || (reg(REAR + 0x1200u) & 3u) != 3u) return;       /* the output is stopped already */
    uint32_t got = 0u;
    fx_z63_stabilizer_flag_clear(MONITOR_FLAGS, 3u);
    fx_z63_stabilizer_stock_monitor_off(0u);
    (void)fx_z63_stabilizer_flag_wait(MONITOR_FLAGS, 1u, &got, 500u);
    fx_z63_stabilizer_delay(100u);                          /* the panel's supply */
}
uint32_t fx_z63_stabilizer_displays_start(Frame *f) { (void)f; off_now(1); return 0u; }
uint32_t fx_z63_stabilizer_display_setup(Frame *f) { (void)f; off_now(0); return 0u; }
uint32_t fx_z63_stabilizer_monitor_on(Frame *f) { (void)f; off_now(0); return 0u; }

void fx_z63_stabilizer_tick(void);
void fx_z63_stabilizer_tick(void) { sg_tick(); }                /* the Port's settings task, every 33 ms */
const FxZ63ModuleService fx_z63_stabilizer_service = {.call = sg_call, .stop = sg_stop};
