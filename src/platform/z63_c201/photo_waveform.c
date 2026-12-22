#include "photo_waveform.h"
#include "item51.h"
#include "photo_log.h"
#include "port.h"
#include "card_boot_native.h"
#include "task.h"
#ifdef FX_HOT_RESUME
#include "hot_resume.h"
#else
#define FX_HOT_KEEP
static inline void fx_hot_heap_forget(void *p) { (void)p; }
#endif

extern int fx_card_port_boot_aborted(void);

/* Read-only mirror for zero-overhead assembly fast path at 0x402b39c4. */
_Atomic uint32_t fx_z63_wf_armed = 0u;

/* Persistent worker state across FX_HOT_RESUME warm restarts. */
static FX_HOT_KEEP _Atomic uint32_t s_wf_thread_started = 0u;
static FX_HOT_KEEP _Atomic uint32_t s_wf_thread_stop = 0u;
static FX_HOT_KEEP _Atomic uint32_t s_wf_thread_busy = 0u;

#define WF_DISP0_BASE       UINT64_C(0x15480000)
#define WF_DISP1_BASE       UINT64_C(0x15484000)
#define WF_DDR_MIN          UINT64_C(0xa00000000)
#define WF_DDR_MAX          UINT64_C(0xa80000000)
#define WF_MOVIE_STATE_ADDR UINT64_C(0xa03d857e0) /* 0=idle, 1=start, 2=live, 3=stop */
#define WF_MARGIN_X         16u
#define WF_MARGIN_Y         20u
#define WF_WORKER_STACK     16384u
#define WF_WORKER_PRIO      34u /* strictly lower than settings worker (33) & UI */
#define WF_WORKER_ACTIVE_MS 16u /* background render cadence (~60 Hz max) */
#define WF_WORKER_IDLE_MS   40u

enum {
    WF_SKIP_NONE        = 0u,
    WF_SKIP_REQ_SLOT    = 1u,
    WF_SKIP_UNIT        = 2u,
    WF_SKIP_MODE_OFF    = 3u,
    WF_SKIP_MASTER_OFF  = 4u,
    WF_SKIP_PHOTO_CTX   = 5u,
    WF_SKIP_MOVIE_STATE = 6u,
    WF_SKIP_MENU        = 7u,
    WF_SKIP_VIEW_ID     = 8u,
    WF_SKIP_BUFFERS     = 9u,
    WF_SKIP_SLOT0_INFO  = 10u,
    WF_SKIP_NV12_INFO   = 11u,
    WF_SKIP_WORKER      = 12u,
};

#if defined(__aarch64__)
static inline void wf_clean_dma_nodsb(const void *addr, uint32_t bytes)
{
    uintptr_t p = ((uintptr_t)addr) & ~(uintptr_t)UINT64_C(63);
    uintptr_t end = (uintptr_t)addr + bytes;
    for (; p < end; p += 64u)
        __asm__ volatile("dc cvac, %0" : : "r"(p) : "memory");
}

static inline int wf_page_readable_ddr(uint64_t bus, uint64_t len)
{
    if (!len || bus < WF_DDR_MIN || bus >= WF_DDR_MAX || len > WF_DDR_MAX - bus)
        return 0;
    uint64_t start = bus & ~UINT64_C(0xfff);
    uint64_t last  = (bus + len - 1u) & ~UINT64_C(0xfff);
    for (uint64_t p = start; p <= last; p += 4096u) {
        uint64_t par;
        __asm__ volatile("at s1e1r, %1\n\tisb\n\tmrs %0, par_el1"
                         : "=r"(par) : "r"(p) : "memory");
        if ((par & 1u) || (par & UINT64_C(0xfffffffff000)) != p)
            return 0;
    }
    return 1;
}

static uint64_t wf_norm_bus(uint32_t lo, uint32_t hi)
{
    uint64_t bus = (uint64_t)lo | ((uint64_t)(hi & 0xfu) << 32);
    if ((bus >> 34) == 3u)
        bus -= UINT64_C(0x400000000);
    return bus;
}

static uint32_t wf_shooting_photo_check(void)
{
    if (fx_card_port_boot_aborted())
        return WF_SKIP_MASTER_OFF;
    /* Hard-exclude active movie state (1=start, 2=live, 3=stop).
     * Do NOT reject 0xa03d804ac == 8u: that value is also active in photo live view. */
    if (*(const volatile uint32_t *)(uintptr_t)WF_MOVIE_STATE_ADDR != 0u)
        return WF_SKIP_MOVIE_STATE;
    if (!fx_z63_photo_log_context_is_photo())
        return WF_SKIP_PHOTO_CTX;
    /* Menu / iMenu exclusion (verified C2.01 0x403ee214). */
    const uint8_t *menu = ((const uint8_t *(*)(void))(uintptr_t)0x403ee214u)();
    if (menu) {
        uint16_t grp = *(const uint16_t *)menu;
        uint16_t id  = *(const uint16_t *)(menu + 2u);
        if (grp == 2u)
            return WF_SKIP_MENU;
        if ((grp == 4u || grp == 5u) && id == 0x65du)
            return WF_SKIP_MENU;
    }
    /* View exclusion: only show in shooting view (id == 3). */
    uintptr_t vp = *(const volatile uintptr_t *)(uintptr_t)UINT64_C(0xa03393110);
    if (!vp || vp < WF_DDR_MIN || vp >= WF_DDR_MAX - 0x60u)
        return WF_SKIP_VIEW_ID;
    uint32_t view_id = ((uint32_t (*)(uintptr_t))(uintptr_t)0x403a2da0u)(vp);
    if (view_id != 3u)
        return WF_SKIP_VIEW_ID;
    return WF_SKIP_NONE;
}

