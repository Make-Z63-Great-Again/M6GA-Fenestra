#ifndef FENESTRA_Z63_PORT_H
#define FENESTRA_Z63_PORT_H

#include "fenestra_startup.h"
#include "module_worker.h"
#include "record_session.h"
#include "opengate.h"
#include "nraw.h"
#include "prores.h"
#include "sdk_services/z63_h265_quality.h"
#include "item51.h"
#include "desqueeze_hook.h"
#include "photo_enhance.h"
#include "movie_trace_bridge.h"
#include "gyro_bridge.h"
#include "raw_precapture.h"
#include "z63_ai_types.h"
#include "sdk_services/z63_pixel_shift.h"
#include "photo_tools.h"
#include "safe_format.h"
#include "z63_assets.h"
#include "../../../adapters/fenestra/z63_fenestra_adapter.h"
#include "fenestra_ptp.h"
#include "z63_debug_bridge.h"
#include <stdatomic.h>

/* z63.menu v2 self-declared row registry; see sdk_services/z63_menu_declare.h. */
#define Z63_MENU2_ROWS 56u
#define Z63_MENU2_EVENTS 8u
#define Z63_MENU2_TEXT_BUF 64u
typedef struct FxZ63Menu2Slot {
    uint32_t in_use, gate_code, ext_slot, owner, event_head, event_count;
    uint64_t token;
    uint32_t place, control, order, option_count, value, visible, enabled;
    uint32_t text_slot;
    char id[32];
    uint16_t title[2][24], help[2][48], options[4][16];
    uint16_t text_buf[Z63_MENU2_TEXT_BUF];
    struct { uint32_t event, value; } events[Z63_MENU2_EVENTS];
} FxZ63Menu2Slot;
typedef struct FxZ63Menu2State {
    FxZ63Menu2Slot slots[Z63_MENU2_ROWS];
    uint64_t gate_used;
    /* Owner whose SUBPAGE row was entered; 0 when no plugin page is open. */
    uint32_t own_page_owner;
} FxZ63Menu2State;
_Static_assert(sizeof(FxZ63Menu2Slot) == 704u, "menu2 slot layout");

enum {
    FX_Z63_JOURNAL_UNCHECKED, FX_Z63_JOURNAL_OFF, FX_Z63_JOURNAL_ON,
    FX_Z63_JOURNAL_ABNORMAL, FX_Z63_JOURNAL_INVALID, FX_Z63_JOURNAL_IO, FX_Z63_JOURNAL_CLOSE,
    FX_Z63_JOURNAL_NEXT_OFF, FX_Z63_JOURNAL_NEXT_ON, FX_Z63_JOURNAL_SAVE_ERROR,
};
enum {
    FX_Z63_SETTINGS_IDLE = 1u, FX_Z63_SETTINGS_TOGGLE, FX_Z63_SETTINGS_RESET,
    FX_Z63_SETTINGS_NEXT_ON, FX_Z63_SETTINGS_NEXT_OFF,
    FX_Z63_SETTINGS_BUSY = 8u, FX_Z63_SETTINGS_STOP = 16u, FX_Z63_SETTINGS_STARTING = 32u,
};
#define FX_Z63_PRO_RES_RETIRE_SLOTS 4u
typedef struct {
    _Atomic uint32_t state;              /* 0 free, 1 writing, 2 ready */
    _Atomic uintptr_t owner;
    _Atomic uint64_t token;
} FxZ63ProresRetire;

typedef struct {
    z63_extension_desc_t desc;
    uint32_t in_use;
    uint32_t visible;
    uint32_t dense_text_id;
    uint32_t setup_bound;
    uint32_t event_count;
    uint32_t last_event;
    uint32_t last_value;
} FxZ63NativeExtRow;

typedef struct {
    uint8_t *data;
    uint32_t size;
    uint32_t pos;
    uint32_t used;
} FxZ63AssetFile;

