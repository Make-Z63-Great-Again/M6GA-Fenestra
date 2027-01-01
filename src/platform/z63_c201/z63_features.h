#ifndef FENESTRA_Z63_FEATURES_H
#define FENESTRA_Z63_FEATURES_H

#include "../common/port_state.h"
#include "z63_ext_abi.h"
#include "z63_boot_scan.h"
#include "module_services/rewrite_port.h"

/* The minimal native image has no module services. */
extern uint32_t fx_z63_gyro_worker_poll(uint32_t owner, uint32_t generation, void *wait) __attribute__((weak));

/* Page IDs in the free [0x7010..0x7019] gap inside [FX_NATIVE_FENESTRA_PAGE .. FX_NATIVE_MANAGER_PAGE_BASE). */
#define Z63_PAGE_CAT_PHOTO  0x7010u
#define Z63_PAGE_CAT_VIDEO  0x7011u
#define Z63_PAGE_CAT_FOCUS  0x7012u
#define Z63_PAGE_CAT_SYSTEM 0x7013u
#define Z63_PAGE_OWN        0x7014u
#define Z63_PAGE_LIST       0x7015u
#define Z63_PAGE_ABOUT      0x7016u
#define Z63_PAGE_CAT_ASSIST 0x7017u
#define Z63_PAGE_CAT_DEBUG  0x7018u
#define Z63_PAGE_CAT_OTHER  0x7019u

/* Row IDs for Z6III main menu and About page. */
#define Z63_ROW_MASTER      0x7e01u
#define Z63_ROW_STATUS      0x7e02u
#define Z63_ROW_CAT_PHOTO   0x7e03u
#define Z63_ROW_CAT_VIDEO   0x7e04u
#define Z63_ROW_CAT_FOCUS   0x7e05u
#define Z63_ROW_CAT_SYSTEM  0x7e06u
#define Z63_ROW_DEV_MODE    0x7e07u
#define Z63_ROW_RESTORE     0x7e08u
#define Z63_ROW_ABOUT       0x7e09u
#define Z63_ROW_CAT_ASSIST  0x7e0au
#define Z63_ROW_CAT_DEBUG   0x7e0bu
#define Z63_ROW_CAT_OTHER   0x7e0cu
#define Z63_ROW_ABOUT_BASE  0x7e10u
#define Z63_ABOUT_ROWS      6u
#define Z63_ROW_M2_BASE     0x7e40u
#define Z63_ROW_LIST_BASE   0x7ec0u
#define Z63_ROW_LIST_PREV   0x7f10u
#define Z63_ROW_LIST_NEXT   0x7f11u
#define Z63_ROW_LIST_BACK   0x7f12u
#define Z63_ROW_EMPTY       0x7f13u
#define Z63_ROW_M3_BASE     0x7f20u
#define Z63_M3_RENDER_SLOTS 30u
#define Z63_LIST_PAGE_ITEMS 10u

