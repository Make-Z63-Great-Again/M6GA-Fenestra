/* ABI & helper contract for video_color_lut module services on Z6III C2.01:
 *   - camera.video.color v2
 *   - camera.video.tone v1 (plus z63.tone v1 compatibility helper)
 *   - camera.video.log_display v2
 *   - z63.log_curve v1 cave/slot helper API
 *   - independent photo_log cache helper (does NOT claim camera.photo.log,
 *     which remains owned by mainline photo_finish.c)
 *
 * Strictly aligned with M6GA-Plugins/plugins/video_color_lut/include/fenestra_z63_sdk.h. */
#ifndef PORT_VIDEO_COLOR_H
#define PORT_VIDEO_COLOR_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "services.h"

/* --- z63.tone v1 compatibility key whitelist --- */
#define FX_Z63_TONE_BINDING             "z63.tone"
#define FX_Z63_TONE_VERSION             1u
enum { FX_Z63_TONE_GET = 0u, FX_Z63_TONE_SET = 1u };

#define FX_Z63_TONE_KEY_FILE_TYPE       0x06000f06u
#define FX_Z63_TONE_KEY_TONE_PRORES     0x06000f3du
#define FX_Z63_TONE_KEY_TONE_H265       0x06000f3eu
#define FX_Z63_TONE_KEY_VIEW_ASSIST     0x06001862u
#define FX_Z63_TONE_KEY_MONITOR_VOLUME  0x03000f33u
#define FX_Z63_TONE_KEY_NRAW_QUALITY    0x05000f55u
#define FX_Z63_TONE_KEY_PHOTO_CONTEXT   0x06000016u
#define FX_Z63_TONE_KEY_PHOTO_TONE      0x07000593u

enum { Z63_TONE_KEY_COUNT = 8u };

/* --- z63.log_curve v1 constants --- */
#define FX_Z63_LOG_CURVE_POINTS         229u
#define FX_Z63_LOG_CURVE_NLOG           0u
#define FX_Z63_LOG_CURVE_SLOG3          1u
#define FX_Z63_LOG_CURVE_LOG3G10        2u
#define FX_Z63_LOG_CURVE_TYPE_COUNT     3u
#define FX_Z63_LOG_CURVE_CAVE_SIZE      0x800u
#define FX_Z63_LOG_CURVE_SLOT_COUNT     3u

#define FX_Z63_LOG_CURVE_ERR_PREIMAGE   (-1)
#define FX_Z63_LOG_CURVE_ERR_MAPPING    (-2)
#define FX_Z63_LOG_CURVE_ERR_IO         (-3)
#define FX_Z63_LOG_CURVE_ERR_ROLLBACK   (-4)

typedef struct FxZ63LogCurveIo {
    void *ctx;
    uint32_t (*read32)(void *ctx, uint64_t va);
    int32_t (*patch32)(void *ctx, uint64_t va, uint32_t value);
    int32_t (*patch_block)(void *ctx, uint64_t va, const uint8_t *data, uint32_t bytes);
    int (*writable)(void *ctx, uint64_t va, uint32_t bytes);
} FxZ63LogCurveIo;

typedef struct FxZ63LogCurveSnapshot {
    uint32_t slot[FX_Z63_LOG_CURVE_SLOT_COUNT];
    uint8_t cave[2][FX_Z63_LOG_CURVE_CAVE_SIZE];
} FxZ63LogCurveSnapshot;

/* --- camera.video.color v2 --- */
#define FX_Z63_VIDEO_COLOR_BINDING      "camera.video.color"
#define FX_Z63_VIDEO_COLOR_VERSION      2u
#define FX_Z63_VIDEO_COLOR_POINTS       229u
#define FX_Z63_VIDEO_COLOR_VA_BYTES     280u
#define FX_Z63_VIDEO_COLOR_NAME_BYTES   16u
#define FX_Z63_VIDEO_COLOR_TONE_LOG     2u
#define FX_Z63_VIDEO_COLOR_FILE_H265_10 3u
#define FX_Z63_VIDEO_COLOR_FILE_PRORES  4u
#define FX_Z63_VIDEO_COLOR_CURVE_CUSTOM 0u
#define FX_Z63_VIDEO_COLOR_CURVE_STOCK  1u
#define FX_Z63_VIDEO_COLOR_NAME_LUT     0u
#define FX_Z63_VIDEO_COLOR_NAME_STOCK   1u
#define FX_Z63_VIDEO_COLOR_VA_MODES     4u
#define FX_Z63_VIDEO_COLOR_VIEW_ASSIST_COUNT 2u

