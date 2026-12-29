#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "grid.h"
#include "live_view.h"
#include "fenestra_memory.h"
#include "fenestra_native_ui_dispatch.h"
#include <stdatomic.h>

static _Atomic uint32_t s_grid_want_unlock;
static _Atomic uint32_t s_grid_published;

#if defined(__aarch64__) && defined(FX_FREESTANDING)

enum {
    GRID_LOCKED = 0u, GRID_UNLOCKED = 1u,
    GRID_PHOTO_PENDING = 2u, GRID_VIDEO_PENDING = 4u,
    GRID_RESTORE_PENDING = GRID_UNLOCKED | GRID_PHOTO_PENDING | GRID_VIDEO_PENDING
};

extern void *fx_port_allocate(uint32_t bytes);

typedef struct { uint64_t event, callback, predicate, target; } GridEvent;

typedef struct {
    uint8_t rows[GRID_COUNT][0x2c];
    const GridEvent *events[GRID_COUNT];
    GridEvent actions[GRID_COUNT][16];
    uintptr_t callbacks[5];
    uint32_t widgets[GRID_COUNT];
    uintptr_t stock_populate;
    uintptr_t stock_select;
    const void *stock_callbacks;
    uint16_t labels_u16[GRID_COUNT][16];
} GridMenuBuf;

typedef struct {
    GridMenuBuf modes[2];
    uint32_t stock_ok;
} FxZ63GridMenuState;

static FxZ63GridMenuState *s_grid_ui;

static const struct {
    uint32_t menu, prop, count;
    uintptr_t rows, events, populate, select;
} k_grid_bind[2] = {
    {Z63_GRID_MENU_PHOTO, Z63_GRID_PROP_PHOTO, Z63_GRID_PHOTO_STOCK_COUNT,
     Z63_GRID_PHOTO_ROWS, Z63_GRID_PHOTO_EVENTS, Z63_GRID_PHOTO_POPULATE, Z63_GRID_PHOTO_SELECT},
    {Z63_GRID_MENU_VIDEO, Z63_GRID_PROP_VIDEO, Z63_GRID_VIDEO_STOCK_COUNT,
     Z63_GRID_VIDEO_ROWS, Z63_GRID_VIDEO_EVENTS, Z63_GRID_VIDEO_POPULATE, Z63_GRID_VIDEO_SELECT},
};

static const uint32_t k_stock_row[2][GRID_COUNT] = {
    {0u, 1u, UINT32_MAX, UINT32_MAX, 2u, UINT32_MAX, 3u, 4u, UINT32_MAX},
    {0u, 1u, 2u, 3u, UINT32_MAX, 4u, 5u, UINT32_MAX, 6u},
};

static const char *const k_labels_u8[GRID_COUNT] = {
    "3\xc3\x97" "3", "4\xc3\x97" "4", "2.35:1", "1.85:1", "5:4", "4:3", "1:1", "16:9", "90%"
};

static const uint16_t *const k_labels_u16[GRID_COUNT] = {
    u"3\u00d73", u"4\u00d74", u"2.35:1", u"1.85:1", u"5:4", u"4:3", u"1:1", u"16:9", u"90%"
};

static const uint16_t k_preview_res[GRID_COUNT] = {
    0x12eeu, 0x12f0u, 0x12ebu, 0x12e9u, 0x12edu, 0x12ecu, 0x12eau, 0x12efu, 0x12f1u
};

static const uint16_t k_title_res[GRID_COUNT] = {
    0x747u, 0x748u, 0x784u, 0x785u, 0x749u, 0x786u, 0x74au, 0x74bu, 0x787u
};

static uint32_t stock_property(uint32_t id) {
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_GRID_STOCK_PROPERTY)(id);
}

