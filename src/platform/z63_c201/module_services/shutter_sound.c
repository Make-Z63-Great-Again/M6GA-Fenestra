#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "shutter_sound.h"
#include "core/module_memory.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef struct { uint64_t x[9], lr; } Frame;

enum {
    SHUTTER_STOCK_ROWS = Z63_SHUTTER_TYPE_STOCK_CNT,
    SHUTTER_MAX_ROWS   = SHUTTER_STOCK_ROWS + WAVS_NATIVE_MAX
};

static _Atomic uint32_t s_native_lock;
static _Atomic uint32_t s_native_want;
static _Atomic uint32_t s_native_dirty;
static _Atomic uint32_t s_native_installed;
static _Atomic uint32_t s_native_selected;
static _Atomic uint32_t s_native_event_seq;
static _Atomic uint32_t s_native_event_val;
static _Atomic uint32_t s_native_count;

static void native_lock(void) {
    uint32_t expected = 0u;
    while (!atomic_compare_exchange_weak_explicit(
        &s_native_lock, &expected, 1u, memory_order_acquire, memory_order_relaxed)) {
        expected = 0u;
    }
}

static void native_unlock(void) {
    atomic_store_explicit(&s_native_lock, 0u, memory_order_release);
}

static void ascii_to_u16(uint16_t dst[WAVS_NAME_MAX], const char src[WAVS_NAME_MAX]) {
    uint32_t i = 0u;
    while (i + 1u < WAVS_NAME_MAX && src[i]) {
        uint8_t c = (uint8_t)src[i];
        dst[i] = (c >= 0x20u && c < 0x7fu) ? (uint16_t)c : (uint16_t)'?';
        ++i;
    }
    dst[i] = 0u;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)

#include "port_hal.h"
#include "fenestra_native_menu.h"
#include "../native_menus/native_page_override.h"

extern void *fx_port_allocate(uint32_t bytes);

typedef struct { uint64_t event, callback, predicate, target; } ShutterEvent;

typedef struct {
    uint8_t rows[SHUTTER_MAX_ROWS][0x2c];
    const ShutterEvent *events[SHUTTER_MAX_ROWS];
    ShutterEvent actions[SHUTTER_MAX_ROWS][16];
    uintptr_t callbacks[5];
    uintptr_t parent_callbacks[5];
    uint32_t widgets[SHUTTER_MAX_ROWS];
    uint16_t labels_u16[WAVS_NATIVE_MAX][WAVS_NAME_MAX];
    uint16_t pending_labels_u16[WAVS_NATIVE_MAX][WAVS_NAME_MAX];
    uint32_t active_count;
    uint32_t pending_count;
    uintptr_t stock_populate;
    const void *stock_menu_callbacks;
    const void *stock_rows;
    const void *stock_events;
    const void *stock_parent_callbacks;
    uint16_t stock_count;
} FxZ63ShutterMenuState;

static FxZ63ShutterMenuState *s_shutter_ui;

static void *pool_alloc(uint32_t bytes, uint32_t pool) {
    return ((void *(*)(uint32_t, uint32_t))(uintptr_t)Z63_SHUTTER_POOL_ALLOC)(bytes, pool);
}

static uint32_t stock_property(uint32_t id) {
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_GRID_STOCK_PROPERTY)(id);
}

static uint8_t *stock_menu(uint32_t id) {
    /* The routed lookup can return the Sound panel clone with a wrapped refresh callback. */
    return (uint8_t *)fx_z63_page_original(2u, id);
}

