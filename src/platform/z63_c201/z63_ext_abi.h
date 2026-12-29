#ifndef FENESTRA_Z63_EXT_ABI_H
#define FENESTRA_Z63_EXT_ABI_H

#include <stddef.h>
#include <stdint.h>
#include "z63_c201_addrs.h"

/* Camera-private copy of the Z6III plugin wire ABI matching main and M6GA-Plugins.
 * Never placed in global include/ (R-ARCH-03 / R-ARCH-10). */

/* Stable catalog IDs. Retired IDs 16/18 and experimental IDs 36..38 remain reserved. */
#define Z63_FEATURE_CATALOG_COUNT 40u
enum z63_feature_code {
    Z63_FEATURE_BATTERY_GUARD = 1u,
    Z63_FEATURE_CFGMENU = 2u,
    Z63_FEATURE_COMPOSE = 3u,
    Z63_FEATURE_FALSE_COLOR = 4u,
    Z63_FEATURE_GYRO_GCSV = 5u,
    Z63_FEATURE_AI_MODEL_SWITCH = 7u,
    Z63_FEATURE_NRAW_TIER = 8u,
    Z63_FEATURE_PAIRED_HDR = 9u,
    Z63_FEATURE_PHOTO_PRESETS = 10u,
    Z63_FEATURE_R3D_NE = 12u,
    Z63_FEATURE_RAW_QUALITY = 13u,
    Z63_FEATURE_VIDEO_COLOR_LUT = 14u,
    Z63_FEATURE_ZH_FONT = 15u,
    Z63_FEATURE_RAW_PRECAPTURE = 39u,
    Z63_FEATURE_WAV_SHUTTER = 17u,
    Z63_FEATURE_NLOG_NR = 40u,
    Z63_FEATURE_LOG_TYPE = 19u,
    Z63_FEATURE_VIEW_ASSIST = 20u,
    Z63_FEATURE_PHOTO_TOOLS = 21u,
    Z63_FEATURE_AF_SUBJECT_OVERLAY = 22u,
    Z63_FEATURE_DEBUG_BRIDGE = 24u,
    Z63_FEATURE_PIXEL_SHIFT = 25u,
    Z63_FEATURE_PHOTO_ENHANCE = 26u,
    Z63_FEATURE_3D_LUT = 27u,
    Z63_FEATURE_THERMAL_STOP = 29u,
    Z63_FEATURE_NRAW_OPENGATE = 30u,
    Z63_FEATURE_CARD_WRITE = 31u,
    Z63_FEATURE_SAFE_FORMAT = 32u,
    Z63_FEATURE_DEHAZE = 33u,
    Z63_FEATURE_NOISEFLT = 34u,
    Z63_FEATURE_BURST_C40 = 35u
};

/* GATE.CFG record format & volatile Developer Mode mask */
#define Z63_GATE_RECORD_BYTES 24u
#define Z63_GATE_BIT_ZH_FONT (UINT64_C(1) << 14)
#define Z63_GATE_BIT_DEBUG_BRIDGE (UINT64_C(1) << 21)
#define Z63_GATE_NRAW_OPENGATE_INDEX 26u
#define Z63_GATE_BIT_NRAW_OPENGATE (UINT64_C(1) << Z63_GATE_NRAW_OPENGATE_INDEX)
#define Z63_GATE_BIT_CARD_WRITE (UINT64_C(1) << 30)
#define Z63_GATE_BIT_SAFE_FORMAT (UINT64_C(1) << 31)
#define Z63_GATE_RAW_PRECAPTURE_INDEX 38u
#define Z63_GATE_NLOG_NR_INDEX 39u
/* Only FXGT6 assigns boot preferences to previously untrusted high bits. */
#define Z63_GATE_V6_MASK (UINT64_C(0x3fff) << 40)
#define Z63_GATE_V5_MASK ((UINT64_C(1) << Z63_GATE_RAW_PRECAPTURE_INDEX) | \
                          (UINT64_C(1) << Z63_GATE_NLOG_NR_INDEX))