/* Feature text IDs precede the manager UI text bank. */
#define Z63_TEXT_BASE (FX_PORT_TEXT_BASE + 26u)
#define Z63_TEXT_MASTER       (Z63_TEXT_BASE + 0u)
#define Z63_TEXT_STATUS       (Z63_TEXT_BASE + 1u)
#define Z63_TEXT_CAT_PHOTO    (Z63_TEXT_BASE + 2u)
#define Z63_TEXT_CAT_VIDEO    (Z63_TEXT_BASE + 3u)
#define Z63_TEXT_CAT_FOCUS    (Z63_TEXT_BASE + 4u)
#define Z63_TEXT_CAT_SYSTEM   (Z63_TEXT_BASE + 5u)
#define Z63_TEXT_CAT_PHOTO_T  (Z63_TEXT_BASE + 6u)
#define Z63_TEXT_CAT_VIDEO_T  (Z63_TEXT_BASE + 7u)
#define Z63_TEXT_CAT_FOCUS_T  (Z63_TEXT_BASE + 8u)
#define Z63_TEXT_CAT_SYSTEM_T (Z63_TEXT_BASE + 9u)
#define Z63_TEXT_DEV_MODE     (Z63_TEXT_BASE + 10u)
#define Z63_TEXT_RESTORE      (Z63_TEXT_BASE + 11u)
#define Z63_TEXT_ABOUT_ENTRY  (Z63_TEXT_BASE + 12u)
#define Z63_TEXT_ABOUT_HELP   (Z63_TEXT_BASE + 13u)
#define Z63_TEXT_ABOUT_ROWS   (Z63_TEXT_BASE + 14u) /* 6 * 2 = 12 IDs: 14..25 */
#define Z63_TEXT_EMPTY        (Z63_TEXT_BASE + 26u)
#define Z63_TEXT_LIST_PREV    (Z63_TEXT_BASE + 27u)
#define Z63_TEXT_LIST_NEXT    (Z63_TEXT_BASE + 28u)
#define Z63_TEXT_CAT_ASSIST   (Z63_TEXT_BASE + 29u)
#define Z63_TEXT_CAT_DEBUG    (Z63_TEXT_BASE + 30u)
#define Z63_TEXT_CAT_OTHER    (Z63_TEXT_BASE + 31u)
#define Z63_TEXT_HELP_BASE    (Z63_TEXT_BASE + 32u) /* 10 main help strings: 32..41 */
#define Z63_TEXT_PHOTO_NATIVE_BASE (Z63_TEXT_BASE + 42u) /* 8 photo native labels: 42..49 */
#define Z63_TEXT_HELP_BUILTIN_BASE (Z63_TEXT_BASE + 50u) /* 8 built-in row helps: 50..57 */
#define Z63_TEXT_PLUGIN_COUNT (Z63_TEXT_BASE + 63u) /* 58..62 belong to AF. */
#define Z63_MENU2_SLOTS       128u
#define Z63_TEXT_M2_STRIDE    6u
#define Z63_TEXT_M2_OFFSET    64u
#define Z63_TEXT_M2_BASE      (Z63_TEXT_BASE + Z63_TEXT_M2_OFFSET) /* 128 * 6 = 768 IDs: 64..831 */
#define Z63_TEXT_LIST_OFFSET  (Z63_TEXT_M2_OFFSET + Z63_MENU2_SLOTS * Z63_TEXT_M2_STRIDE) /* 832 */
#define Z63_TEXT_LIST_BASE    (Z63_TEXT_BASE + Z63_TEXT_LIST_OFFSET) /* 65 item labels: 832..896 */
#define Z63_TEXT_VN_OFFSET    (Z63_TEXT_LIST_OFFSET + FX_Z63_MENU2_LIST_MAX) /* 897 */
#define Z63_TEXT_VN_BASE      (Z63_TEXT_BASE + Z63_TEXT_VN_OFFSET) /* 3 labels: S-Log3, Log3G10, help */
#define Z63_TEXT_M3_STRIDE    2u
#define Z63_TEXT_M3_OFFSET    (Z63_TEXT_VN_OFFSET + 3u) /* 900..959: 30 * (title+value, help) */
#define Z63_TEXT_M3_BASE      (Z63_TEXT_BASE + Z63_TEXT_M3_OFFSET)
#define Z63_TEXT_OG_OFFSET    (Z63_TEXT_M3_OFFSET + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE)
#define Z63_TEXT_OG_BASE      (Z63_TEXT_BASE + Z63_TEXT_OG_OFFSET)
#define Z63_TEXT_SDR_ULTRA    (Z63_TEXT_OG_BASE + 6u)
#define Z63_MENU_TEXT_SLOTS   (Z63_TEXT_OG_OFFSET + 7u)
_Static_assert(Z63_TEXT_LIST_BASE <= UINT16_MAX, "Menu2 title IDs must fit own_title_id");
_Static_assert(Z63_TEXT_BASE + Z63_MENU_TEXT_SLOTS <= UINT16_MAX, "Z63 feature text slot table overflow");
_Static_assert(Z63_ROW_M3_BASE + Z63_M3_RENDER_SLOTS <= 0x7ff4u,
               "Z63 menu3 row IDs collide with built-in rows");
_Static_assert(Z63_ROW_M2_BASE + Z63_MENU2_SLOTS <= Z63_ROW_LIST_BASE,
               "Z63 menu2 row IDs collide with list row IDs");
_Static_assert(Z63_ROW_LIST_BASE + FX_Z63_MENU2_LIST_MAX <= Z63_ROW_LIST_PREV,
               "Z63 list row IDs collide with list navigation row IDs");