enum {
    FX_Z63_VIDEO_COLOR_STAGE_CURVE = 0u,
    FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST = 1u,
    FX_Z63_VIDEO_COLOR_COMMIT = 2u,
    FX_Z63_VIDEO_COLOR_RESTORE = 3u,
    FX_Z63_VIDEO_COLOR_STATUS = 4u,
    FX_Z63_VIDEO_COLOR_UI_VIEW = 5u,
    FX_Z63_VIDEO_COLOR_UI_POLL = 6u,
    FX_Z63_VIDEO_COLOR_UI_DIAG = 7u
};

enum {
    FX_Z63_VIDEO_COLOR_STATUS_COMMITTED = 1u << 0,
    FX_Z63_VIDEO_COLOR_STATUS_ATTACHED = 1u << 1,
    FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED = 1u << 2,
    FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED = 1u << 3
};

enum {
    FX_Z63_VIDEO_COLOR_VIEW_ACTIVE = 1u << 0,
    FX_Z63_VIDEO_COLOR_VIEW_GATE = 1u << 1,
    FX_Z63_VIDEO_COLOR_VIEW_LUT_READY = 1u << 2,
    FX_Z63_VIDEO_COLOR_VIEW_SCAN_DONE = 1u << 3
};

enum {
    FX_Z63_VIDEO_COLOR_UI_SELECT_LOG = 1u,
    FX_Z63_VIDEO_COLOR_UI_SELECT_LUT = 2u,
    FX_Z63_VIDEO_COLOR_UI_PAGE_STEP = 3u,
    FX_Z63_VIDEO_COLOR_UI_STRENGTH = 4u,
    FX_Z63_VIDEO_COLOR_UI_ROUTE = 5u,
    FX_Z63_VIDEO_COLOR_UI_KIND = 6u,
    FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG = 7u,
    FX_Z63_VIDEO_COLOR_UI_SCAN = 8u,
    FX_Z63_VIDEO_COLOR_UI_RESTORE = 9u,
    FX_Z63_VIDEO_COLOR_UI_SAVE = 10u,
    FX_Z63_VIDEO_COLOR_UI_BOOT = 11u,
    FX_Z63_VIDEO_COLOR_UI_REFRESH = 12u,
    FX_Z63_VIDEO_COLOR_UI_STOCK = 13u
};

typedef struct {
    uint32_t type, curve_kind, name_kind, reserved;
    uint16_t curve[FX_Z63_VIDEO_COLOR_POINTS];
    char name[FX_Z63_VIDEO_COLOR_NAME_BYTES];
} __attribute__((packed)) FxZ63VideoColorCurve;

typedef struct {
    uint32_t log_type, flags, reserved0, reserved1;
    uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES];
} FxZ63VideoColorViewAssist;

typedef struct {
    uint32_t file_type, log_type, tone, flags, expected_generation, reserved;
} FxZ63VideoColorCommit;

typedef struct {
    uint32_t generation, flags;
} FxZ63VideoColorStatus;

typedef struct {
    uint32_t sequence, flags, log_type, log_selected, va_mode, va_selected;
    uint32_t lut_slot, lut_selected, lut_name_count, lut_file_count;
    uint32_t lut_page, lut_page_count, lut_file_idx;
    uint32_t lut_slots[3], lut_file_idx_by_log[3];
    uint32_t lut_kind_mask, lut_strength, lut_route, lut_photo_log, lut_error;
    uint32_t page_base, lut_active, lut_size, reserved[2];
    uint32_t supported_logs, format_type, curve_type, curve_active;
    uint32_t log_error, va_active;
    char slot_names[4][32];
    char page_names[4][64];
    char file_name[64];
} FxZ63VideoColorView;

typedef struct {
    uint32_t op, arg0, arg1, arg2;
} FxZ63VideoColorCommand;