#define Z63_GATE_VOLATILE_DEV_MASK (Z63_GATE_BIT_DEBUG_BRIDGE | Z63_GATE_BIT_CARD_WRITE)
#define Z63_GATE_DEFAULT_MASK (Z63_GATE_BIT_ZH_FONT | Z63_GATE_BIT_SAFE_FORMAT)

enum z63_gate_result {
    Z63_GATE_OK = 0,
    Z63_GATE_ERR_INVALID = -1,
    Z63_GATE_ERR_DUPLICATE = -2,
    Z63_GATE_ERR_FULL = -3,
    Z63_GATE_ERR_NOT_FOUND = -4,
    Z63_GATE_ERR_MENU = -5,
    Z63_GATE_ERR_ARM = -6,
    Z63_GATE_ERR_ROLLBACK = -7,
    Z63_GATE_ERR_STORE = -8,
    Z63_GATE_ERR_GATED = -9,
    Z63_GATE_ERR_STATE = -10
};

/* --- z63.gate v1 --- */
#define FX_Z63_GATE_BINDING "z63.gate"
#define FX_Z63_GATE_VERSION 1u
enum {
    FX_Z63_GATE_GET = 0u,
    FX_Z63_GATE_SET = 1u,
    FX_Z63_GATE_PERSIST = 2u,
    FX_Z63_GATE_RESTORE_FACTORY = 3u,
    FX_Z63_GATE_EVENT_POLL = 4u,
    FX_Z63_GATE_LOOKUP = 16u
};
#define FX_Z63_GATE_EVENT_SETTING 1u
typedef struct { uint32_t id_code, value; } FxZ63GateRequest;
typedef struct { uint32_t sequence, kind, key, value; } FxZ63GateEvent;
_Static_assert(sizeof(FxZ63GateRequest) == 8u, "Z63 gate request ABI");
_Static_assert(sizeof(FxZ63GateEvent) == 16u, "Z63 gate event ABI");

/* --- z63.menu v1/v2 --- */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
enum {
    FX_Z63_MENU_REGISTER = 0u,
    FX_Z63_MENU_SHOW = 1u,
    FX_Z63_MENU_UNREGISTER = 2u,
    FX_Z63_MENU_DISPATCH = 3u
};
typedef struct { uint32_t id_code, reserved; } FxZ63MenuRegister;
typedef struct { uint32_t handle, visible; } FxZ63MenuShow;
typedef struct { uint32_t handle, reserved; } FxZ63MenuHandle;
typedef struct { uint32_t handle, event, value, reserved; } FxZ63MenuDispatch;

#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u
#define FX_Z63_MENU2_LIST_MAX 65u
#define FX_Z63_MENU2_LIST_LABEL_UTF16 24u
#define FX_Z63_MENU2_LIST_CHUNK 12u
#define FX_Z63_MENU2_LIST_NO_SELECTION UINT32_MAX

enum {
    FX_Z63_MENU_PLACE_CAT_PHOTO = 1u,
    FX_Z63_MENU_PLACE_CAT_VIDEO,
    FX_Z63_MENU_PLACE_CAT_FOCUS,
    FX_Z63_MENU_PLACE_CAT_SYSTEM,
    FX_Z63_MENU_PLACE_OWN_PAGE,
    FX_Z63_MENU_PLACE_NATIVE_SETUP,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,
    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,
    FX_Z63_MENU_PLACE_RETIRED_12,
    FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,
    FX_Z63_MENU_PLACE_NATIVE_AF_ROW,
    FX_Z63_MENU_PLACE_CAT_ASSIST,
    FX_Z63_MENU_PLACE_CAT_DEBUG,
    FX_Z63_MENU_PLACE_CAT_OTHER,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265, /* 21: quality LIST after the stock N-RAW quality row */
    FX_Z63_MENU_PLACE_COUNT
};
/* Generic stock-page attachment encoded in FxZ63Menu2Row.place without ABI change:
 * bit 31 = 1, bits 23..16 = menu group (1..15), bits 15..0 = stock page_id (non-zero).
 * Port keeps stock rows intact, appends plugin rows within per-page/pool quotas, and
 * auto-reverts when rows are hidden or unregistered. */