static int wf_read_slot0_info(uintptr_t unit,
                              uint8_t **color_out, uint8_t **alpha_out,
                              uint32_t *w_out, uint32_t *h_out,
                              uint32_t *cs_out, uint32_t *as_out)
{
    volatile const uint32_t *r = (volatile const uint32_t *)unit;
    uint32_t fmt   = r[0x2200u / 4u];
    uint32_t roien = r[0x2640u / 4u];
    uint32_t ext   = r[0x2400u / 4u];
    uint32_t cs    = r[0x2580u / 4u] & 0xffffu;
    uint32_t as    = r[0x25c0u / 4u] & 0xffffu;
    if ((fmt & 7u) != 6u || (roien & 1u) == 0u)
        return 0;
    uint32_t sw = ext & 0xffffu;
    uint32_t sh = (ext >> 16) & 0x3fffu;
    if (sw < 320u || sw > 2048u || sh < 240u || sh > 1440u ||
        cs < sw * 2u || as < sw)
        return 0;
    uint64_t cbus = ((uint64_t)r[0x2444u / 4u] << 32) | r[0x2440u / 4u];
    uint64_t abus = ((uint64_t)r[0x2504u / 4u] << 32) | r[0x2500u / 4u];
    if (cbus >= UINT64_C(0xc00000000)) cbus -= UINT64_C(0x400000000);
    if (abus >= UINT64_C(0xc00000000)) abus -= UINT64_C(0x400000000);
    if (!wf_page_readable_ddr(cbus, (uint64_t)cs * sh) ||
        !wf_page_readable_ddr(abus, (uint64_t)as * sh))
        return 0;
    *color_out = (uint8_t *)(uintptr_t)cbus;
    *alpha_out = (uint8_t *)(uintptr_t)abus;
    *w_out = sw; *h_out = sh;
    *cs_out = cs; *as_out = as;
    return 1;
}

static int wf_read_nv12_desc(uintptr_t unit,
                             uint64_t *ybus_out, uint64_t *uvbus_out,
                             uint32_t *w_out, uint32_t *h_out,
                             uint32_t *ys_out, uint32_t *uvs_out)
{
    volatile const uint32_t *r = (volatile const uint32_t *)unit;
    uint32_t out0 = r[0x1200u / 4u] & 3u;
    uint32_t out1 = r[0x1280u / 4u] & 3u;
    if ((out0 != 3u && out1 != 3u) ||
        (r[0x100u / 4u] & 3u) != 3u ||
        (r[0x200u / 4u] & 31u) != 4u)
        return 0;
    uint32_t size = r[0x208u / 4u];
    uint32_t w = size & 0xffffu;
    uint32_t h = (size >> 16) & 0x3fffu;
    uint32_t ys = r[0x250u / 4u] & 0xffffu;
    uint32_t uvs = r[0x254u / 4u] & 0xffffu; /* verified independent register 0x402b17f4 */
    if (!w || !h || ys < w || uvs < (w & ~1u))
        return 0;
    uint64_t ybus  = wf_norm_bus(r[0x210u / 4u], r[0x214u / 4u]);
    uint64_t uvbus = wf_norm_bus(r[0x230u / 4u], r[0x234u / 4u]);
    uint64_t ylen  = (uint64_t)ys * h;
    uint64_t uvlen = (uint64_t)uvs * ((h + 1u) >> 1);
    if (!wf_page_readable_ddr(ybus, ylen) || !wf_page_readable_ddr(uvbus, uvlen))
        return 0;
    *ybus_out = ybus; *uvbus_out = uvbus;
    *w_out = w; *h_out = h;
    *ys_out = ys; *uvs_out = uvs;
    return 1;
}