/* Startup stage of one plugin as recorded in state->plugin_results. */
enum { FX_Z63_PLUGIN_CREATE_FAILED = 1u, FX_Z63_PLUGIN_ISOLATED, FX_Z63_PLUGIN_ENTERED };
/* Which step of fx_z63_worker_start failed, for stage CREATE_FAILED. */
typedef struct {
    char name[FX_MODULE_ID_BYTES];
    _Atomic uint32_t stage; /* FX_Z63_PLUGIN_*; written last, read-only elsewhere */
    uint32_t result;     /* FxResult of the failing step, FX_OK when entered */
    uint32_t phase;      /* FX_Z63_WORKER_* when the wait finished */
    uint32_t elapsed_ms; /* start_workers begin to entered/isolated */
    FxZ63PluginFail fail; /* CREATE_FAILED only; zero otherwise */
} FxZ63PluginResult;

typedef union {
    _Alignas(8) uint8_t legacy[82544];
    FxZ63PixelShiftService service;
} FxZ63PixelShiftSlot;
_Static_assert(sizeof(FxZ63PixelShiftSlot) == 82544u,
               "preserve the pre-split FxZ63PortState layout");

typedef struct {
    uint64_t reserved[8];
} FxZ63WavShutterSlot;

typedef struct {
    uint32_t reserved[11];
} FxZ63AfOverlayStateSlot;