#define FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG 0x80000000u
#define FX_Z63_MENU_PLACE_NATIVE_PAGE(group, page_id) \
    (FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG | (((uint32_t)(group) & 0xFFu) << 16) | ((uint32_t)(page_id) & 0xFFFFu))
#define FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(place) \
    (((uint32_t)(place) & 0xFF000000u) == FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG)
#define FX_Z63_MENU_PLACE_PAGE_GROUP(place) (((uint32_t)(place) >> 16) & 0xFFu)
#define FX_Z63_MENU_PLACE_PAGE_ID(place)    ((uint32_t)(place) & 0xFFFFu)
enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u,
    FX_Z63_MENU2_CONTROL_CHOICE,
    FX_Z63_MENU2_CONTROL_ACTION,
    FX_Z63_MENU2_CONTROL_STATUS,
    FX_Z63_MENU2_CONTROL_SUBPAGE,
    FX_Z63_MENU2_CONTROL_RADIO,
    FX_Z63_MENU2_CONTROL_LIST
};
enum {
    FX_Z63_MENU2_REGISTER = 0u,
    FX_Z63_MENU2_UPDATE = 1u,
    FX_Z63_MENU2_UNREGISTER = 2u,
    FX_Z63_MENU2_PLACE_INFO = 3u,
    FX_Z63_MENU2_EVENT = 4u,
    FX_Z63_MENU2_LIST_SET = 5u,
    FX_Z63_MENU2_LIST_CLEAR = 6u
};
typedef struct {
    uint32_t handle, total, offset, count, selected, reserved;
    uint16_t labels[FX_Z63_MENU2_LIST_CHUNK][FX_Z63_MENU2_LIST_LABEL_UTF16];
} FxZ63Menu2ListChunk;
typedef struct {
    uint32_t size, version;
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t place, control;
    int32_t order;
    uint16_t title_zh[FX_Z63_MENU2_TEXT_UTF16], title_en[FX_Z63_MENU2_TEXT_UTF16];
    uint16_t help_zh[FX_Z63_MENU2_HELP_UTF16], help_en[FX_Z63_MENU2_HELP_UTF16];
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
    uint32_t option_count, value, visible, enabled, reserved;
} FxZ63Menu2Row;
typedef struct {
    uint32_t handle, value, visible, enabled, reserved;
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
} FxZ63Menu2Update;
typedef struct { uint32_t handle, event, value, reserved; } FxZ63Menu2Event;
_Static_assert(sizeof(FxZ63Menu2Row) == 488u, "Z63 menu2 row ABI");
_Static_assert(sizeof(FxZ63Menu2Update) == 148u, "Z63 menu2 update ABI");
_Static_assert(sizeof(FxZ63Menu2Event) == 16u, "Z63 menu2 event ABI");
_Static_assert(sizeof(FxZ63Menu2ListChunk) == 600u, "Z63 menu2 list chunk ABI");

