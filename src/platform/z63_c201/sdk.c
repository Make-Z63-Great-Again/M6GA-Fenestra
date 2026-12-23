#include "sdk.h"
#include "fenestra_weak.h"
#include "port.h"
#include "module_services/services.h"
#include "port_ui_theme.h"
#include "port_highlight_metering.h"
#include "port_power_status.h"
#include "video_controls.h"
#include "record_session.h"
#include "gyro_bridge.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_memory.h"
#include "fenestra_resources.h"
#include "fenestra_z63_raw_quality.h"
#include "photo_color.h"
#include "nraw.h"
#ifdef FX_Z63_H265_QUALITY
#include "sdk_services/z63_h265_quality.h"
#endif
#include "resources.h"
#include "sdk_services/z63_r3d_ne.h"

FX_WEAK_DECL(FxResult, z63_svc_r3d_ne_resource, (uint32_t, FxPlatformOwner *, uint64_t,
                                        uint64_t *, const FxServiceRequest *,
                                        FxServiceReply *));
#include "prores.h"
#include "fenestra_z63_sdk.h"
#include "sdk_services/z63_log_curve.h"
#include "sdk_services/z63_view_assist.h"
#include "sdk_services/z63_card_config.h"
#include "sdk_services/z63_menu.h"
#include "sdk_services/z63_gate.h"
#include "sdk_services/z63_menu_declare.h"
#include "sdk_services/z63_tone.h"
#include "sdk_services/z63_file.h"
#include "sdk_services/z63_nlog_nr.h"
#include "sdk_services/z63_raw_precapture.h"
#include "sdk_services/z63_pixel_shift.h"
#include "sdk_services/z63_photo_tools.h"
#include "sdk_services/z63_photo_enhance.h"
#include "sdk_services/z63_opengate.h"
#include "sdk_services/z63_wav_shutter.h"
#include "sdk_services/z63_callbacks.h"
#include "sdk_services/z63_fn3.h"
#include "sdk_services/z63_desqueeze.h"
#include "module_services/display_scene.h"
#include "sdk_services/z63_ai.h"
#include "sdk_services/z63_af_overlay.h"
#include "sdk_services/z63_font.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

#ifdef FX_Z63_EMBEDDED
extern z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *);
#else
FX_WEAK_DECL(z63_assets_backend_t *, fx_z63_assets_backend, (FxZ63PortState *));
#endif
FX_WEAK_DECL(const z63_extension_desc_t *, z63_feature_catalog, (size_t *));
FX_WEAK_DECL(int, fx_card_port_card_mounted, (void));
FX_WEAK_DECL(FxResult, z63_svc_font_call, (FxZ63PortState *, const FxServiceRequest *,
                                  FxServiceReply *));
FX_WEAK_DECL(int, z63_svc_log_curve_detect, (const z63_mem_io_t *));
FX_WEAK_DECL(int, z63_svc_log_curve_apply, (const z63_mem_io_t *, uint32_t));
FX_WEAK_DECL(int, z63_svc_log_curve_apply_custom, (const z63_mem_io_t *, uint32_t,
                                          const uint16_t[229]));