typedef struct FxZ63PortState {
    /* The startup journal owns this boot's flag. Settings use a fresh card snapshot. */
    FxStartup startup;
    _Atomic uint32_t journal_status,settings;
    _Atomic uintptr_t menu;
    _Atomic uint32_t catalog_lock,worker_count,cleanup_claimed;
    _Atomic uint32_t nvm_guard_latched;
    _Atomic uint32_t raw_quality_lock;
    FxZ63ModuleWorker **workers;
    _Atomic uint32_t video_lock;
    uint32_t video_revision, video_observed;
    _Atomic uint32_t color_lock;
    FxZ63RecordSession record;
    FxZ63Nraw nraw;
    FxZ63Item51 item51;
    FxZ63PhotoEnhance photo_enhance;
    FxZ63MovieTrace movie_trace;
    FxZ63GyroSidecar gyro;
    FxZ63PcRing precapture;
    FxZ63WavShutterSlot wav_shutter;
    FxZ63AiModels ai;
    struct FxZ63AfOverlayMenu *af_overlay_menu;
    FxZ63AfOverlayStateSlot af_overlay_state;
    uint32_t af_overlay_reason;
    uint32_t af_overlay_focus_mode;
    uint32_t af_overlay_af_area;
    uint32_t af_overlay_subject;
    /* Keep the pre-split FxZ63PixelShift span (82544 B) and reuse its start
     * for the thin privileged cursor. Group, mask, policy and menu live in
     * the WLM; this union leaves every FxZ63PortState offset and total size
     * unchanged until Z1 can remove the legacy span. */
    FxZ63PixelShiftSlot pixel_shift;
    FxZ63PhotoTools photo;
    FxZ63H265Quality h265;
    _Atomic uint32_t assets_lock;
    struct {
        uint32_t init;
        z63_assets_backend_t backend;
    } assets_backend;
    FxZ63AssetFile assets_file[4];
    uint32_t assets_diag_mutex_held;
    /* Port-owned writable diagnostic page. The former fixed W2 address
     * 0x416f8000 is read-only under the stock C2.01 tables and faults on
     * write (data abort, permission fault). */
    uint32_t assets_heartbeat[4];
    uint32_t assets_last_detail;
    uint32_t assets_log_reserved;
    uint64_t assets_log_cave_read;
    uint64_t assets_log_cave_write;
    uint32_t prores_grade, prores_saved_type, prores_saved_tone;
    uint32_t prores_captured, prores_restore;
    uintptr_t prores_owner;
    uint64_t prores_token;
    uint32_t prores_pending;
    /* Lock-free mirrors for contexts that cannot take video_lock. */
    _Atomic uint32_t prores_deferred;
    FxZ63ProresRetire prores_retire[FX_Z63_PRO_RES_RETIRE_SLOTS];
    uint32_t prores_nctg_installed, prores_writer_ready, prores_writer_active;
    _Atomic uint32_t r3d_state;
    _Atomic uint32_t maintenance_ticks;
    _Atomic uint32_t activation_pending;
    _Atomic uint32_t font_active;
    z63_fenestra_adapter_t fenestra_adapter;
    int (*fenestra_allowed_fn)(const z63_fenestra_adapter_t *, const char *);
    _Atomic uint32_t fenestra_gate_enforced;
    _Atomic uint32_t fenestra_booted;
    _Atomic uint32_t fenestra_master_on;
    uint64_t fenestra_armed_mask;
    _Atomic uint32_t lut_config_restored;
    FxZ63NativeExtRow ext_rows[Z63_GATE_MAX_FEATURES];
    _Atomic uint32_t ptp_ready;
    _Atomic uint32_t ptp_route; /* FX_Z63_PTP_ROUTE_*: last 0x95Ex lookup owner. */
    FxPtp ptp;
    FxZ63DebugState debug;
    FxZ63SafeFormat safe_format;
    _Atomic uint32_t debug_lock;
    uintptr_t debug_owner;
    uint64_t debug_token;
    /* Fn3: cave-adjacent state read by the switch-report filter at EL1. */
    uint32_t fn3_report[2];
    _Atomic uint32_t fn3_state;
    uint32_t fn3_applied;
    /* Fn3 assignment persistence. Card I/O is admitted only after APP_READY. */
    _Atomic uint32_t fn3_cfg_lock;
    uint32_t fn3_cfg_enabled;
    uint32_t fn3_cfg_valid_mask;
    uint32_t fn3_cfg_values[3];
    uint32_t fn3_cfg_save_rc;
    uint32_t fn3_cfg_save_count;
    uint32_t fn3_cfg_ready;
    uint32_t fn3_cfg_restoring;
    /* Keep appended fields at the tail so earlier state offsets stay stable. */
    _Atomic uint32_t r3d_written;
    _Atomic uint32_t r3d_saved_type;
    _Atomic uint32_t r3d_saved_valid;
    _Atomic uint32_t app_ready;
    _Atomic uint32_t r3d_pending;
    _Atomic uint32_t r3d_last_result;
    /* Runtime media state is separate from the boot mount latch. Keep these
     * fields at the end so existing V4 state offsets remain unchanged. */
    _Atomic uint32_t media_removed, media_epoch, card_io_rejected, media_first_error;
    _Atomic uint32_t media_error_observed;
    /* Boot was not blocked by a left-over/damaged B_<TAG>.FLG (no-guard builds). */
    _Atomic uint32_t stale_flag;
    /* Per-plugin startup outcome, published by the activation wait. Read-only
     * through fx_z63_plugin_result_count/get; the card file is written by the
     * shutdown path, not here. Keep appended fields at the tail. */
    FxZ63PluginResult *plugin_results;
    _Atomic uint32_t plugin_result_count;
    /* Appended after the V4 state tail: generic hook publication slots. */
    _Atomic uint32_t menu_ext_generation[Z63_GATE_MAX_FEATURES];
    /* Appended after the V4 state tail: plugin-published hook policy. */
    FxZ63H265Hook h265_hook;
    FxZ63DesqHook desq_hook;
    /* Appended after the V4 state tail: WLM-published N-RAW hook policy. */
    FxZ63NrawHook nraw_hook;
    /* Appended after the N-RAW slot: WLM-published ProRes hook policy. */
    FxZ63ProResHook prores_hook;
    /* z63.menu v2 self-declared rows. Appended last; earlier offsets stay stable. */
    FxZ63Menu2State menu2;
    /* Pre-reserved menu state (allocated before plugin workers start) and
     * install diagnostics dumped to DIAG.TXT. Appended last. */
    void *menu_reserved;
    _Atomic uint32_t menu_install_reason;
    _Atomic uint32_t menu_install_subfail;
    /* Boot files (LOADTIME/BOOTREC/DIAG/pending GATE upgrade) are written by
     * the settings worker, not by the Sysc APP_READY dispatch: on the camera
     * a file write issued from that dispatch context returns 0 bytes, while
     * the worker's writes (GATE.CFG) land. Bit 1 timing+bootdiag, 2 boot
     * record, 4 diag dump, 8 deferred FXGT upgrade save. */
    _Atomic uint32_t boot_files_pending;
    _Atomic uint32_t boot_files_retry;
    uint32_t boot_worker_ms[16];
    uint32_t boot_worker_count;
    uint32_t boot_app_ready_ms;
    /* Last boot-record attempt, one rc per step: remove, open, write, close;
     * write bytes follow. Debug readback only. */
    volatile uint32_t bootrec_rc[5];
    /* Appended: WLM-published record-session policy, then the debug card I/O
     * serializer (card_fs, fs_write temp). debug_card_lock is never taken
     * together with debug_lock, so card I/O never holds debug_lock. */
    FxZ63RecordHook record_hook;
    _Atomic uint32_t debug_card_lock;
    /* Appended last: last-activity trail for post-mortem of a random freeze.
     * Memory only; never written to the card outside the existing DIAG dump. */
    _Atomic uint32_t last_act_code;
    _Atomic uint32_t last_act_tick;
    /* Appended last: what host_state_load actually read from GATE.CFG
     * (low 32 bits of enabled_mask, and the load result) so DIAG can tell
     * "the card never had the bit" from "the Port dropped it later". */
    _Atomic uint32_t gate_en_mask_seen;
    _Atomic uint32_t gate_load_rc;
    /* Menu install retries from the settings worker after APP_READY; resets
     * with the state so each boot gets a full budget. Port-internal only. */
    _Atomic uint32_t menu_retry_ticks;
    /* Appended last: WLM-published Open Gate format policy (keeps earlier offsets). */
    FxZ63OpenGateHook opengate_hook;
} FxZ63PortState;