static int enum_activation(uint64_t ev) {
    return ev == 0x2b3u || ev == 0x2b8u || ev == 0x2ccu || ev == 0x2dbu;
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

static int current_page_is_shutter_type(void) {
    const FxPortHal *hal = fx_port_hal();
    if (!hal || !hal->ui.current_page) return 0;
    const FxNativePage *cur = (const FxNativePage *)hal->ui.current_page();
    return cur && (cur->identity >> 16) == Z63_SHUTTER_MENU_TYPE;
}

static void shutter_type_populate(void *menu) {
    FxZ63ShutterMenuState *ui = s_shutter_ui;
    if (!menu || !ui) return;
    if (ui->stock_populate)
        ((void (*)(void *))ui->stock_populate)(menu);
    const uint32_t count = ui->active_count;
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t row_idx = SHUTTER_STOCK_ROWS + i;
        void *row = ((void *(*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW_GET)(menu, row_idx);
        ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW_SET_FLAG)(menu, row_idx, 0u);
        set_row_text(row, ui->labels_u16[i]);
        if (row) *((uint8_t *)row + 0x3cu) = 0u;
    }
    const uint32_t sel = atomic_load_explicit(&s_native_selected, memory_order_acquire);
    if (sel >= 1u && sel <= count) {
        const uint32_t stock = stock_property(Z63_SHUTTER_TYPE_PROP);
        if (stock < SHUTTER_STOCK_ROWS)
            ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_CHECK)(
                menu, Z63_SHUTTER_TYPE_WIDGET0 + stock, 0u);
        for (uint32_t i = 0u; i < count; ++i)
            ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_CHECK)(
                menu, ui->widgets[SHUTTER_STOCK_ROWS + i], 0u);
        const uint32_t w = ui->widgets[SHUTTER_STOCK_ROWS + sel - 1u];
        ((void (*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_FOCUS)(menu, w);
        ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_CHECK)(menu, w, 1u);
    } else {
        for (uint32_t i = 0u; i < count; ++i)
            ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_GRID_STOCK_SET_CHECK)(
                menu, ui->widgets[SHUTTER_STOCK_ROWS + i], 0u);
    }
}

static void shutter_type_activate(void *event) {
    FxZ63ShutterMenuState *ui = s_shutter_ui;
    if (!event || !ui || !atomic_load_explicit(&s_native_installed, memory_order_acquire)) return;
    void *menu = *(void **)event;
    if (!menu) return;
    const uint16_t id = *(const uint16_t *)((const uint8_t *)menu + 2u);
    if (id != Z63_SHUTTER_MENU_TYPE) return;
    const int row = (int)(*(const uint16_t *)((const uint8_t *)menu + 0x32u) +
                          *(const uint16_t *)((const uint8_t *)menu + 0x58u));
    if (row < 0 || (uint32_t)row >= SHUTTER_STOCK_ROWS + ui->active_count) return;
    if ((uint32_t)row < SHUTTER_STOCK_ROWS) {
        fx_shutter_sound_clear_active();
        atomic_store_explicit(&s_native_selected, 0u, memory_order_release);
        atomic_store_explicit(&s_native_event_val, 0u, memory_order_release);
        atomic_fetch_add_explicit(&s_native_event_seq, 1u, memory_order_acq_rel);
        ((void (*)(void *))(uintptr_t)Z63_SHUTTER_TYPE_SELECT)(event);
    } else {
        const uint32_t pick = (uint32_t)row - (SHUTTER_STOCK_ROWS - 1u);
        atomic_store_explicit(&s_native_selected, pick, memory_order_release);
        atomic_store_explicit(&s_native_event_val, pick, memory_order_release);
        atomic_fetch_add_explicit(&s_native_event_seq, 1u, memory_order_acq_rel);
    }
}

