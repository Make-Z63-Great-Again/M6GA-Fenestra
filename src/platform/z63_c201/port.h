#ifndef FENESTRA_Z63_PORT_H
#define FENESTRA_Z63_PORT_H

#include "fenestra_startup.h"
#include "module_worker.h"
#include "record_session.h"
#include "nraw.h"
#include "h265_quality.h"
#include "item51.h"
#include "photo_enhance.h"
#include "movie_trace.h"
#include "gyro_sidecar.h"
#include "raw_precapture.h"
#include "wav_shutter.h"
#include "ai_models.h"
#include "af_codec_gate_core.h"
#include "pixel_shift.h"
#include "photo_tools.h"
#include "photo_waveform.h"
#include "safe_format.h"
#include "z63_assets.h"
#include "../../../adapters/fenestra/z63_fenestra_adapter.h"
#include "fenestra_ptp.h"
#include "z63_debug_bridge.h"
#include <stdatomic.h>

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
typedef struct {
    uint32_t attributes,reserved;
    uintptr_t context,entry;
    uint32_t priority,reserved2;
    uint64_t stack_bytes;
    uintptr_t stack;
    uint32_t processor,affinity;
} FxZ63NativeTask;
_Static_assert(sizeof(FxZ63NativeTask)==56u && offsetof(FxZ63NativeTask,entry)==16u &&
    offsetof(FxZ63NativeTask,stack_bytes)==32u && offsetof(FxZ63NativeTask,affinity)==52u,"C2.01 task record");
int32_t fx_z63_native_task_create(const FxZ63NativeTask *);
int32_t fx_z63_native_task_resume(int32_t);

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

struct FxResident;
typedef struct FxZ63PortState {
    /* The startup journal owns this boot's flag. Settings use a fresh card snapshot. */
    FxStartup startup;
    _Atomic uint32_t journal_status,settings;
    _Atomic uintptr_t menu;
    _Atomic uint32_t catalog_lock,worker_count,cleanup_claimed;
    _Atomic uint32_t nvm_guard_latched;
    _Atomic uint32_t app_ready;
    _Atomic uint32_t app_ready_claimed;
    _Atomic uint32_t raw_quality_lock;
    FxZ63ModuleWorker **workers;
    struct FxResident **residents;
    _Atomic uint32_t resident_count;
    _Atomic uint32_t resident_error;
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
    FxZ63WavShutter wav_shutter;
    FxZ63AiModels ai;
    struct FxZ63AfOverlayMenu *af_overlay_menu;
    afcg_state af_overlay_state;
    afcg_reason af_overlay_reason;
    uint32_t af_overlay_focus_mode;
    uint32_t af_overlay_af_area;
    uint32_t af_overlay_subject;
    FxZ63PixelShift pixel_shift;
    FxZ63PhotoTools photo;
#ifdef FX_Z63_H265_QUALITY
    FxZ63H265Quality h265;
#endif
    _Atomic uint32_t assets_lock;
    struct {
        uint32_t init;
        z63_assets_backend_t backend;
    } assets_backend;
    FxZ63AssetFile assets_file[4];
    z63_assets_result_t assets_result;
    uint32_t assets_selftest;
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
    /* 0: no saved gate config yet, 1: loaded, 2: corrupt/unreadable. */
    _Atomic uint32_t fenestra_config_loaded;
    _Atomic uint32_t fenestra_master_on;
    _Atomic uint32_t lut_config_restored;
    uint64_t fenestra_armed_mask;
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
    _Atomic uint32_t r3d_pending;
    _Atomic uint32_t r3d_last_result;
    /* Runtime media state is separate from the boot mount latch. Keep these
     * fields at the end so existing V4 state offsets remain unchanged. */
    _Atomic uint32_t media_removed, media_epoch, card_io_rejected, media_first_error;
    _Atomic uint32_t media_error_observed;
    /* Immutable after attach. Feature codes, not persistent catalog indices. */
    uint64_t installed_wlm;
    uint64_t started_wlm;
    uint64_t disabled_wlm; /* Installed but switched off in saved gate policy. */
    uint64_t skipped_wlm;
    uint32_t launch_error;
    FxModuleInventory boot_inventory;
    uint32_t base_only, watch_only;
    _Atomic uint64_t hif_ptrs, hif_sizes;
    uint32_t no_hif;
    uint32_t scan_step, scan_mode, scan_rows, scan_headers, scan_files, scan_valid;
    uint32_t scan_rc, scan_count, scan_io, scan_size, font_read_bytes;
    uint32_t deferred_boot;
    /* Appended at tail so existing PortState offsets remain unchanged. */
    FxZ63PhotoWaveform waveform;
} FxZ63PortState;
#if defined(FX_Z63_EMBEDDED) && (!defined(FX_Z63_MENU_PASS) || FX_Z63_MENU_PASS == 8)
FxZ63PortState *fx_z63_cached_menu_owner(void);
#else
#define fx_z63_cached_menu_owner fx_z63_port_state
#endif


static inline uint64_t z63_wlm_bit(uint32_t code) {
    return code && code <= 64u ? UINT64_C(1) << (code - 1u) : 0u;
}

FxZ63PortState *fx_z63_port_state(void);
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
void fx_z63_power_stop(FxZ63PortState *);
void fx_z63_power_detach(FxZ63PortState *);
void fx_z63_trace_attach(FxZ63PortState *);
void fx_z63_menu_detach(FxZ63PortState *);
void fx_z63_startup_finish(FxZ63PortState *);
void *fx_z63_menu_reserve(void);
void fx_z63_menu_install(FxZ63PortState *);
FxResult fx_z63_startup_inspect(FxZ63PortState *);
FxResult fx_z63_startup_arm(FxZ63PortState *);
FxResult fx_z63_startup_clean_shutdown(FxZ63PortState *);
void fx_z63_startup_settings_start(FxZ63PortState *);
FxResult fx_z63_startup_settings_request(FxZ63PortState *, uint32_t);
int fx_z63_safe_mode_requested(void);
void fx_z63_startup_activate(FxZ63PortState *);
FxResult fx_z63_startup_after_app_ready(FxZ63PortState *);
FxResult fx_z63_startup_run_pending(FxZ63PortState *);
void fx_z63_startup_maintenance(FxZ63PortState *);
void fx_z63_startup_stop(FxZ63PortState *);
void fx_z63_residents_tick(FxZ63PortState *);
/* Port-owned, XN data-page protection for native resident images. */
FxResult fx_z63_resident_protect_data(uintptr_t base, uint32_t bytes, uint32_t writable);
int fx_z63_assets_font_boot(FxZ63PortState *);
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
