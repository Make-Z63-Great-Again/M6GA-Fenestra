/* camera.video.desqueeze v1 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/thin-all-20261223 (desqueeze_hook.c). */
#include "desqueeze_internal.h"

static _Atomic uint32_t s_active;
static _Atomic uint32_t s_packed_rows;
static _Atomic uint32_t s_generation;
static _Atomic uint32_t s_barrier_generation;
/* Before the first publication the stock view already has inactive geometry. */
static _Atomic uint32_t s_mask_generation = UINT32_MAX;
static _Atomic uint32_t s_mask_barrier;
static _Atomic uint32_t s_window_generation;
static _Atomic uint32_t s_policy_rows;
static _Atomic uint64_t s_window_rows;
static _Atomic uint32_t s_h265_view;
static _Atomic uint32_t s_h265_open_allowed;
static _Atomic uintptr_t s_h265_active_cb;

static const struct { uint64_t at; uint32_t stock; } k_desq_sites[23] = {
    {Z63_DESQ_WIN_VIEW_SITE,   Z63_DESQ_WIN_VIEW_STOCK},
    {Z63_DESQ_WIN_FRAME_SITE,  Z63_DESQ_WIN_FRAME_STOCK},
    {Z63_DESQ_STOP_EVENT_SITE, Z63_DESQ_STOP_EVENT_STOCK},
    {Z63_DESQ_MASK_A_SITE,     Z63_DESQ_MASK_A_STOCK},
    {Z63_DESQ_MASK_B_SITE,     Z63_DESQ_MASK_B_STOCK},
    {Z63_DESQ_AF0_SITE,        Z63_DESQ_AF0_STOCK},
    {Z63_DESQ_AF1_SITE,        Z63_DESQ_AF1_STOCK},
    {Z63_DESQ_AF2_SITE,        Z63_DESQ_AF2_STOCK},
    {Z63_DESQ_AF3_SITE,        Z63_DESQ_AF3_STOCK},
    {Z63_DESQ_TOUCH0_SITE,     Z63_DESQ_TOUCH0_STOCK},
    {Z63_DESQ_TOUCH1_SITE,     Z63_DESQ_TOUCH1_STOCK},
    {Z63_DESQ_TOUCH2_SITE,     Z63_DESQ_TOUCH2_STOCK},
    {Z63_DESQ_TOUCH3_SITE,     Z63_DESQ_TOUCH3_STOCK},
    {Z63_DESQ_TOUCH4_SITE,     Z63_DESQ_TOUCH4_STOCK},
    {Z63_DESQ_LIT_SITE,        Z63_DESQ_LIT_STOCK},
    {Z63_DESQ_PB0_SITE,        Z63_DESQ_PB0_STOCK},
    {Z63_DESQ_PB1_SITE,        Z63_DESQ_PB1_STOCK},
    {Z63_DESQ_PB2_SITE,        Z63_DESQ_PB2_STOCK},
    {Z63_DESQ_PB3_SITE,        Z63_DESQ_PB3_STOCK},
    {Z63_DESQ_PB4_SITE,        Z63_DESQ_PB4_STOCK},
    {Z63_DESQ_PB5_SITE,        Z63_DESQ_PB5_STOCK},
    {Z63_DESQ_PB6_SITE,        Z63_DESQ_PB6_STOCK},
    {Z63_DESQ_PB7_SITE,        Z63_DESQ_PB7_STOCK},
};

uint32_t fx_z63_desq_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_desq_sites / sizeof *k_desq_sites); ++i) {
        const uint32_t r = fw_route(k_desq_sites[i].at, k_desq_sites[i].stock);
        if (r == FW_ROUTE_READY) continue;
        if (detail) *detail = (int32_t)i + 1;
        return r;
    }
    if (detail) *detail = 0;
    return FW_ROUTE_READY;
}

void fx_z63_desq_set_h265_active_cb(int (*cb)(void))
{
    atomic_store_explicit(&s_h265_active_cb, (uintptr_t)cb, memory_order_release);
}

