#include "photo_waveform.h"
#include "item51.h"
#include "photo_log.h"
#include "port.h"
#include "card_boot_native.h"
#include "save_diag.h"
#include "storage_paths.h"
#include <stddef.h>
#if !defined(__aarch64__)
#include <string.h>
#endif
#ifdef FX_HOT_RESUME
#include "hot_resume.h"
#else
#define FX_HOT_KEEP
static inline void __attribute__((unused)) fx_hot_heap_forget(void *p) { (void)p; }
#endif

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_z63_item51_record_busy(void) __attribute__((weak));

#define WF_CFG_PATH        FX_Z63_CONFIG_DIR "\\PWF.CFG"
#define WF_CFG_MAGIC       "FXPWF1\0\0"
#define WF_CFG_VERSION     1u
#define WF_CFG_DEBOUNCE_MS 250u
#define WF_CFG_RETRY_MS    1000u
#define WF_CFG_MAX_RETRIES 8u

typedef struct {
    char     magic[8];
    uint32_t version;
    uint32_t mode;
    uint32_t size;
    uint32_t position;
    uint32_t transparency;
    uint32_t flags;
    uint32_t crc32;
} PwfCfgRecord;
_Static_assert(sizeof(PwfCfgRecord) == 36u, "PWF.CFG record size");

static _Atomic uint32_t s_wf_cfg_loaded = 0u;
static _Atomic uint32_t s_wf_cfg_dirty = 0u;
static _Atomic uint32_t s_wf_cfg_gen = 0u;
static _Atomic uint32_t s_wf_cfg_saved_gen = 0u;
static _Atomic uint64_t s_wf_cfg_dirty_ms = 0u;
static _Atomic uint64_t s_wf_cfg_retry_ms = 0u;
static _Atomic uint32_t s_wf_cfg_retries = 0u;
static _Atomic uint32_t s_wf_cfg_load_err = 0u;
static FxZ63SaveDiag s_wf_save_diag;