static void wf_erase_saved_box(FxZ63WfSavedBox *box)
{
    if (!box || !box->valid)
        return;
    uint8_t *cp = 0, *ap = 0;
    uint32_t sw = 0, sh = 0, cs = 0, as = 0;
    if (wf_read_slot0_info(box->unit, &cp, &ap, &sw, &sh, &cs, &as)) {
        pwf_erase_slot0_alpha(ap, as, box->ox, box->oy, box->w, box->h, sw, sh);
        uint32_t ye = (box->oy + box->h > sh) ? sh : (box->oy + box->h);
        uint32_t xw = (box->ox + box->w > sw) ? (sw - box->ox) : box->w;
        for (uint32_t y = box->oy; y < ye; ++y)
            wf_clean_dma_nodsb(ap + (uint64_t)y * as + box->ox, xw);
        __asm__ volatile("dsb sy" : : : "memory");
    }
    box->valid = 0u;
}

static void wf_worker_entry(void *unused)
{
    (void)unused;
    for (;;) {
        if (atomic_load_explicit(&s_wf_thread_stop, memory_order_acquire) ||
            fx_card_port_boot_aborted()) {
            (void)fx_card_boot_wait_ms(0, 50u);
            continue;
        }
        FxZ63PortState *port = fx_z63_port_state();
        if (!port) {
            (void)fx_card_boot_wait_ms(0, 50u);
            continue;
        }
        FxZ63PhotoWaveform *wf = &port->waveform;
        PwfMode mode = (PwfMode)atomic_load_explicit(&wf->mode, memory_order_acquire);
        if (mode == PWF_MODE_OFF ||
            !atomic_load_explicit(&wf->snap_valid, memory_order_acquire) ||
            !wf->scratch || !wf->rgba_buf || !wf->yuv_buf[0] || !wf->alpha_buf[0]) {
            (void)fx_card_boot_wait_ms(0, WF_WORKER_IDLE_MS);
            continue;
        }

        /* Lock-free seqlock read of the latest liveview NV12 snapshot. */
        FxZ63WfSnapshot snap;
        uint32_t seq1 = atomic_load_explicit(&wf->snap_seq, memory_order_acquire);
        if (seq1 & 1u) {
            (void)fx_card_boot_wait_ms(0, 2u);
            continue;
        }
        snap = wf->snap;
        uint32_t seq2 = atomic_load_explicit(&wf->snap_seq, memory_order_acquire);
        if (seq1 != seq2 || !snap.width || !snap.height || !snap.wfw || !snap.wfh) {
            (void)fx_card_boot_wait_ms(0, 2u);
            continue;
        }

        atomic_store_explicit(&s_wf_thread_busy, 1u, memory_order_release);

        /* Re-validate DDR readability immediately before sampling off the display thread. */
        uint64_t ylen  = (uint64_t)snap.y_stride * snap.height;
        uint64_t uvlen = (uint64_t)snap.uv_stride * ((snap.height + 1u) >> 1);
        if (wf_page_readable_ddr(snap.y_bus, ylen) &&
            wf_page_readable_ddr(snap.uv_bus, uvlen) &&
            !atomic_load_explicit(&s_wf_thread_stop, memory_order_acquire) &&
            !fx_card_port_boot_aborted()) {
            /* Choose an output slot not currently being copied by the display hook. */
            uint32_t front = atomic_load_explicit(&wf->front_idx, memory_order_acquire) & 1u;
            uint32_t back = wf->double_buf ? (1u - front) : 0u;
            uint32_t blit = atomic_load_explicit(&wf->blit_idx, memory_order_acquire);
            if (blit != back + 1u && wf->yuv_buf[back] && wf->alpha_buf[back]) {
                PwfFrame frame = {
                    .y_plane    = (const uint8_t *)(uintptr_t)snap.y_bus,
                    .uv_plane   = (const uint8_t *)(uintptr_t)snap.uv_bus,
                    .width      = snap.width,
                    .height     = snap.height,
                    .y_stride   = snap.y_stride,
                    .uv_stride  = snap.uv_stride,
                    .swap_uv    = (uint8_t)(snap.swap_uv & 1u),
                    .matrix     = PWF_MATRIX_BT709,
                    .full_range = (uint8_t)(snap.full_range & 1u),
                    .reserved   = 0u,
                };
                PwfOptions opts = {
                    .mode         = (PwfMode)snap.mode,
                    .size         = (PwfSize)snap.size,
                    .position     = (PwfPosition)snap.position,
                    .transparency = (uint8_t)snap.transparency,
                    .max_rows     = 0u,
                };
                if (pwf_render_rgba(&frame, &opts, wf->scratch, wf->rgba_buf, snap.wfw * 4u) == 0 &&
                    !atomic_load_explicit(&s_wf_thread_stop, memory_order_acquire) &&
                    atomic_load_explicit(&wf->snap_gen, memory_order_acquire) == snap.gen &&
                    atomic_load_explicit(&wf->blit_idx, memory_order_acquire) != back + 1u) {
                    pwf_pack_yuv422(wf->rgba_buf, snap.wfw, snap.wfh, snap.wfw * 4u,
                                    wf->yuv_buf[back], snap.wfw * 2u,
                                    wf->alpha_buf[back], snap.wfw);
                    if (!atomic_load_explicit(&s_wf_thread_stop, memory_order_acquire) &&
                        atomic_load_explicit(&wf->snap_gen, memory_order_acquire) == snap.gen &&
                        atomic_load_explicit(&wf->blit_idx, memory_order_acquire) != back + 1u) {
                        wf->front_key = snap.key;
                        wf->front_w = snap.wfw;
                        wf->front_h = snap.wfh;
                        atomic_store_explicit(&wf->front_gen, snap.gen, memory_order_release);
                        atomic_store_explicit(&wf->front_idx, back, memory_order_release);
                        atomic_store_explicit(&wf->front_valid, 1u, memory_order_release);
                        wf->frames_rendered++;
                    }
                }
            }
        }

        atomic_store_explicit(&s_wf_thread_busy, 0u, memory_order_release);
        (void)fx_card_boot_wait_ms(0, WF_WORKER_ACTIVE_MS);
    }
}