static int decode_packed(uint32_t value, uint16_t *y0_out, uint16_t *y1_out,
                         uint16_t *open_y0_out, uint16_t *open_y1_out)
{
    uint16_t y0 = (uint16_t)((value & 0x7fu) << 1);
    uint16_t y1 = (uint16_t)(((value >> 7) & 0x1ffu) << 1);
    uint16_t open_y0 = (uint16_t)(((value >> 16) & 0x7fu) << 1);
    uint16_t open_y1 = (uint16_t)(((value >> 23) & 0x1ffu) << 1);
    if (y0 < DESQ_MOVIE_Y0 || y1 > DESQ_MOVIE_Y1 || y1 <= y0 ||
        open_y1 <= open_y0 || open_y1 > DESQ_OPEN_Y1)
        return 0;
    if (y0_out) *y0_out = y0;
    if (y1_out) *y1_out = y1;
    if (open_y0_out) *open_y0_out = open_y0;
    if (open_y1_out) *open_y1_out = open_y1;
    return 1;
}

static int h265_view_want(uint32_t state)
{
    if (state || !fx_z63_service_master_allowed()) return 0;
    uintptr_t cb_raw = atomic_load_explicit(&s_h265_active_cb, memory_order_acquire);
    if (!cb_raw && !atomic_load_explicit(&s_h265_open_allowed, memory_order_acquire))
        return 0;
    if (FW_AT(uint32_t, Z63_DESQ_LV_MODE) != Z63_DESQ_LV_MODE_REC) return 0;
    if (FW_AT(uint32_t, Z63_DESQ_MOVIE_READY) != 1u ||
        FW_AT(uint32_t, Z63_DESQ_MOVIE_WORK) || FW_AT(uint32_t, Z63_DESQ_MOVIE_OUT))
        return 0;
    uint32_t pipeline = FW_AT(uint32_t, Z63_DESQ_PIPE_STATE);
    uint32_t klass = FW_AT(uint32_t, Z63_DESQ_PIPE_CLASS);
    if (pipeline != 2u || klass >= 32u || !((0xFC0u >> klass) & 1u))
        return 0;
    if (cb_raw) {
        int (*cb)(void) = (int (*)(void))cb_raw;
        return cb() != 0;
    }
    return 1;
}

void fxi_desq_h265_view_rect(uint64_t window_class, FxZ63DesqRect *rect)
{
    if (window_class != 1u ||
        rect->x0 != 0u || rect->x1 != DESQ_MOVIE_X1 ||
        rect->y0 != DESQ_MOVIE_Y0 || rect->y1 != DESQ_MOVIE_Y1)
        return;
    uint32_t state = atomic_load_explicit(&s_h265_view, memory_order_acquire);
    if (state == 1u) {
        rect->y0 = 0u;
        rect->y1 = DESQ_OPEN_Y1;
    }
}

void fxi_desq_h265_stop_restore(volatile uint64_t *window)
{
    if (!window || atomic_load_explicit(&s_h265_view, memory_order_acquire) != 1u)
        return;
    uint64_t current = *window;
    uint64_t map = atomic_load_explicit(&s_window_rows, memory_order_acquire);
    uint32_t shown = (uint32_t)map;
    uint32_t policy = atomic_load_explicit(&s_policy_rows, memory_order_acquire);
    if ((current & UINT64_C(0xffff0000ffff)) == ((uint64_t)DESQ_MOVIE_X1 << 32)) {
        uint16_t cy0 = (uint16_t)(current >> 16);
        uint16_t cy1 = (uint16_t)(current >> 48);
        uint32_t rows = desq_pack_rows(cy0, cy1);
        if (map && rows == shown) {
            uint16_t y0 = (uint16_t)policy, y1 = (uint16_t)(policy >> 16);
            if (!policy) {
                y0 = DESQ_MOVIE_Y0;
                y1 = DESQ_MOVIE_Y1;
            }
            if (policy || ((uint16_t)shown == 0u &&
                           (uint16_t)(shown >> 16) == DESQ_OPEN_Y1))
                *window = desq_rect_word(y0, y1);
        } else if (cy0 == 0u && cy1 == DESQ_OPEN_Y1) {
            *window = desq_rect_word(DESQ_MOVIE_Y0, DESQ_MOVIE_Y1);
        }
    }
    atomic_store_explicit(&s_h265_view, 2u, memory_order_release);
}