FX_WEAK_DECL(int, z63_svc_log_curve_restore, (const z63_mem_io_t *, uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_video_color_resource, (uint32_t, FxPlatformOwner *,
    uint64_t, const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(FxResult, z63_svc_photo_log_resource, (uint32_t, FxPlatformOwner *,
    uint64_t, const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(FxResult, z63_svc_log_display_resource, (uint32_t, FxPlatformOwner *,
    uint64_t, const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(FxResult, z63_svc_card_config_resource, (uint32_t, FxPlatformOwner *,
    uint64_t, const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(FxResult, z63_svc_video_tone_resource, (uint32_t, FxPlatformOwner *,
    uint64_t, const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(void, z63_svc_video_color_disable, (void));
FX_WEAK_DECL(uint64_t, z63_svc_view_assist_table, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(void, z63_svc_view_assist_sync, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(void, z63_svc_view_assist_restore, (void));
FX_WEAK_DECL(void, z63_svc_view_assist_invalidate, (void));
FX_WEAK_DECL(void, fx_z63_menu_ext_owner_set, (uint32_t slot, uint32_t owner));
FX_WEAK_DECL(void, fx_z63_menu_ext_release_owner, (FxZ63PortState *, uint32_t owner));
FX_WEAK_DECL(int, z63_svc_menu_register, (void *, const z63_extension_desc_t *, void **));
FX_WEAK_DECL(int, z63_svc_menu_show, (void *, void *, int));
FX_WEAK_DECL(int, z63_svc_menu_unregister, (void *, void *));
FX_WEAK_DECL(int, z63_svc_menu_dispatch, (void *, void *, uint32_t, uint32_t));
FX_WEAK_DECL(int, z63_svc_gate_get, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(int, z63_svc_gate_set, (FxZ63PortState *, uint32_t, int));
FX_WEAK_DECL(int, z63_svc_gate_persist, (FxZ63PortState *));
FX_WEAK_DECL(int, z63_svc_gate_restore_factory, (FxZ63PortState *));
FX_WEAK_DECL(int, z63_svc_gate_take_event, (uint32_t *, uint32_t *, uint32_t *, uint32_t *));
FX_WEAK_DECL(FxResult, z63_svc_nlog_nr_configure, (FxZ63PortState *,
                                          const FxZ63NlogNrPlan *));
FX_WEAK_DECL(FxResult, z63_svc_nlog_nr_take_request, (FxZ63PortState *, uint32_t *));
FX_WEAK_DECL(FxResult, z63_svc_nlog_nr_clear, (FxZ63PortState *));
FX_WEAK_DECL(FxResult, z63_svc_raw_precapture_status, (FxZ63PortState *,
                                              FxZ63RawPrecaptureStatus *));
FX_WEAK_DECL(FxResult, z63_svc_pixel_shift_call, (FxZ63PortState *,
                                         const FxServiceRequest *,
                                         FxServiceReply *));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_status, (FxZ63PortState *,
                                            FxZ63PhotoToolsStatus *));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_write_area, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_write_tone, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_restore, (FxZ63PortState *));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_report, (FxZ63PortState *,
                                           const FxZ63PhotoToolsReport *));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_routeb_config, (FxZ63PortState *,
                                                  const FxZ63PhotoToolsRouteB *));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_xmp_chunk, (FxZ63PortState *,
                                              const FxZ63PhotoToolsXmpChunk *,
                                              uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_photo_tools_xmp_commit, (FxZ63PortState *,
                                               const FxZ63PhotoToolsXmpChunk *));
FX_WEAK_DECL(FxResult, z63_svc_photo_enhance_status, (FxZ63PortState *,
                                              FxZ63PhotoEnhanceStatus *));
FX_WEAK_DECL(FxResult, z63_svc_photo_enhance_write_smoothing, (FxZ63PortState *, uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_photo_enhance_report, (FxZ63PortState *,
                                              const FxZ63PhotoEnhanceReport *));
FX_WEAK_DECL(FxResult, z63_svc_photo_enhance_clear, (FxZ63PortState *));
FX_WEAK_DECL(FxResult, z63_svc_photo_enhance_config_read, (FxZ63PortState *,
                                                   uint8_t *, uint32_t *));
FX_WEAK_DECL(FxResult, z63_svc_photo_enhance_config_write, (FxZ63PortState *,
                                                    const uint8_t *, uint32_t));
/* Menu event return path; the real implementation lives in module_worker.c. */
FX_WEAK_DECL(int, fx_z63_worker_bind_menu, (uint32_t owner, uint32_t feature_id));
FX_WEAK_DECL(int, z63_svc_opengate_file_allowed, (FxZ63PortState *, uint32_t, uint32_t,
                                          uint32_t));
FX_WEAK_DECL(uint64_t, z63_svc_opengate_prores_row_bps, (FxZ63PortState *, uint32_t, uint32_t,
                                                uint64_t));
FX_WEAK_DECL(uint32_t, z63_svc_opengate_record_height, (FxZ63PortState *, uint32_t,
                                               uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_opengate_select, (FxZ63PortState *, uint32_t, uint32_t,
                                        uint32_t));
FX_WEAK_DECL(FxResult, z63_svc_opengate_clear, (FxZ63PortState *));
FX_WEAK_DECL(FxResult, z63_svc_opengate_status, (FxZ63PortState *, uint32_t,
                                        FxZ63OpenGateStatus *));
extern FxResult fx_z63_opengate_resource(uint32_t, FxPlatformOwner *, uint64_t,
                                         uint64_t *, const FxServiceRequest *,
                                         FxServiceReply *);
extern uint32_t fx_z63_opengate_policy_revision(FxZ63PortState *);
FX_WEAK_DECL(FxResult, z63_svc_dehaze_preimage_check, (void));
FX_WEAK_DECL(int, z63_svc_dehaze_setting_preimage_ok, (void));
FX_WEAK_DECL(uint32_t, z63_svc_dehaze_setting_get, (void));
FX_WEAK_DECL(void, z63_svc_dehaze_setting_write, (uint32_t,uint32_t *,uint32_t *));
FX_WEAK_DECL(void, z63_svc_dehaze_attach, (void));
FX_WEAK_DECL(void, z63_svc_dehaze_detach, (void));
FX_WEAK_DECL(void, z63_svc_dehaze_report, (const FxZ63DehazeReport *));
FX_WEAK_DECL(uint32_t, z63_svc_dehaze_take_toggle, (void));
FX_WEAK_DECL(FxResult, z63_svc_raw_precapture_snapshot, (
    FxZ63PortState *, FxZ63RawPrecaptureInputs *));
FX_WEAK_DECL(FxResult, z63_svc_raw_precapture_configure, (
    FxZ63PortState *, const FxZ63RawPrecapturePlan *));
FX_WEAK_DECL(FxResult, z63_svc_raw_precapture_clear, (
    FxZ63PortState *));
FX_WEAK_DECL(FxResult, fx_z63_blacklevel_resource, (uint32_t, FxPlatformOwner *, uint64_t,
                                           uint64_t *, const FxServiceRequest *,
                                           FxServiceReply *));
FX_WEAK_DECL(void, fx_z63_blacklevel_clear_policy, (void));
FX_WEAK_DECL(FxResult, fx_z63_audio_filter_resource, (uint32_t, FxPlatformOwner *, uint64_t,
             uint64_t *, const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(FxResult, z63_svc_wav_call, (FxZ63PortState *, FxPlatformOwner *,
    const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(void, z63_svc_wav_detach, (FxZ63PortState *));
FX_WEAK_DECL(FxResult, fx_z63_movie_trace_resource, (uint32_t, FxPlatformOwner *, uint64_t,
                                            uint64_t *, const FxServiceRequest *,
                                            FxServiceReply *));
FX_WEAK_DECL(void, fx_z63_movie_trace_clear_policy, (void));
FX_WEAK_DECL(FxResult, z63_svc_af_call, (FxZ63PortState *, FxPlatformOwner *,
    const FxServiceRequest *, FxServiceReply *));
FX_WEAK_DECL(void, z63_svc_af_detach, (FxZ63PortState *));
FX_WEAK_DECL(FxResult, fx_z63_gyro_resource, (void *, uint32_t, const FxNamedBinding *,
                                     FxPlatformOwner *, uint64_t, uint64_t *,
                                     const FxServiceRequest *, FxServiceReply *));

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
#if defined(__aarch64__)
extern int fx_z63_port_media_removed(void);
#else
/* Keep standalone host fixtures linkable. The Port's AArch64 implementation
 * in activation.c is the only runtime implementation. */
FX_WEAK_DEF(int, fx_z63_port_media_removed, (void)) { return 0; }
FX_WEAK_DEF(void, fx_z63_port_media_latch, (FxZ63PortState *state, uint32_t error))
{ (void)state; (void)error; }
FX_WEAK_DEF(void, fx_z63_port_media_reinsert, (FxZ63PortState *state)) { (void)state; }
FX_WEAK_DEF(void, fx_z63_port_merge_early_media, (FxZ63PortState *state)) { (void)state; }
#endif
static int runtime_media_removed(void) {
    return fx_z63_port_media_removed();
}
extern uint32_t fx_z63_raw_setting_get(uint32_t key);
extern uint32_t fx_z63_raw_index_get(void);
extern void fx_z63_raw_index_set(uint32_t index);

/* Host fixtures supply this check and the three native calls as separate substitutes. */
int fx_z63_raw_preimage(int write);
#if defined(__aarch64__)
int fx_z63_raw_preimage(int write) {
    const volatile uint32_t *get = (const volatile uint32_t *)(uintptr_t)fx_z63_raw_setting_get;
    const volatile uint32_t *index = (const volatile uint32_t *)(uintptr_t)fx_z63_raw_index_get;
    if (*get != 0x14337cfbu || *index != 0xa9be57feu) return 0;
    if (!write) return 1;
    const volatile uint32_t *set = (const volatile uint32_t *)(uintptr_t)fx_z63_raw_index_set;
    const volatile uint32_t *keys = (const volatile uint32_t *)(uintptr_t)UINT64_C(0xa02848d0c);
    return *set == 0xd10103ffu && set[0x138u / 4u] == 0x97fc0d7fu &&
        get[6] == 0x14337cffu && get[7] == 0x14337e90u &&
        keys[0] == 0x06000503u && keys[1] == 0x06000502u && keys[2] == 0x06000504u;
}
#endif

static FxResult raw_status(FxZ63RawQuality *state) {
    if (!fx_z63_raw_preimage(0)) return FX_INTEGRITY;
    state->index = fx_z63_raw_index_get();
    state->quality_type = fx_z63_raw_setting_get(0x06000502u);
    state->release_mode = fx_z63_raw_setting_get(0x2026u);
    if (state->index > FX_Z63_RAW_QUALITY_MAX_INDEX) return FX_INTEGRITY;
    uint32_t type = state->index < 6u ? 0u : state->index == 6u ? 1u : 3u;
    if (state->quality_type != type) return FX_BUSY;
    /* The ordinary stock menu confirmation (0x404FC478 item 2/0x57 ->
     * 0x404FC4CC -> 0x404FC5B8) does not read 0x2100/0x208C; those operands
     * belong to the HSFC predicate 0x403BDD94 (release 3..6). Keep the
     * high-speed modes read-only and gate writes on the ordinary release plus
     * the validated preimage only. */
    state->writable = state->release_mode <= 2u && fx_z63_raw_preimage(1);
    return FX_OK;
}

static FxResult raw_quality(const FxServiceRequest *q, FxServiceReply *a) {
    if (!q || !a || q->arg[3]) return FX_ARGUMENT;
    FxZ63RawQualitySet change = {0};
    const int set = q->arg[2] == FX_Z63_RAW_QUALITY_SET;
    if (set) {
        if (q->bytes != sizeof(change)) return FX_ARGUMENT;
        memcpy(&change, q->data, sizeof(change));
        if (change.index > FX_Z63_RAW_QUALITY_MAX_INDEX || change.expected_index > FX_Z63_RAW_QUALITY_MAX_INDEX)
            return FX_ARGUMENT;
    } else if (q->arg[2] != FX_Z63_RAW_QUALITY_GET || q->bytes) return FX_ARGUMENT;

    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !fx_z63_port_admits_modules()) return FX_INTERRUPTED;
    uint32_t idle = 0u;
    if (!atomic_compare_exchange_strong_explicit(&port->raw_quality_lock, &idle, 1u,
                                                 memory_order_acquire, memory_order_relaxed)) return FX_BUSY;
    FxZ63RawQuality state;
    FxResult result = raw_status(&state);
    if (result == FX_OK && set) {
        if (!state.writable) result = FX_CAPABILITY;
        else if (state.index != change.expected_index) result = FX_STALE;
        else if (state.index != change.index) {
            if (!fx_z63_port_admits_modules()) result = FX_INTERRUPTED;
            else {
                fx_z63_raw_index_set(change.index);
                result = raw_status(&state);
                if (result == FX_OK && state.index != change.index) result = FX_IO;
            }
        }
    }
    if (result == FX_OK) {
        memcpy(a->data, &state, sizeof(state));
        a->bytes = sizeof(state);
    }
    atomic_store_explicit(&port->raw_quality_lock, 0u, memory_order_release);
    return result;
}

static const char photo_color_name[] = FX_Z63_PHOTO_COLOR;

static void *allocate(uint32_t bytes, uint32_t pool) {
    return pool ? 0 : fx_card_boot_allocate(0, bytes);
}

static void release(void *p) { fx_card_boot_release(0, p); }

static int32_t open_read(const char *path, uint32_t flags, uint32_t attributes) {
    if (flags || attributes) return -1;
    return fx_card_boot_open(0, path, FX_TEXT_READ);
}

static uint32_t read_file(int32_t fd, void *data, uint32_t bytes, uint32_t *actual) {
    return fx_card_boot_read_native(0, fd, data, bytes, actual);
}

static uint32_t close_file(int32_t fd) { return fx_card_boot_close(0, fd); }

FX_WEAK_DECL(uint32_t, fx_z63_directory_open, (const char *, int32_t *));
FX_WEAK_DECL(uint32_t, fx_z63_directory_next, (int32_t, void *));
FX_WEAK_DECL(uint32_t, fx_z63_directory_close, (int32_t));

static uint32_t dir_open(const char *path, int32_t *directory) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_directory_open)
        ? fx_z63_directory_open(path, directory) : UINT32_C(0x80000001);
}

static uint32_t dir_next(int32_t directory, void *entry) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_directory_next)
        ? fx_z63_directory_next(directory, entry) : UINT32_C(0x80000001);
}

static uint32_t dir_close(int32_t directory) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_directory_close)
        ? fx_z63_directory_close(directory) : UINT32_C(0x80000001);
}

static FxResult card_files(void *context, uint32_t op, const FxNamedBinding *binding, FxPlatformOwner *owner,
                           uint64_t token, uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    if (op != FX_RESOURCE_CALL)
        return fx_native_resource(context, op, binding, owner, token, cookie, q, a);
    if (!q || !a) return FX_ARGUMENT;
    if (q->arg[3] && q->arg[2] != FX_FILE_DIRECTORY_NEXT &&
        q->arg[2] != FX_FILE_DIRECTORY_CLOSE)
        return FX_ARGUMENT;
    switch (q->arg[2]) {
        case FX_FILE_OPEN: {
            if (q->bytes != sizeof(FxFileRequest)) return FX_ARGUMENT;
            FxFileRequest request;
            memcpy(&request, q->data, sizeof(request));
            if (request.mode != FX_FILE_READ_ONLY) return FX_CAPABILITY;
            /* Relative names resolve below A:\FENESTRA in the shared provider. */
            if ((request.name[0] == 'B' || request.name[0] == 'b') && request.name[1] == ':') return FX_CAPABILITY;
            break;
        }
        case FX_FILE_READ:
            break;
        case FX_FILE_READ_MODULE:
            /* Bulk read into this module's validated writable range only;
             * native_files.inc enforces handle, mode, and module range. */
            if (q->arg[3] || q->bytes != sizeof(FxFileModuleRequest)) return FX_ARGUMENT;
            break;
        case FX_FILE_CLOSE:
            /* Boot abort keeps the stock close path available to release a
             * live handle. Physical media removal fails closed and never
             * re-enters the card service. */
            if (runtime_media_removed()) return FX_INTERRUPTED;
            return fx_native_resource(context, op, binding, owner, token, cookie, q, a);
        case FX_FILE_DIRECTORY_OPEN:
            if (q->arg[3] || q->bytes > FX_FILE_PATH_BYTES) return FX_ARGUMENT;
            break;
        case FX_FILE_DIRECTORY_NEXT:
        case FX_FILE_DIRECTORY_CLOSE:
            if (q->bytes) return FX_ARGUMENT;
            break;
        case FX_FILE_QUERY: {
            if (fx_card_port_boot_aborted() || runtime_media_removed()) return FX_INTERRUPTED;
            if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
            FxResult result = fx_native_resource(context, op, binding, owner, token, cookie, q, a);
            if (result != FX_OK) return result;
            if (a->bytes != sizeof(FxFileInfo)) return FX_INTEGRITY;
            FxFileInfo info;
            memcpy(&info, a->data, sizeof(info));
            info.operations &= (1u << FX_FILE_OPEN) | (1u << FX_FILE_READ) |
                (1u << FX_FILE_READ_MODULE) |
                (1u << FX_FILE_CLOSE) | (1u << FX_FILE_QUERY) |
                (1u << FX_FILE_DIRECTORY_OPEN) |
                (1u << FX_FILE_DIRECTORY_NEXT) |
                (1u << FX_FILE_DIRECTORY_CLOSE);
            memcpy(a->data, &info, sizeof(info));
            return FX_OK;
        }
        default:
            return FX_CAPABILITY;
    }
    /* Recheck immediately before every card.files call so a media event
     * cannot race the validation above into the native file service. */
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (runtime_media_removed()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    return fx_native_resource(context, op, binding, owner, token, cookie, q, a);
}

enum { CARD_FILES = 1u, RAW_QUALITY = 3u, VIDEO = 4u, PHOTO_COLOR = 5u,
       RECORD_SESSION = 6u, NRAW_TIER = 7u, ASSETS = 8u, H265_QUALITY = 9u,
       DEBUG_BRIDGE = 10u, DISPLAY_SCENE = 11u, AI_MODEL = 12u,
       PREVIEW_FRAME = 13u, MOTION_GYRO = 14u, R3D_NE = 15u,
       SENSOR_WINDOW = 16u, VIDEO_COLOR = 17u, Z63_TONE = 18u, Z63_FILE = 19u,
       Z63_LOG_CURVE = 20u, Z63_VIEW_ASSIST = 21u, Z63_MENU = 22u,
       Z63_GATE = 23u, Z63_PRO_RES = 24u,
       Z63_NLOG_NR = 26u, Z63_RAW_PRECAPTURE = 27u, Z63_PIXEL_SHIFT = 28u,
       Z63_PHOTO_TOOLS = 29u, Z63_PHOTO_ENHANCE = 30u, Z63_OPENGATE = 31u,
       Z63_DEHAZE = 32u, BLACKLEVEL = 33u, Z63_WAV_SHUTTER = 34u,
       Z63_CALLBACKS = 35u, Z63_FN3 = 36u, MOVIE_TRACE = 37u,
       Z63_AF_OVERLAY = 38u, Z63_FONT = 39u, VIDEO_COLOR_V2 = 40u,
       VIDEO_PHOTO_LOG = 41u, VIDEO_LOG_DISPLAY = 42u,
       Z63_CARD_CONFIG = 43u, Z63_VIDEO_TONE = 44u, DEBUG_CONTROL = 45u,
       AUDIO_CAPTURE_FILTER = 46u, VIDEO_DESQUEEZE = 47u };

static int z63_other_file_lease(const FxPlatformOwner *owner, uint64_t token) {
    if (!owner)
        return 0;
    for (uint32_t i = 0u; i < owner->bindings.lease_capacity; ++i) {
        const FxBindingLease *lease = fx_binding_store_lease_at(&owner->bindings, i);
        if (!lease || lease->token == token || lease->attached != 1u)
            continue;
        const FxNamedBinding *active = fx_platform_binding(owner, lease->index);
        if (active && (active->address == CARD_FILES ||
                       active->address == Z63_FILE))
            return 1;
    }
    return 0;
}

/* z63.file: read-only FENESTRA subset shared by enabled extensions. */
static FxResult z63_file_resource(void *context, uint32_t op, const FxNamedBinding *binding,
                                  FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                  const FxServiceRequest *q, FxServiceReply *a) {
    if (!binding || !owner)
        return FX_ARGUMENT;
    const FxNamedBinding *card_binding = fx_platform_find(owner, "card.files");
    if (!card_binding)
        return FX_CAPABILITY;
    if (op == FX_RESOURCE_DETACH) {
        if (z63_other_file_lease(owner, token))
            return FX_OK;
        return card_files(context, op, card_binding, owner, token, cookie, q, a);
    }
    if (op == FX_RESOURCE_PANIC)
        return card_files(context, op, card_binding, owner, token, cookie, q, a);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_INTERRUPTED;
    if (op == FX_RESOURCE_ATTACH)
        return fx_z63_port_admits_modules()
            ? card_files(context, op, card_binding, owner, token, cookie, q, a)
            : FX_INTERRUPTED;
    if (op != FX_RESOURCE_CALL)
        return FX_CAPABILITY;
    if (!q || !a)
        return FX_ARGUMENT;
    if (q->arg[2] == FX_FILE_OPEN) {
        if (q->bytes != sizeof(FxFileRequest))
            return FX_ARGUMENT;
        FxFileRequest request;
        memcpy(&request, q->data, sizeof(request));
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_file_path_allowed) ||
            !z63_svc_file_path_allowed(request.name, sizeof(request.name)))
            return FX_CAPABILITY;
    }
    if (q->arg[2] == FX_FILE_DIRECTORY_OPEN) {
        if (q->arg[3] || q->bytes == 0u || q->bytes > 64u)
            return FX_ARGUMENT;
        char name[65] = {0};
        memcpy(name, q->data, q->bytes);
        if (name[q->bytes] != '\0' || !FX_WEAK_HOOK_PRESENT(z63_svc_file_path_allowed) ||
            !z63_svc_file_path_allowed(name, sizeof(name)))
            return FX_CAPABILITY;
    }
    return card_files(context, op, card_binding, owner, token, cookie, q, a);
}

static int z63_service_live(FxZ63PortState *port, FxPlatformOwner *owner) {
    return port && owner &&
        atomic_load_explicit(&owner->phase, memory_order_acquire) == FX_OWNER_RUNNING &&
        fx_z63_port_admits_modules();
}

/* While the Port stops, plugins get no service. The one exception is a sidecar
 * file already begun: it may be closed and given its name, or removed. Nothing
 * is opened or written then, and nothing happens once the card is gone. */
static int gyro_file_can_finish(FxPlatformOwner *owner, const FxServiceRequest *q) {
    return owner && q &&
        atomic_load_explicit(&owner->phase, memory_order_acquire) == FX_OWNER_RUNNING &&
        fx_z63_data_service_guard_active() &&
        FX_WEAK_HOOK_PRESENT(fx_card_port_card_mounted) && fx_card_port_card_mounted() &&
        (q->arg[2] == FX_Z63_GYRO_FILE_CLOSE || q->arg[2] == FX_Z63_GYRO_FILE_REMOVE ||
         q->arg[2] == FX_Z63_GYRO_FILE_RENAME);
}

static FxResult z63_gate_result(int rc) {
    switch (rc) {
        case Z63_GATE_OK: return FX_OK;
        case Z63_GATE_ERR_INVALID: return FX_ARGUMENT;
        case Z63_GATE_ERR_FULL: return FX_BUDGET;
        case Z63_GATE_ERR_NOT_FOUND:
        case Z63_GATE_ERR_MENU:
        case Z63_GATE_ERR_GATED: return FX_CAPABILITY;
        case Z63_GATE_ERR_STORE:
        case Z63_GATE_ERR_ARM:
        case Z63_GATE_ERR_ROLLBACK: return FX_IO;
        case Z63_GATE_ERR_DUPLICATE:
        case Z63_GATE_ERR_STATE: return FX_STATE;
        default: return FX_STATE;
    }
}

static const z63_extension_desc_t *z63_feature_desc(uint32_t id_code) {
    if (!id_code || !FX_WEAK_HOOK_PRESENT(z63_feature_catalog))
        return 0;
    size_t count = 0u;
    const z63_extension_desc_t *entries = z63_feature_catalog(&count);
    if (!entries)
        return 0;
    for (size_t i = 0u; i < count; ++i) {
        if (entries[i].id_code == id_code)
            return &entries[i];
    }
    return 0;
}

static FxResult z63_log_curve_result(int rc) {
    if (rc == 0) return FX_OK;
    if (rc == -1) return FX_INTEGRITY;
    if (rc == -2) return FX_CAPABILITY;
    if (rc == -3) return FX_IO;
    if (rc == -4) return FX_STATE;
    return rc > 0 ? FX_OK : FX_IO;
}

static FxResult z63_log_curve_call(FxZ63PortState *port, const FxServiceRequest *q,
                                   FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
#ifdef FX_Z63_EMBEDDED
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
#else
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_assets_backend))
        return FX_CAPABILITY;
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
#endif
    if (!backend)
        return FX_STATE;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_LOG_CURVE_DETECT) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_log_curve_detect))
            return FX_CAPABILITY;
        int result = z63_svc_log_curve_detect(&backend->log);
        if (result < 0)
            return z63_log_curve_result(result);
        a->value[0] = (uint64_t)(uint32_t)result;
        return FX_OK;
    }
    if (op == FX_Z63_LOG_CURVE_APPLY || op == FX_Z63_LOG_CURVE_RESTORE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63LogCurveRequest))
            return FX_ARGUMENT;
        FxZ63LogCurveRequest request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved || request.type > FX_Z63_LOG_CURVE_LOG3G10)
            return FX_ARGUMENT;
        int result;
        if (op == FX_Z63_LOG_CURVE_APPLY) {
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_log_curve_apply))
                return FX_CAPABILITY;
            result = z63_svc_log_curve_apply(&backend->log, request.type);
        } else {
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_log_curve_restore))
                return FX_CAPABILITY;
            result = z63_svc_log_curve_restore(&backend->log, request.type);
        }
        return z63_log_curve_result(result);
    }
    if (op == FX_Z63_LOG_CURVE_APPLY_CUSTOM) {
        if (q->bytes != (uint32_t)sizeof(FxZ63LogCurveCustom))
            return FX_ARGUMENT;
        FxZ63LogCurveCustom request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved || request.type > FX_Z63_LOG_CURVE_LOG3G10)
            return FX_ARGUMENT;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_log_curve_apply_custom))
            return FX_CAPABILITY;
        return z63_log_curve_result(
            z63_svc_log_curve_apply_custom(&backend->log, request.type, request.curve));
    }
    return FX_ARGUMENT;
}