static int wf_ensure_worker(FxZ63PhotoWaveform *wf)
{
    if (atomic_load_explicit(&s_wf_thread_started, memory_order_acquire)) {
        atomic_store_explicit(&wf->worker_ready, 1u, memory_order_release);
        return 1;
    }
    void *allocation = fx_card_boot_allocate(0, WF_WORKER_STACK + 15u);
    if (!allocation) return 0;
    void *stack = (void *)(((uintptr_t)allocation + 15u) & ~(uintptr_t)15u);
    FxZ63TaskScope task = {0};
    FxResult created = fx_z63_task_create(&task, wf_worker_entry, 0, stack,
                                          WF_WORKER_STACK, WF_WORKER_PRIO, 1u, UINT32_MAX);
    if (created != FX_OK) {
        fx_card_boot_release(0, allocation);
        return 0;
    }
    fx_hot_heap_forget(allocation); /* persistent across FX_HOT_RESUME */
    atomic_store_explicit(&s_wf_thread_stop, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_thread_started, 1u, memory_order_release);
    if (fx_z63_task_resume(&task) != FX_OK) {
        atomic_store_explicit(&s_wf_thread_stop, 1u, memory_order_release);
        return 0;
    }
    atomic_store_explicit(&wf->worker_ready, 1u, memory_order_release);
    return 1;
}
#else
static int wf_ensure_worker(FxZ63PhotoWaveform *wf)
{
    atomic_store_explicit(&wf->worker_ready, 1u, memory_order_release);
    return 1;
}
#endif

static int wf_ensure_buffers(FxZ63PhotoWaveform *wf)
{
    if (!wf->scratch) {
        wf->scratch = (PwfScratch *)fx_card_boot_allocate(0, (uint32_t)sizeof(PwfScratch));
        if (!wf->scratch) return 0;
    }
    if (!wf->rgba_buf) {
        wf->rgba_buf = (uint8_t *)fx_card_boot_allocate(0, PWF_MAX_W * PWF_MAX_H * 4u);
        if (!wf->rgba_buf) return 0;
    }
    if (!wf->yuv_buf[0]) {
        wf->yuv_buf[0] = (uint8_t *)fx_card_boot_allocate(0, PWF_MAX_W * PWF_MAX_H * 2u);
        if (!wf->yuv_buf[0]) return 0;
    }
    if (!wf->alpha_buf[0]) {
        wf->alpha_buf[0] = (uint8_t *)fx_card_boot_allocate(0, PWF_MAX_W * PWF_MAX_H);
        if (!wf->alpha_buf[0]) return 0;
    }
    /* Slot [1] enables lock-free double buffering; degrade gracefully to guarded slot [0] if OOM. */
    if (!wf->yuv_buf[1])
        wf->yuv_buf[1] = (uint8_t *)fx_card_boot_allocate(0, PWF_MAX_W * PWF_MAX_H * 2u);
    if (!wf->alpha_buf[1])
        wf->alpha_buf[1] = (uint8_t *)fx_card_boot_allocate(0, PWF_MAX_W * PWF_MAX_H);
    wf->double_buf = (wf->yuv_buf[1] && wf->alpha_buf[1]) ? 1u : 0u;
    return 1;
}

static void wf_invalidate(FxZ63PhotoWaveform *wf)
{
    atomic_fetch_add_explicit(&wf->snap_gen, 1u, memory_order_acq_rel);
    atomic_store_explicit(&wf->front_valid, 0u, memory_order_release);
    wf->next_ms = 0u;
}