static void shutter_parent_summary(void *menu) {
    ((void (*)(void *))(uintptr_t)Z63_SHUTTER_PARENT_SUMMARY)(menu);
    FxZ63ShutterMenuState *ui = s_shutter_ui;
    if (!menu || !ui || !atomic_load_explicit(&s_native_installed, memory_order_acquire)) return;
    const uint32_t sel = atomic_load_explicit(&s_native_selected, memory_order_acquire);
    if (sel == 0u || sel > ui->active_count) return;
    void *value = ((void *(*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_SHUTTER_PARENT_FIND_VAL)(
        menu, 0x3be1u, 0x4dc0u);
    void *label = ((void *(*)(void *, uint32_t))(uintptr_t)Z63_GRID_STOCK_ROW_GET)(menu, 2u);
    if (!value || !label) return;
    ((void (*)(void *))(uintptr_t)Z63_GRID_STOCK_TEXT_INIT)(value);
    ((void (*)(void *))(uintptr_t)Z63_GRID_STOCK_TEXT_INIT)(label);
    uint8_t *cache = *(uint8_t **)((uint8_t *)value + 0x68u);
    const uint8_t *face = *(const uint8_t **)((uint8_t *)label + 0x68u);
    if (!cache || !face) return;
    memcpy(cache + 8u, face + 8u, 12u);
    cache[0x21u] = face[0x21u];
    *(uint32_t *)(cache + 0x40u) = *(const uint32_t *)(face + 0x40u);
    *(uint32_t *)(cache + 0x44u) = 4u;
    *(uint32_t *)((uint8_t *)value + 0x18u) = 2u;
    *(uint32_t *)(cache + 0x60u) = 2u;
    const uint16_t *text = ui->labels_u16[sel - 1u];
    uint32_t n = 0u;
    while (text[n]) ++n;
    *(const uint16_t **)(cache + 0x28u) = text;
    *(const uint16_t **)(cache + 0x80u) = text;
    *(uint32_t *)(cache + 0x30u) = n * 2u;
    *(uint32_t *)(cache + 0x34u) = n * 2u;
}

static int ensure_ui(void) {
    if (s_shutter_ui) return 1;
    FxZ63ShutterMenuState *buf = (FxZ63ShutterMenuState *)fx_port_allocate((uint32_t)sizeof(*buf));
    if (!buf) return 0;
    memset(buf, 0, sizeof(*buf));
    s_shutter_ui = buf;
    return 1;
}

static int shutter_native_publish(void) {
    if (current_page_is_shutter_type()) return 0;
    FxZ63ShutterMenuState *ui = s_shutter_ui;
    if (!ui) return 0;
    uint8_t *menu = stock_menu(Z63_SHUTTER_MENU_TYPE);
    uint8_t *desc = menu ? *(uint8_t **)(menu + 0x50u) : 0;
    uint8_t *parent = stock_menu(Z63_SHUTTER_MENU_PARENT);
    if (!menu || !desc || !parent) return 0;

    const int already = atomic_load_explicit(&s_native_installed, memory_order_acquire) != 0u;
    const uint8_t *stock_rows = 0;
    const ShutterEvent *const *stock_events = 0;
    const uintptr_t *stock_cb = 0;
    const uintptr_t *stock_pc = 0;
    if (!already) {
        stock_rows = *(const uint8_t **)(desc + 0x10u);
        stock_events = *(const ShutterEvent *const **)(desc + 0x18u);
        stock_cb = *(const uintptr_t **)(menu + 0x28u);
        stock_pc = *(const uintptr_t **)(parent + 0x28u);
        if ((uintptr_t)stock_rows != Z63_SHUTTER_TYPE_ROWS ||
            *(const uint16_t *)(desc + 0x20u) != SHUTTER_STOCK_ROWS ||
            !stock_cb || stock_cb[0] != Z63_SHUTTER_TYPE_POPULATE ||
            !stock_pc || stock_pc[4] != Z63_SHUTTER_PARENT_SUMMARY) {
            return 0;
        }
    } else {
        stock_rows = (const uint8_t *)ui->stock_rows;
        stock_events = (const ShutterEvent *const *)ui->stock_events;
        stock_cb = (const uintptr_t *)ui->stock_menu_callbacks;
        stock_pc = (const uintptr_t *)ui->stock_parent_callbacks;
        if (!stock_rows || !stock_events || !stock_cb || !stock_pc) return 0;
    }

    native_lock();
    const uint32_t count = ui->pending_count;
    if (count == 0u || count > WAVS_NATIVE_MAX) {
        native_unlock();
        return 0;
    }
    memcpy(ui->labels_u16, ui->pending_labels_u16, sizeof(ui->labels_u16));
    ui->active_count = count;
    native_unlock();

    const uint32_t total = SHUTTER_STOCK_ROWS + count;
    for (uint32_t i = 0u; i < total; ++i) {
        const uint32_t src = (i < SHUTTER_STOCK_ROWS) ? i : 0u;
        memcpy(ui->rows[i], stock_rows + src * 0x2cu, 0x2cu);
        if (i >= SHUTTER_STOCK_ROWS) {
            *(uint32_t *)(ui->rows[i] + 0u) = 0u;
            *(uint32_t *)(ui->rows[i] + 4u) = 0xffffu;
            *(uint32_t *)(ui->rows[i] + 0x18u) = Z63_SHUTTER_CUSTOM_WIDGET0 + i;
        }
        ui->widgets[i] = *(const uint32_t *)(ui->rows[i] + 0x18u);
        memcpy(ui->actions[i], stock_events[src], sizeof(ui->actions[i]));
        for (uint32_t j = 0u; j < 16u; ++j) {
            if (enum_activation(ui->actions[i][j].event)) {
                ui->actions[i][j].callback = (uintptr_t)shutter_type_activate;
                ui->actions[i][j].predicate = 0u;
                ui->actions[i][j].target = 0x713u;
            }
        }
        ui->events[i] = ui->actions[i];
    }

    if (!already) {
        memcpy(ui->callbacks, stock_cb, sizeof(ui->callbacks));
        ui->stock_populate = stock_cb[0];
        ui->callbacks[0] = (uintptr_t)shutter_type_populate;
        memcpy(ui->parent_callbacks, stock_pc, sizeof(ui->parent_callbacks));
        ui->parent_callbacks[4] = (uintptr_t)shutter_parent_summary;
        ui->stock_menu_callbacks = stock_cb;
        ui->stock_rows = stock_rows;
        ui->stock_events = stock_events;
        ui->stock_count = *(const uint16_t *)(desc + 0x20u);
        ui->stock_parent_callbacks = stock_pc;
    }

    *(void **)(menu + 0x28u) = ui->callbacks;
    *(void **)(desc + 0x10u) = ui->rows;
    *(void **)(desc + 0x18u) = ui->events;
    *(uint16_t *)(desc + 0x20u) = (uint16_t)total;
    *(void **)(parent + 0x28u) = ui->parent_callbacks;
    atomic_store_explicit(&s_native_installed, 1u, memory_order_release);
    atomic_store_explicit(&s_native_dirty, 0u, memory_order_release);
    return 1;
}

void fx_shutter_sound_native_unhook(void) {
    FxZ63ShutterMenuState *ui = s_shutter_ui;
    const int was_installed = atomic_exchange_explicit(&s_native_installed, 0u, memory_order_acq_rel) != 0u;
    atomic_store_explicit(&s_native_want, 0u, memory_order_release);
    atomic_store_explicit(&s_native_dirty, 0u, memory_order_release);
    atomic_store_explicit(&s_native_selected, 0u, memory_order_release);
    atomic_store_explicit(&s_native_count, 0u, memory_order_release);
    if (!ui || !was_installed) return;
    uint8_t *menu = stock_menu(Z63_SHUTTER_MENU_TYPE);
    uint8_t *desc = menu ? *(uint8_t **)(menu + 0x50u) : 0;
    uint8_t *parent = stock_menu(Z63_SHUTTER_MENU_PARENT);
    if (menu && desc && ui->stock_menu_callbacks && ui->stock_rows && ui->stock_events && ui->stock_count) {
        *(const void **)(menu + 0x28u) = ui->stock_menu_callbacks;
        *(const void **)(desc + 0x10u) = ui->stock_rows;
        *(const void **)(desc + 0x18u) = ui->stock_events;
        *(uint16_t *)(desc + 0x20u) = ui->stock_count;
    }
    if (parent && ui->stock_parent_callbacks) {
        *(const void **)(parent + 0x28u) = ui->stock_parent_callbacks;
    }
    ui->active_count = 0u;
    ui->pending_count = 0u;
}

int fx_shutter_sound_native_set_list(const WavsNativeList *list) {
    if (!list) return 0;
    if (list->count == 0u) {
        fx_shutter_sound_native_unhook();
        return 1;
    }
    if (!ensure_ui()) return 0;
    native_lock();
    for (uint32_t i = 0u; i < list->count; ++i)
        ascii_to_u16(s_shutter_ui->pending_labels_u16[i], list->names[i]);
    s_shutter_ui->pending_count = list->count;
    native_unlock();
    atomic_store_explicit(&s_native_count, list->count, memory_order_release);
    atomic_store_explicit(&s_native_selected, list->selected, memory_order_release);
    atomic_store_explicit(&s_native_want, 1u, memory_order_release);
    atomic_store_explicit(&s_native_dirty, 1u, memory_order_release);
    if (fx_z63_service_master_allowed())
        (void)shutter_native_publish();
    return 1;
}

void fx_shutter_sound_native_poll(WavsNativeEvent *out) {
    if (!out) return;
    out->seq = atomic_load_explicit(&s_native_event_seq, memory_order_acquire);
    out->selected = atomic_load_explicit(&s_native_event_val, memory_order_acquire);
    out->installed = atomic_load_explicit(&s_native_installed, memory_order_acquire);
    out->reserved = 0u;
}

void fx_z63_shutter_tick(void) {
    if (!fx_z63_service_master_allowed()) return;
    const uint32_t want = atomic_load_explicit(&s_native_want, memory_order_acquire);
    const uint32_t dirty = atomic_load_explicit(&s_native_dirty, memory_order_acquire);
    const uint32_t inst = atomic_load_explicit(&s_native_installed, memory_order_acquire);
    if (want && (dirty || !inst))
        (void)shutter_native_publish();
    else if (!want && inst)
        fx_shutter_sound_native_unhook();
}

void fx_shutter_sound_preview(void) {
    ((void (*)(void))(uintptr_t)Z63_SHUTTER_PREVIEW_FN)();
}

#else

static uint16_t s_host_labels_u16[WAVS_NATIVE_MAX][WAVS_NAME_MAX];
static uint32_t s_host_previews;

__attribute__((weak)) void *fx_test_shutter_alloc(uint32_t bytes, uint32_t pool) { (void)bytes; (void)pool; return 0; }
static void *pool_alloc(uint32_t bytes, uint32_t pool) { return fx_test_shutter_alloc(bytes, pool); }

int fx_shutter_sound_native_set_list(const WavsNativeList *list) {
    if (!list) return 0;
    if (list->count == 0u) {
        fx_shutter_sound_native_unhook();
        return 1;
    }
    native_lock();
    for (uint32_t i = 0u; i < list->count; ++i)
        ascii_to_u16(s_host_labels_u16[i], list->names[i]);
    native_unlock();
    atomic_store_explicit(&s_native_count, list->count, memory_order_release);
    atomic_store_explicit(&s_native_selected, list->selected, memory_order_release);
    atomic_store_explicit(&s_native_want, 1u, memory_order_release);
    atomic_store_explicit(&s_native_dirty, 0u, memory_order_release);
    atomic_store_explicit(&s_native_installed, 1u, memory_order_release);
    return 1;
}

void fx_shutter_sound_native_poll(WavsNativeEvent *out) {
    if (!out) return;
    out->seq = atomic_load_explicit(&s_native_event_seq, memory_order_acquire);
    out->selected = atomic_load_explicit(&s_native_event_val, memory_order_acquire);
    out->installed = atomic_load_explicit(&s_native_installed, memory_order_acquire);
    out->reserved = 0u;
}

void fx_shutter_sound_native_unhook(void) {
    atomic_store_explicit(&s_native_installed, 0u, memory_order_release);
    atomic_store_explicit(&s_native_want, 0u, memory_order_release);
    atomic_store_explicit(&s_native_dirty, 0u, memory_order_release);
    atomic_store_explicit(&s_native_selected, 0u, memory_order_release);
    atomic_store_explicit(&s_native_count, 0u, memory_order_release);
}

void fx_z63_shutter_tick(void) {}

void fx_shutter_sound_preview(void) { ++s_host_previews; }

/* Host test helpers (unused on freestanding AArch64). */
void fx_test_shutter_native_pick(uint32_t row) {
    const uint32_t count = atomic_load_explicit(&s_native_count, memory_order_acquire);
    if (row >= SHUTTER_STOCK_ROWS + count) return;
    if (row < SHUTTER_STOCK_ROWS) {
        fx_shutter_sound_clear_active();
        atomic_store_explicit(&s_native_selected, 0u, memory_order_release);
        atomic_store_explicit(&s_native_event_val, 0u, memory_order_release);
    } else {
        const uint32_t pick = row - (SHUTTER_STOCK_ROWS - 1u);
        atomic_store_explicit(&s_native_selected, pick, memory_order_release);
        atomic_store_explicit(&s_native_event_val, pick, memory_order_release);
    }
    atomic_fetch_add_explicit(&s_native_event_seq, 1u, memory_order_acq_rel);
}
uint32_t fx_test_shutter_preview_count(void) { return s_host_previews; }
void fx_test_shutter_reset_previews(void) { s_host_previews = 0u; }

#endif

uint32_t fx_shutter_sound_place(void) {
    const uint32_t a = fw_route(Z63_SHUTTER_REQ_SITE, Z63_SHUTTER_REQ_STOCK);
    const uint32_t b = fw_route(Z63_SHUTTER_SUB_SITE, Z63_SHUTTER_SUB_STOCK);
    const uint32_t c = fw_route(Z63_SHUTTER_SPL_SITE, Z63_SHUTTER_SPL_STOCK);
    return a ? a : b ? b : c;
}

uint8_t *fx_shutter_sound_memory(uint32_t bytes) {
    if (!bytes || bytes > FX_SHUTTER_CAP) return 0;
    const uint32_t need = bytes + 64u;
    /* The DMA block is permanent. Avoid splitting General's last large block on resume. */
    uint32_t left, largest;
    module_memory_pool(&left, &largest);
    uint32_t first = largest && largest < need + PORT_MEMORY_RESERVE_PIECE ? 1u : 0u;
    uint8_t *block = pool_alloc(need, first);
    if (!block) block = pool_alloc(need, first ^ 1u);
    return block ? (uint8_t *)(((uintptr_t)block + 63u) & ~(uintptr_t)63u) : 0;
}

void fx_shutter_sound_sync(const void *samples, uint32_t bytes) { fw_flush((uintptr_t)samples, bytes); }
uint64_t fx_shutter_sound_ticks(void) { return fw_ticks(); }
uint64_t fx_shutter_sound_tick_rate(void) { return fw_rate(); }

void fx_shutter_sound_cut(void) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(void))(uintptr_t)Z63_SHUTTER_STOCK_STOP)();
#endif
}

