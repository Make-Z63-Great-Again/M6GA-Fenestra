#ifndef FENESTRA_PORT_STATE_H
#define FENESTRA_PORT_STATE_H
#include "port_hal.h"
#include "port_media.h"
#ifdef FX_Z63_SHUTDOWN_CLEANUP
#include "port_boot_parent.h"
#endif
#include "port_worker.h"
#include "fenestra_core_port.h"
#include "fenestra_core_runtime.h"
#include "fenestra_native_apps.h"
#include "fenestra_native_modules.h"
#include "fenestra_native_ui_pager.h"
#include "fenestra_platform_native.h"
#include "fenestra_about.h"
#include "fenestra_module_bus.h"
#include "fenestra_hooks.h"
#include "fenestra_native_mapping.h"
#include "fenestra_startup_service.h"
#include "fenestra_startup_files.h"
#include "fenestra_observation.h"
#include "fenestra_shared_accounts.h"
#include "fenestra_accounting_service.h"
#include "fenestra_resident.h"
#include "fenestra_load_sequence.h"
#include "platform_port_profile.h"
#include "fenestra_port_card_shim.h"

#define FX_PORT_FN(a, t) ((t)(uintptr_t)(a))
#define FX_PORT_SETUP_ID FX_PORT_SETUP_PAGE_ID
#define FX_PORT_FENESTRA_ID FX_NATIVE_FENESTRA_PAGE
#define FX_PORT_WONDER_ID FX_NATIVE_WONDER_PAGE
#define FX_PORT_TEXT_BASE FX_PORT_STOCK_TEXT_COUNT
#define FX_PORT_UI_PAGE_BASE FX_NATIVE_MODULE_PAGE_BASE
#define FX_PORT_MODULE_TEXT_STRIDE (FX_NATIVE_UI_TEXTS + 2u)
#define FX_PORT_LANGUAGES FX_PORT_STOCK_LANGUAGE_COUNT

#define FX_PORT_BOOT_ROWS 64u
typedef struct {
    char id[FX_MODULE_ID_BYTES];
    FxResult result;
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxDiscoveredModule loose;
    uint8_t *staged;
#endif
} FxPortBootRow;
_Static_assert(sizeof(FxPortBootRow) * FX_PORT_BOOT_ROWS <= 16385u, "boot rows share discovery scratch");

struct FxPortState {
    /* Must remain at offset 0: Nikon Setup page->descriptor points to (uintptr_t)s. */
    FxNativeDescriptor setup;
    uint32_t magic;
    _Atomic uint32_t installed, menu_attached, menu_claiming;
    _Atomic uint32_t safe_format_off, nvm_guard_latched, clear_nvm_requested;
    _Atomic uint32_t activation, phase, error;
    FxNativeRow rows[FX_PORT_SETUP_STOCK_ROW_COUNT + 2u];
    uintptr_t events[FX_PORT_SETUP_STOCK_ROW_COUNT + 2u];
    FxNativeEvent entry_events[2][18];
    FxNativeEvent navigation[18];
    _Atomic(FxNativeTextBank *) text_bank;
    _Atomic uint32_t text_lock;
    FxPortTaskScope task;
    _Atomic(void *) task_stack;
    /* Enumeration is complete before any per-module outcome is published. */
    union {
        uint8_t scratch[16385];
        FxPortBootRow boot_rows[FX_PORT_BOOT_ROWS];
    };
    /* A later load may fill an empty slot below the published high-water mark. */
    _Atomic(FxPortModuleWorker *) *workers;
    FxPortServices **services;
    uint32_t capacity;
    FxResident **residents;
    _Atomic(FxPlatformOwner *) *owners;
    FxNativeUi **ui;
    uint32_t ui_count, ui_capacity;
    _Atomic(FxNativeApps *) apps;
    _Atomic(FxNativeModules *) management;
    _Atomic(FxAboutState *) about;
    _Atomic uint32_t management_accounted, ui_vector_accounted, stack_accounted;
    _Atomic(FxModuleBus *) bus;
    _Atomic uint32_t modules;
    _Atomic(FxObservation *) observation;
    _Atomic uint64_t observation_boot, observation_disconnect;
    _Atomic uint32_t boot_settled, task_start_error, loader_started;
    void *feature_state;
    FxCoreRuntime *runtime;
    uint8_t *pending_bootpkg;
    uint32_t session_heap_left, warm_count;
    uint32_t workers_stopped;
    uint64_t loader_start, load_start, load_finish;
    uint64_t guard_ticks, finish_ticks;
    uint32_t replay_pairs;
    FxResult bootpkg_result;
    uint32_t static_gates;
    uint32_t wlm_reads, wlm_seeks;
    uint64_t deferred_slots, reclaim_slots; /* Loader-owned, verified package slots. */
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    struct {
        uint64_t loader_enter, loader_card_ready, nvm_scan_ticks;
        uint64_t slot_ticks[2], slot_open[2];
        uint64_t package_open, nvm_open;
        uint64_t preload_seek, preload_read, preload_close;
        uint32_t preload_bytes;
        uint32_t slot_reads[2];
        FxBootParent parent;
    } boot_timing;
    FxResult (*startup_read_record)(void *, uint32_t, uint8_t *, uint32_t, uint32_t *);
    uint8_t retained_header[128];
    /* Loader-owned, immutable until the worker finishes staging. Slot is one-based. */
    uint32_t update_slot;
    uint64_t update_started;
    uint8_t *update_data;
    FxDiscoveredModule update_entry;
#endif
};
_Static_assert(offsetof(FxPortState, setup) == 0, "Setup descriptor prefix at offset 0");