void fx_z63_photo_waveform_init(FxZ63PortState *port)
{
    if (!port) return;
    FxZ63PhotoWaveform *wf = &port->waveform;
    atomic_store_explicit(&wf->mode, PWF_MODE_OFF, memory_order_release);
    atomic_store_explicit(&wf->size, PWF_SIZE_STANDARD, memory_order_release);
    atomic_store_explicit(&wf->position, PWF_POS_BOTTOM_LEFT, memory_order_release);
    atomic_store_explicit(&wf->transparency, 2u, memory_order_release);
    atomic_store_explicit(&wf->busy, 0u, memory_order_release);
    atomic_store_explicit(&wf->swap_uv, 0u, memory_order_release);
    atomic_store_explicit(&wf->full_range, 1u, memory_order_release);
    wf->next_ms = 0u;
    wf->scratch = 0;
    wf->rgba_buf = 0;
    wf->yuv_buf[0] = 0;
    wf->yuv_buf[1] = 0;
    wf->alpha_buf[0] = 0;
    wf->alpha_buf[1] = 0;
    wf->double_buf = 0u;
    atomic_store_explicit(&wf->snap_seq, 0u, memory_order_release);
    atomic_store_explicit(&wf->snap_valid, 0u, memory_order_release);
    atomic_store_explicit(&wf->snap_gen, 1u, memory_order_release);
    atomic_store_explicit(&wf->front_valid, 0u, memory_order_release);
    atomic_store_explicit(&wf->front_idx, 0u, memory_order_release);
    atomic_store_explicit(&wf->blit_idx, 0u, memory_order_release);
    atomic_store_explicit(&wf->front_gen, 0u, memory_order_release);
    wf->front_key = 0u;
    wf->front_w = 0u;
    wf->front_h = 0u;
    atomic_store_explicit(&wf->worker_ready,
                          atomic_load_explicit(&s_wf_thread_started, memory_order_acquire) ? 1u : 0u,
                          memory_order_release);
    wf->saved[0].valid = 0u;
    wf->saved[1].valid = 0u;
    wf->last_slot_w = 0u;
    wf->last_slot_h = 0u;
    wf->last_unit = 0u;
    wf->last_skip = 0u;
    wf->last_fmt = 0u;
    wf->last_nv_ctrl = 0u;
    wf->frames_drawn = 0u;
    wf->frames_rendered = 0u;
    atomic_store_explicit(&s_wf_thread_stop, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_wf_armed, 0u, memory_order_release);
}

void fx_z63_photo_waveform_stop(FxZ63PortState *port)
{
    atomic_store_explicit(&fx_z63_wf_armed, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_thread_stop, 1u, memory_order_release);
    if (!port) return;
    FxZ63PhotoWaveform *wf = &port->waveform;
    atomic_store_explicit(&wf->mode, PWF_MODE_OFF, memory_order_release);
    atomic_store_explicit(&wf->snap_valid, 0u, memory_order_release);
    atomic_store_explicit(&wf->front_valid, 0u, memory_order_release);
    atomic_fetch_add_explicit(&wf->snap_gen, 1u, memory_order_acq_rel);
    /* Bounded wait for an in-flight worker frame to finish before teardown. */
    for (uint32_t i = 0u; i < 20u; ++i) {
        if (!atomic_load_explicit(&s_wf_thread_busy, memory_order_acquire))
            break;
        (void)fx_card_boot_wait_ms(0, 2u);
    }
    /* Do not punch alpha=0 into slot0 during shutdown/teardown transitions. */
    wf->saved[0].valid = 0u;
    wf->saved[1].valid = 0u;
}

static int wf_master_on(const FxZ63PortState *port)
{
    return port && fx_z63_item51_master(&port->item51);
}

uint32_t fx_z63_photo_waveform_cycle_mode(FxZ63PortState *port)
{
    if (!wf_master_on(port)) return 0u;
    FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t cur = atomic_load_explicit(&wf->mode, memory_order_acquire);
    uint32_t next = (cur + 1u) % PWF_MODE_COUNT;
    if (next != PWF_MODE_OFF) {
        if (!wf_ensure_buffers(wf) || !wf_ensure_worker(wf)) {
            wf->last_skip = WF_SKIP_WORKER;
            return 0u;
        }
        atomic_store_explicit(&s_wf_thread_stop, 0u, memory_order_release);
    }
    atomic_store_explicit(&wf->mode, next, memory_order_release);
    wf_invalidate(wf);
    if (next == PWF_MODE_OFF) {
        atomic_store_explicit(&wf->snap_valid, 0u, memory_order_release);
        if (!wf->saved[0].valid && !wf->saved[1].valid)
            atomic_store_explicit(&fx_z63_wf_armed, 0u, memory_order_release);
    } else {
        atomic_store_explicit(&fx_z63_wf_armed, 1u, memory_order_release);
    }
    return 1u;
}

uint32_t fx_z63_photo_waveform_cycle_size(FxZ63PortState *port)
{
    if (!wf_master_on(port)) return 0u;
    FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t next = (atomic_load_explicit(&wf->size, memory_order_acquire) + 1u) % PWF_SIZE_COUNT;
    atomic_store_explicit(&wf->size, next, memory_order_release);
    wf_invalidate(wf);
    return 1u;
}

