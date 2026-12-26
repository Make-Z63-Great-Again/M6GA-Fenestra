#include "port_state.h"
#include "port_card_dma.h"
#include "fenestra_memory.h"
#include "fenestra_native_ui_callbacks.h"
#include "fenestra_native_ui_pager.h"
#include "fenestra_native_namespace.h"
#include "fenestra_platform_native.h"

FxResult fx_native_apps_flush_native(void) {
    if (!fx_port_menu_ui_ready()) return FX_EMPTY;
    const FxPortHal *hal = fx_port_hal();
    void *mutex = (void *)(uintptr_t)FX_PORT_GUI_MUTEX;
    FX_PORT_FN(FX_PORT_GUI_LOCK_FN, void (*)(void *))(mutex);
    FxNativePage *page = (FxNativePage *)hal->ui.current_page();
    uint32_t destination = 0u;
    FxResult result = fx_native_apps_prepare_navigation(fx_native_apps_domain(), page, &destination);
    FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
    if (destination) { (void)fx_port_menu_navigate(destination); return FX_OK; }
    return result;
}

static int flush_apply_structure(const FxPortHal *hal, FxNativeUi *ui, FxNativePage *page,
                                 const FxNativeDescriptor *d, const FxNativeRow *rows) {
    int ok = 1;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t row = rows[i].word[6];
        int enabled = 1;
        int visible = fx_native_ui_row_visible(ui, page->identity >> 16, row);
        uint32_t value = fx_native_ui_value(ui, row, &enabled);
        if (fx_native_ui_trace(ui, 3u, 0u, fx_native_row_visibility(hal->ui.visibility, page, row, visible)) != FX_OK ||
            fx_native_ui_trace(ui, 4u, 0u, fx_native_row_arrow(hal->ui.visibility, page, row,
                visible && fx_native_ui_row_submenu(ui, row))) != FX_OK ||
            fx_native_ui_trace(ui, 5u, 0u, fx_native_row_value_visibility(hal->ui.visibility, page, row,
                visible && value)) != FX_OK)
            ok = 0;
    }
    if (ok && fx_native_ui_trace(ui, 6u, 0u, fx_native_ui_order_page(ui, page)) != FX_OK) ok = 0;
    if (ok && fx_native_ui_trace(ui, 7u, 0u, fx_native_row_reflow(hal->ui.layout, page)) != FX_OK) ok = 0;
    return ok;
}

static int flush_repaint_rows(const FxPortHal *hal, FxNativeUi *ui, FxNativePage *page,
                              const FxNativeDescriptor *d, const FxNativeRow *rows,
                              uint32_t changed, uint32_t *painted) {
    uint32_t repaint_rows = fx_native_ui_repaint_rows(ui, page, changed);
    int ok = 1;
    for (uint32_t i = 0u; i < d->count && ok; ++i) {
        uint32_t row_id = rows[i].word[6];
        int enabled = 1;
        if (!(changed & FX_NATIVE_UI_STRUCTURE) && repaint_rows != UINT32_MAX &&
            (i >= 32u || !(repaint_rows & (1u << i))))
            continue;
        uint32_t value_id = fx_native_ui_value(ui, row_id, &enabled);
        if (fx_native_ui_trace(ui, 8u, row_id,
                fx_native_text_prepare(hal->ui.text, page, row_id, rows[i].word[0], value_id, enabled, ui)) != FX_OK) {
            ok = 0;
            continue;
        }
        void *row = FX_PORT_FN(FX_PORT_GUI_FIND_ROW, void *(*)(uint32_t, void *))(row_id, fx_native_page_rows(page));
        if (row) {
            FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(row, 1u);
            void *value = FX_PORT_FN(FX_PORT_GUI_ROW_CHILD, void *(*)(void *, uint32_t))(row, FX_PORT_GUI_VALUE_CHILD_ID);
            if (value) FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(value, 1u);
            *painted = 1u;
        }
    }
    return ok;
}