#ifdef FX_Z63_SHUTDOWN_CLEANUP
static inline FxBootParent *fx_port_boot_parent(FxPortState *s, uint32_t request) {
    if (!s || fx_port_media_removed()) return 0;
    return fx_boot_parent_begin(&s->boot_timing.parent, (uintptr_t)atomic_load(&s->task_stack), request);
}
#endif

/* --- Dynamic text-ID layout helpers (port_state.c) --- */
uint32_t fx_port_ui_text_base(void);
uint32_t fx_port_about_text_base(void);
uint32_t fx_port_module_text_base(void);
uint32_t fx_port_text_count(void);

/* --- State & heap primitives (port_state.c) --- */
FxPortState *fx_port_state(void);
#ifdef FX_CARD_PORT_INPUTS
FxPortState *fx_port_published_state(void);
#endif
int fx_port_menu_ui_ready(void);
FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id);
void *fx_port_allocate(uint32_t bytes);
void *fx_port_allocate_session(FxPortState *s, uint32_t bytes);
void fx_port_release(void *memory);
void *fx_port_map_allocate(void *context, uint32_t bytes);
void fx_port_map_release(void *context, void *memory);
uint32_t fx_port_noop(void *p);
FxPortState *fx_port_ensure_early_state(void);
void fx_port_release_unanchored_state(FxPortState *s, int created_unanchored);

#if defined(__aarch64__)
static inline void port_dmb_ish(void) { __asm__ volatile("dmb ish" ::: "memory"); }
static inline uint64_t port_cntpct(void) { uint64_t t = 1u; __asm__ volatile("mrs %0,cntpct_el0" : "=r"(t)); return t; }
static inline void port_cnt_now(uint64_t *t, uint64_t *f) { __asm__ volatile("isb; mrs %0, cntpct_el0; mrs %1, cntfrq_el0" : "=&r"(*t), "=r"(*f)); }
#else
static inline void port_dmb_ish(void) { __asm__ volatile("" ::: "memory"); }
static inline uint64_t port_cntpct(void) { return 1u; }
static inline void port_cnt_now(uint64_t *t, uint64_t *f) { *t = 0u; *f = 0u; }
#endif

/* --- Core<->Port v3 immutable services bundle (port_state.c) --- */
extern const FxPortServicesV3 fx_port_services;
extern const FxNativeFontProfile fx_port_font_profile;

/* --- v3-ready opaque Core-struct accessors (port_state.c) --- */
FxNativeMenu *fx_port_core_menu(FxPortState *s);
FxNativeMenu *fx_port_core_wonder(FxPortState *s);
FxHookRegistry *fx_port_core_hooks(FxPortState *s);
FxNativeMappingRegistry *fx_port_core_mappings(FxPortState *s);
FxNativeUiDispatch *fx_port_core_ui_dispatch(FxPortState *s);
FxNativeUiSpace *fx_port_core_ui_space(FxPortState *s);
FxStartupService *fx_port_core_startup(FxPortState *s);
FxStartupFiles *fx_port_core_startup_files(FxPortState *s);
FxPtp *fx_port_core_ptp(FxPortState *s);
FxRtos *fx_port_core_rtos(FxPortState *s);
FxLinuxBridge *fx_port_core_linux(FxPortState *s);
FxNativeFont *fx_port_core_font(FxPortState *s);
FxTextRegions *fx_port_core_text_regions(FxPortState *s);
FxTextRegion *fx_port_core_text_region(FxPortState *s, uint32_t slot);
FxSharedAccounts *fx_port_core_accounts(FxPortState *s);
FxCapacityRegistry *fx_port_core_capacity(FxPortState *s);
FxNativeCapacityDomains *fx_port_core_capacity_domains(FxPortState *s);
FxNativeApps *fx_port_core_apps_storage(FxPortState *s);
FxWorkerWait *fx_port_core_loader_wait(FxPortState *s);
FxLoadTiming *fx_port_core_load_timing(FxPortState *s);