static FxResult z63_view_assist_call(FxZ63PortState *port, const FxServiceRequest *q,
                                     FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_VIEW_ASSIST_QUERY) {
        if (q->bytes != (uint32_t)sizeof(FxZ63ViewAssistQuery))
            return FX_ARGUMENT;
        FxZ63ViewAssistQuery request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved || request.table > FX_Z63_VIEW_ASSIST_TABLE_CURVE_B)
            return FX_ARGUMENT;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_view_assist_table))
            return FX_CAPABILITY;
        uint64_t table = z63_svc_view_assist_table(port, request.table);
        a->value[0] = table ? 1u : 0u;
        return FX_OK;
    }
    if (op == FX_Z63_VIEW_ASSIST_SYNC) {
        if (q->bytes != (uint32_t)sizeof(FxZ63ViewAssistSync))
            return FX_ARGUMENT;
        FxZ63ViewAssistSync request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved || request.log_type > FX_Z63_LOG_CURVE_LOG3G10)
            return FX_ARGUMENT;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_view_assist_sync))
            return FX_CAPABILITY;
        z63_svc_view_assist_sync(port, request.log_type);
        return FX_OK;
    }
    if (op == FX_Z63_VIEW_ASSIST_RESTORE || op == FX_Z63_VIEW_ASSIST_INVALIDATE) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (op == FX_Z63_VIEW_ASSIST_RESTORE) {
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_view_assist_restore))
                return FX_CAPABILITY;
            z63_svc_view_assist_restore();
        } else {
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_view_assist_invalidate))
                return FX_CAPABILITY;
            z63_svc_view_assist_invalidate();
        }
        return FX_OK;
    }
    return FX_ARGUMENT;
}

static int text_equal(const char *a, const char *b);
static int gate_allows(const char *id);

static int z63_menu_slot(FxZ63PortState *port, uint32_t handle) {
    if (!port || !handle || handle > (uint32_t)Z63_GATE_MAX_FEATURES)
        return -1;
    uint32_t index = handle - 1u;
    return port->ext_rows[index].in_use ? (int)index : -1;
}

/* z63.menu v2 sub-operations (self-declared rows). v1 keeps its own op
 * numbers and its catalog-only behaviour. */
static FxResult z63_menu2_call(FxZ63PortState *port, FxPlatformOwner *owner,
                               uint64_t token, uint32_t op,
                               const FxServiceRequest *q, FxServiceReply *a) {
    if (op == FX_Z63_MENU2_REGISTER) {
        if (q->bytes != (uint32_t)sizeof(FxZ63Menu2Row) || !owner)
            return FX_ARGUMENT;
        FxZ63Menu2Row row;
        memcpy(&row, q->data, sizeof(row));
        uint32_t handle = 0u;
        FxResult result = z63_menu2_register(port, &row, owner, token, &handle);
        a->value[0] = handle;
        return result;
    }
    if (op == FX_Z63_MENU2_UPDATE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63Menu2Update))
            return FX_ARGUMENT;
        FxZ63Menu2Update change;
        memcpy(&change, q->data, sizeof(change));
        return z63_menu2_update(port, change.handle, &change);
    }
    if (op == FX_Z63_MENU2_UNREGISTER) {
        if (q->bytes != 8u)
            return FX_ARGUMENT;
        uint32_t handle = 0u;
        memcpy(&handle, q->data, sizeof(handle));
        return z63_menu2_unregister(port, handle);
    }
    if (op == FX_Z63_MENU2_PLACE_INFO) {
        if (q->bytes)
            return FX_ARGUMENT;
        a->value[0] = z63_menu2_place_mask();
        return FX_OK;
    }
    if (op == FX_Z63_MENU2_EVENT) {
        if (q->bytes != 8u)
            return FX_ARGUMENT;
        uint32_t handle = 0u;
        memcpy(&handle, q->data, sizeof(handle));
        FxZ63Menu2Event event;
        memset(&event, 0, sizeof(event));
        FxResult result = z63_menu2_next_event(port, handle, &event);
        if (result != FX_OK)
            return result;
        memcpy(a->data, &event, sizeof(event));
        a->bytes = (uint32_t)sizeof(event);
        return FX_OK;
    }
    if (op == FX_Z63_MENU2_LIST_SET) {
        if (q->bytes != (uint32_t)sizeof(FxZ63Menu2ListChunk))
            return FX_ARGUMENT;
        FxZ63Menu2ListChunk chunk;
        memcpy(&chunk, q->data, sizeof(chunk));
        return z63_menu2_list_set(port, chunk.handle, &chunk);
    }
    if (op == FX_Z63_MENU2_LIST_CLEAR) {
        if (q->bytes != 8u)
            return FX_ARGUMENT;
        uint32_t handle = 0u;
        memcpy(&handle, q->data, sizeof(handle));
        return z63_menu2_list_clear(port, handle);
    }
    return FX_ARGUMENT;
}