FxResult fx_native_ui_flush_owner(FxPlatformOwner *owner) {
    if (!fx_port_menu_ui_ready()) return FX_EMPTY;
    const FxPortHal *hal = fx_port_hal();
    void *mutex = (void *)(uintptr_t)FX_PORT_GUI_MUTEX;
    FX_PORT_FN(FX_PORT_GUI_LOCK_FN, void (*)(void *))(mutex);
    FxNativePage *page = (FxNativePage *)hal->ui.current_page();
    FxNativeUi *ui = page ? fx_native_ui_find_page(page->identity >> 16) : 0;
    if (ui && ui->owner == owner) {
        uint32_t destination = 0u;
        FxResult redirect = fx_native_ui_retirement_target(ui, page->identity >> 16, &destination);
        if (redirect == FX_EMPTY) redirect = fx_native_ui_prepare_navigation(ui, page, &destination);
        if (redirect != FX_EMPTY) {
            FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
            if (redirect != FX_OK) return redirect;
            (void)fx_port_menu_navigate(destination);
            fx_native_ui_refresh_owner(owner);
            return FX_OK;
        }
    }
    uint32_t changed = 0u;
    FxResult refreshed = ui && ui->owner == owner
        ? fx_native_ui_trace(ui, 1u, 0u, fx_native_ui_recover_values(ui, page->identity >> 16, &changed))
        : FX_EMPTY;
    int repaint = refreshed == FX_OK;
    uint32_t painted = 0u;
    if (repaint) {
        const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
        const FxNativeRow *rows = (const FxNativeRow *)d->rows;
        if (changed & FX_NATIVE_UI_TITLE) {
            if (fx_native_ui_trace(ui, 2u, 0u, fx_native_title_prepare(hal->ui.title, page)) != FX_OK)
                repaint = 0;
            else
                painted = 1u;
        }
        if (repaint && (changed & FX_NATIVE_UI_STRUCTURE))
            repaint = flush_apply_structure(hal, ui, page, d, rows);
        if (repaint)
            repaint = flush_repaint_rows(hal, ui, page, d, rows, changed, &painted);
        if (repaint && painted) {
            FxNativeMenuDrawProfile draw = hal->ui.menu_draw;
            draw.restore = (changed & FX_NATIVE_UI_STRUCTURE)
                ? (uintptr_t)fx_native_menu_restore : (uintptr_t)fx_native_backdrop_restore;
            if (fx_native_ui_trace(ui, 9u, 0u, fx_native_menu_draw(&draw, page)) != FX_OK) repaint = 0;
        }
    }
    uint32_t revision = repaint ? ui->revision : 0u;
    if (repaint && painted)
        FX_PORT_FN(FX_PORT_GUI_COMPOSITOR_SUBMIT, void (*)(void *, uint32_t, uint32_t))(
            (void *)(uintptr_t)FX_PORT_GUI_COMPOSITOR_CTX, 3u, 7u);
    if (repaint) (void)fx_native_ui_trace(ui, 10u, 0u, fx_native_ui_presented(ui, revision));
    FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
    return repaint ? FX_OK : refreshed == FX_OK ? FX_BUSY : refreshed;
}

FxNativeUi *fx_port_module_ui(uint32_t index, int create) {
    (void)create;
    FxPortState *s = fx_port_state();
    if (!s) return 0;
    if (index == UINT32_MAX) {
        FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_acquire);
        if (!m) return 0;
        int ready = atomic_load(&s->phase) == 2u;
        for (uint32_t i = 0u; i < atomic_load(&s->modules); ++i) {
            if (s->residents[i] && fx_resident_phase(s->residents[i]) == FX_RESIDENT_LOADING) ready = 0;
            if (s->workers[i] && fx_port_worker_phase(s->workers[i]) == FX_PORT_WORKER_LOADING) ready = 0;
        }
        if (ready) fx_module_manager_ready(&m->manager);
        return &m->ui;
    }
    return index < s->ui_count ? s->ui[index] : 0;
}

static FxResult ui_space_text(void *context, uint32_t required) {
    return fx_port_text_ensure(context, required) ? FX_OK : FX_BUDGET;
}

FxResult fx_port_ui_space_ready(FxPortState *s) {
    uint32_t mod_base = fx_port_module_text_base();
    return fx_native_ui_space_init(fx_port_core_ui_space(s), fx_port_core_ui_dispatch(s),
        (FxIndexMemory){0, fx_port_map_allocate, fx_port_map_release}, s, ui_space_text,
        FX_PORT_UI_PAGE_BASE, FX_NATIVE_EXTENSION_PAGE_LIMIT, mod_base,
        FX_PORT_MODULE_TEXT_STRIDE,
        mod_base + FX_NATIVE_UI_OWNERS * FX_PORT_MODULE_TEXT_STRIDE);
}