/* --- Menu profile & navigation helpers (port_state.c) --- */
const FxNativeEvent *fx_port_nav_table(const FxPortState *s);
FxNativeMenuProfile fx_port_make_menu_profile(const FxPortState *s, const FxNativePage *parent,
                                              const FxNativeRow *template_row, uint64_t back);

/* --- Global service state getters (port_state.c) --- */
FxPtp *fx_port_menu_ptp(void);
FxRtos *fx_port_menu_rtos(void);
FxLinuxBridge *fx_port_menu_linux(void);
int fx_port_menu_ptp_active(void);
FxObservation *fx_port_menu_observation(int create);
uint64_t fx_port_menu_observation_boot(void);
uint64_t fx_port_menu_observation_disconnect_epoch(int bump);

/* --- PTP & startup files shell (port_ptp_shell.c) --- */
extern const FxStartupFileProfile fx_port_startup_file_profile;
void fx_port_ptp_disconnect(void);
void fx_port_ptp_init(FxPtp *p);
const FxNativePtpDescriptor *fx_port_ptp_lookup(uint32_t op);
void fx_port_ptp_session(uint32_t session);
uint32_t fx_port_ptp_operations(uint8_t *out, uint32_t capacity, const uint8_t *operations);
void fx_port_ptp_poll(void);

/* --- Module loader & startup backend (port_loader.c) --- */
void fx_port_load_once(FxPortState *s);
typedef int (*FxDemandCheck)(FxPortState *, uint32_t, uint32_t);
FxResult fx_port_start_deferred(FxPortState *s, uint32_t index, uint32_t ticket, FxDemandCheck valid);
FxResult fx_port_start_modules(void *context);
FxResult fx_port_startup_health(void *context);
FxResult fx_port_startup_stop(void *context, uint32_t ep);
uint64_t fx_port_startup_token(void *context);

/* --- Lifecycle, attach, system dispatch (port_lifecycle.c) --- */
void fx_port_seed_accounting(FxPortState *s);
FxResult fx_port_alloc_module_slots(FxPortState *s, FxSharedAccounts *acc, uint32_t count);
void fx_port_ensure_loader_started(FxPortState *s);
#ifdef FX_CARD_PORT_INPUTS
FxResult fx_port_card_port_attach(void);
#endif
uint64_t fx_port_system_dispatch(void *message, uint32_t sync);

/* --- About & font hooks (port_about_ui.c) --- */
FxAboutState *fx_port_about_ensure(FxPortState *s);
uint32_t fx_port_about_open_action(void *p);
void fx_port_font_enter(const void *request);
uint32_t fx_port_font_line_metrics(uintptr_t engine, uintptr_t layout, int32_t dimensions[2]);
void fx_port_font_leave(void);

/* --- Module UI, Apps page & Manager (port_module_ui.c) --- */
FxNativeUi *fx_port_module_ui(uint32_t index, int create);
FxResult fx_port_ui_space_ready(FxPortState *s);
FxNativePage *fx_port_apps_page(FxPortState *s, uint32_t page);
int fx_port_module_text(FxPortState *s, uint32_t id, const uint16_t **text, uint32_t *bytes);
uint32_t fx_port_manage_modules(void *p);
uint32_t fx_port_manage_modules_from(FxPortState *s, const FxNativePage *parent);

/* --- Core Menu UI (port_menu_ui.c) --- */
int fx_port_text_ensure(FxPortState *s, uint32_t required);
const FxPlatform *fx_port_platform(void);
void fx_port_module_dir_path(char *out, uint32_t cap);
void fx_port_module_file_path(char *out, uint32_t cap, const char *file);
void fx_port_refresh_page(FxPortState *s, FxNativePage *page);
uint32_t fx_port_enable_toggle(void *p);
uint32_t fx_port_reset_settings(void *p);
uint32_t fx_port_usb_toggle(void *p);
#ifdef FX_CARD_PORT_INPUTS
int fx_port_safe_format_enabled(void);
uint32_t fx_port_safe_format_toggle(void *p);
uint32_t fx_port_clear_nvm_action(void *p);
#endif
uint32_t fx_port_page_opened(void *context);
void fx_port_refresh_core(FxPortState *s);
void fx_port_try_install_menu(void);
void fx_port_menu_record_roots(uintptr_t font_root, uintptr_t attr_root);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
int fx_port_menu_uninstall(FxPortState *s);
#endif
int fx_card_port_nvm_poll(uint64_t now_ms, int force_all);
FxNativePage *fx_port_menu_page(uint32_t group, uint32_t id);
void fx_port_menu_text(int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes);
uint64_t fx_port_menu_navigate(uint32_t page);