static FxResult z63_menu_call(FxZ63PortState *port, FxPlatformOwner *owner,
                              uint64_t token, const FxServiceRequest *q,
                              FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op >= FX_Z63_MENU2_VERSION * 256u)
        return z63_menu2_call(port, owner, token, op - FX_Z63_MENU2_VERSION * 256u, q, a);
    if (op == FX_Z63_MENU_REGISTER) {
        if (q->bytes != (uint32_t)sizeof(FxZ63MenuRegister))
            return FX_ARGUMENT;
        FxZ63MenuRegister request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        const z63_extension_desc_t *desc = z63_feature_desc(request.id_code);
        if (!desc)
            return FX_ARGUMENT;
        for (uint32_t i = 0u; i < (uint32_t)Z63_GATE_MAX_FEATURES; ++i) {
            if (port->ext_rows[i].in_use &&
                port->ext_rows[i].desc.id_code == request.id_code) {
                /* Reuse the gate-owned catalog row for desqueeze so the WLM
                 * can publish packed rows to desqueeze_hook.c without
                 * colliding with the row bound by z63_extension_gate. */
                if (request.id_code == 23u &&
                    port->ext_rows[i].desc.control_id != 0x4d32u) {
                    if (owner && FX_WEAK_HOOK_PRESENT(fx_z63_worker_bind_menu))
                        (void)fx_z63_worker_bind_menu(owner->owner, request.id_code);
                    a->value[0] = (uint64_t)(i + 1u);
                    return FX_OK;
                }
                return FX_STATE;
            }
        }
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_menu_register))
            return FX_CAPABILITY;
        void *handle = 0;
        int result = z63_svc_menu_register(port, desc, &handle);
        if (result != Z63_GATE_OK)
            return z63_gate_result(result);
        int slot = -1;
        for (uint32_t i = 0u; i < (uint32_t)Z63_GATE_MAX_FEATURES; ++i) {
            if (handle == &port->ext_rows[i]) {
                slot = (int)i;
                break;
            }
        }
        if (slot < 0 || !port->ext_rows[(uint32_t)slot].in_use)
            return FX_INTEGRITY;
        /* Route later Port menu callbacks for this feature back to the
         * registering EL0 worker as FX_EVENT_ACTION. */
        if (owner && FX_WEAK_HOOK_PRESENT(fx_z63_worker_bind_menu))
            (void)fx_z63_worker_bind_menu(owner->owner, request.id_code);
        if (owner && FX_WEAK_HOOK_PRESENT(fx_z63_menu_ext_owner_set))
            fx_z63_menu_ext_owner_set((uint32_t)slot, owner->owner);
        a->value[0] = (uint64_t)((uint32_t)slot + 1u);
        return FX_OK;
    }
    if (op == FX_Z63_MENU_SHOW) {
        if (q->bytes != (uint32_t)sizeof(FxZ63MenuShow))
            return FX_ARGUMENT;
        FxZ63MenuShow request;
        memcpy(&request, q->data, sizeof(request));
        if (request.visible > 1u)
            return FX_ARGUMENT;
        int slot = z63_menu_slot(port, request.handle);
        if (slot < 0 || !FX_WEAK_HOOK_PRESENT(z63_svc_menu_show))
            return slot < 0 ? FX_STALE : FX_CAPABILITY;
        return z63_gate_result(
            z63_svc_menu_show(port, &port->ext_rows[(uint32_t)slot], (int)request.visible));
    }
    if (op == FX_Z63_MENU_UNREGISTER) {
        if (q->bytes != (uint32_t)sizeof(FxZ63MenuHandle))
            return FX_ARGUMENT;
        FxZ63MenuHandle request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        int slot = z63_menu_slot(port, request.handle);
        if (slot < 0 || !FX_WEAK_HOOK_PRESENT(z63_svc_menu_unregister))
            return slot < 0 ? FX_STALE : FX_CAPABILITY;
        if (port->ext_rows[(uint32_t)slot].desc.id_code == 23u &&
            port->ext_rows[(uint32_t)slot].desc.control_id != 0x4d32u &&
            gate_allows("desqueeze")) {
            if (FX_WEAK_HOOK_PRESENT(z63_svc_menu_dispatch))
                (void)z63_svc_menu_dispatch(
                    port, &port->ext_rows[(uint32_t)slot], 0u, 0u);
            return FX_OK;
        }
        return z63_gate_result(
            z63_svc_menu_unregister(port, &port->ext_rows[(uint32_t)slot]));
    }
    if (op == FX_Z63_MENU_DISPATCH) {
        if (q->bytes != (uint32_t)sizeof(FxZ63MenuDispatch))
            return FX_ARGUMENT;
        FxZ63MenuDispatch request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        int slot = z63_menu_slot(port, request.handle);
        if (slot < 0 || !FX_WEAK_HOOK_PRESENT(z63_svc_menu_dispatch))
            return slot < 0 ? FX_STALE : FX_CAPABILITY;
        return z63_gate_result(z63_svc_menu_dispatch(
            port, &port->ext_rows[(uint32_t)slot], request.event, request.value));
    }
    return FX_ARGUMENT;
}

static FxResult z63_gate_call(FxZ63PortState *port, const FxServiceRequest *q,
                              FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_GATE_LOOKUP) {
        /* Resolve a feature id string to the numeric code GET/SET accept. */
        if (q->bytes != FX_Z63_MENU2_ID_BYTES)
            return FX_ARGUMENT;
        const char *id = (const char *)q->data;
        uint32_t id_code = 0u;
        uint32_t length = 0u;
        while (length < FX_Z63_MENU2_ID_BYTES && id[length])
            ++length;
        if (!length || length >= FX_Z63_MENU2_ID_BYTES)
            return FX_ARGUMENT;
        /* Catalog features keep answering their own code; v2 rows get one
         * above the catalog. */
        const z63_extension_desc_t *desc = z63_feature_desc(0u);
        for (uint32_t code = 1u; code <= Z63_FEATURE_CATALOG_COUNT && !id_code; ++code) {
            desc = z63_feature_desc(code);
            if (!desc || !text_equal(desc->id, id))
                continue;
            /* No code, no row: a module left on the card must not show a
             * switch for a feature the Port cannot carry out. */
            if (desc->flags & Z63_EXT_FLAG_HIDDEN)
                return FX_CAPABILITY;
            id_code = code;
        }
        if (!id_code && !z63_menu2_gate_lookup(port, id, &id_code))
            return FX_ARGUMENT;
        a->value[0] = id_code;
        return FX_OK;
    }
    if (op == FX_Z63_GATE_GET || op == FX_Z63_GATE_SET) {
        if (q->bytes != (uint32_t)sizeof(FxZ63GateRequest))
            return FX_ARGUMENT;
        FxZ63GateRequest request;
        memcpy(&request, q->data, sizeof(request));
        /* Codes above the catalog address a v2 self-declared row: its value
         * lives in the Port row, not in GATE.CFG. */
        if (request.id_code >= Z63_MENU2_GATE_BASE && request.id_code <= Z63_MENU2_GATE_MAX) {
            FxZ63Menu2Slot *slot = 0;
            for (uint32_t i = 0u; i < Z63_MENU2_ROWS && !slot; ++i)
                if (port->menu2.slots[i].in_use && port->menu2.slots[i].gate_code == request.id_code)
                    slot = &port->menu2.slots[i];
            if (!slot)
                return FX_STALE;
            if (op == FX_Z63_GATE_GET) {
                a->value[0] = slot->value ? 1u : 0u;
                return FX_OK;
            }
            if (request.value > 1u)
                return FX_ARGUMENT;
            if (slot->control != FX_Z63_MENU2_CONTROL_TOGGLE)
                return FX_ARGUMENT;
            FxZ63Menu2Update change;
            memset(&change, 0, sizeof(change));
            change.handle = slot->text_slot + 1u;
            change.value = request.value;
            change.visible = slot->visible;
            change.enabled = slot->enabled;
            return z63_menu2_update(port, change.handle, &change);
        }
        if (!z63_feature_desc(request.id_code))
            return FX_ARGUMENT;
        if (op == FX_Z63_GATE_GET) {
            if (request.value || !FX_WEAK_HOOK_PRESENT(z63_svc_gate_get))
                return request.value ? FX_ARGUMENT : FX_CAPABILITY;
            int result = z63_svc_gate_get(port, request.id_code);
            if (result < 0)
                return z63_gate_result(result);
            a->value[0] = result ? 1u : 0u;
            return FX_OK;
        }
        if (request.value > 1u || !FX_WEAK_HOOK_PRESENT(z63_svc_gate_set))
            return request.value > 1u ? FX_ARGUMENT : FX_CAPABILITY;
        return z63_gate_result(
            z63_svc_gate_set(port, request.id_code, (int)request.value));
    }
    if (op == FX_Z63_GATE_PERSIST || op == FX_Z63_GATE_RESTORE_FACTORY) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (op == FX_Z63_GATE_PERSIST) {
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_gate_persist))
                return FX_CAPABILITY;
            return z63_gate_result(z63_svc_gate_persist(port));
        }
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_gate_restore_factory))
            return FX_CAPABILITY;
        return z63_gate_result(z63_svc_gate_restore_factory(port));
    }
    if (op == FX_Z63_GATE_EVENT_POLL) {
        if (q->bytes || !FX_WEAK_HOOK_PRESENT(z63_svc_gate_take_event))
            return q->bytes ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63GateEvent event;
        if (!z63_svc_gate_take_event(&event.sequence, &event.kind,
                                     &event.key, &event.value))
            return FX_EMPTY;
        memcpy(a->data, &event, sizeof(event));
        a->bytes = (uint32_t)sizeof(event);
        return FX_OK;
    }
    return FX_ARGUMENT;
}