static void ui_pager_if_needed(FxPortState *s, FxNativeUi *u) {
    uint32_t count = 0u;
    int visible = 0;
    if (!u || u->source || fx_ui_presence(u->owner, &count, &visible) != FX_OK || count <= FX_UI_CONTROLS)
        return;
    if (fx_port_ui_space_ready(s) == FX_OK)
        (void)fx_native_ui_pager_enable(u, fx_port_core_ui_space(s));
}

static FxNativeUi *instance_ui(FxPortState *s, uint32_t index, const FxNativePage *parent) {
    FxPlatformOwner *owner = index < atomic_load_explicit(&s->modules, memory_order_acquire) && s->owners[index]
        ? s->owners[index] : 0;
    if (!owner || (owner->phase != FX_OWNER_RUNNING && owner->phase != FX_OWNER_FINISHED)) return 0;
    FxNativeUi *cached = (FxNativeUi *)atomic_load_explicit(&owner->native_ui, memory_order_acquire);
    if (cached) {
        uint32_t pinned = 0u;
        for (uint32_t i = 0u; i < FX_NATIVE_UI_PAGES; ++i) pinned |= cached->pinned[i];
        if (!pinned) { cached->profile.page = parent; cached->profile.back = parent->identity >> 16; }
        ui_pager_if_needed(s, cached);
        return cached;
    }
    if (!s->ui) {
        uint32_t count = s->capacity > FX_NATIVE_UI_OWNERS ? FX_NATIVE_UI_OWNERS : s->capacity;
        if (!count) return 0;
        s->ui = fx_port_allocate(count * (uint32_t)sizeof(*s->ui));
        if (!s->ui) return 0;
        memset(s->ui, 0, count * sizeof(*s->ui));
        s->ui_capacity = count;
        fx_retained_account(fx_shared_ui_account(fx_port_core_accounts(s)),
                            &s->ui_vector_accounted, count * (uint32_t)sizeof(*s->ui));
    }
    if (fx_port_ui_space_ready(s) != FX_OK) return 0;
    uint32_t slot = s->ui_count;
    uint32_t mod_base = fx_port_module_text_base();
    if (slot >= s->ui_capacity || !fx_port_text_ensure(s, mod_base + (slot + 1u) * FX_PORT_MODULE_TEXT_STRIDE))
        return 0;
    FxAllocationObserver observer = fx_platform_account_observer(owner, "ui.native");
    FxNativeUi *u = fx_port_allocate((uint32_t)sizeof(*u));
    if (!u) return 0;
    memset(u, 0, sizeof(*u));
    fx_allocation_observe(observer, (uint32_t)sizeof(*u), FX_ALLOC_REQUESTED);
    const FxPortHal *hal = fx_port_hal();
    FxNativeMenuProfile profile = fx_port_make_menu_profile(
        s, parent, &s->rows[FX_PORT_SETUP_TEMPLATE_ROW_INDEX + fx_port_setup_extra_rows()], parent->identity >> 16);
    uintptr_t close_cb = hal->menu.page_close_cb ? hal->menu.page_close_cb : (uintptr_t)fx_port_noop;
    uintptr_t callbacks[5] = {(uintptr_t)fx_port_page_opened, (uintptr_t)fx_native_ui_page_close,
                              close_cb, (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop};
    uint32_t controls = 0u, primary_pages = FX_NATIVE_UI_PAGES;
    int visible = 0;
    if (fx_ui_presence(owner, &controls, &visible) == FX_OK && controls > FX_UI_CONTROLS) primary_pages = 2u;
    uint32_t physical = 0u;
    FxNativeUiSpace *space = fx_port_core_ui_space(s);
    if (fx_native_ui_space_take(space, primary_pages, &physical) != FX_OK) {
        fx_port_release(u);
        fx_allocation_observe(observer, (uint32_t)sizeof(*u), FX_ALLOC_FREE_PENDING);
        return 0;
    }
    if (fx_native_ui_init(u, owner, &profile, fx_port_allocate, physical,
                          mod_base + slot * FX_PORT_MODULE_TEXT_STRIDE,
                          0x8000u + slot * 64u, fx_native_ui_actions_table(),
                          fx_native_ui_options_table(), callbacks) != FX_OK) {
        fx_native_ui_space_rollback(space, physical, primary_pages);
        fx_port_release(u);
        fx_allocation_observe(observer, (uint32_t)sizeof(*u), FX_ALLOC_FREE_PENDING);
        return 0;
    }
    if (primary_pages == 2u) u->picker_page = physical + 1u;
    u->dialog = hal->ui.dialog;
    u->editor_profile = hal->ui.editor;
    u->reader_profile = hal->ui.reader;
    u->request_refresh = fx_native_ui_refresh_owner;
    if (fx_ui_dispatch_bind_page(fx_port_core_ui_dispatch(s), u) != FX_OK) {
        fx_native_ui_space_rollback(space, physical, primary_pages);
        fx_port_release(u);
        fx_allocation_observe(observer, (uint32_t)sizeof(*u), FX_ALLOC_FREE_PENDING);
        return 0;
    }
    fx_native_ui_identity(u, s->residents[index] ? fx_resident_identity(s->residents[index])
                                                 : fx_port_worker_identity(s->workers[index]));
    s->ui[slot] = u;
    s->ui_count = slot + 1u;
    atomic_store_explicit(&owner->native_ui, (uintptr_t)u, memory_order_release);
    fx_allocation_observe(observer, (uint32_t)sizeof(*u), FX_ALLOC_PUBLISHED);
    ui_pager_if_needed(s, u);
    return u;
}

static uint32_t apps_count(void *context) {
    FxPortState *s = context;
    return atomic_load(&s->phase) == 2u ? atomic_load_explicit(&s->modules, memory_order_acquire) : 0u;
}

static FxResult apps_entry(void *context, uint32_t index, const FxNativePage *parent,
                           int selected, FxNativeAppEntry *entry) {
    FxPortState *s = context;
    FxPlatformOwner *owner = index < atomic_load_explicit(&s->modules, memory_order_acquire) && s->owners[index]
        ? s->owners[index] : 0;
    if (!owner || (owner->phase != FX_OWNER_RUNNING && owner->phase != FX_OWNER_FINISHED)) return FX_EMPTY;
    uint32_t controls = 0u;
    int visible = 0;
    FxResult present = fx_ui_presence(owner, &controls, &visible);
    if (present != FX_OK) return present;
    if (!controls || !visible) return FX_EMPTY;
    if (!parent) { memset(entry, 0, sizeof(*entry)); return FX_OK; }
    FxNativeUi *u = instance_ui(s, index, parent);
    if (!u) return FX_BUDGET;
    if (selected && !fx_native_ui_page(u, u->page_base)) return FX_BUDGET;
    if (selected && !fx_native_ui_root_visible(u)) return FX_EMPTY;
    *entry = (FxNativeAppEntry){
        u->text_base + FX_NATIVE_UI_TEXTS, 0u, u->page_base,
        !fx_startup_service_shutting_down(fx_port_core_startup(s)) &&
            (owner->phase == FX_OWNER_RUNNING || owner->phase == FX_OWNER_FINISHED),
        &u->app_links, u->observer
    };
    return FX_OK;
}

static FxResult apps_action(void *context, uint32_t index) {
    FxPortState *s = context;
    return index < atomic_load(&s->modules) && s->workers[index]
        ? fx_port_worker_action(s->workers[index], 1u) : FX_EMPTY;
}

FxNativePage *fx_port_apps_page(FxPortState *s, uint32_t page) {
    FxNativeApps *apps = atomic_load_explicit(&s->apps, memory_order_acquire);
    if (!apps) {
        apps = fx_port_core_apps_storage(s);
        const FxPortHal *hal = fx_port_hal();
        FxNativeMenuProfile profile = fx_port_make_menu_profile(
            s, fx_port_stock_page(2u, FX_PORT_SETUP_ID),
            &s->rows[FX_PORT_SETUP_TEMPLATE_ROW_INDEX + fx_port_setup_extra_rows()], FX_PORT_SETUP_ID);
        uintptr_t close_cb = hal->menu.page_close_cb ? hal->menu.page_close_cb : (uintptr_t)fx_port_noop;
        uintptr_t callbacks[5] = {(uintptr_t)fx_port_page_opened, (uintptr_t)fx_native_ui_page_close,
                                  close_cb, (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop};
        if (fx_native_apps_init(apps, &profile, callbacks, s, fx_port_allocate, apps_count, apps_entry,
                apps_action, FX_PORT_TEXT_BASE + 1u, FX_PORT_TEXT_BASE + 21u, FX_PORT_TEXT_BASE + 22u,
                FX_PORT_TEXT_BASE + 5u, FX_PORT_TEXT_BASE + 4u, FX_PORT_TEXT_BASE + 24u,
                FX_PORT_TEXT_BASE + 25u) != FX_OK)
            return 0;
        apps->capture_task = fx_native_ui_capture_task;
        apps->embedded = 1u;
        apps->account = fx_shared_ui_account(fx_port_core_accounts(s));
        atomic_store_explicit(&s->apps, apps, memory_order_release);
        fx_native_apps_account_retained(apps);
    }
    return fx_native_apps_page(apps, page);
}

int fx_port_module_text(FxPortState *s, uint32_t id, const uint16_t **text, uint32_t *bytes) {
    if (fx_native_ui_pager_text(fx_port_core_ui_space(s), id, text, bytes)) return 1;
    uint32_t mod_base = fx_port_module_text_base();
    if (id < mod_base) return 0;
    uint32_t slot = (id - mod_base) / FX_PORT_MODULE_TEXT_STRIDE;
    uint32_t offset = (id - mod_base) % FX_PORT_MODULE_TEXT_STRIDE;
    FxNativeUi *u = fx_port_module_ui(slot, 0);
    static const uint16_t empty[] = u"";
    *text = empty;
    *bytes = 0u;
    if (!u) return 1;
    if (offset < FX_NATIVE_UI_TEXTS) { (void)fx_native_ui_text(u, id, text, bytes); return 1; }
    if (offset == FX_NATIVE_UI_TEXTS) {
        *text = u->contribution_title;
        uint32_t n = 0u;
        while (n < FX_UI_TEXT_V2 && (*text)[n]) ++n;
        *bytes = n * 2u;
    }
    return 1;
}

static int mgr_disabled_to_off(const char *path, char *out, size_t cap) {
    static const char suffix[] = ".wlm.disabled";
    static const char sub[] = "plugins";
    if (!path || !out || !fx_port_is_fenestra_path(path)) return 0;
    size_t len = 0u;
    while (path[len]) {
        if (len >= 95u) return 0;
        ++len;
    }
    if (len <= 13u) return 0;
    size_t stem_end = len - 13u;
    char prev = path[stem_end - 1u];
    if (prev == '\\' || prev == '/' || prev == ':') return 0;
    size_t start = 12u;
    int has_sub = (stem_end > 20u && (path[19u] == '\\' || path[19u] == '/'));
    for (size_t i = 0u; has_sub && i < 7u; ++i)
        if (fx_port_ascii_lower(path[12u + i]) != sub[i]) has_sub = 0;
    if (has_sub) start = 20u;
    for (size_t i = start; i < stem_end; ++i)
        if (path[i] == '\\' || path[i] == '/') return 0;
    for (size_t i = 0u; i < 13u; ++i)
        if (fx_port_ascii_lower(path[stem_end + i]) != suffix[i]) return 0;
    if (stem_end + 5u > cap) return 0;
    memcpy(out, path, stem_end);
    memcpy(out + stem_end, ".off", 5u);
    return 1;
}

static int32_t mgr_open_read(const char *p) {
    if (fx_port_media_removed()) return -1;
    int32_t fd = FX_PORT_FN(FX_PORT_CARD_OPEN, int32_t (*)(const char *, uint32_t, uint32_t))(p, 0u, 0u);
    if (fd < 0) {
        uint32_t err = (uint32_t)fd;
        if (err == UINT32_C(0x80001001) || err == UINT32_C(0x80000010)) {
            char alt[96];
            if (mgr_disabled_to_off(p, alt, sizeof(alt)) && !fx_port_media_removed()) {
                int32_t fd2 = FX_PORT_FN(FX_PORT_CARD_OPEN,
                                         int32_t (*)(const char *, uint32_t, uint32_t))(alt, 0u, 0u);
                if (fd2 >= 0 || err == UINT32_C(0x80001001)) return fd2;
            }
        }
    }
    return fd;
}

static uint32_t mgr_rename_raw(const char *a, const char *b) {
    if (fx_port_media_removed()) return 1u;
    uint32_t r = FX_PORT_FN(FX_PORT_CARD_RENAME, uint32_t (*)(const char *, const char *))(a, b);
    if (!r) return r;
    char aalt[96], balt[96];
    int ao = mgr_disabled_to_off(a, aalt, sizeof(aalt));
    int bo = mgr_disabled_to_off(b, balt, sizeof(balt));
    if ((ao || bo) && (r == UINT32_C(0x80001001) || (r == UINT32_C(0x80000010) && ao)) &&
        !fx_port_media_removed())
        return FX_PORT_FN(FX_PORT_CARD_RENAME, uint32_t (*)(const char *, const char *))(ao ? aalt : a, bo ? balt : b);
    return r;
}

static FxResult mgr_open_directory(void *ctx) {
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    FxNativeModules *m = ctx;
    if (m->poisoned) return FX_CLOSE;
    m->directory = -1;
    char dir[32];
    fx_port_module_dir_path(dir, (uint32_t)sizeof(dir));
    uint32_t r = fx_port_card_dir_open(dir, &m->directory);
    return r == UINT32_C(0x80000010) ? FX_EMPTY : (r || m->directory < 0 ? FX_IO : FX_OK);
}

static FxResult mgr_read_module(void *ctx, const char *file, uint8_t *out,
                                uint32_t capacity, uint32_t *bytes) {
    FxNativeModules *m = ctx;
    char name[96];
    *bytes = 0u;
    if (m->poisoned) return FX_CLOSE;
    if (!fx_service_name(file, FX_MODULE_FILE_BYTES, 1) || !capacity ||
        capacity > FX_NATIVE_MODULE_PACKAGE_LIMIT + 1u)
        return FX_ARGUMENT;
    fx_port_module_file_path(name, (uint32_t)sizeof(name), file);
    int32_t fd = mgr_open_read(name);
    FxCapacityClaim claim = fx_file_observe_open(m->file_observer, fd);
    if (fd < 0) return FX_IO;
    uint32_t error = 0u, calls = 0u;
    while (*bytes < capacity) {
        if (++calls > FX_READ_CALL_LIMIT * 64u) { error = 1u; break; }
        uint32_t done = 0u, room = capacity - *bytes;
        error = fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                          fd, out + *bytes, room, &done);
        if (error || done > room) { error = 1u; break; }
        *bytes += done;
        if (!done) break;
    }
    uint32_t closed = FX_PORT_CLOSE_FILE(fd);
    fx_file_observe_close(m->file_observer, &claim, closed);
    if (closed) m->poisoned = 1u;
    return closed ? FX_CLOSE : (error ? FX_IO : FX_OK);
}

static FxResult mgr_rename_module(void *ctx, const char *from, const char *to) {
    FxNativeModules *m = ctx;
    char a[96], b[96];
    if (m->poisoned) return FX_CLOSE;
    if (!fx_service_name(from, FX_MODULE_FILE_BYTES, 1) || !fx_service_name(to, FX_MODULE_FILE_BYTES, 1))
        return FX_ARGUMENT;
    fx_port_module_file_path(a, (uint32_t)sizeof(a), from);
    fx_port_module_file_path(b, (uint32_t)sizeof(b), to);
    int32_t fd = mgr_open_read(b);
    FxCapacityClaim claim = fx_file_observe_open(m->file_observer, fd);
    if (fd >= 0) {
        uint32_t closed = FX_PORT_CLOSE_FILE(fd);
        fx_file_observe_close(m->file_observer, &claim, closed);
        if (closed) { m->poisoned = 1u; return FX_CLOSE; }
        return FX_INTEGRITY;
    }
    if ((uint32_t)fd != UINT32_C(0x80000010) && (uint32_t)fd != UINT32_C(0x80001001)) return FX_IO;
    uint32_t r = mgr_rename_raw(a, b);
    if (r == UINT32_C(0x80001001)) return FX_ARGUMENT;
    if (r) { m->poisoned = 1u; return FX_CLOSE; }
    fd = mgr_open_read(a);
    claim = fx_file_observe_open(m->file_observer, fd);
    if (fd >= 0) {
        uint32_t closed = FX_PORT_CLOSE_FILE(fd);
        fx_file_observe_close(m->file_observer, &claim, closed);
        m->poisoned = 1u;
        return FX_CLOSE;
    }
    if ((uint32_t)fd != UINT32_C(0x80000010)) { m->poisoned = 1u; return FX_CLOSE; }
    fd = mgr_open_read(b);
    claim = fx_file_observe_open(m->file_observer, fd);
    if (fd < 0) { m->poisoned = 1u; return FX_CLOSE; }
    uint32_t closed = FX_PORT_CLOSE_FILE(fd);
    fx_file_observe_close(m->file_observer, &claim, closed);
    if (closed) { m->poisoned = 1u; return FX_CLOSE; }
    return FX_OK;
}

uint32_t fx_port_manage_modules(void *p) {
    (void)p;
    return fx_port_manage_modules_from(fx_port_state(), 0);
}

uint32_t fx_port_manage_modules_from(FxPortState *s, const FxNativePage *parent) {
    if (!s || fx_startup_service_shutting_down(fx_port_core_startup(s))) return 0u;
    uint32_t back = parent ? parent->identity >> 16 : FX_PORT_FENESTRA_ID;
    if (!parent) parent = &fx_port_core_menu(s)->page;
    FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_acquire);
    if (!m) {
        m = fx_port_allocate((uint32_t)sizeof(*m));
        if (!m) return 0u;
        FxNativeMenuProfile profile = fx_port_make_menu_profile(
            s, parent, &s->rows[FX_PORT_SETUP_TEMPLATE_ROW_INDEX + fx_port_setup_extra_rows()], back);
        uintptr_t callbacks[5] = {(uintptr_t)fx_port_page_opened, (uintptr_t)fx_native_ui_page_close,
                                  (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop};
        if (fx_native_modules_init(m, fx_port_platform(), &profile, fx_port_allocate,
                                   fx_port_ui_text_base(), 0x7d00u, callbacks,
                                   atomic_load(&s->activation) != 0u) != FX_OK) {
            fx_port_release(m);
            return 0u;
        }
#ifdef FX_PORT_VERSION_STR
        {
            uint32_t port_ver = 0u;
            if (fx_port_version_parse(FX_PORT_VERSION_STR, &port_ver))
                fx_module_manager_set_port_version(&m->manager, port_ver);
        }
#endif
        const FxPortHal *hal = fx_port_hal();
        if (hal->features && hal->features->module_subdir) {
            m->manager.io.directory.open = mgr_open_directory;
            m->manager.io.directory.read = mgr_read_module;
            m->manager.io.rename = mgr_rename_module;
        }
        FxSharedAccounts *acc = fx_port_core_accounts(s);
        m->ui.retained_account = fx_shared_ui_account(acc);
        m->ui.editor_profile = fx_port_hal()->ui.editor;
        m->file_observer = fx_capacity_file_observer(fx_port_core_capacity(s));
        if (atomic_load_explicit(&acc->ready, memory_order_acquire))
            (void)fx_module_manager_account(&m->manager, fx_account_observer(&acc->indexes),
                                            fx_account_observer(&acc->inspect));
        atomic_store_explicit(&s->management, m, memory_order_release);
        fx_retained_account(fx_shared_ui_account(acc), &s->management_accounted, (uint32_t)sizeof(*m));
    } else if (!m->ui.pinned[0] && m->ui.profile.page != parent) {
        /* The native builder derives Left from the parent page on each entry. */
        m->ui.profile.page = parent;
        m->ui.profile.back = back;
    }
    FxNativeUiDispatch *uid = fx_port_core_ui_dispatch(s);
    if (fx_ui_dispatch_register(uid, &m->manager.ui) != FX_OK ||
        fx_ui_dispatch_bind_page(uid, &m->ui) != FX_OK)
        return 0u;
    (void)fx_native_modules_open(m);
    return 1u;
}