static void stock_write(uint32_t id, uint32_t value) {
    ((void (*)(uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_WRITE)(id, value);
}

static uint8_t *stock_menu(uint32_t id) {
    return (uint8_t *)((void *(*)(uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_MENU)(2u, id);
}

static uint32_t grid_selected(uint32_t mode) {
    uint32_t val = UINT32_MAX;
    if (fx_grid_override(mode, &val)) return val;
    return UINT32_MAX;
}

static int grid_cursor(void *menu, uint32_t *mode_out) {
    if (!menu || !mode_out) return -1;
    uint32_t id = *(const uint16_t *)((const uint8_t *)menu + 2u);
    if (id != k_grid_bind[0].menu && id != k_grid_bind[1].menu) return -1;
    *mode_out = (id == k_grid_bind[1].menu) ? 1u : 0u;
    return (int)(*(const uint16_t *)((const uint8_t *)menu + 0x32u) +
                 *(const uint16_t *)((const uint8_t *)menu + 0x58u));
}

static void set_row_text(void *widget, const uint16_t *text) {
    if (!widget || !text) return;
    ((uint32_t (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_TEXT_PREP)(widget, 2u, 0x2e4u);
    ((void (*)(void *))(uintptr_t)Z63_GRID_STOCK_TEXT_INIT)(widget);
    uint8_t *cache = *(uint8_t **)((uint8_t *)widget + 0x68u);
    if (!cache) return;
    uint32_t n = 0u;
    while (text[n]) ++n;
    *(const uint16_t **)(cache + 0x28u) = text;
    *(const uint16_t **)(cache + 0x80u) = text;
    *(uint32_t *)(cache + 0x30u) = n * 2u;
    *(uint32_t *)(cache + 0x34u) = n * 2u;
}

static void grid_activate(void *event) {
    if (!event) return;
    FxZ63GridMenuState *g = s_grid_ui;
    if (!g || !atomic_load_explicit(&s_grid_published, memory_order_acquire)) return;
    void *menu = *(void **)event;
    uint32_t mode = 0u;
    int value = grid_cursor(menu, &mode);
    if (value < 0 || (uint32_t)value >= GRID_COUNT) return;
    fx_grid_select_from_menu(mode, (uint32_t)value);
    if (k_stock_row[mode][value] != UINT32_MAX)
        ((void (*)(void *))g->modes[mode].stock_select)(event);
}

void fx_z63_grid_image(void *menu, void *widget);
void fx_z63_grid_title(void *menu, uint32_t widget_id);

static void grid_populate(void *menu) {
    FxZ63GridMenuState *g = s_grid_ui;
    if (!menu || !g) return;
    uint32_t mode = (*(const uint16_t *)((const uint8_t *)menu + 2u) == k_grid_bind[1].menu) ? 1u : 0u;
    GridMenuBuf *mb = &g->modes[mode];
    ((void (*)(void *))mb->stock_populate)(menu);
    for (uint32_t i = 0u; i < GRID_COUNT; ++i) {
        /* Last stock Video row owns a dynamic string and its destructor. */
        if (mode && k_stock_row[mode][i] == k_grid_bind[mode].count - 1u) continue;
        void *row = ((void *(*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW_GET)(menu, i);
        ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW_SET_FLAG)(menu, i, 0u);
        set_row_text(row, mb->labels_u16[i]);
        if (row) *((uint8_t *)row + 0x3cu) = 0u;
        void *list = *(void **)((uint8_t *)menu + 0x48u);
        void *lrow = ((void *(*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW)(list, 1u, i);
        if (lrow) ((void (*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW_STYLE)(lrow, 0u);
    }
    uint32_t val = grid_selected(mode);
    if (val < GRID_COUNT && fx_z63_service_master_allowed()) {
        int preview = grid_cursor(menu, &mode);
        for (uint32_t i = 0u; i < GRID_COUNT; ++i)
            ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_CHECK)(menu, mb->widgets[i], 0u);
        ((void (*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_FOCUS)(menu, mb->widgets[val]);
        ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_CHECK)(menu, mb->widgets[val], 1u);
        /* Stock populate drew the old property before we restored the session focus. */
        if (preview != (int)val) {
            void *image = ((void *(*)(uint32_t, void *))(uintptr_t)Z63_GRID_STOCK_FIND_WIDGET)(
                0x964u, (uint8_t *)menu + 0x18u);
            if (image) fx_z63_grid_image(menu, image);
            fx_z63_grid_title(menu, mode ? 0x956u : 0x955u);
        }
    }
}

static void grid_unpublish(void) {
    FxZ63GridMenuState *g = s_grid_ui;
    if (!g || !atomic_exchange_explicit(&s_grid_published, 0u, memory_order_acq_rel)) return;
    for (uint32_t mode = 0u; mode < 2u; ++mode) {
        uint8_t *menu = stock_menu(k_grid_bind[mode].menu);
        uint8_t *desc = menu ? *(uint8_t **)(menu + 0x50u) : 0;
        if (!menu || !desc) continue;
        if (g->modes[mode].stock_callbacks)
            *(const void **)(menu + 0x28u) = g->modes[mode].stock_callbacks;
        *(const void **)(desc + 0x10u) = (const void *)k_grid_bind[mode].rows;
        *(const void **)(desc + 0x18u) = (const void *)k_grid_bind[mode].events;
        *(uint16_t *)(desc + 0x20u) = (uint16_t)k_grid_bind[mode].count;
    }
}

static int grid_try_publish(void) {
    if (atomic_load_explicit(&s_grid_published, memory_order_acquire)) return 1;
    if (!s_grid_ui) {
        FxZ63GridMenuState *buf = (FxZ63GridMenuState *)fx_port_allocate((uint32_t)sizeof(*buf));
        if (!buf) return 0;
        memset(buf, 0, sizeof(*buf));
        for (uint32_t mode = 0u; mode < 2u; ++mode) {
            for (uint32_t i = 0u; i < GRID_COUNT; ++i) {
                uint32_t j = 0u;
                while (j < 15u && k_labels_u16[i][j]) {
                    buf->modes[mode].labels_u16[i][j] = k_labels_u16[i][j];
                    ++j;
                }
                buf->modes[mode].labels_u16[i][j] = 0u;
            }
        }
        s_grid_ui = buf;
    }
    FxZ63GridMenuState *g = s_grid_ui;
    for (uint32_t mode = 0u; mode < 2u; ++mode) {
        uint8_t *menu = stock_menu(k_grid_bind[mode].menu);
        uint8_t *desc = menu ? *(uint8_t **)(menu + 0x50u) : 0;
        if (!menu || !desc) return 0;
        const uint8_t *rows = *(const uint8_t **)(desc + 0x10u);
        const GridEvent *const *events = *(const GridEvent *const **)(desc + 0x18u);
        const uintptr_t *callbacks = *(const uintptr_t **)(menu + 0x28u);
        if ((uintptr_t)rows != k_grid_bind[mode].rows ||
            (uintptr_t)events != k_grid_bind[mode].events ||
            *(const uint16_t *)(desc + 0x20u) != k_grid_bind[mode].count ||
            !callbacks || callbacks[0] != k_grid_bind[mode].populate)
            return 0;
        GridMenuBuf *mb = &g->modes[mode];
        for (uint32_t i = 0u; i < GRID_COUNT; ++i) {
            uint32_t src = (k_stock_row[mode][i] == UINT32_MAX) ? 0u : k_stock_row[mode][i];
            memcpy(mb->rows[i], rows + src * 0x2cu, 0x2cu);
            if (k_stock_row[mode][i] == UINT32_MAX)
                *(uint32_t *)(mb->rows[i] + 0x18u) = 0x3f00u + mode * 32u + i;
            mb->widgets[i] = *(const uint32_t *)(mb->rows[i] + 0x18u);
            memcpy(mb->actions[i], events[src], sizeof(mb->actions[i]));
            for (uint32_t j = 0u; j < 16u; ++j)
                if (mb->actions[i][j].callback == k_grid_bind[mode].select)
                    mb->actions[i][j].callback = (uintptr_t)grid_activate;
            mb->events[i] = mb->actions[i];
        }
        memcpy(mb->callbacks, callbacks, sizeof(mb->callbacks));
        mb->callbacks[0] = (uintptr_t)grid_populate;
        mb->stock_callbacks = callbacks;
        mb->stock_populate = callbacks[0];
        mb->stock_select = k_grid_bind[mode].select;
    }
    for (uint32_t mode = 0u; mode < 2u; ++mode) {
        uint8_t *menu = stock_menu(k_grid_bind[mode].menu);
        uint8_t *desc = *(uint8_t **)(menu + 0x50u);
        GridMenuBuf *mb = &g->modes[mode];
        *(void **)(menu + 0x28u) = mb->callbacks;
        *(void **)(desc + 0x10u) = mb->rows;
        *(void **)(desc + 0x18u) = mb->events;
        *(uint16_t *)(desc + 0x20u) = (uint16_t)GRID_COUNT;
    }
    atomic_store_explicit(&s_grid_published, 1u, memory_order_release);
    return 1;
}

uint32_t fx_grid_read_stock(uint32_t mode) {
    if (mode > 1u) return 0u;
    uint32_t raw = stock_property(k_grid_bind[mode].prop);
    /* The property holds the display enum, not the position in the shorter stock list. */
    return raw < GRID_COUNT && k_stock_row[mode][raw] != UINT32_MAX ? raw : 0u;
}

int fx_grid_set_unlock(int enable) {
    if (enable) {
        /* GRID_SET_UNLOCK has published both selectors. Wake the original UI
         * once even if it entered an indefinite wait before the plugin ran. */
        uint32_t state = GRID_LOCKED;
        if (atomic_compare_exchange_strong_explicit(&s_grid_want_unlock, &state, GRID_RESTORE_PENDING,
                                                    memory_order_release, memory_order_relaxed)) {
            const FxNativeUiDispatchProfile *ui = &fx_native_ui_dispatch_profile;
            void *group = ((void *(*)(void))ui->event_group)();
            if (group && *(const uintptr_t *)group)
                ((void (*)(void *, uint32_t))ui->event_set)(group, ui->wake_mask);
        }
        (void)grid_try_publish();
        return 1;
    }
    atomic_store_explicit(&s_grid_want_unlock, GRID_LOCKED, memory_order_release);
    grid_unpublish();
    return 1;
}

/* d16 and g17 may first become visible on different UI polls. */
void fx_z63_grid_ui_refresh(void) {
    uint32_t state = atomic_load_explicit(&s_grid_want_unlock, memory_order_acquire);
    if (state <= GRID_UNLOCKED) return;
    if (!fx_z63_service_master_allowed()) {
        atomic_compare_exchange_strong(&s_grid_want_unlock, &state, GRID_UNLOCKED);
        return;
    }
    const uint32_t view = fx_z63_live_view();
    const uint32_t mode = view == Z63_VIEW_VIDEO;
    const uint32_t bit = mode ? GRID_VIDEO_PENDING : GRID_PHOTO_PENDING;
    if (view == Z63_VIEW_UNKNOWN || !(state & bit) || !fw_float() || !fx_z63_grid_visible()) return;

    uint32_t remaining = state & ~bit;
    if (!atomic_compare_exchange_strong(&s_grid_want_unlock, &state, remaining)) return;
    uint32_t selected;
    if (!fx_grid_override(mode, &selected) || selected == stock_property(k_grid_bind[mode].prop)) return;
    uint32_t eligible = ((uint32_t (*)(void))(uintptr_t)Z63_GRID_STOCK_ELIGIBLE)() & 1u;
    if (!eligible || fx_z63_live_view() != view || !fx_z63_grid_visible()) {
        /* Retry only in this session. Never re-arm a stopped or replaced request. */
        atomic_compare_exchange_strong(&s_grid_want_unlock, &remaining, state);
        return;
    }
    if (atomic_load(&s_grid_want_unlock) == remaining && fx_z63_service_master_allowed())
        ((void (*)(uint32_t))(uintptr_t)Z63_GRID_STOCK_REFRESH)(eligible);
}

int fx_grid_is_unlocked(void) {
    return atomic_load_explicit(&s_grid_want_unlock, memory_order_acquire) != 0u;
}

void fx_z63_grid_tick(void) {
    if (atomic_load_explicit(&s_grid_want_unlock, memory_order_acquire) &&
        !atomic_load_explicit(&s_grid_published, memory_order_acquire) &&
        fx_z63_service_master_allowed())
        (void)grid_try_publish();
}

void fx_z63_grid_write(uint32_t id, uint32_t value) {
    if (atomic_load_explicit(&s_grid_published, memory_order_acquire) &&
        fx_z63_service_master_allowed()) {
        for (uint32_t mode = 0u; mode < 2u; ++mode) {
            if (id == k_grid_bind[mode].prop && fx_grid_is_extension(mode, value))
                return; /* Never pass an extension enum into persistent OEM setter. */
        }
    }
    stock_write(id, value);
}

static void grid_parent_common(uint32_t mode, uint32_t enc, const char *stock,
                               uint32_t resource, uint32_t font, void *widget) {
    const char *text = stock;
    if (atomic_load_explicit(&s_grid_published, memory_order_acquire) &&
        fx_z63_service_master_allowed()) {
        uint32_t val = grid_selected(mode);
        if (val < GRID_COUNT)
            text = k_labels_u8[val];
    }
    ((void (*)(uint32_t, const char *, uint32_t, uint32_t, void *))(uintptr_t)Z63_GRID_STOCK_PARENT)(
        enc, text, resource, font, widget);
}

void fx_z63_grid_photo_parent(uint32_t e, const char *s, uint32_t r, uint32_t f, void *w) {
    grid_parent_common(0u, e, s, r, f, w);
}

void fx_z63_grid_video_parent(uint32_t e, const char *s, uint32_t r, uint32_t f, void *w) {
    grid_parent_common(1u, e, s, r, f, w);
}

void *fx_z63_grid_video_row(void *list, uint32_t kind, uint32_t index) {
    if (atomic_load_explicit(&s_grid_published, memory_order_acquire) &&
        fx_z63_service_master_allowed() && index == k_grid_bind[1].count - 1u) {
        for (uint32_t i = 0u; i < GRID_COUNT; ++i)
            if (k_stock_row[1][i] == index) { index = i; break; }
    }
    return ((void *(*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW)(list, kind, index);
}

void fx_z63_grid_image(void *menu, void *widget) {
    uint32_t mode = 0u;
    int idx = grid_cursor(menu, &mode);
    if (atomic_load_explicit(&s_grid_published, memory_order_acquire) &&
        fx_z63_service_master_allowed() &&
        idx >= 0 && (uint32_t)idx < GRID_COUNT && fx_grid_is_extension(mode, (uint32_t)idx)) {
        ((void (*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_RES)(widget, k_preview_res[idx]);
        return;
    }
    ((void (*)(void *, void *))(uintptr_t)Z63_GRID_STOCK_IMAGE)(menu, widget);
}

void fx_z63_grid_title(void *menu, uint32_t widget_id) {
    uint32_t mode = 0u;
    int idx = grid_cursor(menu, &mode);
    if (atomic_load_explicit(&s_grid_published, memory_order_acquire) &&
        fx_z63_service_master_allowed() &&
        idx >= 0 && (uint32_t)idx < GRID_COUNT && fx_grid_is_extension(mode, (uint32_t)idx)) {
        void *widget = ((void *(*)(uint32_t, void *))(uintptr_t)Z63_GRID_STOCK_FIND_WIDGET)(
            widget_id, (uint8_t *)menu + 0x18u);
        if (widget)
            ((void (*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_RES)(widget, k_title_res[idx]);
        return;
    }
    ((void (*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_TITLE)(menu, widget_id);
}

#else

static uint32_t stock_property(uint32_t id) { (void)id; return 0u; }

uint32_t fx_grid_read_stock(uint32_t mode) { (void)mode; return 0u; }

int fx_grid_set_unlock(int enable) {
    atomic_store_explicit(&s_grid_want_unlock, enable ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&s_grid_published, enable ? 1u : 0u, memory_order_release);
    return 1;
}

int fx_grid_is_unlocked(void) {
    return atomic_load_explicit(&s_grid_want_unlock, memory_order_acquire) != 0u;
}

void fx_z63_grid_tick(void) {}

#endif

uint32_t fx_z63_grid_property(uint32_t id) {
    if (!fx_z63_service_master_allowed()) return stock_property(id);
    const uint32_t mode = FW_AT(uint8_t, Z63_GRID_MODE_ADDR) != 0u ? 1u : 0u;
    const uint32_t want_prop = mode ? Z63_GRID_PROP_VIDEO : Z63_GRID_PROP_PHOTO;
    uint32_t val = 0u;
    /* Native and extra rows share one selection, even before an OEM write is visible. */
    if (id == want_prop && fx_grid_override(mode, &val)) return val;
    return stock_property(id);
}

uint32_t fx_grid_place(void) {
    static const struct { uint64_t site; uint32_t stock; } k_sites[19] = {
        {Z63_GRID_SITE0, Z63_GRID_STOCK0},
        {Z63_GRID_SITE1, Z63_GRID_STOCK1},
        {Z63_GRID_WRITE_SITE0, Z63_GRID_WRITE_STOCK0},
        {Z63_GRID_WRITE_SITE1, Z63_GRID_WRITE_STOCK1},
        {Z63_GRID_PARENT_SITE0, Z63_GRID_PARENT_STOCK0},
        {Z63_GRID_PARENT_SITE1, Z63_GRID_PARENT_STOCK1},
        {Z63_GRID_VROW_SITE, Z63_GRID_VROW_STOCK},
        {Z63_GRID_IMG_SITE0, Z63_GRID_IMG_STOCK0},
        {Z63_GRID_IMG_SITE1, Z63_GRID_IMG_STOCK1},
        {Z63_GRID_IMG_SITE2, Z63_GRID_IMG_STOCK2},
        {Z63_GRID_IMG_SITE3, Z63_GRID_IMG_STOCK3},
        {Z63_GRID_IMG_SITE4, Z63_GRID_IMG_STOCK4},
        {Z63_GRID_IMG_SITE5, Z63_GRID_IMG_STOCK5},
        {Z63_GRID_TITLE_SITE0, Z63_GRID_TITLE_STOCK0},
        {Z63_GRID_TITLE_SITE1, Z63_GRID_TITLE_STOCK1},
        {Z63_GRID_TITLE_SITE2, Z63_GRID_TITLE_STOCK2},
        {Z63_GRID_TITLE_SITE3, Z63_GRID_TITLE_STOCK3},
        {Z63_GRID_TITLE_SITE4, Z63_GRID_TITLE_STOCK4},
        {Z63_GRID_TITLE_SITE5, Z63_GRID_TITLE_STOCK5},
    };
    for (uint32_t i = 0u; i < 19u; ++i) {
        uint32_t r = fw_route(k_sites[i].site, k_sites[i].stock);
        if (r) return r;
    }
    return 0u;
}

const FxZ63ModuleService fx_z63_grid_service = {.call = fx_grid_call, .stop = fx_grid_stop};