static FxResult z63_dehaze_call(const FxServiceRequest *q,FxServiceReply *a)
{
    if(!q || !a || q->arg[3] || q->arg[2]>UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op=(uint32_t)q->arg[2];
    a->bytes=0u;
    if(op==FX_Z63_DEHAZE_PREIMAGE) {
        if(q->bytes)return FX_ARGUMENT;
        if(!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_preimage_check))return FX_CAPABILITY;
        FxResult result=z63_svc_dehaze_preimage_check();
        if(result!=FX_OK)return result;
        a->value[0]=1u;
        return FX_OK;
    }
    if(op==FX_Z63_DEHAZE_SETTING_PREIMAGE) {
        if(q->bytes)return FX_ARGUMENT;
        if(!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_setting_preimage_ok))return FX_CAPABILITY;
        a->value[0]=z63_svc_dehaze_setting_preimage_ok()?1u:0u;
        return FX_OK;
    }
    if(op==FX_Z63_DEHAZE_GET) {
        if(q->bytes)return FX_ARGUMENT;
        if(!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_setting_get))return FX_CAPABILITY;
        a->value[0]=z63_svc_dehaze_setting_get();
        return FX_OK;
    }
    if(op==FX_Z63_DEHAZE_WRITE) {
        if(q->bytes!=sizeof(FxZ63DehazeWrite))return FX_ARGUMENT;
        if(!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_setting_write))return FX_CAPABILITY;
        FxZ63DehazeWrite request;
        memcpy(&request,q->data,sizeof(request));
        if(request.reserved)return FX_ARGUMENT;
        uint32_t set_result=0u,readback=0u;
        z63_svc_dehaze_setting_write(request.value,&set_result,&readback);
        a->value[0]=set_result;
        a->value[1]=readback;
        return FX_OK;
    }
    if(op==FX_Z63_DEHAZE_TAKE_TOGGLE) {
        if(q->bytes)return FX_ARGUMENT;
        if(!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_take_toggle))return FX_CAPABILITY;
        a->value[0]=z63_svc_dehaze_take_toggle()?1u:0u;
        return FX_OK;
    }
    if(op==FX_Z63_DEHAZE_REPORT) {
        if(q->bytes!=sizeof(FxZ63DehazeReport))return FX_ARGUMENT;
        if(!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_report))return FX_CAPABILITY;
        FxZ63DehazeReport report;
        memcpy(&report,q->data,sizeof(report));
        if(report.reserved || report.active>1u ||
           report.strength>=FX_Z63_DEHAZE_STRENGTH_COUNT ||
           report.preimage_checked>1u || report.preimage_ok>1u)
            return FX_ARGUMENT;
        z63_svc_dehaze_report(&report);
        return FX_OK;
    }
    return FX_ARGUMENT;
}


static FxResult z63_nlog_nr_call(FxZ63PortState *port, const FxServiceRequest *q,
                                 FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_NLOG_NR_CONFIGURE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63NlogNrPlan))
            return FX_ARGUMENT;
        FxZ63NlogNrPlan plan;
        memcpy(&plan, q->data, sizeof(plan));
        return FX_WEAK_HOOK_PRESENT(z63_svc_nlog_nr_configure)
            ? z63_svc_nlog_nr_configure(port, &plan) : FX_CAPABILITY;
    }
    if (op == FX_Z63_NLOG_NR_TAKE_REQUEST) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_nlog_nr_take_request))
            return FX_CAPABILITY;
        uint32_t level = 0u;
        FxResult result = z63_svc_nlog_nr_take_request(port, &level);
        if (result == FX_OK)
            a->value[0] = level;
        return result;
    }
    return FX_ARGUMENT;
}

static FxResult z63_raw_precapture_call(FxZ63PortState *port,
                                        const FxServiceRequest *q,
                                        FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    const uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_RAW_PRECAPTURE_STATUS) {
        if (q->bytes || !FX_WEAK_HOOK_PRESENT(z63_svc_raw_precapture_status))
            return q->bytes ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63RawPrecaptureStatus status;
        FxResult result = z63_svc_raw_precapture_status(port, &status);
        if (result == FX_OK) {
            memcpy(a->data, &status, sizeof(status));
            a->bytes = (uint32_t)sizeof(status);
        }
        return result;
    }
    if (op == FX_Z63_RAW_PRECAPTURE_SNAPSHOT) {
        if (q->bytes || !FX_WEAK_HOOK_PRESENT(z63_svc_raw_precapture_snapshot))
            return q->bytes ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63RawPrecaptureInputs inputs;
        FxResult result = z63_svc_raw_precapture_snapshot(port, &inputs);
        if (result == FX_OK) {
            memcpy(a->data, &inputs, sizeof(inputs));
            a->bytes = (uint32_t)sizeof(inputs);
        }
        return result;
    }
    if (op == FX_Z63_RAW_PRECAPTURE_CONFIGURE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63RawPrecapturePlan))
            return FX_ARGUMENT;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_raw_precapture_configure))
            return FX_CAPABILITY;
        FxZ63RawPrecapturePlan plan;
        memcpy(&plan, q->data, sizeof(plan));
        return z63_svc_raw_precapture_configure(port, &plan);
    }
    return FX_ARGUMENT;
}

static FxResult z63_pixel_shift_call(FxZ63PortState *port,
                                     const FxServiceRequest *q, FxServiceReply *a) {
    return FX_WEAK_HOOK_PRESENT(z63_svc_pixel_shift_call)
        ? z63_svc_pixel_shift_call(port, q, a) : FX_CAPABILITY;
}

static FxResult z63_photo_tools_call(FxZ63PortState *port,
                                     const FxServiceRequest *q, FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_PHOTO_TOOLS_STATUS) {
        if (q->bytes || !FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_status))
            return q->bytes ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63PhotoToolsStatus status;
        FxResult result = z63_svc_photo_tools_status(port, &status);
        if (result == FX_OK) {
            memcpy(a->data, &status, sizeof(status));
            a->bytes = (uint32_t)sizeof(status);
        }
        return result;
    }
    if (op == FX_Z63_PHOTO_TOOLS_WRITE_AREA || op == FX_Z63_PHOTO_TOOLS_WRITE_TONE) {
        if (q->bytes != (uint32_t)sizeof(FxZ63PhotoToolsRequest))
            return FX_ARGUMENT;
        FxZ63PhotoToolsRequest request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        if (op == FX_Z63_PHOTO_TOOLS_WRITE_AREA)
            return FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_write_area)
                ? z63_svc_photo_tools_write_area(port, request.value) : FX_CAPABILITY;
        if (request.value > 1u)
            return FX_ARGUMENT;
        return FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_write_tone)
            ? z63_svc_photo_tools_write_tone(port, request.value) : FX_CAPABILITY;
    }
    if (op == FX_Z63_PHOTO_TOOLS_RESTORE) {
        if (q->bytes)
            return FX_ARGUMENT;
        return FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_restore)
            ? z63_svc_photo_tools_restore(port) : FX_CAPABILITY;
    }
    if (op == FX_Z63_PHOTO_TOOLS_REPORT) {
        if (q->bytes != (uint32_t)sizeof(FxZ63PhotoToolsReport) || !FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_report))
            return q->bytes != (uint32_t)sizeof(FxZ63PhotoToolsReport) ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63PhotoToolsReport report;
        memcpy(&report, q->data, sizeof(report));
        return z63_svc_photo_tools_report(port, &report);
    }
    if (op == FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG) {
        if (q->bytes != (uint32_t)sizeof(FxZ63PhotoToolsRouteB) || !FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_routeb_config))
            return q->bytes != (uint32_t)sizeof(FxZ63PhotoToolsRouteB) ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63PhotoToolsRouteB config;
        memcpy(&config, q->data, sizeof(config));
        return z63_svc_photo_tools_routeb_config(port, &config);
    }
    if (op == FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP || op == FX_Z63_PHOTO_TOOLS_XMP_COMMIT) {
        const uint32_t header = (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data);
        if (q->bytes < header || q->bytes > (uint32_t)sizeof(FxZ63PhotoToolsXmpChunk))
            return FX_ARGUMENT;
        FxZ63PhotoToolsXmpChunk chunk;
        memset(&chunk, 0, sizeof(chunk));
        memcpy(&chunk, q->data, q->bytes);
        if (op == FX_Z63_PHOTO_TOOLS_XMP_COMMIT) {
            if (q->bytes != header || !FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_xmp_commit))
                return q->bytes != header ? FX_ARGUMENT : FX_CAPABILITY;
            return z63_svc_photo_tools_xmp_commit(port, &chunk);
        }
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_photo_tools_xmp_chunk))
            return FX_CAPABILITY;
        return z63_svc_photo_tools_xmp_chunk(port, &chunk, q->bytes - header);
    }
    return FX_ARGUMENT;
}

static FxResult z63_photo_enhance_call(FxZ63PortState *port,
                                       const FxServiceRequest *q, FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_PHOTO_ENHANCE_STATUS) {
        if (q->bytes || !FX_WEAK_HOOK_PRESENT(z63_svc_photo_enhance_status))
            return q->bytes ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63PhotoEnhanceStatus status;
        FxResult result = z63_svc_photo_enhance_status(port, &status);
        if (result == FX_OK) {
            memcpy(a->data, &status, sizeof(status));
            a->bytes = (uint32_t)sizeof(status);
        }
        return result;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING) {
        if (q->bytes != (uint32_t)sizeof(FxZ63PhotoEnhanceRequest))
            return FX_ARGUMENT;
        FxZ63PhotoEnhanceRequest request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        if (request.level > 1u)
            return FX_ARGUMENT;
        return FX_WEAK_HOOK_PRESENT(z63_svc_photo_enhance_write_smoothing)
            ? z63_svc_photo_enhance_write_smoothing(port, request.level)
            : FX_CAPABILITY;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_REPORT) {
        if (q->bytes != (uint32_t)sizeof(FxZ63PhotoEnhanceReport) ||
            !FX_WEAK_HOOK_PRESENT(z63_svc_photo_enhance_report))
            return q->bytes != (uint32_t)sizeof(FxZ63PhotoEnhanceReport)
                ? FX_ARGUMENT : FX_CAPABILITY;
        FxZ63PhotoEnhanceReport report;
        memcpy(&report, q->data, sizeof(report));
        return z63_svc_photo_enhance_report(port, &report);
    }
    if (op == FX_Z63_PHOTO_ENHANCE_CLEAR) {
        if (q->bytes)
            return FX_ARGUMENT;
        return FX_WEAK_HOOK_PRESENT(z63_svc_photo_enhance_clear)
            ? z63_svc_photo_enhance_clear(port) : FX_CAPABILITY;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_CONFIG_READ) {
        if (q->bytes || !FX_WEAK_HOOK_PRESENT(z63_svc_photo_enhance_config_read))
            return q->bytes ? FX_ARGUMENT : FX_CAPABILITY;
        uint32_t bytes = 0u;
        FxResult result = z63_svc_photo_enhance_config_read(
            port, a->data, &bytes);
        if (result == FX_OK) {
            if (bytes > sizeof(a->data))
                return FX_INTEGRITY;
            a->bytes = bytes;
        }
        return result;
    }
    if (op == FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE) {
        if (q->bytes != FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES ||
            !FX_WEAK_HOOK_PRESENT(z63_svc_photo_enhance_config_write))
            return q->bytes != FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES
                ? FX_ARGUMENT : FX_CAPABILITY;
        return z63_svc_photo_enhance_config_write(
            port, q->data, q->bytes);
    }
    return FX_ARGUMENT;
}