#define Z63_MENU2_EVENTS 8u
#define Z63_MENU2_GATE_BASE (Z63_FEATURE_CATALOG_COUNT + 1u)
#define Z63_FONT_BLOCKS 2u
#define Z63_CALLBACK_SLOTS 8u
#define Z63_FILE_SLOTS 4u
#define Z63_GATE_EVENT_SLOTS 8u
#define Z63_MAX_MERGED_BINDINGS 512u

typedef struct {
    uint32_t in_use, gate_code, owner, generation;
    uint64_t token;
    uint32_t place, control, order, option_count, value, visible, enabled;
    uint32_t event_head, event_count;
    char id[FX_Z63_MENU2_ID_BYTES];
    uint16_t title[2][FX_Z63_MENU2_TEXT_UTF16];
    uint16_t help[2][FX_Z63_MENU2_HELP_UTF16];
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
    uint16_t text_buf[64];
    struct { uint32_t event, value; } events[Z63_MENU2_EVENTS];
    uint32_t list_total, list_selected, list_confirmed;
    uint32_t preference_bit; /* Zero for rows without a restorable Menu2 toggle. */
    uint16_t (*list_labels)[FX_Z63_MENU2_LIST_LABEL_UTF16];
    struct Z63LutUpload *lut_upload;
} FxZ63Menu2Slot;

typedef struct {
    uint32_t used, file_size, cap;
    void *raw;
    struct z63_font_block_hdr *blk;
    uint8_t *hif;
} FxZ63FontBlock;

typedef struct {
    _Atomic uint32_t attached;
    _Atomic uint32_t owner;
    _Atomic uint32_t generation;
    _Atomic uint32_t req_seq, req_kind, req_arg0, req_arg1;
    _Atomic uint32_t claimed_seq, ack_seq;
    _Atomic int32_t ack_result;
} FxZ63CallbackSlot;

typedef struct {
    int32_t fd;
    uint64_t owner_token;
    uint32_t used;
} FxZ63FileSlot;

typedef struct {
    _Atomic uint32_t lock;
    uint32_t head, tail, count, sequence;
    uint32_t kind[Z63_GATE_EVENT_SLOTS];
    uint32_t key[Z63_GATE_EVENT_SLOTS];
    uint32_t value[Z63_GATE_EVENT_SLOTS];
} FxZ63GateEventRing;

/* Bits 54..63 are local to a validated directory. FXGT7 stores names only. */
#define Z63_PORTABLE_FIRST 54u
#define Z63_PORTABLE_COUNT (64u - Z63_PORTABLE_FIRST)
#define Z63_PORTABLE_MASK (UINT64_MAX << Z63_PORTABLE_FIRST)
#define Z63_PORTABLE_CAPS (FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_SIMD)
#define Z63_PORTABLE_BINDINGS 25u
typedef struct { char stem[9], id[23]; } FxZ63PortableKey;
#define Z63_GATE_V7_BYTES (Z63_GATE_RECORD_BYTES + Z63_PORTABLE_COUNT * sizeof(FxZ63PortableKey))

typedef struct {
    _Atomic uint32_t master_on, dev_mode, booted, dirty, save_error, last_save_rc;
    _Atomic uint64_t enabled_mask;
    _Atomic uint64_t catalog_mask, next_mask;
    uint64_t restore_mask; /* Consumed once per boot under the Menu2 lock. */
    uint64_t armed_mask, failed_rollback_mask;
    _Atomic uint32_t saving;
    uint32_t retry_ticks;
    uint8_t on_card[Z63_GATE_V7_BYTES];
    uint32_t on_card_bytes;
    uint8_t master_only;
    /* Keep the original gate state layout. The disk choice survives teardown separately. */
    _Atomic uint8_t dev_checked, dev_disk, dev_choice;
    FxZ63PortableKey saved[Z63_PORTABLE_COUNT];
    _Atomic uint32_t saved_valid;
    int32_t last_result;
    FxZ63GateEventRing events;
} FxZ63GateState;