int fxi_desq_selected_rows(DesqSelection *selection)
{
    if (!selection || !fx_z63_service_master_allowed() ||
        !atomic_load_explicit(&s_active, memory_order_acquire))
        return 0;
    uint32_t generation = atomic_load_explicit(&s_generation, memory_order_acquire);
    if (generation <= atomic_load_explicit(&s_barrier_generation, memory_order_acquire))
        return 0;
    uint32_t value = atomic_load_explicit(&s_packed_rows, memory_order_acquire);
    if (!decode_packed(value, &selection->y0, &selection->y1,
                       &selection->open_y0, &selection->open_y1))
        return 0;
    selection->generation = generation;
    return 1;
}

void fxi_desq_clear_window(void)
{
    atomic_store_explicit(&s_window_rows, 0u, memory_order_release);
    atomic_store_explicit(&s_window_generation, 0u, memory_order_release);
    atomic_store_explicit(&s_policy_rows, 0u, memory_order_release);
}

void fxi_desq_store_window(uint64_t map, uint32_t policy_rows, uint32_t gen)
{
    atomic_store_explicit(&s_window_rows, map, memory_order_release);
    atomic_store_explicit(&s_policy_rows, policy_rows, memory_order_release);
    atomic_store_explicit(&s_window_generation, gen, memory_order_release);
}

int fxi_desq_active_mapping(uint16_t *native_y0, uint16_t *native_y1,
                            uint16_t *shown_y0, uint16_t *shown_y1)
{
    DesqSelection selection;
    if (!fxi_desq_selected_rows(&selection))
        return 0;
    if (atomic_load_explicit(&s_window_generation, memory_order_acquire) != selection.generation)
        return 0;
    uint64_t map = atomic_load_explicit(&s_window_rows, memory_order_acquire);
    uint32_t policy = atomic_load_explicit(&s_policy_rows, memory_order_acquire);
    uint32_t native = (uint32_t)(map >> 32);
    uint32_t shown = (uint32_t)map;
    uint16_t ny0 = (uint16_t)native, ny1 = (uint16_t)(native >> 16);
    uint16_t sy0 = (uint16_t)shown, sy1 = (uint16_t)(shown >> 16);
    if (ny1 <= ny0 || sy1 <= sy0 ||
        policy != desq_pack_rows(selection.y0, selection.y1) ||
        sy1 - sy0 >= ny1 - ny0)
        return 0;
    *native_y0 = ny0; *native_y1 = ny1;
    *shown_y0 = sy0; *shown_y1 = sy1;
    return 1;
}

int fx_z63_desq_publish_selection(uint32_t packed_rows, uint32_t generation)
{
    if (packed_rows == 0u) {
        fx_z63_desq_hook_reset();
        return 1;
    }
    if (!decode_packed(packed_rows, 0, 0, 0, 0))
        return 0;
    uint32_t next_gen = generation;
    if (next_gen == 0u) {
        uint32_t cur = atomic_load_explicit(&s_generation, memory_order_acquire);
        uint32_t bar = atomic_load_explicit(&s_barrier_generation, memory_order_acquire);
        uint32_t base = cur > bar ? cur : bar;
        next_gen = base + 1u;
        if (next_gen == 0u || next_gen == UINT32_MAX) return 0;
    }
    atomic_store_explicit(&s_packed_rows, packed_rows, memory_order_release);
    atomic_store_explicit(&s_generation, next_gen, memory_order_release);
    atomic_store_explicit(&s_active, 1u, memory_order_release);
    return 1;
}