uint32_t fx_z63_photo_waveform_cycle_position(FxZ63PortState *port)
{
    if (!wf_master_on(port)) return 0u;
    FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t next = (atomic_load_explicit(&wf->position, memory_order_acquire) + 1u) % PWF_POS_COUNT;
    atomic_store_explicit(&wf->position, next, memory_order_release);
    wf_invalidate(wf);
    return 1u;
}

uint32_t fx_z63_photo_waveform_cycle_transparency(FxZ63PortState *port)
{
    if (!wf_master_on(port)) return 0u;
    FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t cur = atomic_load_explicit(&wf->transparency, memory_order_acquire);
    if (cur < 1u || cur > 3u) cur = 2u;
    uint32_t next = (cur >= 3u) ? 1u : (cur + 1u);
    atomic_store_explicit(&wf->transparency, next, memory_order_release);
    wf_invalidate(wf);
    return 1u;
}

uint32_t fx_z63_photo_waveform_get_mode(const FxZ63PortState *port)
{
    if (!port) return PWF_MODE_OFF;
    uint32_t v = atomic_load_explicit(&port->waveform.mode, memory_order_acquire);
    return v < PWF_MODE_COUNT ? v : PWF_MODE_OFF;
}

uint32_t fx_z63_photo_waveform_get_size(const FxZ63PortState *port)
{
    if (!port) return PWF_SIZE_STANDARD;
    uint32_t v = atomic_load_explicit(&port->waveform.size, memory_order_acquire);
    return v < PWF_SIZE_COUNT ? v : PWF_SIZE_STANDARD;
}

uint32_t fx_z63_photo_waveform_get_position(const FxZ63PortState *port)
{
    if (!port) return PWF_POS_BOTTOM_LEFT;
    uint32_t v = atomic_load_explicit(&port->waveform.position, memory_order_acquire);
    return v < PWF_POS_COUNT ? v : PWF_POS_BOTTOM_LEFT;
}

uint32_t fx_z63_photo_waveform_get_transparency(const FxZ63PortState *port)
{
    if (!port) return 2u;
    uint32_t v = atomic_load_explicit(&port->waveform.transparency, memory_order_acquire);
    return (v >= 1u && v <= 3u) ? v : 2u;
}

static void wf_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

uint32_t fx_z63_photo_waveform_diag(uint8_t out[128])
{
    if (!out) return 0u;
    for (uint32_t i = 0u; i < 128u; ++i) out[i] = 0u;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0u;
    const FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t movie = 0u, photo_ctx = UINT32_MAX, view_id = UINT32_MAX;
    uint32_t menu_grp = UINT32_MAX, menu_id = UINT32_MAX;
#if defined(__aarch64__)
    movie = *(const volatile uint32_t *)(uintptr_t)WF_MOVIE_STATE_ADDR;
    extern uint32_t fx_z63_color_read_setting(uint32_t, uint32_t *);
    if (fx_z63_color_read_setting(FX_Z63_PHOTO_CONTEXT_KEY, &photo_ctx) != 1u)
        photo_ctx = UINT32_MAX;
    const uint8_t *menu = ((const uint8_t *(*)(void))(uintptr_t)0x403ee214u)();
    if (menu) {
        menu_grp = *(const uint16_t *)menu;
        menu_id  = *(const uint16_t *)(menu + 2u);
    }
    uintptr_t vp = *(const volatile uintptr_t *)(uintptr_t)UINT64_C(0xa03393110);
    if (vp >= WF_DDR_MIN && vp < WF_DDR_MAX - 0x60u)
        view_id = ((uint32_t (*)(uintptr_t))(uintptr_t)0x403a2da0u)(vp);
#endif
    uint32_t w[32] = {
        0x3146574du, /* "MWF1" */
        atomic_load_explicit(&wf->mode, memory_order_relaxed),
        atomic_load_explicit(&wf->size, memory_order_relaxed),
        atomic_load_explicit(&wf->position, memory_order_relaxed),
        atomic_load_explicit(&wf->transparency, memory_order_relaxed),
        wf->double_buf,
        atomic_load_explicit(&wf->worker_ready, memory_order_relaxed),
        wf->last_unit,
        wf->last_skip,
        wf->last_slot_w,
        wf->last_slot_h,
        wf->frames_drawn,
        wf->frames_rendered,
        wf->hits_u0_s0, wf->hits_u0_s1,
        wf->hits_u1_s0, wf->hits_u1_s1,
        wf->u0_fmt, wf->u0_roi, wf->u0_ext, wf->u0_nv, wf->u0_out, wf->u0_in,
        wf->u1_fmt, wf->u1_roi, wf->u1_ext, wf->u1_nv, wf->u1_out, wf->u1_in,
        movie, photo_ctx, (menu_grp & 0xffffu) | ((menu_id & 0xffffu) << 16),
    };
    /* Pack view_id in word 6 upper 16 bits to stay strictly 128 bytes. */
    w[6] = (w[6] & 0xffffu) | ((view_id & 0xffffu) << 16);
    for (uint32_t i = 0u; i < 32u; ++i)
        wf_put32(out + i * 4u, w[i]);
    return 128u;
}