typedef struct {
    FxZ63FontBlock blocks[Z63_FONT_BLOCKS];
    int32_t file_fd;
    uint32_t file_size;
    _Atomic uint32_t font_active;
    uint8_t autoload_done;
    uint8_t autoload_handle, pending_handle;
    uint8_t pending_digest[32];
    uint8_t attempts, retry_ticks;
    FxResult last_error;
} FxZ63FontState;

typedef struct {
    _Atomic uint32_t lock;
    FxZ63Menu2Slot slots[Z63_MENU2_SLOTS];
    uint64_t gate_used[2], gate_live[2];
    uint8_t by_place[Z63_MENU2_SLOTS], place_count, indexed;
    uint8_t boot_bits[FX_PORT_BOOT_ROWS];
    FxZ63PortableKey portable[Z63_PORTABLE_COUNT];
    _Atomic uint64_t boot_mask;
    _Atomic uint32_t catalog_count;
    _Atomic uint16_t own_title_id;
    _Atomic uint8_t lut_unpainted;
    uint8_t lut_retries;
    uint32_t own_page_owner, list_slot_idx, list_page, list_parent;
    /* Navigation survives slot removal, which clears list_parent to reject stale selections. */
    uint32_t own_origin, list_origin, own_parent_row, list_m3_handle;
    /* Last rendered child and list length, owned by the GUI thread. */
    uint32_t bound_owner, bound_origin, bound_parent_row, list_m3_count;
    _Atomic uint32_t dirty;
} FxZ63Menu2State;

static inline int fx_z63_portable_owner(const FxZ63Menu2State *m, const FxPlatformOwner *owner) {
    return owner && owner->owner && owner->owner <= atomic_load(&m->catalog_count) &&
           m->boot_bits[owner->owner - 1u] >= Z63_PORTABLE_FIRST;
}

/* Only the category switch can change its owner's next-boot choice. */
static inline uint32_t fx_z63_switch_index(const FxZ63Menu2State *m, uint32_t slot) {
    uint32_t count = atomic_load(&m->catalog_count);
    if (slot < count) return slot;
    const FxZ63Menu2Slot *sl = &m->slots[slot];
    if (sl->owner && sl->owner <= count && sl->control == FX_Z63_MENU2_CONTROL_TOGGLE &&
        ((sl->place >= FX_Z63_MENU_PLACE_CAT_PHOTO && sl->place <= FX_Z63_MENU_PLACE_CAT_SYSTEM) ||
         (sl->place >= FX_Z63_MENU_PLACE_CAT_ASSIST && sl->place <= FX_Z63_MENU_PLACE_CAT_OTHER)))
        return sl->owner - 1u;
    return UINT32_MAX;
}

#define Z63_SETUP_EXTRA_MAX 8u
#define Z63_SETUP_ROW_CAP (FX_PORT_SETUP_STOCK_ROW_COUNT + 2u + Z63_SETUP_EXTRA_MAX)
#define Z63_NATIVE_PAGE_COUNT 12u
#define Z63_DYNAMIC_PAGE_MAX 8u
_Static_assert(Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX <= 32u, "native binding mask");
_Static_assert(Z63_MENU2_SLOTS <= UINT8_MAX, "menu2 place index");
#define Z63_NATIVE_ROW_POOL (334u + Z63_SETUP_ROW_CAP)

/* A published row can outlive the registration that supplied its text ID. */
typedef struct {
    uint64_t token;
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t pages;
} Z63NativeBinding;

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    uintptr_t callbacks[5], original_open, original_refresh;
    uint16_t base_count;
} Z63ProjectedPage;

typedef struct {
    Z63ProjectedPage fixed[Z63_NATIVE_PAGE_COUNT];
    _Atomic(struct Z63DynamicPage *) dynamic[Z63_DYNAMIC_PAGE_MAX];
    FxNativeRow rows[Z63_NATIVE_ROW_POOL];
    uintptr_t events[Z63_NATIVE_ROW_POOL];
    FxNativeEvent handlers[3][FX_NATIVE_EVENTS];
    FxNativeEvent monitor_handlers[3][FX_NATIVE_EVENTS];
    uint8_t linked;
    Z63NativeBinding bindings[Z63_MENU2_SLOTS];
    uintptr_t *overflow[Z63_NATIVE_PAGE_COUNT];
    _Atomic uintptr_t pending_open;
    uint8_t pending_ticks;
} FxZ63MenuProjection;