typedef struct {
    uint32_t step, err, retry, menu_state, menu_err, format_type, ready, flags;
    uint32_t loops, m2_ev, ui_cmd, last_cmd, rej, m2_polls;
    char svc[16];
} FxZ63VideoColorDiag;

_Static_assert(sizeof(FxZ63VideoColorDiag) == 72u, "Z63 video color diag ABI");
_Static_assert(sizeof(FxZ63VideoColorDiag) <= FX_SERVICE_BYTES, "Z63 video color diag fits");
_Static_assert(sizeof(FxZ63VideoColorCurve) == 490u, "Z63 video color curve ABI");
_Static_assert(sizeof(FxZ63VideoColorViewAssist) == 296u, "Z63 video color view assist ABI");
_Static_assert(sizeof(FxZ63VideoColorCommit) == 24u, "Z63 video color commit ABI");
_Static_assert(sizeof(FxZ63VideoColorStatus) == 8u, "Z63 video color status ABI");
_Static_assert(sizeof(FxZ63VideoColorView) <= FX_SERVICE_BYTES, "Z63 video color view fits");
_Static_assert(sizeof(FxZ63VideoColorCommand) == 16u, "Z63 video color command ABI");
_Static_assert(sizeof(FxZ63VideoColorCurve) <= FX_SERVICE_BYTES, "Z63 video color curve fits");
_Static_assert(sizeof(FxZ63VideoColorViewAssist) <= FX_SERVICE_BYTES, "Z63 video color view assist fits");

/* --- camera.video.tone v1 --- */
#define FX_Z63_VIDEO_TONE_BINDING       "camera.video.tone"
#define FX_Z63_VIDEO_TONE_VERSION       1u

enum {
    FX_Z63_VIDEO_TONE_GET = 0u,
    FX_Z63_VIDEO_TONE_SET = 1u,
    FX_Z63_VIDEO_TONE_CAS = 2u
};

typedef struct { uint32_t key, value; } FxZ63VideoToneRequest;
typedef struct { uint32_t key, value, expected_generation, reserved; } FxZ63VideoToneCas;
typedef struct { uint32_t value, generation; } FxZ63VideoToneState;

_Static_assert(sizeof(FxZ63VideoToneRequest) == 8u, "Z63 video tone request ABI");
_Static_assert(sizeof(FxZ63VideoToneCas) == 16u, "Z63 video tone CAS ABI");
_Static_assert(sizeof(FxZ63VideoToneState) == 8u, "Z63 video tone state ABI");

/* --- Independent photo_log helper cache ABI (NOT registered as camera.photo.log) --- */
#define FX_Z63_VIDEO_PHOTO_LOG_POINTS   229u
typedef struct {
    uint32_t enable, generation, reserved0, reserved1;
    uint16_t curve[FX_Z63_VIDEO_PHOTO_LOG_POINTS];
} __attribute__((packed)) FxZ63PhotoLogCache;

_Static_assert(sizeof(FxZ63PhotoLogCache) == 474u, "Z63 photo log cache ABI");
_Static_assert(sizeof(FxZ63PhotoLogCache) <= FX_SERVICE_BYTES, "Z63 photo log cache fits");

/* --- camera.video.log_display v2 --- */
#define FX_Z63_VIDEO_LOG_DISPLAY_BINDING     "camera.video.log_display"
#define FX_Z63_VIDEO_LOG_DISPLAY_VERSION     2u
#define FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES 16u

enum {
    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG = 0u,
    FX_Z63_VIDEO_LOG_DISPLAY_COMMIT = 2u,
    FX_Z63_VIDEO_LOG_DISPLAY_CLEAR = 3u,
    FX_Z63_VIDEO_LOG_DISPLAY_STATUS = 4u
};

typedef struct {
    uint32_t retired, selected, flags, reserved;
    uint8_t label[2][FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES];
} FxZ63LogDisplayConfig;

typedef struct {
    uint32_t generation, flags;
} FxZ63LogDisplayStatus;

_Static_assert(sizeof(FxZ63LogDisplayConfig) == 48u, "Z63 log display config ABI");
_Static_assert(sizeof(FxZ63LogDisplayStatus) == 8u, "Z63 log display status ABI");