static inline int fx_port_feature_lookup_text(const FxPortHal *hal, FxPortState *s, int32_t lang,
                                              int32_t id, const uint16_t **text, uint32_t *bytes) {
    if (!s || !hal->features) return 0;
    if (hal->features->lookup_text_lang)
        return hal->features->lookup_text_lang(s, lang, id, text, bytes);
    return hal->features->lookup_text ? hal->features->lookup_text(s, id, text, bytes) : 0;
}

static inline void fx_port_feature_build_core(const FxPortHal *hal, FxPortState *s,
                                              const FxNativeMenuProfile *profile,
                                              const uintptr_t callbacks[5],
                                              FxNativeEntry *core, uint32_t cap, uint32_t *count_io) {
    if (!hal->features) return;
    if (hal->features->override_core_menu) {
        uint32_t n = 0u;
        if (hal->features->override_core_menu(s, profile, callbacks, core, cap, &n) && n <= cap)
            *count_io = n;
        return;
    }
    if (hal->features->extra_menu_entries && *count_io < cap)
        *count_io += hal->features->extra_menu_entries(s, profile, core + *count_io, cap - *count_io);
}

static inline void fx_port_feature_menu_attached(const FxPortHal *hal, FxPortState *s) {
    if (hal->features && hal->features->on_menu_attached) hal->features->on_menu_attached(s);
}

static inline uint32_t fx_port_setup_extra_rows(void) {
    return fx_port_hal()->menu.setup_row_id_wonder ? 2u : 1u;
}
#ifdef FX_PORT_SETUP_TEMPLATE_ROW_INDEX
static inline const FxNativeRow *fx_port_setup_template_row(const FxPortState *s) {
    return &s->rows[FX_PORT_SETUP_TEMPLATE_ROW_INDEX + fx_port_setup_extra_rows()];
}
#endif

/* Helper macro defining immutable PTP identity strictly from platform_port_profile.h. */
#define FX_PORT_DEFINE_PTP_IDENTITY(var_name, caps, app_sha, mod_sha, bld_sha) \
    static const FxPtpIdentity var_name = { \
        FX_PORT_PTP_VERSION_CODE, (caps), 3u | FX_PTP_FLAG_CONTROL, \
        FX_TARGET_MODEL, FX_TARGET_VERSION, (app_sha), (mod_sha), (bld_sha) \
    }

#ifdef FX_CARD_PORT_INPUTS
#define FX_PORT_DEFINE_CARD_ATTACH(prefix) \
    FxResult fx_##prefix##_card_port_attach(void) { return fx_port_card_port_attach(); }
#else
#define FX_PORT_DEFINE_CARD_ATTACH(prefix)
#endif

/* Helper macro defining target-prefixed entry adapters forwarding to shared port_* shell. */
#define FX_PORT_DEFINE_TARGET_EXPORTS(prefix) \
    FxNativePage *fx_##prefix##_menu_page(uint32_t g, uint32_t id) { return fx_port_menu_page(g, id); } \
    void fx_##prefix##_menu_text(int32_t l, int32_t id, const uint16_t **t, uint32_t *b) { fx_port_menu_text(l, id, t, b); } \
    uint64_t fx_##prefix##_menu_navigate(uint32_t p) { return fx_port_menu_navigate(p); } \
    uint64_t fx_##prefix##_system_dispatch(void *m, uint32_t s) { return fx_port_system_dispatch(m, s); } \
    void fx_##prefix##_font_enter(const void *r) { fx_port_font_enter(r); } \
    uint32_t fx_##prefix##_font_line_metrics(uintptr_t e, uintptr_t l, int32_t d[2]) { return fx_port_font_line_metrics(e, l, d); } \
    void fx_##prefix##_font_leave(void) { fx_port_font_leave(); } \
    const FxNativePtpDescriptor *fx_##prefix##_ptp_lookup(uint32_t o) { return fx_port_ptp_lookup(o); } \
    void fx_##prefix##_ptp_session(uint32_t s) { fx_port_ptp_session(s); } \
    uint32_t fx_##prefix##_ptp_operations(uint8_t *o, uint32_t c, const uint8_t *ops) { return fx_port_ptp_operations(o, c, ops); } \
    FxPtp *fx_##prefix##_menu_ptp(void) { return fx_port_menu_ptp(); } \
    FxRtos *fx_##prefix##_menu_rtos(void) { return fx_port_menu_rtos(); } \
    FxLinuxBridge *fx_##prefix##_menu_linux(void) { return fx_port_menu_linux(); } \
    int fx_##prefix##_menu_ptp_active(void) { return fx_port_menu_ptp_active(); } \
    FX_PORT_DEFINE_CARD_ATTACH(prefix)