typedef struct FxZ63DebugControlState FxZ63DebugControlState;

typedef struct {
    uint64_t gate_ticks, gate_open, font_ticks, menu_ticks, font_ready, font_verify;
    FxZ63RootScan root_scan;
    uint64_t font_open, font_seek, font_read, font_close, font_prepare, font_publish;
    uint32_t font_opens, font_reads, font_bytes, font_cached;
    uint32_t ticks, written, retries;
    _Atomic uint32_t registered[FX_PORT_BOOT_ROWS], register_error[FX_PORT_BOOT_ROWS];
} FxZ63BootLog;

typedef struct FxZ63FeatureState {
    FxPlatform platform;
    FxNamedBinding bindings[Z63_MAX_MERGED_BINDINGS];
    FxPlatform portable_platform;
    FxNamedBinding portable_bindings[Z63_PORTABLE_BINDINGS];
    FxZ63GateState gate;
    FxZ63FontState font;
    FxZ63Menu2State menu2;
    FxZ63CallbackSlot callbacks[Z63_CALLBACK_SLOTS];
    FxZ63FileSlot files[Z63_FILE_SLOTS];
    FxNativeMenu cat_menus[7];
    FxNativeMenu own_menu;
    FxNativeMenu list_menu;
    FxNativeMenu about_menu;
    uint8_t cat_built[7];
    uint8_t own_built, list_built, about_built;
    uint8_t plugins_dir_checked, plugins_dir_exists, first_boot_synced, fn3_edge_prev, usb_boot_armed;
    uint8_t menu_page[8];
    _Atomic uint32_t native_reset;
    uint8_t native_ready, lut_rows_bound;
    uint16_t native_ticks, menu_ticks;
    FxNativeRow donor_row;
    uint16_t status_buf[64];
    uint16_t about_port_buf[64];
    uint16_t about_loader_buf[64];
    FxZ63DebugControlState *debug;
    FxZ63BootLog boot_log;
    FxZ63MenuProjection projection;
    /* One-based catalog slots, published only for the boot-authorized pilots. */
    _Atomic uint32_t pixel_slot, debug_slot, pixel_ticket, debug_ticket;
    _Atomic uintptr_t pixel_origin;
    _Atomic uint32_t pixel_timeout, pixel_stopping;
    uint32_t debug_attempt;
    uint64_t debug_session;
    uint64_t scene_slots, scene_attempted, stopping_slots, isolated_slots;
    uint64_t idle_since[2];
    uint32_t reclaimed_bytes, reclaim_count;
    _Atomic uint32_t update_status;
    /* Slot masks. The GUI publishes intent, only the loader changes worker lifetime. */
    _Atomic uint64_t switch_pending, switch_failed, switch_enable;
    uint64_t switch_stopping, switch_since[FX_PORT_BOOT_ROWS];
    uint64_t reload_slots, scan_wait;
    uint32_t scan_result;
    uint32_t catalog_pixel, catalog_debug;
    uint64_t catalog_reclaim;
} FxZ63FeatureState;

enum { Z63_UPDATE_IDLE, Z63_UPDATE_REQUEST, Z63_UPDATE_WAIT, Z63_UPDATE_STAGED,
       Z63_UPDATE_LOADING, Z63_UPDATE_LOADED, Z63_UPDATE_SAME, Z63_UPDATE_MISSING,
       Z63_UPDATE_BUSY, Z63_UPDATE_RESTART, Z63_UPDATE_INVALID, Z63_UPDATE_FAILED };
int fx_z63_demand_allowed(FxZ63FeatureState *fs, uint32_t slot);
int fx_z63_plugins_ready(FxPortState *s, FxZ63FeatureState *fs, uint32_t epoch);
void fx_z63_switch_tick(FxPortState *s, FxZ63FeatureState *fs);
void fx_z63_update_tick(FxPortState *s, FxZ63FeatureState *fs);