/* last_act_code values (0 = none recorded yet). */
enum {
    FX_Z63_ACT_APP_READY = 1u,
    FX_Z63_ACT_MENU = 2u,
    FX_Z63_ACT_REC_START = 3u,
    FX_Z63_ACT_REC_STOP = 4u,
    FX_Z63_ACT_SHUTDOWN = 5u,
    FX_Z63_ACT_FONT_RETRY = 6u
};

static inline void fx_z63_note_activity(FxZ63PortState *state, uint32_t code)
{
    if (!state) return;
    atomic_store_explicit(&state->last_act_code, code, memory_order_relaxed);
    atomic_store_explicit(&state->last_act_tick,
                          atomic_load_explicit(&state->maintenance_ticks, memory_order_relaxed),
                          memory_order_relaxed);
}

/* menu_install_reason codes (0 = installed OK). */
enum {
    FX_Z63_MENU_OK = 0u,
    FX_Z63_MENU_ERR_STATE = 1u,
    FX_Z63_MENU_ERR_SETUP_PAGE = 2u,
    FX_Z63_MENU_ERR_SETUP_DESC = 3u,
    FX_Z63_MENU_ERR_DONOR_ROW = 4u,
    FX_Z63_MENU_ERR_FONTS = 5u,
    FX_Z63_MENU_ERR_ALLOC = 6u,
    FX_Z63_MENU_ERR_MAIN_BUILD = 7u,
    FX_Z63_MENU_ERR_CATEGORY_BUILD = 8u,
    FX_Z63_MENU_ERR_TEXT_BANK = 9u,
    FX_Z63_MENU_ERR_PUBLISH_MENU = 10u,
    FX_Z63_MENU_ERR_PUBLISH_FONTS = 11u,
    FX_Z63_MENU_ERR_PUBLISH_DESC = 12u,
};
/* menu_install_subfail bits: optional submenus skipped without hiding main menu. */
enum {
    FX_Z63_MENU_SUB_VIDEO   = 1u << 0,
    FX_Z63_MENU_SUB_MONITOR = 1u << 1,
    FX_Z63_MENU_SUB_BL      = 1u << 2,
    FX_Z63_MENU_SUB_LUT     = 1u << 3,
    FX_Z63_MENU_SUB_WAV     = 1u << 4,
    FX_Z63_MENU_SUB_PHOTO   = 1u << 5,
    FX_Z63_MENU_SUB_FRAME   = 1u << 6,
};

FxZ63PortState *fx_z63_port_state(void);
uint32_t fx_z63_plugin_result_count(const FxZ63PortState *);
int fx_z63_plugin_result_get(const FxZ63PortState *, uint32_t index, FxZ63PluginResult *out);
/* Read-only stack high-water bytes for the worker at index; 0 when none. */
int fx_z63_plugin_stack_water(const FxZ63PortState *, uint32_t index, uint32_t *native_used, uint32_t *user_used);
int fx_z63_port_admits_modules(void);
int fx_z63_port_can_start_workers(void);
int fx_z63_data_service_guard_active(void);
int fx_z63_port_media_removed(void);
void fx_z63_port_media_latch(FxZ63PortState *, uint32_t);
void fx_z63_port_media_reinsert(FxZ63PortState *);
void fx_z63_port_card_io_rejected(void);
void fx_z63_port_merge_early_media(FxZ63PortState *);
FxResult fx_z63_card_port_attach(void);
uint64_t fx_z63_card_port_dispatch(void *, uint32_t);
void fx_z63_port_run_app_ready_once(FxZ63PortState *state, uint32_t src);
void fx_z63_port_request_late_app_ready(uint32_t src);
uint32_t fx_z63_port_take_late_app_ready(void);
uint32_t fx_z63_port_app_ready_src(void);
/* Idempotent menu install; retries safely from the settings worker. */
void fx_z63_port_menu_try_install(FxZ63PortState *state);
/* Sysc event ids observed through the Port dispatch, as a 128-bit mask
 * (out[4]) plus the total event count. Diagnostics only. */