void fx_z63_wf_on_layer_request(void *device, uint32_t request)
{
#if defined(__aarch64__)
    if (!device) return;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return;
    FxZ63PhotoWaveform *wf = &port->waveform;

    uintptr_t unit = *(const uintptr_t *)((const uint8_t *)device + 8u);
    uint32_t is_s0 = ((request & 0xffu) == 0u) ? 1u : 0u;
    if (unit == WF_DISP0_BASE) {
        if (is_s0) wf->hits_u0_s0++; else wf->hits_u0_s1++;
        volatile const uint32_t *r0 = (volatile const uint32_t *)unit;
        wf->u0_fmt = r0[0x2200u / 4u];
        wf->u0_roi = r0[0x2640u / 4u];
        wf->u0_ext = r0[0x2400u / 4u];
        wf->u0_nv  = r0[0x200u / 4u] & 31u;
        wf->u0_out = (r0[0x1200u / 4u] & 3u) | ((r0[0x1280u / 4u] & 3u) << 4);
        wf->u0_in  = r0[0x100u / 4u] & 3u;
    } else if (unit == WF_DISP1_BASE) {
        if (is_s0) wf->hits_u1_s0++; else wf->hits_u1_s1++;
        volatile const uint32_t *r1 = (volatile const uint32_t *)unit;
        wf->u1_fmt = r1[0x2200u / 4u];
        wf->u1_roi = r1[0x2640u / 4u];
        wf->u1_ext = r1[0x2400u / 4u];
        wf->u1_nv  = r1[0x200u / 4u] & 31u;
        wf->u1_out = (r1[0x1200u / 4u] & 3u) | ((r1[0x1280u / 4u] & 3u) << 4);
        wf->u1_in  = r1[0x100u / 4u] & 3u;
    }
    /* Only handle slot0 commits (request == 0 -> +0x2684); skip slot1. */
    if (!is_s0) return;

    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(
            &wf->busy, &expected, 1u, memory_order_acquire, memory_order_relaxed))
        return;

    wf->last_unit = (uint32_t)unit;
    if (unit != WF_DISP0_BASE && unit != WF_DISP1_BASE) {
        wf->last_skip = WF_SKIP_UNIT;
        goto out;
    }
    uint32_t idx = (unit == WF_DISP0_BASE) ? 0u : 1u;

    PwfMode mode = (PwfMode)atomic_load_explicit(&wf->mode, memory_order_acquire);
    uint32_t skip = WF_SKIP_NONE;
    if (mode == PWF_MODE_OFF)
        skip = WF_SKIP_MODE_OFF;
    else if (!wf_master_on(port))
        skip = WF_SKIP_MASTER_OFF;
    else
        skip = wf_shooting_photo_check();

    if (skip != WF_SKIP_NONE) {
        /* Never punch alpha=0 over a freshly drawn Menu/iMenu/Playback/Video layer.
         * Stock UI owns and clears slot0 when leaving shooting view. */
        wf->last_skip = skip;
        atomic_store_explicit(&wf->snap_valid, 0u, memory_order_release);
        wf->saved[idx].valid = 0u;
        if (mode == PWF_MODE_OFF && !wf->saved[0].valid && !wf->saved[1].valid)
            atomic_store_explicit(&fx_z63_wf_armed, 0u, memory_order_release);
        goto out;
    }

    if (!wf->yuv_buf[0] || !wf->alpha_buf[0]) {
        wf->last_skip = WF_SKIP_BUFFERS;
        goto out;
    }

    uint8_t *cp = 0, *ap = 0;
    uint32_t sw = 0, sh = 0, cs = 0, as = 0;
    wf->last_fmt = ((volatile const uint32_t *)unit)[0x2200u / 4u];
    wf->last_nv_ctrl = ((volatile const uint32_t *)unit)[0x200u / 4u] & 31u;
    if (!wf_read_slot0_info(unit, &cp, &ap, &sw, &sh, &cs, &as)) {
        wf->last_skip = WF_SKIP_SLOT0_INFO;
        goto out;
    }

    uint32_t sz   = atomic_load_explicit(&wf->size, memory_order_acquire);
    uint32_t pos  = atomic_load_explicit(&wf->position, memory_order_acquire);
    uint32_t tr   = atomic_load_explicit(&wf->transparency, memory_order_acquire);
    uint32_t key  = ((uint32_t)mode) | (sz << 4) | (pos << 8) | (tr << 12);
    uint32_t wfw = 0u, wfh = 0u, ox = 0u, oy = 0u;
    pwf_get_dimensions((PwfSize)sz, &wfw, &wfh);

    /* Publish NV12 snapshot via seqlock for the background render worker. */
    uint64_t ybus = 0u, uvbus = 0u;
    uint32_t nw = 0u, nh = 0u, nys = 0u, nuvs = 0u;
    if (wf_read_nv12_desc(unit, &ybus, &uvbus, &nw, &nh, &nys, &nuvs)) {
        uint32_t gen = atomic_load_explicit(&wf->snap_gen, memory_order_acquire);
        uint32_t seq = atomic_load_explicit(&wf->snap_seq, memory_order_relaxed);
        atomic_store_explicit(&wf->snap_seq, seq + 1u, memory_order_release);
        wf->snap.y_bus        = ybus;
        wf->snap.uv_bus       = uvbus;
        wf->snap.width        = nw;
        wf->snap.height       = nh;
        wf->snap.y_stride     = nys;
        wf->snap.uv_stride    = nuvs;
        wf->snap.unit         = (uint32_t)unit;
        wf->snap.key          = key;
        wf->snap.wfw          = wfw;
        wf->snap.wfh          = wfh;
        wf->snap.mode         = (uint32_t)mode;
        wf->snap.size         = sz;
        wf->snap.position     = pos;
        wf->snap.transparency = tr;
        wf->snap.swap_uv      = atomic_load_explicit(&wf->swap_uv, memory_order_relaxed) & 1u;
        wf->snap.full_range   = atomic_load_explicit(&wf->full_range, memory_order_relaxed) & 1u;
        wf->snap.gen          = gen;
        atomic_store_explicit(&wf->snap_seq, seq + 2u, memory_order_release);
        atomic_store_explicit(&wf->snap_valid, 1u, memory_order_release);
    } else {
        wf->last_skip = WF_SKIP_NV12_INFO;
        atomic_store_explicit(&wf->snap_valid, 0u, memory_order_release);
        goto out;
    }

    if (!atomic_load_explicit(&wf->front_valid, memory_order_acquire))
        goto out;

    /* Acquire the front YUV422+Alpha buffer (zero rendering under display mutex!). */
    uint32_t fidx = atomic_load_explicit(&wf->front_idx, memory_order_acquire) & 1u;
    atomic_store_explicit(&wf->blit_idx, fidx + 1u, memory_order_seq_cst);
    if ((atomic_load_explicit(&wf->front_idx, memory_order_acquire) & 1u) != fidx ||
        wf->front_key != key || wf->front_w != wfw || wf->front_h != wfh ||
        !wf->yuv_buf[fidx] || !wf->alpha_buf[fidx]) {
        atomic_store_explicit(&wf->blit_idx, 0u, memory_order_release);
        goto out;
    }

    uint32_t is_top  = (pos == PWF_POS_TOP_LEFT || pos == PWF_POS_TOP_RIGHT);
    uint32_t is_left = (pos == PWF_POS_BOTTOM_LEFT || pos == PWF_POS_TOP_LEFT);
    uint32_t margin_x = is_left ? ((sw * 6u) / 100u) : WF_MARGIN_X;
    if (margin_x < WF_MARGIN_X) margin_x = WF_MARGIN_X;
    uint32_t margin_y = is_top ? ((sh * 10u) / 100u) : ((sh * 15u) / 100u);
    if (margin_y < WF_MARGIN_Y) margin_y = WF_MARGIN_Y;
    pwf_place_in_viewport((PwfPosition)pos, wfw, wfh, sw, sh, margin_x, margin_y, &ox, &oy);

    if (wf->saved[idx].valid &&
        (wf->saved[idx].ox != ox || wf->saved[idx].oy != oy ||
         wf->saved[idx].w != wfw || wf->saved[idx].h != wfh)) {
        wf_erase_saved_box(&wf->saved[idx]);
    }

    pwf_copy_slot0_yuv422(wf->yuv_buf[fidx], wfw * 2u, wf->alpha_buf[fidx], wfw,
                          wfw, wfh, cp, cs, ap, as, ox, oy, sw, sh);
    atomic_store_explicit(&wf->blit_idx, 0u, memory_order_release);

    uint32_t ye = (oy + wfh > sh) ? sh : (oy + wfh);
    uint32_t xw = (ox + wfw > sw) ? (sw - ox) : wfw;
    for (uint32_t y = oy; y < ye; ++y) {
        wf_clean_dma_nodsb(cp + (uint64_t)y * cs + (uint64_t)ox * 2u, xw * 2u);
        wf_clean_dma_nodsb(ap + (uint64_t)y * as + ox, xw);
    }
    __asm__ volatile("dsb sy" : : : "memory");
    wf->last_skip = WF_SKIP_NONE;
    wf->saved[idx].valid = 1u;
    wf->saved[idx].unit = unit;
    wf->saved[idx].ox = ox;
    wf->saved[idx].oy = oy;
    wf->saved[idx].w = wfw;
    wf->saved[idx].h = wfh;
    wf->last_slot_w = sw;
    wf->last_slot_h = sh;
    wf->frames_drawn++;

out:
    atomic_store_explicit(&wf->busy, 0u, memory_order_release);
#else
    (void)device;
    (void)request;
#endif
}