enum { PX_IDLE, PX_REQUEST, PX_STARTED, PX_FAILED };
static inline void fx_z63_cancel_pixel(FxZ63FeatureState *fs) {
    uint32_t old = atomic_load(&fs->pixel_ticket);
    while ((old & 3u) != PX_STARTED && !atomic_compare_exchange_weak(&fs->pixel_ticket, &old,
           (old & ~3u) + 4u)) {}
}
int fx_z63_pixel_pending(void);
void fx_z63_pixel_request(int open);
uint64_t fx_z63_debug_session(void);
typedef FxResult (*FxZ63DemandStart)(FxPortState *, uint32_t, uint32_t, FxDemandCheck);
void fx_z63_demand_tick(FxPortState *s, FxZ63DemandStart start);
void fx_z63_demand_loader_tick(FxPortState *s, FxZ63FeatureState *fs);
void fx_z63_demand_shutdown(FxPortState *s, FxZ63FeatureState *fs);
void fx_z63_boot_log_tick(FxPortState *s, FxZ63FeatureState *fs);
#ifdef FX_CARD_PORT_INPUTS
static inline void fx_z63_reports_tick(FxPortState *s, FxZ63FeatureState *fs, FxStartupService *startup)
{
    if (fx_startup_service_shutting_down(startup)) return;
    if (fs->boot_log.written != 7u && fs->boot_log.retries < 3u) fx_z63_boot_log_tick(s, fs);
#if defined(FX_FREESTANDING) && defined(__aarch64__)
    else if (fs->boot_log.written == 7u && atomic_load(&fs->gate.master_on)) {
        extern void fx_z63_hif_log_tick(FxPortState *);
        extern void fx_z63_burst_log_tick(FxPortState *);
        extern void fx_z63_color_report_tick(FxPortState *);
        fx_z63_hif_log_tick(s);
        fx_z63_burst_log_tick(s);
        fx_z63_color_report_tick(s);
    }
#endif
}
#endif

/* Accessor helper */
static inline FxZ63FeatureState *fx_z63_fs(FxPortState *s) {
    return s ? (FxZ63FeatureState *)s->feature_state : 0;
}

/* Keep the first 50 passes fast, then check missing pages once per 100 ticks. */
static inline uint32_t fx_z63_menu_retry_phase(uint16_t *ticks) {
    uint32_t now = (*ticks)++;
    if (*ticks >= 600u) *ticks = 500u;
    return now < 500u ? now % 10u : now - 500u;
}

static inline void fx_z63_arm_usb_boot(FxPortState *s, FxZ63FeatureState *fs) {
    if (fs->usb_boot_armed || !atomic_load_explicit(&fs->gate.booted, memory_order_acquire) ||
        !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) || !fx_port_menu_ptp_active())
        return;
    FxPtp *ptp = fx_port_core_ptp(s);
    fs->usb_boot_armed = 1u;
    if (ptp) fx_ptp_enable(ptp, 1);
}

/* --- z63_ext_gate.c --- */
void fx_z63_gate_init(FxZ63FeatureState *fs);
void fx_z63_wake_gate_writer(FxPortState *s);
uint32_t fx_z63_toggle_locked(FxZ63FeatureState *fs, uint32_t slot);
FxResult fx_z63_install_switches(FxPortState *s, const uint8_t *rows, uint32_t count, uint64_t *launch);
int fx_z63_gate_record_encode(int master_on, uint64_t enabled_mask,
                              uint8_t out[Z63_GATE_RECORD_BYTES]);
int fx_z63_gate_record_decode(const uint8_t *raw, uint32_t bytes,
                              int *out_master_on, uint64_t *out_enabled_mask);
uint32_t fx_z63_gate_lookup_code(FxZ63FeatureState *fs, const char *id);
int fx_z63_gate_code_bit(uint32_t id_code, uint32_t *out_bit);
static inline int fx_z63_gate_volatile_dev(uint32_t id_code) {
    return id_code == Z63_FEATURE_DEBUG_BRIDGE || id_code == Z63_FEATURE_CARD_WRITE;
}