static FxResult z63_opengate_call(FxZ63PortState *port, const FxServiceRequest *q,
                                  FxServiceReply *a) {
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    if (op == FX_Z63_OPENGATE_STATUS || op == FX_Z63_OPENGATE_SELECT ||
        op == FX_Z63_OPENGATE_FILE_ALLOWED) {
        FxZ63OpenGateSelect request;
        if (q->bytes != (uint32_t)sizeof(request))
            return FX_ARGUMENT;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        if (op == FX_Z63_OPENGATE_STATUS) {
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_opengate_status))
                return FX_CAPABILITY;
            FxZ63OpenGateStatus status;
            FxResult result = z63_svc_opengate_status(port, request.file_type, &status);
            if (result == FX_OK) {
                status.revision = fx_z63_opengate_policy_revision(port);
                memcpy(a->data, &status, sizeof(status));
                a->bytes = (uint32_t)sizeof(status);
            }
            return result;
        }
        if (op == FX_Z63_OPENGATE_SELECT && !FX_WEAK_HOOK_PRESENT(z63_svc_opengate_select))
            return FX_CAPABILITY;
        if (op == FX_Z63_OPENGATE_FILE_ALLOWED && !FX_WEAK_HOOK_PRESENT(z63_svc_opengate_file_allowed))
            return FX_CAPABILITY;
        if (op == FX_Z63_OPENGATE_SELECT)
            return z63_svc_opengate_select(port, request.file_type, request.kind, request.rate);
        a->value[0] = (uint64_t)(uint32_t)z63_svc_opengate_file_allowed(
            port, request.file_type, request.kind, request.rate);
        return FX_OK;
    }
    if (op == FX_Z63_OPENGATE_CLEAR) {
        if (q->bytes)
            return FX_ARGUMENT;
        return FX_WEAK_HOOK_PRESENT(z63_svc_opengate_clear) ? z63_svc_opengate_clear(port) : FX_CAPABILITY;
    }
    if (op == FX_Z63_OPENGATE_RECORD_HEIGHT) {
        FxZ63OpenGateHeight request;
        if (q->bytes != (uint32_t)sizeof(request))
            return FX_ARGUMENT;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved || !FX_WEAK_HOOK_PRESENT(z63_svc_opengate_record_height))
            return request.reserved ? FX_ARGUMENT : FX_CAPABILITY;
        a->value[0] = z63_svc_opengate_record_height(port, request.file_type, request.kind);
        return FX_OK;
    }
    if (op == FX_Z63_OPENGATE_PRORES_ROW_BPS) {
        FxZ63OpenGateRowBps request;
        if (q->bytes != (uint32_t)sizeof(request) || !FX_WEAK_HOOK_PRESENT(z63_svc_opengate_prores_row_bps))
            return q->bytes != (uint32_t)sizeof(request) ? FX_ARGUMENT : FX_CAPABILITY;
        memcpy(&request, q->data, sizeof(request));
        const uint64_t stock_bps = (uint64_t)request.bps[0] |
            ((uint64_t)request.bps[1] << 32);
        a->value[0] = z63_svc_opengate_prores_row_bps(
            port, request.file_type, request.kind, stock_bps);
        return FX_OK;
    }
    return FX_ARGUMENT;
}

FX_WEAK_DECL(FxResult, fx_z63_debug_resource, (FxZ63PortState *, uint32_t, FxPlatformOwner *,
                                      uint64_t, uint64_t *, const FxServiceRequest *,
                                      FxServiceReply *));
FX_WEAK_DECL(FxResult, fx_z63_debug_control_resource, (FxZ63PortState *, uint32_t, FxPlatformOwner *,
                                      uint64_t, uint64_t *, const FxServiceRequest *,
                                      FxServiceReply *));

static int gate_allows(const char *id) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return port->fenestra_allowed_fn &&
        port->fenestra_allowed_fn(&port->fenestra_adapter, id);
}

static int any_feature_allowed(void) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return port->fenestra_adapter.gate.master_on &&
        port->fenestra_adapter.gate.armed_mask != 0u;
}

static int fn3_master_allowed(void) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire) != 0u;
}

static FxResult readonly_extension(const char *feature, uint32_t op) {
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
    if (!gate_allows(feature)) return FX_CAPABILITY;
    if (op == FX_RESOURCE_ATTACH)
        return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
    return FX_CAPABILITY;
}

static const struct {
    uint32_t address;
    const char *feature;
} readonly_bindings[] = {
    {PREVIEW_FRAME, "false_color"},
    {SENSOR_WINDOW, "nraw_tier"},
};

static FxResult r3d_resource(uint32_t op, FxPlatformOwner *owner,
                             uint64_t token, uint64_t *cookie,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    if (!FX_WEAK_HOOK_PRESENT(z63_svc_r3d_ne_resource))
        return op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC
            ? FX_OK : FX_CAPABILITY;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
        return z63_svc_r3d_ne_resource(op, owner, token, cookie, q, a);
    if (!gate_allows("r3d_ne")) return FX_CAPABILITY;
    return z63_svc_r3d_ne_resource(op, owner, token, cookie, q, a);
}

static int text_equal(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static int video_binding_allowed(const FxNamedBinding *binding) {
    if (!binding || !binding->name) return 0;
    if (text_equal(binding->name, "camera.video.record_session"))
        return gate_allows("prores_ctrl");
    if (text_equal(binding->name, "camera.video.controls") ||
        text_equal(binding->name, "camera.video.codec_prores"))
        return gate_allows("prores_ctrl");
    return gate_allows("prores_ctrl") || gate_allows("video_color_lut");
}

static const char *video_color_feature(const FxNamedBinding *binding) {
    if (binding && binding->name &&
        text_equal(binding->name, "camera.video.desqueeze"))
        return "desqueeze";
    return "video_color_lut";
}

static int video_tone_allowed(void) {
    return gate_allows("video_color_lut") || gate_allows("prores_ctrl") ||
        gate_allows("nraw_tier");
}

static int video_bind_subop(const FxServiceRequest *q) {
    return q && q->operation == FX_S_PLATFORM &&
        q->arg[0] == FX_BIND_CALL && q->arg[2] <= UINT32_MAX
        ? (int)(uint32_t)q->arg[2] : -1;
}

static int video_tone_gate_allows_call(const FxServiceRequest *q) {
    if (video_tone_allowed())
        return 1;
    int subop = video_bind_subop(q);
    if (subop == (int)FX_Z63_VIDEO_TONE_GET)
        return 1;
    if (subop == (int)FX_Z63_VIDEO_TONE_SET &&
        q->bytes == (uint32_t)sizeof(FxZ63VideoToneRequest)) {
        FxZ63VideoToneRequest r;
        memcpy(&r, q->data, sizeof(r));
        return r.key == FX_Z63_TONE_KEY_VIEW_ASSIST && r.value <= 1u;
    }
    if (subop == (int)FX_Z63_VIDEO_TONE_CAS &&
        q->bytes == (uint32_t)sizeof(FxZ63VideoToneCas)) {
        FxZ63VideoToneCas r;
        memcpy(&r, q->data, sizeof(r));
        return r.key == FX_Z63_TONE_KEY_VIEW_ASSIST && r.value <= 1u &&
               r.reserved == 0u;
    }
    return 0;
}

static int video_gate_allows_resource_call(uint32_t address,
                                           const FxServiceRequest *q) {
    if (gate_allows("video_color_lut"))
        return 1;
    int subop = video_bind_subop(q);
    if (address == VIDEO_COLOR_V2)
        return subop == (int)FX_Z63_VIDEO_COLOR_RESTORE ||
            subop == (int)FX_Z63_VIDEO_COLOR_STATUS ||
            subop == (int)FX_Z63_VIDEO_COLOR_UI_VIEW ||
            subop == (int)FX_Z63_VIDEO_COLOR_UI_POLL ||
            subop == (int)FX_Z63_VIDEO_COLOR_UI_DIAG;
    if (address == VIDEO_PHOTO_LOG)
        return subop == (int)FX_Z63_VIDEO_PHOTO_LOG_CLEAR;
    if (address == VIDEO_LOG_DISPLAY)
        return subop == (int)FX_Z63_VIDEO_LOG_DISPLAY_CLEAR ||
            subop == (int)FX_Z63_VIDEO_LOG_DISPLAY_STATUS;
    return 0;
}

static FxResult resource(void *context, uint32_t op, const FxNamedBinding *binding, FxPlatformOwner *owner,
                         uint64_t token, uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    if (binding->address == Z63_TONE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_tone_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        return z63_svc_tone_resource(q, a);
    }
    if (binding->address == Z63_VIDEO_TONE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        if (!video_tone_gate_allows_call(q))
            return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return FX_WEAK_HOOK_PRESENT(z63_svc_video_tone_resource)
            ? z63_svc_video_tone_resource(op, owner, token, q, a)
            : FX_CAPABILITY;
    }
    /* Direct symbol references keep weak imports weak on PE/COFF; storing
     * them in a local function pointer turns them into hard undefined refs. */
#define VIDEO_COLOR_DISPATCH(ADDR, FN) \
    if (binding->address == (ADDR)) { \
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) { \
            if (!FX_WEAK_HOOK_PRESENT(FN)) return FX_OK; \
            FxResult released = (FN)(op, owner, token, q, a); \
            if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_disable)) \
                z63_svc_video_color_disable(); \
            return released; \
        } \
        if (op == FX_RESOURCE_ATTACH) \
            return fx_z63_port_admits_modules() && FX_WEAK_HOOK_PRESENT(FN) \
                ? (FN)(op, owner, token, q, a) : FX_CAPABILITY; \
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY; \
        if (!video_gate_allows_resource_call((uint32_t)binding->address, q)) \
            return FX_CAPABILITY; \
        FxZ63PortState *port = fx_z63_port_state(); \
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED; \
        return FX_WEAK_HOOK_PRESENT(FN) ? (FN)(op, owner, token, q, a) : FX_CAPABILITY; \
    }
    VIDEO_COLOR_DISPATCH(VIDEO_COLOR_V2, z63_svc_video_color_resource)
    VIDEO_COLOR_DISPATCH(VIDEO_PHOTO_LOG, z63_svc_photo_log_resource)
    VIDEO_COLOR_DISPATCH(VIDEO_LOG_DISPLAY, z63_svc_log_display_resource)