void fx_z63_shutter_request(Frame *f) {
    if (!fx_z63_service_master_allowed()) return;
    if (f->x[3] != Z63_SHUTTER_ENGINE) return;
    if (f->lr == Z63_SHUTTER_FROM_PIECE) {
        const uint32_t w0 = (uint32_t)f->x[0];
        uint32_t piece = FX_SHUTTER_WHOLE;
        if (w0 < 32u) {
            if ((Z63_SHUTTER_W1_PHASE1 >> w0) & 1u) piece = FX_SHUTTER_FIRST;
            else if ((Z63_SHUTTER_W1_PHASE2 >> w0) & 1u) piece = FX_SHUTTER_SECOND;
        }
        fx_shutter_sound_asked(piece, 1);
    } else if (f->lr == Z63_SHUTTER_FROM_BURST ||
               (f->lr == Z63_SHUTTER_FROM_PLAY && !(uint32_t)f->x[1])) {
        fx_shutter_sound_asked(FX_SHUTTER_WHOLE, 0);
    }
}

void fx_z63_shutter_submit(Frame *f) {
    if (!fx_z63_service_master_allowed()) return;
    const uint64_t stock = (uint64_t)(uint32_t)f->x[1] * (uint32_t)f->x[2];
    const uint8_t *samples;
    uint64_t bytes = stock;
    if (!fx_shutter_sound_output(&samples, &bytes)) return;
    f->x[0] = (uint64_t)(uintptr_t)samples;
    if (bytes == stock) return;
    const uint32_t pieces = bytes / 4u > 0xffffu ? 2u : 1u;
    f->x[1] = bytes / pieces;
    f->x[2] = pieces;
}

const FxZ63ModuleService fx_z63_shutter_sound_service = {.call = fx_shutter_sound_call, .stop = fx_shutter_sound_stop};