#define FX_PORT_DEFINE_CORE_METADATA(prefix, startup_magic, ptp_magic) \
    const uint32_t fx_##prefix##_startup_metadata[] = { \
        (startup_magic), 3u, (uint32_t)offsetof(FxPortState, runtime), \
        (uint32_t)offsetof(FxStartupService, phase), \
        (uint32_t)offsetof(FxStartupService, desired), \
        (uint32_t)offsetof(FxStartupService, error), \
        (uint32_t)offsetof(FxStartupService, shutdown_epoch), \
        (uint32_t)offsetof(FxStartupService, shutdown_done_epoch), \
        (uint32_t)offsetof(FxStartupService, abnormal_flag), \
        (uint32_t)offsetof(FxStartupFiles, native_error) \
    }; \
    const uint32_t fx_##prefix##_ptp_metadata[] = { \
        (ptp_magic), 2u, (uint32_t)offsetof(FxPortState, runtime), \
        (uint32_t)sizeof(FxPtp), \
        (uint32_t)offsetof(FxPtp, enabled), \
        (uint32_t)offsetof(FxPtp, generation), \
        (uint32_t)offsetof(FxPtp, executions) \
    }

/* Helper macro so thin camera hal_profile.c exports camera-prefixed metadata tables
 * matching the exact layout of fx_port_menu_metadata / startup / ptp metadata. */
#define FX_PORT_DEFINE_METADATA(prefix, menu_magic, startup_magic, ptp_magic) \
    const uint32_t fx_##prefix##_menu_metadata[] = { \
        (menu_magic), 4u, (uint32_t)sizeof(FxPortState), \
        (uint32_t)offsetof(FxPortState, magic), \
        (uint32_t)offsetof(FxPortState, phase), \
        (uint32_t)offsetof(FxPortState, activation), \
        (uint32_t)offsetof(FxPortState, error), \
        (uint32_t)offsetof(FxPortState, modules), \
        (uint32_t)offsetof(FxPortState, workers), \
        (uint32_t)offsetof(FxPortState, services), \
        (uint32_t)offsetof(FxPortState, management), \
        (uint32_t)offsetof(FxPortState, bus), \
        (uint32_t)offsetof(FxPortState, ui), \
        (uint32_t)offsetof(FxPlatformOwner, native_ui) \
    }; \
    FX_PORT_DEFINE_CORE_METADATA(prefix, startup_magic, ptp_magic)

static inline FxResult fx_port_init_worker_services(FxPortState *s, FxPortServices *services,
                                                     uint32_t i, uint32_t gen, uint32_t caps,
                                                     const FxPlatform *view, uint64_t bytes) {
    FxIndexMemory mem = {0, fx_port_map_allocate, fx_port_map_release};
    FxResult mod_r = fx_runtime_accounts_init(&services->accounting, i + 1u, gen, mem);
    if (mod_r == FX_OK) services->accounting.state.shared = &fx_port_core_accounts(s)->state;
    if (mod_r == FX_OK) mod_r = view ? fx_platform_init(&services->platform, view, i + 1u, gen, caps)
                                    : fx_port_services_init(services, i + 1u, gen, caps);
    if (mod_r == FX_OK) (void)fx_account_acquire(&services->accounting.allocation, bytes + sizeof(*services), 3u, 1u);
    /* A filtered view omits the RTOS allocator bindings. Keep lease growth private to the host. */
    if (mod_r == FX_OK && view && !services->platform.bindings.memory.allocate)
        services->platform.bindings.memory = mem;
    if (mod_r == FX_OK) services->platform.accounting = &services->accounting.state;
    if (mod_r == FX_OK) services->platform.capacity = fx_port_core_capacity(s);
    if (mod_r == FX_OK) fx_account_owner_bind(&services->platform);
    if (mod_r == FX_OK) mod_r = fx_ui_dispatch_register(fx_port_core_ui_dispatch(s), &services->platform);
    return mod_r;
}

#endif