#undef VIDEO_COLOR_DISPATCH
    if (binding->address == Z63_CARD_CONFIG) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() && FX_WEAK_HOOK_PRESENT(z63_svc_card_config_resource)
                ? FX_OK : (fx_z63_port_admits_modules()
                    ? FX_CAPABILITY : FX_INTERRUPTED);
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        /* LUT.CFG belongs to one feature; a module's own record only needs the master switch. */
        FxZ63CardConfigRecord wanted = {0};
        if (q && q->bytes == sizeof(wanted)) memcpy(&wanted, q->data, sizeof(wanted));
        if (wanted.path == FX_Z63_CARD_CONFIG_PATH_PLUGIN ? !fn3_master_allowed()
                                                          : !gate_allows("video_color_lut")) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return FX_WEAK_HOOK_PRESENT(z63_svc_card_config_resource)
            ? z63_svc_card_config_resource(op, owner, token, q, a)
            : FX_CAPABILITY;
    }
    if (binding->address == Z63_FILE) {
        if (op == FX_RESOURCE_CALL && !any_feature_allowed())
            return FX_CAPABILITY;
        return z63_file_resource(context, op, binding, owner, token, cookie, q, a);
    }
    if (binding->address == Z63_LOG_CURVE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (!gate_allows("item51.log_type")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_log_curve_call(port, q, a);
    }
    if (binding->address == Z63_VIEW_ASSIST) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (!gate_allows("item51.view_assist")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_view_assist_call(port, q, a);
    }
    if (binding->address == Z63_MENU) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            z63_menu2_release_owner(fx_z63_port_state(), owner);
            if (FX_WEAK_HOOK_PRESENT(fx_z63_menu_ext_release_owner))
                fx_z63_menu_ext_release_owner(fx_z63_port_state(), owner->owner);
            return FX_OK;
        }
        if (!fn3_master_allowed()) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        /* z63.menu v2 is shared by any enabled feature plugin; v1 stays gated on cfgmenu (or desqueeze for its DISPATCH hook). */
        if (q && q->arg[2] < FX_Z63_MENU2_VERSION * 256u &&
            !gate_allows("cfgmenu") && !gate_allows("desqueeze"))
            return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_menu_call(port, owner, token, q, a);
    }
    if (binding->address == Z63_GATE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        /* Only the main switch closes this service: a plugin whose switch was
         * the last one on must be able to turn it on again. */
        if (!fn3_master_allowed()) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_gate_call(port, q, a);
    }
    if (binding->address == Z63_PRO_RES) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("prores_ctrl"))
            return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH && !fx_z63_port_admits_modules())
            return FX_INTERRUPTED;
        if (op == FX_RESOURCE_CALL && !z63_service_live(fx_z63_port_state(), owner))
            return FX_INTERRUPTED;
        return fx_z63_prores_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == Z63_NLOG_NR) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            FxZ63PortState *port = fx_z63_port_state();
            if (port && FX_WEAK_HOOK_PRESENT(z63_svc_nlog_nr_clear))
                (void)z63_svc_nlog_nr_clear(port);
            return FX_OK;
        }
        if (!gate_allows("item51.nlog_nr")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_nlog_nr_call(port, q, a);
    }
    if (binding->address == Z63_RAW_PRECAPTURE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            FxZ63PortState *port = fx_z63_port_state();
            if (port && FX_WEAK_HOOK_PRESENT(z63_svc_raw_precapture_clear)) {
                FX_WEAK_DECL(void, fx_z63_pc_note_clear, (uint32_t));
                if (FX_WEAK_HOOK_PRESENT(fx_z63_pc_note_clear)) fx_z63_pc_note_clear(2u);
                (void)z63_svc_raw_precapture_clear(port);
            }
            return FX_OK;
        }
        if (!gate_allows("raw_precapture")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_raw_precapture_call(port, q, a);
    }
    if (binding->address == Z63_PIXEL_SHIFT) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (!gate_allows("pixel_shift_merge")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_pixel_shift_call(port, q, a);
    }
    if (binding->address == Z63_PHOTO_TOOLS) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        /* STATUS and RESTORE are the observation and exit paths: the plugin
         * must still read state and put the camera back to stock after the
         * feature gate has been withdrawn. */
        if (op == FX_RESOURCE_CALL &&
            q && (q->arg[2] == FX_Z63_PHOTO_TOOLS_STATUS ||
                  q->arg[2] == FX_Z63_PHOTO_TOOLS_RESTORE)) {
            FxZ63PortState *port = fx_z63_port_state();
            if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
            return z63_photo_tools_call(port, q, a);
        }
        if (!gate_allows("photo_tools")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_photo_tools_call(port, q, a);
    }
    if (binding->address == Z63_PHOTO_ENHANCE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (!gate_allows("photo_enhance")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_photo_enhance_call(port, q, a);
    }
    if (binding->address == Z63_OPENGATE) {
        /* Detach and panic always run so a bound policy is retired and the
         * stock geometry restored even if the feature gate has been pulled. */
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
            return fx_z63_opengate_resource(op, owner, token, cookie, q, a);
        /* The feature is default-off: with the switch off every other op
         * answers FX_CAPABILITY before any state is read or written. */
        if (!gate_allows("nraw_opengate")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (q && q->arg[2] == FX_Z63_OPENGATE_POLICY)
            return fx_z63_opengate_resource(op, owner, token, cookie, q, a);
        return z63_opengate_call(port, q, a);
    }
    if (binding->address == Z63_DEHAZE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            if (FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_detach)) z63_svc_dehaze_detach();
            return FX_OK;
        }
        if (op == FX_RESOURCE_ATTACH) {
            if (!fx_z63_port_admits_modules()) return FX_INTERRUPTED;
            if (!FX_WEAK_HOOK_PRESENT(z63_svc_dehaze_attach)) return FX_CAPABILITY;
            z63_svc_dehaze_attach();
            return FX_OK;
        }
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return z63_dehaze_call(q, a);
    }
    if (binding->address == BLACKLEVEL) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
            return FX_WEAK_HOOK_PRESENT(fx_z63_blacklevel_resource)
                ? fx_z63_blacklevel_resource(op, owner, token, cookie, q, a)
                : FX_OK;
        if (!gate_allows("black_level")) {
            if (FX_WEAK_HOOK_PRESENT(fx_z63_blacklevel_clear_policy)) fx_z63_blacklevel_clear_policy();
            return FX_CAPABILITY;
        }
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_blacklevel_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules()
                ? fx_z63_blacklevel_resource(op, owner, token, cookie, q, a)
                : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return fx_z63_blacklevel_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == AUDIO_CAPTURE_FILTER) {
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_audio_filter_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH && !fx_z63_port_admits_modules()) return FX_INTERRUPTED;
        if (op == FX_RESOURCE_CALL && !z63_service_live(fx_z63_port_state(), owner)) return FX_INTERRUPTED;
        return fx_z63_audio_filter_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == Z63_WAV_SHUTTER) {
        FxZ63PortState *port = fx_z63_port_state();
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            if (FX_WEAK_HOOK_PRESENT(z63_svc_wav_detach)) z63_svc_wav_detach(port);
            return FX_OK;
        }
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        if (!port || !z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_wav_call)) return FX_CAPABILITY;
        return z63_svc_wav_call(port, owner, q, a);
    }
    if (binding->address == Z63_CALLBACKS) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            if (FX_WEAK_HOOK_PRESENT(z63_svc_callbacks_release)) z63_svc_callbacks_release(owner);
            return FX_OK;
        }
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_callbacks_call)) return FX_CAPABILITY;
        return z63_svc_callbacks_call(owner, q, a);
    }
    if (binding->address == VIDEO_DESQUEEZE) {
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_desqueeze_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH && !fx_z63_port_admits_modules()) return FX_INTERRUPTED;
        if (op == FX_RESOURCE_CALL) {
            if (!gate_allows("desqueeze")) return FX_CAPABILITY;
            if (!z63_service_live(fx_z63_port_state(), owner)) return FX_INTERRUPTED;
        }
        return z63_svc_desqueeze_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == Z63_FN3) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            if (FX_WEAK_HOOK_PRESENT(z63_svc_fn3_detach)) z63_svc_fn3_detach(owner);
            return FX_OK;
        }
        if (!fn3_master_allowed()) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_fn3_call)) return FX_CAPABILITY;
        return z63_svc_fn3_call(port, owner, q, a);
    }
    if (binding->address == AI_MODEL) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (!gate_allows("ai_model_switch")) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_ai_call)) return FX_CAPABILITY;
        return z63_svc_ai_call(port, token, q, a);
    }
    if (binding->address == MOVIE_TRACE) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
            return FX_WEAK_HOOK_PRESENT(fx_z63_movie_trace_resource)
                ? fx_z63_movie_trace_resource(op, owner, token, cookie, q, a)
                : FX_OK;
        if (!gate_allows("gyro_gcsv") && !gate_allows("thermal_stop")) {
            if (FX_WEAK_HOOK_PRESENT(fx_z63_movie_trace_clear_policy)) fx_z63_movie_trace_clear_policy();
            return FX_CAPABILITY;
        }
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_movie_trace_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules()
                ? fx_z63_movie_trace_resource(op, owner, token, cookie, q, a)
                : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        return fx_z63_movie_trace_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == Z63_AF_OVERLAY) {
        FxZ63PortState *port = fx_z63_port_state();
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
            if (FX_WEAK_HOOK_PRESENT(z63_svc_af_detach)) z63_svc_af_detach(port);
            return FX_OK;
        }
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        if (!port || !z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_af_call)) return FX_CAPABILITY;
        return z63_svc_af_call(port, owner, q, a);
    }
    if (binding->address == Z63_FONT) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        if (!z63_service_live(port, owner)) return FX_INTERRUPTED;
        if (!FX_WEAK_HOOK_PRESENT(z63_svc_font_call)) return FX_CAPABILITY;
        return z63_svc_font_call(port, q, a);
    }
    if (binding->address == VIDEO) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !video_binding_allowed(binding))
            return FX_CAPABILITY;
        return fx_z63_video_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address >= FX_Z63_MODULE_SERVICE_FIRST && binding->address < FX_Z63_MODULE_SERVICE_END) {
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_module_service)) return FX_CAPABILITY;
        return fx_z63_module_service((uint32_t)binding->address, op, owner, token,
            fn3_master_allowed() && z63_service_live(fx_z63_port_state(), owner), q, a);
    }
    if (binding->address == CARD_FILES) {
        /* A module without a feature switch (camera.ui.theme) reads its files
         * and shows its page whenever the master switch is on. */
        if (op == FX_RESOURCE_CALL && !fn3_master_allowed())
            return FX_CAPABILITY;
        if (op == FX_RESOURCE_DETACH && z63_other_file_lease(owner, token))
            return FX_OK;
        return card_files(context, op, binding, owner, token, cookie, q, a);
    }
    if (binding->address == PHOTO_COLOR) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("photo_presets"))
            return FX_CAPABILITY;
        return fx_z63_photo_color(op, q, a);
    }
    if (binding->address == RECORD_SESSION) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("prores_ctrl"))
            return FX_CAPABILITY;
        return fx_z63_record_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == NRAW_TIER) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("nraw_tier"))
            return FX_CAPABILITY;
        return fx_z63_nraw_resource(op, owner, token, cookie, q, a);
    }
#ifdef FX_Z63_H265_QUALITY
    if (binding->address == H265_QUALITY) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("h265_quality"))
            return FX_CAPABILITY;
        return fx_z63_h265_quality_resource(op, owner, token, cookie, q, a);
    }