/* --- Exported FxZ63ModuleService descriptors --- */
extern const FxZ63ModuleService fx_z63_video_color_service;
extern const FxZ63ModuleService fx_z63_video_tone_service;
extern const FxZ63ModuleService fx_z63_video_log_display_service;

/* --- video_tone_svc.c helpers (+ z63.tone v1 compatibility) --- */
int fx_z63_tone_key_allowed(uint32_t key);
FxResult fx_z63_tone_state(uint32_t key, uint32_t *value, uint32_t *generation);
FxResult fx_z63_tone_apply(uint32_t key, uint32_t value,
                           uint32_t expected_generation, int use_cas,
                           uint32_t *generation_out);
FxResult fx_z63_tone_compat_call(uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_z63_video_tone_reset(void);

/* --- video_log_display_svc.c helpers --- */
const FxZ63LogDisplayConfig *fx_z63_log_display_config(uint32_t *generation);
uint64_t fx_z63_log_display_label(const char *s, uint32_t slot, uint32_t group);
uint32_t fx_z63_log_display_routes_check(int32_t *detail);
void fx_z63_log_display_reset(void);

/* --- video_color_svc.c helpers (log_curve, pipeline, VA, UI mailbox, photo_log cache) --- */
void fx_z63_log_curve_set_io(const FxZ63LogCurveIo *io);
int fx_z63_log_curve_detect(const FxZ63LogCurveIo *io);
int fx_z63_log_curve_snapshot(const FxZ63LogCurveIo *io, FxZ63LogCurveSnapshot *out);
int fx_z63_log_curve_apply(const FxZ63LogCurveIo *io, uint32_t type);
int fx_z63_log_curve_apply_named(const FxZ63LogCurveIo *io, uint32_t type,
                                 const uint16_t curve[FX_Z63_LOG_CURVE_POINTS],
                                 const char *name);
int fx_z63_log_curve_restore(const FxZ63LogCurveIo *io, uint32_t type);
int fx_z63_log_curve_verify_slots(const FxZ63LogCurveIo *io, uint32_t type);
int fx_z63_log_curve_rollback(const FxZ63LogCurveIo *io,
                              const FxZ63LogCurveSnapshot *snapshot);
const uint16_t *fx_z63_log_curve_base(uint32_t type);

uint32_t fx_z63_video_color_pure_log_type(void);
const uint8_t *fx_z63_video_color_view_assist_record(uint32_t *bytes, uint32_t *generation);
uint64_t fx_z63_view_assist_table(uint32_t table);

/* Independent photo_log helper query/update (does NOT touch mainline camera.photo.log). */
FxResult fx_z63_video_color_photo_log_publish(const FxZ63PhotoLogCache *cache,
                                              uint32_t *generation_out);
uint32_t fx_z63_video_color_photo_log_clear(void);
const FxZ63PhotoLogCache *fx_z63_video_color_photo_log_active(uint32_t *generation);

int fx_z63_video_color_ui_view(FxZ63VideoColorView *out);
int fx_z63_video_color_ui_command(uint32_t op, uint32_t arg0);
void fx_z63_video_color_ui_clear(void);
int fx_z63_video_color_diag(FxZ63VideoColorDiag *out, uint32_t *out_seq);
uint32_t fx_z63_video_color_ui_seq(void);

/* Clean-room log pipeline callbacks invoked by video_color_gates.S. */
void fx_z63_log_pipeline_sync(uint32_t type, uint32_t file_type);
uint32_t fx_z63_log_pipeline_active_type(void);
void fx_z63_log_m1_transform_3x3(int16_t mat[9], uint32_t log_type);
void fx_z63_log_m1_post(void *ctx);
uint32_t fx_z63_log_prores_kc_filter(uint32_t key_count);
const void *fx_z63_log_prores_copy_filter(const void *src, uint64_t *len_inout);
uint32_t fx_z63_log_prores_next_adjust(uint32_t end_off);
const char *fx_z63_log_label_filter(const char *src);
uint32_t fx_z63_log_nctg_tone_tag(void *src, void *dst);
uint32_t fx_z63_log_nctg_pc_name(void *src, void *dst);

uint32_t fx_z63_video_color_routes_check(int32_t *detail);
void fx_z63_video_color_reset(void);

#endif /* PORT_VIDEO_COLOR_H */