static inline int fx_z63_gate_builtin_row(uint32_t code) {
    /* Legacy cfgmenu can still register and update, but Setup owns the permanent entry. */
    if (code == Z63_FEATURE_CFGMENU) return 1;
#ifdef FX_CARD_PORT_INPUTS
    return code == Z63_FEATURE_SAFE_FORMAT;
#else
    return 0;
#endif
}
int fx_z63_gate_toggle_safe_format(FxPortState *s);
static inline int32_t fx_z63_boot_gate_open(FxPortState *s, const char *path) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxBootParent *parent = fx_port_boot_parent(s, FX_PARENT_GATE);
#ifdef FX_CARD_PORT_INPUTS
    uint8_t *raw = 0;
    if (parent) {
        FxZ63RootScan *scan = &fx_z63_fs(s)->boot_log.root_scan;
        raw = fx_port_allocate(Z63_SCAN_BYTES + 511u + 128u);
        scan->capacity = Z63_SCAN_SECTORS;
        if (!raw) {
            raw = fx_port_allocate(Z63_SCAN_SMALL * 512u + 511u + 128u);
            scan->capacity = raw ? Z63_SCAN_SMALL : 0u;
        }
        if (raw) scan->buffer = (uint8_t *)(((uintptr_t)raw + 64u + 511u) & ~(uintptr_t)511u);
    }
#endif
    uint64_t start = fx_load_ticks_now();
#endif
    int32_t fd = fx_port_card_open(path, 0u, 0u);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    fx_boot_parent_end(parent);
    if (!s->load_start) fx_z63_fs(s)->boot_log.gate_open += fx_load_ticks_now() - start;
#ifdef FX_CARD_PORT_INPUTS
    if (raw) {
        fx_z63_fs(s)->boot_log.root_scan.buffer = 0;
        fx_port_release(raw);
    }
#endif
#else
    (void)s;
#endif
    return fd;
}
void fx_z63_gate_boot_from_card(FxPortState *s);
int fx_z63_gate_save_to_card(FxPortState *s);
int fx_z63_gate_safe_format(FxPortState *s, int toggle);
int fx_z63_gate_set_master(FxPortState *s, int on);
int fx_z63_gate_set_dev_mode(FxPortState *s, int on);
enum { Z63_DEV_NONE = 0, Z63_DEV_OFF, Z63_DEV_ON, Z63_DEV_UNCERTAIN, Z63_DEV_PRESET };
enum { Z63_DEV_UNREAD = 0, Z63_DEV_CHECKED, Z63_DEV_RETRY };
#define Z63_GATE_DEBUG_MODULE (UINT64_C(1) << 41)
void fx_z63_dev_profile_poll(FxPortState *s);
int fx_z63_gate_dev_menu(FxPortState *s, int on);
int fx_z63_gate_set_feature(FxPortState *s, uint32_t id_code, int on);
int fx_z63_gate_get_feature(FxZ63FeatureState *fs, uint32_t id_code);
int fx_z63_gate_restore_factory(FxPortState *s);
void fx_z63_gate_publish_setting(FxZ63FeatureState *fs, uint32_t key, uint32_t value);
FxResult fx_z63_gate_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a);

/* --- z63_features.c --- */
void fx_z63_sync_text_styles(FxPortState *s);

/* --- z63_font_runtime.c --- */
void fx_z63_font_init(FxZ63FeatureState *fs);
void fx_z63_font_autoload(FxPortState *s);
void fx_z63_font_stage_asset(FxPortState *s, struct FxBootPkg *pkg);
void fx_z63_font_detach(FxPortState *s);
FxResult fx_z63_font_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a);

/* --- z63_menu_svc.c --- */
void fx_z63_menu_svc_init(FxZ63FeatureState *fs);
void fx_z63_menu_svc_free(FxZ63FeatureState *fs);
void fx_z63_menu2_push_event_locked(FxZ63Menu2Slot *slot, uint32_t event, uint32_t value);
uint32_t fx_z63_menu2_collect_locked(FxZ63Menu2State *m, uint32_t place, FxZ63Menu2Slot **out,
                                     uint32_t n, uint32_t cap);
void fx_z63_menu2_push_event(FxZ63Menu2Slot *slot, uint32_t event, uint32_t value);
uint32_t fx_z63_menu2_place_slots(FxZ63FeatureState *fs, uint32_t place,
                                  FxZ63Menu2Slot **out, uint32_t cap);
uint32_t fx_z63_menu2_own_slots_locked(FxZ63Menu2State *m, uint32_t owner,
                                       FxZ63Menu2Slot **out, uint32_t cap);
uint32_t fx_z63_menu2_gate_code(FxZ63FeatureState *fs, const char *id);
int fx_z63_menu2_gate(FxZ63FeatureState *fs, uint32_t code, const int *set);
int fx_z63_menu2_reset_gates(FxZ63FeatureState *fs);
FxResult fx_z63_menu_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a);