uint32_t fx_z63_desq_mask_bits(uint32_t current)
{
    (void)current;
    uint32_t bits = 0u;
    uint32_t h265 = atomic_load_explicit(&s_h265_view, memory_order_acquire);
    if (h265 == 2u) {
        atomic_store_explicit(&s_h265_view, 0u, memory_order_release);
    } else {
        uint32_t view = h265_view_want(h265) ? 1u : 0u;
        if (view != h265) {
            atomic_store_explicit(&s_h265_view, view, memory_order_release);
            bits |= DESQ_MASK_CHANGE_BITS;
        }
    }
    uint32_t generation = atomic_load_explicit(&s_generation, memory_order_acquire);
    uint32_t barrier = atomic_load_explicit(&s_barrier_generation, memory_order_acquire);
    uint32_t seen_barrier = atomic_load_explicit(&s_mask_barrier, memory_order_acquire);
    int allowed = fx_z63_service_master_allowed() &&
                  atomic_load_explicit(&s_active, memory_order_acquire) != 0u;
    uint32_t boundary = allowed ? (generation > barrier ? generation : barrier)
                                : UINT32_MAX;
    if (seen_barrier != barrier) {
        atomic_store_explicit(&s_mask_barrier, barrier, memory_order_release);
        atomic_store_explicit(&s_mask_generation, boundary, memory_order_release);
        return bits | DESQ_MASK_CHANGE_BITS;
    }
    uint32_t seen = atomic_load_explicit(&s_mask_generation, memory_order_acquire);
    if (seen == boundary) return bits;
    atomic_store_explicit(&s_mask_generation, boundary, memory_order_release);
    return bits | DESQ_MASK_CHANGE_BITS;
}

void fx_z63_desq_hook_reset(void)
{
    uint32_t generation = atomic_load_explicit(&s_generation, memory_order_acquire);
    atomic_store_explicit(&s_barrier_generation, generation, memory_order_release);
    fxi_desq_clear_window();
    atomic_store_explicit(&s_packed_rows, 0u, memory_order_release);
    atomic_store_explicit(&s_active, 0u, memory_order_release);
    atomic_store_explicit(&s_h265_open_allowed, 0u, memory_order_release);
}

static void fill_status(FxDesqueezeStatus *st)
{
    uint64_t map = atomic_load_explicit(&s_window_rows, memory_order_acquire);
    st->active = atomic_load_explicit(&s_active, memory_order_acquire);
    st->packed_rows = atomic_load_explicit(&s_packed_rows, memory_order_acquire);
    st->policy_rows = atomic_load_explicit(&s_policy_rows, memory_order_acquire);
    st->window_rows_lo = (uint32_t)map;
    st->window_rows_hi = (uint32_t)(map >> 32);
    st->h265_view = atomic_load_explicit(&s_h265_view, memory_order_acquire);
    st->generation = atomic_load_explicit(&s_generation, memory_order_acquire);
    st->route_status = fx_z63_desq_routes_check(0);
}

static FxResult desq_call(FxPlatformOwner *owner, uint32_t op,
                          const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (op == FX_DESQUEEZE_STATUS) {
        if (q->bytes) return FX_ARGUMENT;
    } else if (op == FX_DESQUEEZE_CLEAR) {
        if (q->bytes) return FX_ARGUMENT;
        fx_z63_desq_hook_reset();
    } else if (op == FX_DESQUEEZE_SET) {
        if (q->bytes != (uint32_t)sizeof(FxDesqueezeSet)) return FX_ARGUMENT;
        FxDesqueezeSet req;
        memcpy(&req, q->data, sizeof(req));
        if (req.reserved[0] || req.reserved[1] || req.h265_open_allowed > 1u)
            return FX_ARGUMENT;
        if (req.packed_rows == 0u) {
            fx_z63_desq_hook_reset();
        } else {
            if (!fx_z63_desq_publish_selection(req.packed_rows, 0u))
                return FX_ARGUMENT;
            atomic_store_explicit(&s_h265_open_allowed, req.h265_open_allowed,
                                  memory_order_release);
        }
    } else {
        return FX_ARGUMENT;
    }
    FxDesqueezeStatus st;
    fill_status(&st);
    memcpy(a->data, &st, sizeof(st));
    a->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

static void desq_stop(void)
{
    fx_z63_desq_hook_reset();
}

const FxZ63ModuleService fx_z63_desqueeze_service = {
    .call = desq_call,
    .stop = desq_stop,
};