void fx_z63_port_sysc_seen(uint32_t out[4]);
uint32_t fx_z63_port_sysc_event_count(void);
void fx_z63_menu_reserve(FxZ63PortState *);
void fx_z63_menu_install(FxZ63PortState *);
FxResult fx_z63_startup_inspect(FxZ63PortState *);
FxResult fx_z63_startup_arm(FxZ63PortState *);
FxResult fx_z63_startup_clean_shutdown(FxZ63PortState *);
/* 1 when this boot found a left-over or unreadable B_<TAG>.FLG on the card. */
int fx_z63_startup_unclean(void);
/* Best-effort per-plugin boot record to FENESTRA\BOOTREC.TXT; APP_READY only. */
FxResult fx_z63_boot_record_write(FxZ63PortState *);
void fx_z63_startup_settings_start(FxZ63PortState *);
FxResult fx_z63_startup_settings_request(FxZ63PortState *, uint32_t);
/* Settings-worker tick: late APP_READY, gyro, deferred boot files, ProRes, R3D retry, trace. */
void fx_z63_startup_maintenance(FxZ63PortState *);
/* 1 when no settings-worker maintenance card operation is in progress. */
int fx_z63_startup_maintenance_idle(void);
typedef struct {
    uint32_t window_rc;
    uint32_t catalog_rc;
    uint32_t arm_rc;
    uint32_t start_rc;
    uint32_t entered_count;
    uint32_t failed_count;
    uint32_t timed_out;
    /* 1 once fx_z63_startup_activate returned on any path (plugins started,
     * none to start, safe mode or journal off). The Port-judged APP_READY
     * waits on this so it never fires while activation is running. */
    uint32_t finished;
    /* 1 once every started worker (including background workers) finished. */
    uint32_t bg_done;
} FxZ63StartupDiag;
void fx_z63_startup_diag(FxZ63StartupDiag *out);
void fx_z63_startup_activate(FxZ63PortState *);
void fx_z63_startup_poll_workers(FxZ63PortState *);
void fx_z63_startup_poll_deferred(FxZ63PortState *);
uint32_t fx_z63_port_ready_mask(FxZ63PortState *);
uint32_t fx_z63_stock_menu_ready_mask(void);
void fx_z63_startup_stop(FxZ63PortState *);
/* state->workers has this many places; the free ones are for plugins loaded later. */
uint32_t fx_z63_startup_worker_capacity(void);
/* Rewrites one plugin's line in the boot record (hot_load.c). */
void fx_z63_startup_record(FxZ63PortState *, uint32_t index, const char *name, uint32_t stage, FxResult result,
                           uint32_t phase, uint64_t began, const FxZ63PluginFail *fail);
int fx_z63_assets_font_boot(FxZ63PortState *);
int fx_z63_assets_font_restore(FxZ63PortState *);
z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *);
int fx_z63_assets_log_rollback(FxZ63PortState *);
int fx_z63_assets_models_rollback(FxZ63PortState *);
void fx_z63_menu_sync_setup(FxZ63PortState *);
void fx_z63_menu_sync_projection(FxZ63PortState *);
int fx_z63_menu_ext_register(void *ctx, const z63_extension_desc_t *desc, void **out_handle);
int fx_z63_menu_ext_show(void *ctx, void *handle, int visible);
int fx_z63_menu_ext_unregister(void *ctx, void *handle);
int fx_z63_menu_ext_event(void *ctx, void *handle, uint32_t event, uint32_t value);
int fx_z63_menu_snapshot(FxZ63DebugMenu *);

#endif