#endif
    if (binding->address == ASSETS) return fx_z63_assets_resource(op, q, a);
    if (binding->address == DISPLAY_SCENE) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("compose")) {
            /* switched off while a scene is on the screen */
            if (op == FX_RESOURCE_CALL && FX_WEAK_HOOK_PRESENT(fx_z63_display_scene_off)) fx_z63_display_scene_off(cookie);
            return FX_CAPABILITY;
        }
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_display_scene_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH && !fx_z63_port_admits_modules()) return FX_INTERRUPTED;
        if (op == FX_RESOURCE_CALL && !z63_service_live(fx_z63_port_state(), owner)) return FX_INTERRUPTED;
        return fx_z63_display_scene_resource(op, owner, token, cookie, q, a);
    }
    if (binding->address == DEBUG_BRIDGE) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("debug_bridge"))
            return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        return port && FX_WEAK_HOOK_PRESENT(fx_z63_debug_resource)
            ? fx_z63_debug_resource(port, op, owner, token, cookie, q, a)
            : FX_CAPABILITY;
    }
    if (binding->address == DEBUG_CONTROL) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC &&
            !gate_allows("debug_bridge"))
            return FX_CAPABILITY;
        FxZ63PortState *port = fx_z63_port_state();
        return port && FX_WEAK_HOOK_PRESENT(fx_z63_debug_control_resource)
            ? fx_z63_debug_control_resource(port, op, owner, token, cookie, q, a)
            : FX_CAPABILITY;
    }
    if (binding->address == VIDEO_COLOR)
        return readonly_extension(video_color_feature(binding), op);
    if (binding->address == MOTION_GYRO) {
        if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
            return FX_WEAK_HOOK_PRESENT(fx_z63_gyro_resource)
                ? fx_z63_gyro_resource(context, op, binding, owner, token, cookie, q, a)
                : FX_OK;
        if (!gate_allows("gyro_gcsv") && !gate_allows("thermal_stop")) return FX_CAPABILITY;
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_gyro_resource)) return FX_CAPABILITY;
        if (op == FX_RESOURCE_ATTACH)
            return fx_z63_port_admits_modules()
                ? fx_z63_gyro_resource(context, op, binding, owner, token, cookie, q, a)
                : FX_INTERRUPTED;
        if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
        if (!z63_service_live(fx_z63_port_state(), owner) && !gyro_file_can_finish(owner, q))
            return FX_INTERRUPTED;
        return fx_z63_gyro_resource(context, op, binding, owner, token, cookie, q, a);
    }
    if (binding->address == R3D_NE)
        return r3d_resource(op, owner, token, cookie, q, a);
    for (size_t i = 0u; i < sizeof(readonly_bindings) / sizeof(readonly_bindings[0]); ++i) {
        if (binding->address == readonly_bindings[i].address)
            return readonly_extension(readonly_bindings[i].feature, op);
    }
    return FX_CAPABILITY;
}

#define NATIVE_FUNCTION(name, fn) {name, FX_BIND_FUNCTION, FX_CALL_U64_8, 1u, 0u, FX_SDK_NATIVE, 0u, (uintptr_t)(fn), {0}}
static const char raw_quality_name[] = FX_Z63_RAW_QUALITY_BINDING;
static const char assets_name[] = FX_Z63_ASSETS_BINDING;
static const FxNamedBinding bindings[] = {
    NATIVE_FUNCTION("rtos.memory.allocate", allocate),
    NATIVE_FUNCTION("rtos.memory.release", release),
    NATIVE_FUNCTION("camera.card.open", open_read),
    NATIVE_FUNCTION("camera.card.read", read_file),
    NATIVE_FUNCTION("camera.card.close", close_file),
    NATIVE_FUNCTION("camera.card.directory.open", dir_open),
    NATIVE_FUNCTION("camera.card.directory.next", dir_next),
    NATIVE_FUNCTION("camera.card.directory.close", dir_close),
    {.name = "card.files", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE, .version = 1u,
     .capabilities = FX_SDK_FILES, .address = CARD_FILES},
    {.name = PORT_THEME_SERVICE, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE, .version = PORT_THEME_VERSION,
     .capabilities = FX_SDK_BINDING, .address = FX_Z63_UI_THEME},
    {.name = PORT_POWER_SERVICE, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE, .version = PORT_POWER_VERSION,
     .capabilities = FX_SDK_BINDING, .address = FX_Z63_POWER_STATUS},
    {.name = HIGHLIGHT_NAME, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE, .version = HIGHLIGHT_VERSION,
     .capabilities = FX_SDK_BINDING, .address = FX_Z63_HIGHLIGHT},
    {.name = "camera.display.scene", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE, .version = 1u,
     .capabilities = FX_SDK_MENU, .address = DISPLAY_SCENE},
    {.name = raw_quality_name, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE, .version = FX_Z63_RAW_QUALITY_VERSION,
     .capabilities = FX_SDK_BINDING, .address = RAW_QUALITY},
    {.name = Z63_VIDEO_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = Z63_VIDEO_BINDING_VERSION, .capabilities = FX_SDK_BINDING, .address = VIDEO},
    {.name = "camera.video.codec_prores", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = VIDEO},
    {.name = photo_color_name, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_PHOTO_COLOR_VERSION, .capabilities = FX_SDK_BINDING, .address = PHOTO_COLOR},
    {.name = Z63_RECORD_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = Z63_RECORD_BINDING_VERSION, .capabilities = FX_SDK_BINDING, .address = RECORD_SESSION},
    {.name = FX_Z63_NRAW_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_NRAW_VERSION, .capabilities = FX_SDK_BINDING, .address = NRAW_TIER},
#ifdef FX_Z63_H265_QUALITY
    {.name = Z63_H265_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = Z63_H265_BINDING_VERSION, .capabilities = FX_SDK_BINDING, .address = H265_QUALITY},
#endif
    {.name = assets_name, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_ASSETS_VERSION, .capabilities = FX_SDK_BINDING, .address = ASSETS},
    {.name = "camera.ai.model", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = AI_MODEL},
    {.name = "camera.video.preview_frame", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = PREVIEW_FRAME},
    {.name = "camera.motion.gyro", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = MOTION_GYRO},
    {.name = "camera.video.r3d_ne", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_R3D_NE_VERSION, .capabilities = FX_SDK_BINDING, .address = R3D_NE},
    {.name = "camera.sensor.window", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = SENSOR_WINDOW},
    {.name = FX_Z63_VIDEO_COLOR_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_VIDEO_COLOR_VERSION, .capabilities = FX_SDK_BINDING,
     .address = VIDEO_COLOR_V2},
    {.name = FX_Z63_VIDEO_TONE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_VIDEO_TONE_VERSION, .capabilities = FX_SDK_BINDING,
     .address = Z63_VIDEO_TONE},
    {.name = FX_Z63_VIDEO_PHOTO_LOG_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_VIDEO_PHOTO_LOG_VERSION, .capabilities = FX_SDK_BINDING,
     .address = VIDEO_PHOTO_LOG},
    {.name = FX_Z63_VIDEO_LOG_DISPLAY_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_VIDEO_LOG_DISPLAY_VERSION, .capabilities = FX_SDK_BINDING,
     .address = VIDEO_LOG_DISPLAY},
    {.name = FX_Z63_CARD_CONFIG_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_CARD_CONFIG_VERSION, .capabilities = FX_SDK_BINDING,
     .address = Z63_CARD_CONFIG},
    {.name = "camera.video.monitor_lut", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = VIDEO_COLOR},
    {.name = FX_Z63_DESQUEEZE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_DESQUEEZE_VERSION, .capabilities = FX_SDK_BINDING,
     .address = VIDEO_DESQUEEZE},
    {.name = "camera.video.noise", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = VIDEO_COLOR},
    {.name = FX_Z63_BLACKLEVEL_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_BLACKLEVEL_VERSION, .capabilities = FX_SDK_BINDING,
     .address = BLACKLEVEL},
    {.name = FX_Z63_AUDIO_FILTER_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_AUDIO_FILTER_VERSION, .capabilities = FX_SDK_BINDING,
     .address = AUDIO_CAPTURE_FILTER},
    {.name = FX_Z63_MOVIE_TRACE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_MOVIE_TRACE_VERSION, .capabilities = FX_SDK_BINDING,
     .address = MOVIE_TRACE},
    {.name = FX_Z63_DEBUG_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_DEBUG_BINDING_VERSION, .capabilities = FX_SDK_BINDING,
     .address = DEBUG_BRIDGE},
    {.name = FX_Z63_TONE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_TONE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_TONE},
    {.name = FX_Z63_FILE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_FILE_VERSION,
     .capabilities = FX_SDK_BINDING | FX_SDK_FILES, .address = Z63_FILE},
    {.name = FX_Z63_LOG_CURVE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_LOG_CURVE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_LOG_CURVE},
    {.name = FX_Z63_VIEW_ASSIST_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_VIEW_ASSIST_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_VIEW_ASSIST},
    {.name = FX_Z63_MENU_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_MENU_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_MENU},
    {.name = FX_Z63_GATE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_GATE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_GATE},
    {.name = FX_Z63_PRO_RES_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_PRO_RES_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_PRO_RES},
    {.name = FX_Z63_NLOG_NR_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_NLOG_NR_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_NLOG_NR},
    {.name = FX_Z63_RAW_PRECAPTURE_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_RAW_PRECAPTURE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_RAW_PRECAPTURE},
    {.name = FX_Z63_PIXEL_SHIFT_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_PIXEL_SHIFT_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_PIXEL_SHIFT},
    {.name = FX_Z63_PHOTO_TOOLS_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_PHOTO_TOOLS_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_PHOTO_TOOLS},
    {.name = FX_Z63_PHOTO_ENHANCE_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_PHOTO_ENHANCE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_PHOTO_ENHANCE},
    {.name = FX_Z63_OPENGATE_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_OPENGATE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_OPENGATE},
    {.name = FX_Z63_DEHAZE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_DEHAZE_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_DEHAZE},
    {.name = FX_Z63_WAV_SHUTTER_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_WAV_SHUTTER_VERSION,
     .capabilities = FX_SDK_BINDING | FX_SDK_FILES, .address = Z63_WAV_SHUTTER},
    {.name = FX_Z63_CALLBACK_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_CALLBACK_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_CALLBACKS},
    {.name = FX_Z63_FN3_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_FN3_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_FN3},
    {.name = FX_Z63_AF_OVERLAY_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = FX_Z63_AF_OVERLAY_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_AF_OVERLAY},
    {.name = FX_Z63_FONT_BINDING, .kind = FX_BIND_DEVICE,
     .abi = FX_CALL_DEVICE, .version = FX_Z63_FONT_VERSION,
     .capabilities = FX_SDK_BINDING, .address = Z63_FONT},
    {.name = "camera.debug.control", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
     .version = 1u, .capabilities = FX_SDK_BINDING, .address = DEBUG_CONTROL},
};

static FxResult sdk_resource(void *context, uint32_t op, const FxNamedBinding *binding, FxPlatformOwner *owner,
                             uint64_t token, uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    if (binding->address != RAW_QUALITY) return resource(context, op, binding, owner, token, cookie, q, a);
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
    if (!gate_allows("raw_quality")) return FX_CAPABILITY;
    if (op == FX_RESOURCE_CALL) return raw_quality(q, a);
    if (op == FX_RESOURCE_ATTACH) return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
    return FX_CAPABILITY;
}

const FxPlatform *fx_z63_sdk_platform(void) {
    static const FxPlatform platform = {
        .abi = FX_PLATFORM_ABI, .count = sizeof(bindings) / sizeof(bindings[0]),
        .model = "Nikon Z6III", .firmware = "C 2.01", .identity = FX_BOOT_APPLICATION_SHA,
        .bindings = bindings, .io = {.resource = sdk_resource}, .module_identity = FX_BOOT_APPLICATION_SHA,
    };
    return &platform;
}