/* --- camera.assets.font v1 --- */
#define FX_Z63_FONT_BINDING "camera.assets.font"
#define FX_Z63_FONT_VERSION 1u
enum {
    FX_Z63_FONT_STATUS = 0u,
    FX_Z63_FONT_ALLOC = 1u,
    FX_Z63_FONT_WRITE = 2u,
    FX_Z63_FONT_PREPARE = 3u,
    FX_Z63_FONT_CLEAN = 4u,
    FX_Z63_FONT_PUBLISH = 5u,
    FX_Z63_FONT_FREE = 6u,
    FX_Z63_FONT_RESTORE = 7u,
    FX_Z63_FONT_FILE_OPEN = 8u,
    FX_Z63_FONT_FILE_SIZE = 9u,
    FX_Z63_FONT_FILE_READ = 10u,
    FX_Z63_FONT_FILE_CLOSE = 11u,
    FX_Z63_FONT_MATCH = 12u
};
/* Followed by 1..512 HIF bytes. Reply bit i matches retained handle i + 1. */
typedef struct { uint32_t file_size, offset; } FxZ63FontMatch;
typedef struct { uint32_t handle, reserved; } FxZ63FontHandle;
typedef struct { uint32_t bytes, reserved; } FxZ63FontAlloc;
typedef struct { uint32_t handle, offset, size, reserved; } FxZ63FontChunk;
typedef struct { uint32_t handle, hif_size, reserved, reserved2; } FxZ63FontPrepare;
typedef struct { uint32_t file, offset, size, reserved; } FxZ63FontRead;
typedef struct { uint32_t active, cache_count, handle, active_size; } FxZ63FontStatus;
_Static_assert(sizeof(FxZ63FontHandle) == 8u, "Z63 font handle ABI");
_Static_assert(sizeof(FxZ63FontChunk) == 16u, "Z63 font chunk ABI");
_Static_assert(sizeof(FxZ63FontRead) == 16u, "Z63 font read ABI");
_Static_assert(sizeof(FxZ63FontStatus) == 16u, "Z63 font status ABI");

struct z63_font_block_hdr {
    uint64_t ram_ptrs[Z63_FONT_TABLE_ENTRIES];
    uint32_t ram_sizes[Z63_FONT_TABLE_ENTRIES];
    uint32_t magic;
    uint32_t hif_size;
    uint64_t stock_ptrs_va;
    uint64_t stock_sizes_va;
    void *raw_alloc;
};
_Static_assert(sizeof(struct z63_font_block_hdr) == 0x140u, "block header must be 320 B");

struct z63_font_cache_entry {
    uint64_t handle;
    uint32_t fid;
    uint32_t _pad0;
    uint64_t font_ptr;
    uint32_t font_size;
    uint32_t _pad1[3];
};
_Static_assert(sizeof(struct z63_font_cache_entry) == 0x28u, "font cache entry 40 B");

/* --- camera.plugin.callback v1 --- */
#define FX_Z63_CALLBACK_BINDING "camera.plugin.callback"
#define FX_Z63_CALLBACK_VERSION 1u
enum { FX_Z63_CB_ZH_FONT = 1u, FX_Z63_CB_AI_MODEL = 2u, FX_Z63_CB_FN3 = 3u };
enum { FX_Z63_CB_ATTACH = 0u, FX_Z63_CB_POLL = 1u, FX_Z63_CB_ACK = 2u, FX_Z63_CB_DETACH = 3u };
typedef struct { uint32_t feature, reserved; } FxZ63CallbackFeature;
typedef struct { uint32_t feature, sequence, result, reserved; } FxZ63CallbackAck;
_Static_assert(sizeof(FxZ63CallbackFeature) == 8u, "Z63 callback feature ABI");
_Static_assert(sizeof(FxZ63CallbackAck) == 16u, "Z63 callback ack ABI");

/* --- camera.card.config v1 --- */
#define FX_Z63_CARD_CONFIG_BINDING "camera.card.config"
#define FX_Z63_CARD_CONFIG_VERSION 1u
#define FX_Z63_CARD_CONFIG_RECORD_BYTES 248u
#define FX_Z63_CARD_CONFIG_PATH_LUT_CFG 1u
#define FX_Z63_CARD_CONFIG_PATH_PLUGIN 2u
enum { FX_Z63_CARD_CONFIG_READ = 0u, FX_Z63_CARD_CONFIG_WRITE = 1u };
typedef struct {
    uint32_t path, bytes, step, rc;
    uint8_t record[FX_Z63_CARD_CONFIG_RECORD_BYTES];
} FxZ63CardConfigRecord;
_Static_assert(sizeof(FxZ63CardConfigRecord) == 264u, "Z63 card config ABI");

/* --- z63.file v1 --- */
#define FX_Z63_FILE_BINDING "z63.file"
#define FX_Z63_FILE_VERSION 1u

#endif