/* --- z63_core_svcs.c --- */
void fx_z63_core_svcs_init(FxZ63FeatureState *fs);
int32_t fx_z63_plugin_card_open(const char *path, uint32_t flags, uint32_t attr);
int fx_z63_file_rel_allowed(const char *name, uint32_t name_bytes);
FxResult fx_z63_callback_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                  FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                  const FxServiceRequest *q, FxServiceReply *a);
FxResult fx_z63_card_config_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                     FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                     const FxServiceRequest *q, FxServiceReply *a);
FxResult fx_z63_file_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a);

/* --- z63_menu_ui.c --- */
int fx_z63_override_core_menu(FxPortState *s, const FxNativeMenuProfile *profile,
                              const uintptr_t callbacks[5], FxNativeEntry *out,
                              uint32_t capacity, uint32_t *count_out);
void fx_z63_bind_core_menu_help(FxPortState *s);
int fx_z63_prepare_menu_page(FxPortState *s, FxNativePage *page);
void fx_z63_refresh_pending_menu(FxPortState *s);
FxNativePage *fx_z63_lookup_page(FxPortState *s, uint32_t group, uint32_t id, int *handled);
uint32_t fx_z63_row_value(FxPortState *s, const FxNativePage *page, uint32_t row_id,
                          int *enabled, int *handled);

/* --- z63_menu_text.c --- */
int fx_z63_skip_font_fallback(FxPortState *s, const void *request);
int fx_z63_lookup_text_lang(FxPortState *s, int32_t language, int32_t id,
                            const uint16_t **text, uint32_t *bytes);

/* --- module_services/services.c (PIE Port link only; stubbed in Core intermediate link) --- */
enum {
    FX_Z63_MS_LANGUAGE = 1u,
    FX_Z63_MS_GRID,
    FX_Z63_MS_SHUTTER_SOUND,
    FX_Z63_MS_ORIENTATION,
    FX_Z63_MS_POWER_STATUS,
    FX_Z63_MS_HIGHLIGHT,
    FX_Z63_MS_AF_SUBJECTS,
    FX_Z63_MS_AF_PREFER,
    FX_Z63_MS_UI_THEME,
    FX_Z63_MS_RECORD_SOUND,
    FX_Z63_MS_PHOTO_FINISH,
    FX_Z63_MS_PHOTO_LOG,
    FX_Z63_MS_STABILIZER,
    FX_Z63_MS_H265_RATE,
    FX_Z63_MS_PRORES_GRADE,
    FX_Z63_MS_MODULE_MEMORY,
    FX_Z63_MS_DISPLAY_SCENE,
    FX_Z63_MS_AUDIO_FILTER,
    FX_Z63_MS_AI_MODEL,
    FX_Z63_MS_GYRO,
    FX_Z63_MS_NLOG_NR,
    FX_Z63_MS_DESQUEEZE,
    FX_Z63_MS_BLACKLEVEL,
    FX_Z63_MS_RAW_PRECAPTURE,
    FX_Z63_MS_NRAW_TIER,
    FX_Z63_MS_R3D_NE,
    FX_Z63_MS_PHOTO_ENHANCE,
    FX_Z63_MS_PHOTO_TOOLS,
    FX_Z63_MS_AF_OVERLAY,
    FX_Z63_MS_FN3,
    FX_Z63_MS_VIDEO_COLOR,
    FX_Z63_MS_VIDEO_TONE,
    FX_Z63_MS_VIDEO_LOG_DISPLAY,
    FX_Z63_MS_OPENGATE,
    FX_Z63_MS_LOG_CURVE_QUERY,
    FX_Z63_MS_LEGACY_TONE,
    FX_Z63_MS_VIDEO_PHOTO_LOG,
    FX_Z63_MS_END
};
int fx_z63_port_master_on(void);
extern FxResult fx_z63_module_service_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                               FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                               const FxServiceRequest *q, FxServiceReply *a);
extern void fx_z63_module_services_stop_all(void);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
extern void fx_card_port_cancel_shutdown(void);
extern void fx_z63_set_loader_exited(uint32_t);
#endif
extern void fx_z63_module_services_tick(void);

#endif