static uint32_t __attribute__((unused)) wf_crc32(const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static void wf_mark_cfg_dirty(void)
{
    atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
    atomic_fetch_add_explicit(&s_wf_cfg_gen, 1u, memory_order_acq_rel);
    atomic_store_explicit(&s_wf_cfg_dirty_ms, fx_card_boot_clock_ms(0), memory_order_release);
    atomic_store_explicit(&s_wf_cfg_retry_ms, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_retries, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_dirty, 1u, memory_order_release);
}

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
#define WF_SHOOT_MODE_ADDR  UINT64_C(0xa033939a0) /* key 0x06000004: 0=photo, 1=video */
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
    if (!bytes) return;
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
    /* Only show on the root photo/video Live View page (grp=5, id=0x65c).
     * Measured live on Z6III C2.01 UI stack (0xa03420de8):
     *   [0] LCD/EVF live view:        grp=5, id=0x65c (ctx=0xa0343cc20)
     *   [1] i-Menu L1:                grp=5, id=0x65d (ctx=0xa03483180)
     *   [2] i-Menu L2 (e.g. metering): grp=5, id=0x661 (ctx=0xa03483180)
     * Main menu uses grp=2. Allowlisting (5, 0x65c) hides the waveform on
     * i-Menu L1, all L2 sub-menus, main menu, and any overlay page. */
    const uint8_t *menu = ((const uint8_t *(*)(void))(uintptr_t)0x403ee214u)();
    if (!menu)
        return WF_SKIP_MENU;
    uint16_t grp = *(const uint16_t *)menu;
    uint16_t id  = *(const uint16_t *)(menu + 2u);
    if (grp != 5u || id != 0x65cu)
        return WF_SKIP_MENU;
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
    if ((box->unit == WF_DISP0_BASE || box->unit == WF_DISP1_BASE) &&
        wf_read_slot0_info(box->unit, &cp, &ap, &sw, &sh, &cs, &as)) {
        /* Never erase coordinates recorded for a different viewport size
         * (e.g. EVF 1600x1200 -> LCD 1024x682), and guard against unsigned
         * underflow before cleaning D-cache lines. */
        if (box->sw == sw && box->sh == sh &&
            box->ox < sw && box->oy < sh && box->w > 0u && box->h > 0u) {
            pwf_erase_slot0_alpha(ap, as, box->ox, box->oy, box->w, box->h, sw, sh);
            uint32_t ye = (box->oy + box->h > sh) ? sh : (box->oy + box->h);
            uint32_t xw = (box->ox + box->w > sw) ? (sw - box->ox) : box->w;
            for (uint32_t y = box->oy; y < ye; ++y)
                wf_clean_dma_nodsb(ap + (uint64_t)y * as + box->ox, xw);
            __asm__ volatile("dsb sy" : : : "memory");
        }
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
    FxZ63NativeTask task = {
        .context     = 0u,
        .entry       = (uintptr_t)wf_worker_entry,
        .priority    = WF_WORKER_PRIO,
        .stack_bytes = WF_WORKER_STACK,
        .stack       = (uintptr_t)stack,
        .processor   = 1u,
        .affinity    = UINT32_MAX,
    };
    int32_t id = fx_z63_native_task_create(&task);
    if (id < 1) {
        fx_card_boot_release(0, allocation);
        return 0;
    }
    fx_hot_heap_forget(allocation); /* persistent across FX_HOT_RESUME */
    atomic_store_explicit(&s_wf_thread_stop, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_thread_started, 1u, memory_order_release);
    if (fx_z63_native_task_resume(id) != 0) {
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
    atomic_store_explicit(&wf->position, PWF_POS_BOTTOM_RIGHT, memory_order_release);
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
    atomic_store_explicit(&s_wf_cfg_loaded, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_dirty, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_gen, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_saved_gen, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_dirty_ms, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_retry_ms, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_retries, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_load_err, 0u, memory_order_release);
    s_wf_save_diag.step = 0u;
    s_wf_save_diag.rc = 0u;
    s_wf_save_diag.bytes = 0u;
    s_wf_save_diag.age_ms = 0u;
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

static void __attribute__((unused)) wf_cfg_load_once(FxZ63PortState *port)
{
#if defined(__aarch64__)
    if (!port || !wf_master_on(port)) return;
    if (atomic_load_explicit(&s_wf_cfg_loaded, memory_order_acquire)) return;
    if (!fx_card_port_card_mounted() || fx_card_port_boot_aborted()) return;
    if (fx_z63_item51_record_busy && fx_z63_item51_record_busy()) return;

    int32_t fd = fx_card_boot_open(0, WF_CFG_PATH, FX_TEXT_READ);
    if (fd < 0) {
        /* Absent config on first run: stay DEFAULT_OFF cleanly. */
        atomic_store_explicit(&s_wf_cfg_load_err, 0u, memory_order_release);
        atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
        return;
    }
    uint8_t raw[sizeof(PwfCfgRecord) + 1u];
    uint32_t total = 0u;
    uint32_t rc = 0u;
    while (total < sizeof(raw)) {
        uint32_t chunk = 0u;
        rc = fx_card_boot_read_native(0, fd, raw + total,
                                      (uint32_t)(sizeof(raw) - total), &chunk);
        if (rc != 0u || chunk == 0u) break;
        total += chunk;
    }
    (void)fx_card_boot_close(0, fd);

    /* Never clobber a setting changed while the read was in flight. */
    if (atomic_load_explicit(&s_wf_cfg_gen, memory_order_acquire) != 0u) {
        atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
        return;
    }
    if (rc != 0u || total != sizeof(PwfCfgRecord)) {
        atomic_store_explicit(&s_wf_cfg_load_err, 1u, memory_order_release);
        atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
        return;
    }
    PwfCfgRecord rec;
    memcpy(&rec, raw, sizeof(rec));
    uint32_t expected_crc = wf_crc32(&rec, offsetof(PwfCfgRecord, crc32));
    if (memcmp(rec.magic, WF_CFG_MAGIC, 8u) != 0 ||
        rec.version != WF_CFG_VERSION ||
        rec.mode >= PWF_MODE_COUNT ||
        rec.size >= PWF_SIZE_COUNT ||
        rec.position >= PWF_POS_COUNT ||
        rec.transparency < 1u || rec.transparency > 3u ||
        rec.flags != 0u ||
        rec.crc32 != expected_crc) {
        atomic_store_explicit(&s_wf_cfg_load_err, 2u, memory_order_release);
        atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
        return;
    }

    FxZ63PhotoWaveform *wf = &port->waveform;
    atomic_store_explicit(&wf->size, rec.size, memory_order_release);
    atomic_store_explicit(&wf->position, rec.position, memory_order_release);
    atomic_store_explicit(&wf->transparency, rec.transparency, memory_order_release);
    if (rec.mode != PWF_MODE_OFF) {
        if (!wf_ensure_buffers(wf) || !wf_ensure_worker(wf)) {
            wf->last_skip = WF_SKIP_WORKER;
            atomic_store_explicit(&s_wf_cfg_load_err, 3u, memory_order_release);
            atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
            return;
        }
        atomic_store_explicit(&s_wf_thread_stop, 0u, memory_order_release);
        atomic_store_explicit(&wf->mode, rec.mode, memory_order_release);
        wf_invalidate(wf);
        atomic_store_explicit(&fx_z63_wf_armed, 1u, memory_order_release);
    } else {
        atomic_store_explicit(&wf->mode, PWF_MODE_OFF, memory_order_release);
        wf_invalidate(wf);
    }
    atomic_store_explicit(&s_wf_cfg_load_err, 0u, memory_order_release);
    atomic_store_explicit(&s_wf_cfg_loaded, 1u, memory_order_release);
#else
    (void)port;
#endif
}

void fx_z63_photo_waveform_persist_poll(FxZ63PortState *port)
{
#if defined(__aarch64__)
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return;
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return;
    if (fx_z63_item51_record_busy && fx_z63_item51_record_busy())
        return;
    if (!atomic_load_explicit(&s_wf_cfg_loaded, memory_order_acquire)) {
        wf_cfg_load_once(port);
        return;
    }
    if (!atomic_load_explicit(&s_wf_cfg_dirty, memory_order_acquire))
        return;
    uint32_t retries = atomic_load_explicit(&s_wf_cfg_retries, memory_order_acquire);
    if (retries >= WF_CFG_MAX_RETRIES)
        return;
    uint64_t now = fx_card_boot_clock_ms(0);
    uint64_t dirty_ms = atomic_load_explicit(&s_wf_cfg_dirty_ms, memory_order_acquire);
    uint64_t retry_ms = atomic_load_explicit(&s_wf_cfg_retry_ms, memory_order_acquire);
    if (now < dirty_ms + WF_CFG_DEBOUNCE_MS || now < retry_ms)
        return;

    uint32_t gen = atomic_load_explicit(&s_wf_cfg_gen, memory_order_acquire);
    PwfCfgRecord rec;
    memset(&rec, 0, sizeof(rec));
    memcpy(rec.magic, WF_CFG_MAGIC, 8u);
    rec.version = WF_CFG_VERSION;
    rec.mode = fx_z63_photo_waveform_get_mode(port);
    rec.size = fx_z63_photo_waveform_get_size(port);
    rec.position = fx_z63_photo_waveform_get_position(port);
    rec.transparency = fx_z63_photo_waveform_get_transparency(port);
    rec.flags = 0u;
    rec.crc32 = wf_crc32(&rec, offsetof(PwfCfgRecord, crc32));

    if (fx_z63_cfg_store(WF_CFG_PATH, &rec, (uint32_t)sizeof(rec), &s_wf_save_diag) == 0) {
        atomic_store_explicit(&s_wf_cfg_saved_gen, gen, memory_order_release);
        atomic_store_explicit(&s_wf_cfg_retries, 0u, memory_order_release);
        if (atomic_load_explicit(&s_wf_cfg_gen, memory_order_acquire) == gen)
            atomic_store_explicit(&s_wf_cfg_dirty, 0u, memory_order_release);
    } else {
        atomic_store_explicit(&s_wf_cfg_retries, retries + 1u, memory_order_release);
        atomic_store_explicit(&s_wf_cfg_retry_ms, now + WF_CFG_RETRY_MS, memory_order_release);
    }
#else
    (void)port;
#endif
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
    wf_mark_cfg_dirty();
    return 1u;
}

uint32_t fx_z63_photo_waveform_cycle_size(FxZ63PortState *port)
{
    if (!wf_master_on(port)) return 0u;
    FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t next = (atomic_load_explicit(&wf->size, memory_order_acquire) + 1u) % PWF_SIZE_COUNT;
    atomic_store_explicit(&wf->size, next, memory_order_release);
    wf_invalidate(wf);
    wf_mark_cfg_dirty();
    return 1u;
}

uint32_t fx_z63_photo_waveform_cycle_position(FxZ63PortState *port)
{
    if (!wf_master_on(port)) return 0u;
    FxZ63PhotoWaveform *wf = &port->waveform;
    uint32_t next = (atomic_load_explicit(&wf->position, memory_order_acquire) + 1u) % PWF_POS_COUNT;
    atomic_store_explicit(&wf->position, next, memory_order_release);
    wf_invalidate(wf);
    wf_mark_cfg_dirty();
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
    wf_mark_cfg_dirty();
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
    if (!port) return PWF_POS_BOTTOM_RIGHT;
    uint32_t v = atomic_load_explicit(&port->waveform.position, memory_order_acquire);
    return v < PWF_POS_COUNT ? v : PWF_POS_BOTTOM_RIGHT;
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

#if defined(__aarch64__)
static void wf_compute_box(uint32_t pos, uint32_t wfw, uint32_t wfh,
                           uint32_t sw, uint32_t sh, uint32_t is_video,
                           uint32_t *ox_out, uint32_t *oy_out)
{
    if (sw == 1024u && sh == 682u) {
        uint32_t ox = 0u, oy = 0u;
        if (is_video) {
            /* Measured directly from live Z6III C2.01 Video LCD slot0 alpha buffer:
             *   Top bar icons:           y=4..113
             *   Top-left ASSIST/icon:    x=6..101, y=127..179; row3 x=5..57, y=193..238
             *   Top-right 60p/icon:      x=847..1018, y=127..179; row3 x=919..994, y=190..241
             *   Virtual horizon line:    y=337..344
             *   Left VR/touch-AF/icons:  VR x=5..57; [touch] AF x=5..119, y=437..506
             *   Right [i] touch button:  x=927..1018, y=462..531
             *   Bottom bar (audio/exp):  y=600..676
             */
            if (pos == PWF_POS_BOTTOM_RIGHT) {
                ox = (916u > wfw) ? (916u - wfw) : 0u;
                oy = (590u > wfh) ? (590u - wfh) : 0u;
            } else if (pos == PWF_POS_BOTTOM_LEFT) {
                ox = 130u;
                oy = (590u > wfh) ? (590u - wfh) : 0u;
            } else if (pos == PWF_POS_TOP_RIGHT) {
                ox = (836u > wfw) ? (836u - wfw) : 0u;
                oy = 128u;
            } else {
                ox = 112u;
                oy = 128u;
            }
        } else {
            /* Measured directly from live Z6III C2.01 Photo LCD slot0 alpha buffer:
             *   Top bar icons:           bottom at y=119
             *   Left [A]/IBIS icons:     x=0..57
             *   Right +/- exp indicator: active bar x=964..984, ticks x=985..1016 (y=208..470)
             *   Battery/wireless icons:  y=565..600
             *   Bottom exposure bar:     y=605..680
             *   Virtual horizon line:    y=329..346
             */
            if (pos == PWF_POS_BOTTOM_RIGHT) {
                /* Clear right exp indicator (964) with 10 px gap and battery row (565). */
                ox = (954u > wfw) ? (954u - wfw) : 0u;
                oy = (555u > wfh) ? (555u - wfh) : 0u;
            } else if (pos == PWF_POS_BOTTOM_LEFT) {
                /* Clear left [A]/IBIS icons (0..57) and bottom bar (605..). */
                ox = 72u;
                oy = (580u > wfh) ? (580u - wfh) : 0u;
            } else if (pos == PWF_POS_TOP_RIGHT) {
                /* Clear right exp indicator (964) with 10 px gap and top bar (119);
                 * LRG (199px) ends at y=326, just above horizon line (329..346). */
                ox = (954u > wfw) ? (954u - wfw) : 0u;
                oy = 128u;
            } else {
                ox = 72u;
                oy = 128u;
            }
        }
        *ox_out = ox & ~1u;
        *oy_out = oy;
        return;
    }
    if (sw == 1600u && sh == 1200u) {
        /* Measured directly from live Z6III C2.01 EVF slot0 alpha buffer:
         *   Battery/wireless icons:  y=1085..1110, x=1488..1530
         *   No side exposure meter on EVF (horizontal meter is bottom center).
         */
        uint32_t ox = 0u, oy = 0u;
        if (pos == PWF_POS_BOTTOM_RIGHT) {
            ox = (1568u > wfw) ? (1568u - wfw) : 0u;
            oy = (1024u > wfh) ? (1024u - wfh) : 0u;
        } else if (pos == PWF_POS_BOTTOM_LEFT) {
            ox = 48u;
            oy = (1024u > wfh) ? (1024u - wfh) : 0u;
        } else if (pos == PWF_POS_TOP_RIGHT) {
            ox = (1568u > wfw) ? (1568u - wfw) : 0u;
            oy = 104u;
        } else {
            ox = 48u;
            oy = 104u;
        }
        *ox_out = ox & ~1u;
        *oy_out = oy;
        return;
    }
    /* Proportional fallback for any other viewport size. */
    uint32_t is_top  = (pos == PWF_POS_TOP_LEFT || pos == PWF_POS_TOP_RIGHT);
    uint32_t is_left = (pos == PWF_POS_BOTTOM_LEFT || pos == PWF_POS_TOP_LEFT);
    uint32_t margin_x = is_left ? ((sw * 8u) / 100u) : ((sw * 6u) / 100u);
    if (margin_x < WF_MARGIN_X) margin_x = WF_MARGIN_X;
    uint32_t margin_y = is_top ? ((sh * 12u) / 100u) : ((sh * 20u) / 100u);
    if (margin_y < WF_MARGIN_Y) margin_y = WF_MARGIN_Y;
    pwf_place_in_viewport((PwfPosition)pos, wfw, wfh, sw, sh, margin_x, margin_y, ox_out, oy_out);
}
#endif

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

    uint32_t is_video = (*(const volatile uint32_t *)(uintptr_t)WF_SHOOT_MODE_ADDR != 0u) ? 1u : 0u;
    wf_compute_box(pos, wfw, wfh, sw, sh, is_video, &ox, &oy);

    if (wf->saved[idx].valid &&
        (wf->saved[idx].sw != sw || wf->saved[idx].sh != sh ||
         wf->saved[idx].ox != ox || wf->saved[idx].oy != oy ||
         wf->saved[idx].w != wfw || wf->saved[idx].h != wfh)) {
        wf_erase_saved_box(&wf->saved[idx]);
    }

    pwf_copy_slot0_yuv422(wf->yuv_buf[fidx], wfw * 2u, wf->alpha_buf[fidx], wfw,
                          wfw, wfh, cp, cs, ap, as, ox, oy, sw, sh);
    atomic_store_explicit(&wf->blit_idx, 0u, memory_order_release);

    if (ox < sw && oy < sh) {
        uint32_t ye = (oy + wfh > sh) ? sh : (oy + wfh);
        uint32_t xw = (ox + wfw > sw) ? (sw - ox) : wfw;
        for (uint32_t y = oy; y < ye; ++y) {
            wf_clean_dma_nodsb(cp + (uint64_t)y * cs + (uint64_t)ox * 2u, xw * 2u);
            wf_clean_dma_nodsb(ap + (uint64_t)y * as + ox, xw);
        }
    }
    __asm__ volatile("dsb sy" : : : "memory");
    wf->last_skip = WF_SKIP_NONE;
    wf->saved[idx].valid = 1u;
    wf->saved[idx].unit = unit;
    wf->saved[idx].ox = ox;
    wf->saved[idx].oy = oy;
    wf->saved[idx].w = wfw;
    wf->saved[idx].h = wfh;
    wf->saved[idx].sw = sw;
    wf->saved[idx].sh = sh;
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
