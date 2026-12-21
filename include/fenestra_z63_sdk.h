#ifndef FENESTRA_PUBLIC_Z63_SDK_H
#define FENESTRA_PUBLIC_Z63_SDK_H
#include "fenestra_sdk.h"
/* Z6III (C 2.01) Port bindings served from P_236BBD.BIN. Open by name with
 * fx_sdk_open(); every call submits one copied exchange, so take the reply
 * before the next call. Both services are default-off behind the Fenestra
 * feature gate and refuse every call before APP_READY. */

/* z63.tone v1: GET/SET of a closed whitelist of scalar movie-setting keys
 * (file type, H.265/ProRes tone, View Assist, monitor volume, N-RAW tier,
 * N-Log NR). A key outside the whitelist answers FX_CAPABILITY and never
 * reaches the native accessor. The reply to GET carries the uint32 value. */
#define FX_Z63_TONE_BINDING "z63.tone"
#define FX_Z63_TONE_VERSION 1u
enum { FX_Z63_TONE_GET=0u,FX_Z63_TONE_SET=1u };
/* The complete closed key whitelist; no other key is accepted. */
#define FX_Z63_TONE_KEY_FILE_TYPE       0x06000f06u /* movie file type */
#define FX_Z63_TONE_KEY_TONE_PRORES     0x06000f3du /* ProRes tone */
#define FX_Z63_TONE_KEY_TONE_H265       0x06000f3eu /* H.265 tone */
#define FX_Z63_TONE_KEY_VIEW_ASSIST     0x06001862u /* View Assist on/off */
#define FX_Z63_TONE_KEY_MONITOR_VOLUME  0x03000f33u
#define FX_Z63_TONE_KEY_NRAW_QUALITY    0x05000f55u
#define FX_Z63_TONE_KEY_NLOG_NR_LEVEL   0x40000301u

static inline FxResult fx_sdk_z63_tone(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t get_or_set,uint32_t key,uint32_t value) {
    if((get_or_set!=FX_Z63_TONE_GET && get_or_set!=FX_Z63_TONE_SET) || (get_or_set==FX_Z63_TONE_GET && value))
        return FX_ARGUMENT;
    const uint32_t request[2]={key,value};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,get_or_set,0u,request,sizeof(request));
}

/* z63.file v1: read-only file access strictly below A:\FENESTRA\. It shares
 * the card.files wire ABI (FX_FILE_OPEN/READ/CLOSE/QUERY; handle in
 * FxFileRequest.handle) but accepts relative names only: a drive letter or
 * leading separator is refused, and "..", control and wildcard characters
 * are rejected by the provider. Write modes answer FX_CAPABILITY. */
#define FX_Z63_FILE_BINDING "z63.file"
#define FX_Z63_FILE_VERSION 1u

static inline FxResult fx_sdk_z63_file_open(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,const char *name) {
    FxFileRequest request={0u,0u,FX_FILE_READ_ONLY,{0}};
    if(!name)return FX_ARGUMENT;
    uint32_t n=0u;while(n<sizeof(request.name) && name[n]){request.name[n]=name[n];++n;}
    if(!n || n==sizeof(request.name) || name[n])return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_FILE_OPEN,0u,&request,sizeof(request));
}

/* z63.log_curve v1: detect/apply/restore the three H.265 Log types and a
 * bounded 229-point custom curve. The Port supplies its own native backend;
 * EL0 sends only the type and curve values, never an address or callback. */
#define FX_Z63_LOG_CURVE_BINDING "z63.log_curve"
#define FX_Z63_LOG_CURVE_VERSION 1u
#define FX_Z63_LOG_CURVE_POINTS 229u
#define FX_Z63_LOG_CURVE_NLOG 0u
#define FX_Z63_LOG_CURVE_SLOG3 1u
#define FX_Z63_LOG_CURVE_LOG3G10 2u
enum { FX_Z63_LOG_CURVE_DETECT=0u,FX_Z63_LOG_CURVE_APPLY=1u,
       FX_Z63_LOG_CURVE_APPLY_CUSTOM=2u,FX_Z63_LOG_CURVE_RESTORE=3u };
typedef struct { uint32_t type,reserved; } FxZ63LogCurveRequest;
typedef struct { uint32_t type,reserved; uint16_t curve[FX_Z63_LOG_CURVE_POINTS]; } FxZ63LogCurveCustom;
_Static_assert(sizeof(FxZ63LogCurveRequest)==8u,"Z63 log curve request ABI");
_Static_assert(sizeof(FxZ63LogCurveCustom)==468u,"Z63 log curve custom ABI");
static inline FxResult fx_sdk_z63_log_curve_detect(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_LOG_CURVE_DETECT,0u,0,0u);
}
static inline FxResult fx_sdk_z63_log_curve_apply(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t type) {
    const FxZ63LogCurveRequest request={type,0u};
    if(type>FX_Z63_LOG_CURVE_LOG3G10)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_LOG_CURVE_APPLY,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_log_curve_custom(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t type,const uint16_t curve[FX_Z63_LOG_CURVE_POINTS]) {
    FxZ63LogCurveCustom request={type,0u,{0}};
    if(!curve || type>FX_Z63_LOG_CURVE_LOG3G10)return FX_ARGUMENT;
    for(uint32_t i=0u;i<FX_Z63_LOG_CURVE_POINTS;++i)request.curve[i]=curve[i];
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_LOG_CURVE_APPLY_CUSTOM,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_log_curve_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t type) {
    const FxZ63LogCurveRequest request={type,0u};
    if(type>FX_Z63_LOG_CURVE_LOG3G10)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_LOG_CURVE_RESTORE,0u,&request,sizeof(request));
}

/* z63.view_assist v1: query table presence and control the custom View Assist
 * record. QUERY reports only 0/1 availability, never the Port table address. */
#define FX_Z63_VIEW_ASSIST_BINDING "z63.view_assist"
#define FX_Z63_VIEW_ASSIST_VERSION 1u
#define FX_Z63_VIEW_ASSIST_TABLE_MATRIX 0u
#define FX_Z63_VIEW_ASSIST_TABLE_CURVE_A 1u
#define FX_Z63_VIEW_ASSIST_TABLE_CURVE_B 2u
enum { FX_Z63_VIEW_ASSIST_QUERY=0u,FX_Z63_VIEW_ASSIST_SYNC=1u,
       FX_Z63_VIEW_ASSIST_RESTORE=2u,FX_Z63_VIEW_ASSIST_INVALIDATE=3u };
typedef struct { uint32_t table,reserved; } FxZ63ViewAssistQuery;
typedef struct { uint32_t log_type,reserved; } FxZ63ViewAssistSync;
_Static_assert(sizeof(FxZ63ViewAssistQuery)==8u,"Z63 view assist query ABI");
_Static_assert(sizeof(FxZ63ViewAssistSync)==8u,"Z63 view assist sync ABI");
static inline FxResult fx_sdk_z63_view_assist_query(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t table) {
    const FxZ63ViewAssistQuery request={table,0u};
    if(table>FX_Z63_VIEW_ASSIST_TABLE_CURVE_B)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIEW_ASSIST_QUERY,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_view_assist_sync(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t log_type) {
    const FxZ63ViewAssistSync request={log_type,0u};
    if(log_type>FX_Z63_LOG_CURVE_LOG3G10)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIEW_ASSIST_SYNC,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_view_assist_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIEW_ASSIST_RESTORE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_view_assist_invalidate(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIEW_ASSIST_INVALIDATE,0u,0,0u);
}

/* z63.menu v1: register a catalog menu row by id and operate it through an
 * opaque nonzero slot token. No descriptor pointer or row handle is exposed. */
#define FX_Z63_MENU_BINDING "z63.menu"
#define FX_Z63_MENU_VERSION 1u
enum { FX_Z63_MENU_REGISTER=0u,FX_Z63_MENU_SHOW=1u,
       FX_Z63_MENU_UNREGISTER=2u,FX_Z63_MENU_DISPATCH=3u };
typedef struct { uint32_t id_code,reserved; } FxZ63MenuRegister;
typedef struct { uint32_t handle,visible; } FxZ63MenuShow;
typedef struct { uint32_t handle,reserved; } FxZ63MenuHandle;
typedef struct { uint32_t handle,event,value,reserved; } FxZ63MenuDispatch;
_Static_assert(sizeof(FxZ63MenuRegister)==8u,"Z63 menu register ABI");
_Static_assert(sizeof(FxZ63MenuShow)==8u,"Z63 menu show ABI");
_Static_assert(sizeof(FxZ63MenuHandle)==8u,"Z63 menu handle ABI");
_Static_assert(sizeof(FxZ63MenuDispatch)==16u,"Z63 menu dispatch ABI");
static inline FxResult fx_sdk_z63_menu_register(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t id_code) {
    const FxZ63MenuRegister request={id_code,0u};
    if(!id_code)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MENU_REGISTER,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_show(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t handle,uint32_t visible) {
    const FxZ63MenuShow request={handle,visible};
    if(!handle || visible>1u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MENU_SHOW,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_unregister(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t handle) {
    const FxZ63MenuHandle request={handle,0u};
    if(!handle)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MENU_UNREGISTER,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_menu_dispatch(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t handle,uint32_t event,uint32_t value) {
    const FxZ63MenuDispatch request={handle,event,value,0u};
    if(!handle)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MENU_DISPATCH,0u,&request,sizeof(request));
}

/* z63.gate v1: inspect and change registered feature switches by numeric id.
 * PERSIST keeps the service's own APP_READY and booted checks. */
#define FX_Z63_GATE_BINDING "z63.gate"
#define FX_Z63_GATE_VERSION 1u
enum { FX_Z63_GATE_GET=0u,FX_Z63_GATE_SET=1u,
       FX_Z63_GATE_PERSIST=2u,FX_Z63_GATE_RESTORE_FACTORY=3u };
typedef struct { uint32_t id_code,value; } FxZ63GateRequest;
_Static_assert(sizeof(FxZ63GateRequest)==8u,"Z63 gate request ABI");
static inline FxResult fx_sdk_z63_gate_get(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t id_code) {
    const FxZ63GateRequest request={id_code,0u};
    if(!id_code)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_GET,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_set(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t id_code,uint32_t on) {
    const FxZ63GateRequest request={id_code,on};
    if(!id_code || on>1u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_SET,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_persist(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_PERSIST,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gate_restore_factory(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_RESTORE_FACTORY,0u,0,0u);
}

/* z63.prores v1: apply/restore the bounded ProRes grade and evaluate one row
 * bitrate calculation from three scalar keys. Addresses never cross the ABI. */
#define FX_Z63_PRO_RES_BINDING "z63.prores"
#define FX_Z63_PRO_RES_VERSION 1u
#define FX_Z63_PRO_RES_GRADE_HQ 0u
#define FX_Z63_PRO_RES_GRADE_422 1u
#define FX_Z63_PRO_RES_GRADE_LT 2u
#define FX_Z63_PRO_RES_GRADE_PROXY 3u
enum { FX_Z63_PRO_RES_APPLY=0u,FX_Z63_PRO_RES_RESTORE=1u,FX_Z63_PRO_RES_ROW_BPS=2u };
typedef struct { uint32_t value,reserved; } FxZ63ProResRequest;
typedef struct { uint64_t row_key0,row_key1,stock_bps; } FxZ63ProResRowBps;
_Static_assert(sizeof(FxZ63ProResRequest)==8u,"Z63 ProRes request ABI");
_Static_assert(sizeof(FxZ63ProResRowBps)==24u,"Z63 ProRes row ABI");
static inline FxResult fx_sdk_z63_prores_apply(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t value) {
    const FxZ63ProResRequest request={value,0u};
    if(value>FX_Z63_PRO_RES_GRADE_PROXY)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_APPLY,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_prores_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_RESTORE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_prores_row_bps(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint64_t row_key0,uint64_t row_key1,uint64_t stock_bps) {
    const FxZ63ProResRowBps request={row_key0,row_key1,stock_bps};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_ROW_BPS,0u,&request,sizeof(request));
}

/* z63.nraw v1: set or clear the bounded N-RAW tier using the binding's own
 * owner/token lease. The raw stock-budget callback is intentionally not part
 * of the EL0 ABI. */
#define FX_Z63_NRAW_BINDING "z63.nraw"
#define FX_Z63_NRAW_VERSION 1u
#define FX_Z63_NRAW_TIER_BASIC 0u
#define FX_Z63_NRAW_TIER_FINE 1u
#define FX_Z63_NRAW_TIER_NORMAL 2u
#define FX_Z63_NRAW_TIER_HIGH 3u
enum { FX_Z63_NRAW_TIER=0u,FX_Z63_NRAW_RESTORE=1u };
typedef struct { uint32_t tier,reserved; } FxZ63NrawRequest;
_Static_assert(sizeof(FxZ63NrawRequest)==8u,"Z63 N-RAW request ABI");
static inline FxResult fx_sdk_z63_nraw_tier(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t tier) {
    const FxZ63NrawRequest request={tier,0u};
    if(tier>FX_Z63_NRAW_TIER_HIGH)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NRAW_TIER,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_nraw_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NRAW_RESTORE,0u,0,0u);
}

/* z63.nlog_nr v1: apply or restore one bounded N-Log High ISO NR level.
 * The Port keeps the saved stock value and refuses while recording or when
 * the N-Log NR feature is not enabled. */
#define FX_Z63_NLOG_NR_BINDING "z63.nlog_nr"
#define FX_Z63_NLOG_NR_VERSION 1u
#define FX_Z63_NLOG_NR_LEVEL_OFF 0u
#define FX_Z63_NLOG_NR_LEVEL_LOW 1u
#define FX_Z63_NLOG_NR_LEVEL_NORMAL 2u
#define FX_Z63_NLOG_NR_LEVEL_HIGH 3u
enum { FX_Z63_NLOG_NR_APPLY=0u,FX_Z63_NLOG_NR_RESTORE=1u };
typedef struct { uint32_t level,reserved; } FxZ63NlogNrRequest;
_Static_assert(sizeof(FxZ63NlogNrRequest)==8u,"Z63 N-Log NR request ABI");
static inline FxResult fx_sdk_z63_nlog_nr_apply(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t level) {
    const FxZ63NlogNrRequest request={level,0u};
    if(level>FX_Z63_NLOG_NR_LEVEL_HIGH)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NLOG_NR_APPLY,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_nlog_nr_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NLOG_NR_RESTORE,0u,0,0u);
}

/* z63.raw.precapture v1: read-only scalar snapshot of the RAW pre-capture
 * policy and ring counters. No strip, frame, metadata or buffer address is
 * returned. frame_mode is one of the RAW_PRECAPTURE_FRAME_* values below. */
#define FX_Z63_RAW_PRECAPTURE_BINDING "z63.raw.precapture"
#define FX_Z63_RAW_PRECAPTURE_VERSION 1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG 0u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW 1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_JPEG 3u
enum { FX_Z63_RAW_PRECAPTURE_STATUS=0u };
typedef struct {
    uint32_t allowed,release,quality,compression,frame_mode,hsfc;
    uint32_t ring_used,ring_rejected,admitted,kept,published,refused,last_refused;
} FxZ63RawPrecaptureStatus;
_Static_assert(sizeof(FxZ63RawPrecaptureStatus)==52u,"Z63 RAW pre-capture status ABI");
static inline FxResult fx_sdk_z63_raw_precapture_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RAW_PRECAPTURE_STATUS,0u,0,0u);
}

/* camera.photo.pixel_shift v1: inspect and edit bounded group selection.
 * Paths and work buffers stay in the Port; the EL0 ABI carries only counters,
 * the selected frame index and scalar state. RUN is deliberately not exposed. */
#define FX_Z63_PIXEL_SHIFT_BINDING "camera.photo.pixel_shift"
#define FX_Z63_PIXEL_SHIFT_VERSION 1u
#define FX_Z63_PIXEL_SHIFT_MAX_FRAMES 32u
enum { FX_Z63_PIXEL_SHIFT_STATUS=0u,FX_Z63_PIXEL_SHIFT_CYCLE_SIZE=1u,
       FX_Z63_PIXEL_SHIFT_CLEAR=2u,FX_Z63_PIXEL_SHIFT_TOGGLE=3u };
typedef struct { uint32_t index,reserved; } FxZ63PixelShiftToggle;
typedef struct {
    uint32_t allowed,group_size,frame_count,selected,busy,merge_state,last_result;
    uint32_t progress_staged,progress_total;
} FxZ63PixelShiftStatus;
_Static_assert(sizeof(FxZ63PixelShiftToggle)==8u,"Z63 pixel shift toggle ABI");
_Static_assert(sizeof(FxZ63PixelShiftStatus)==36u,"Z63 pixel shift status ABI");
static inline FxResult fx_sdk_z63_pixel_shift_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_cycle_size(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_CYCLE_SIZE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_CLEAR,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_toggle(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t index) {
    const FxZ63PixelShiftToggle request={index,0u};
    if(index>=FX_Z63_PIXEL_SHIFT_MAX_FRAMES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_TOGGLE,0u,&request,sizeof(request));
}

/* camera.photo.tools v2: the plugin owns every still-photo policy (selection
 * state machine, transactions, crop/ROI geometry, menu and XMP packets). The
 * Port keeps only trust boundaries: preimage checks, stock write primitives
 * with read-back, ordinary/release/busy admission and the fixed firmware
 * hooks, which read the plugin's published configuration. Every exchange is a
 * fixed little-endian struct of scalars; no address crosses the ABI. */
#define FX_Z63_PHOTO_TOOLS_BINDING "camera.photo.tools"
#define FX_Z63_PHOTO_TOOLS_VERSION 2u
#define FX_Z63_PHOTO_TOOLS_SDR_JPEG 0u
#define FX_Z63_PHOTO_TOOLS_SDR_HEIF 1u
#define FX_Z63_PHOTO_TOOLS_AREA_FX 0u
#define FX_Z63_PHOTO_TOOLS_AREA_DX 1u
#define FX_Z63_PHOTO_TOOLS_AREA_16_9 4u
#define FX_Z63_PHOTO_TOOLS_AREA_1_1 8u
/* Private wide selectors; never written to the stock ImageFrame key. */
#define FX_Z63_PHOTO_TOOLS_AREA_239 3u
#define FX_Z63_PHOTO_TOOLS_AREA_6524 6u
#define FX_Z63_PHOTO_TOOLS_XMP_CHUNK 512u
enum { FX_Z63_PHOTO_TOOLS_STATUS=0u,FX_Z63_PHOTO_TOOLS_WRITE_AREA=1u,
       FX_Z63_PHOTO_TOOLS_WRITE_TONE=2u,FX_Z63_PHOTO_TOOLS_RESTORE=3u,
       FX_Z63_PHOTO_TOOLS_REPORT=4u,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG=5u,
       FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP=6u,FX_Z63_PHOTO_TOOLS_XMP_COMMIT=7u };
/* Port observation only. The plugin derives menu/route readiness itself. */
#define FX_Z63_PT_F_ADMITTED      1u   /* master on + feature allowed */
#define FX_Z63_PT_F_PREIMAGE      2u   /* menu/setting preimages hold */
#define FX_Z63_PT_F_SDR_PREIMAGE  4u   /* SDR HEIF encode-chain preimages hold */
#define FX_Z63_PT_F_ROUTEB_PREIMAGE 8u /* Route B route preimages hold */
#define FX_Z63_PT_F_ORDINARY      16u  /* release mode <= 2 */
#define FX_Z63_PT_F_RECORD_BUSY   32u
#define FX_Z63_PT_F_ROUTEB_BUFFER_BUSY 64u
#define FX_Z63_PT_F_BOOTED        128u /* APP_READY passed; card/config allowed */
#define FX_Z63_PT_F_SDR_WIRED     256u /* build has the SDR HEIF route */
typedef struct {
    uint32_t flags,stock_area,tone_mode,release_mode,stock_sdr_heif,reserved;
} FxZ63PhotoToolsStatus;
/* Plugin-owned decisions that Port hooks and the Port menu projection read. */
#define FX_Z63_PT_R_SDR_HEIF        1u
#define FX_Z63_PT_R_RAW_UNCROPPED   2u
#define FX_Z63_PT_R_ROUTEB_ACTIVE   4u
#define FX_Z63_PT_R_WIDE_DIRTY      8u  /* stock ImageFrame currently forced to FX */
#define FX_Z63_PT_R_SDR_READY       16u /* plugin verified tone=SDR, ordinary, not busy */
/* Catalog feature id (z63_feature_catalog) used for menu registration and
 * for routing Port menu callbacks back to this plugin. */
#define FX_Z63_PHOTO_TOOLS_FEATURE_ID 21u
#define FX_Z63_MENU_FEATURE_PHOTO_TOOLS FX_Z63_PHOTO_TOOLS_FEATURE_ID
/* FX_EVENT_ACTION values the Port menu posts to the plugin. The plugin owns
 * what each one does; the Port only forwards the user's choice. */
#define FX_Z63_PT_ACT_SDR_JPEG    1u
#define FX_Z63_PT_ACT_SDR_HEIF    2u
#define FX_Z63_PT_ACT_AREA_FX     3u
#define FX_Z63_PT_ACT_AREA_DX     4u
#define FX_Z63_PT_ACT_AREA_16_9   5u
#define FX_Z63_PT_ACT_AREA_1_1    6u
#define FX_Z63_PT_ACT_RAW_TOGGLE  7u
#define FX_Z63_PT_ACT_RESTORE     8u
#define FX_Z63_PT_ACT_WIDE_239    9u
#define FX_Z63_PT_ACT_WIDE_6524   10u
#define FX_Z63_PT_ACT_AREA_ENTER  11u   /* menu opened: re-sync stock area */
typedef struct {
    uint32_t flags,image_area,selected_custom,wide_stage,wide_failed_stage,reserved;
} FxZ63PhotoToolsReport;
/* Route B geometry published by the plugin after its own pt_* validation.
 * roi is the full-frame crop; lv_ratio fits the live view; af_origin/limit
 * shift and clamp the stock 8.8 fixed-point AF corners. */
typedef struct {
    uint32_t selector;              /* 0 none, 239, 6524 */
    uint32_t roi_x,roi_y,roi_w,roi_h;
    uint32_t lv_num,lv_den;
    uint32_t af_x,af_y,af_w,af_h;   /* same rectangle as roi, in sensor px */
} FxZ63PhotoToolsRouteB;
/* Chunked XMP packet upload. offset is byte-exact and chunks must be
 * contiguous; COMMIT fails unless exactly total bytes arrived and the packet
 * carries the XMP packet begin/end markers. Packet content is plugin policy;
 * the Port only proves the upload is complete before any NEF hook uses it. */
typedef struct {
    uint32_t offset,total,aspect,width,height;
    uint8_t data[FX_Z63_PHOTO_TOOLS_XMP_CHUNK];
} FxZ63PhotoToolsXmpChunk;
typedef struct { uint32_t value,reserved; } FxZ63PhotoToolsRequest;
_Static_assert(sizeof(FxZ63PhotoToolsStatus)==24u,"Z63 photo tools status ABI");
_Static_assert(sizeof(FxZ63PhotoToolsReport)==24u,"Z63 photo tools report ABI");
_Static_assert(sizeof(FxZ63PhotoToolsRouteB)==44u,"Z63 photo tools routeb ABI");
_Static_assert(sizeof(FxZ63PhotoToolsXmpChunk)==532u,"Z63 photo tools xmp ABI");
_Static_assert(sizeof(FxZ63PhotoToolsRequest)==8u,"Z63 photo tools request ABI");
static inline FxResult fx_sdk_z63_photo_tools_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_tools_write_area(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t area) {
    const FxZ63PhotoToolsRequest request={area,0u};
    if(area>FX_Z63_PHOTO_TOOLS_AREA_1_1)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_WRITE_AREA,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_tools_write_tone(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t mode) {
    const FxZ63PhotoToolsRequest request={mode,0u};
    if(mode>1u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_WRITE_TONE,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_tools_restore(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_RESTORE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_tools_report(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63PhotoToolsReport *report) {
    if(!report)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_REPORT,0u,
                           report,sizeof(*report));
}
static inline FxResult fx_sdk_z63_photo_tools_routeb_config(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63PhotoToolsRouteB *config) {
    if(!config)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,0u,
                           config,sizeof(*config));
}
static inline FxResult fx_sdk_z63_photo_tools_xmp_chunk(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63PhotoToolsXmpChunk *chunk) {
    if(!chunk || !chunk->total || chunk->offset>=chunk->total)return FX_ARGUMENT;
    uint32_t bytes=chunk->total-chunk->offset;
    if(bytes>FX_Z63_PHOTO_TOOLS_XMP_CHUNK)bytes=FX_Z63_PHOTO_TOOLS_XMP_CHUNK;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP,0u,
                           chunk,(uint32_t)offsetof(FxZ63PhotoToolsXmpChunk,data)+bytes);
}
static inline FxResult fx_sdk_z63_photo_tools_xmp_commit(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,uint32_t aspect,uint32_t width,uint32_t height) {
    FxZ63PhotoToolsXmpChunk request={0u,0u,aspect,width,height,{0}};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_XMP_COMMIT,0u,
                           &request,(uint32_t)offsetof(FxZ63PhotoToolsXmpChunk,data));
}

/* camera.photo.enhance v1: bounded exposure-smoothing and long-exposure
 * dark-current choices. The Port validates ordinary photo mode, preimages,
 * recording state and persistence before applying a selection. */
#define FX_Z63_PHOTO_ENHANCE_BINDING "camera.photo.enhance"
#ifndef FX_Z63_PHOTO_ENHANCE_VERSION
#define FX_Z63_PHOTO_ENHANCE_VERSION 1u
#endif
#define FX_Z63_PHOTO_ENHANCE_FLICKER_OFF 0u
#define FX_Z63_PHOTO_ENHANCE_FLICKER_LOW 1u
#define FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH 2u
#define FX_Z63_PHOTO_ENHANCE_DARK_STOCK 0u
#define FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED 1u
enum { FX_Z63_PHOTO_ENHANCE_STATUS=0u,FX_Z63_PHOTO_ENHANCE_SELECT_FLICKER=1u,
       FX_Z63_PHOTO_ENHANCE_SELECT_DARK_CURRENT=2u,FX_Z63_PHOTO_ENHANCE_RESTORE=3u };
typedef struct { uint32_t level,reserved; } FxZ63PhotoEnhanceRequest;
typedef struct { uint32_t menu_allowed,flicker,dark_current,reserved; } FxZ63PhotoEnhanceStatus;
_Static_assert(sizeof(FxZ63PhotoEnhanceRequest)==8u,"Z63 photo enhance request ABI");
_Static_assert(sizeof(FxZ63PhotoEnhanceStatus)==16u,"Z63 photo enhance status ABI");
static inline FxResult fx_sdk_z63_photo_enhance_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_enhance_select_flicker(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t level) {
    const FxZ63PhotoEnhanceRequest request={level,0u};
    if(level>FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_SELECT_FLICKER,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_enhance_select_dark_current(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,uint32_t level) {
    const FxZ63PhotoEnhanceRequest request={level,0u};
    if(level>FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_SELECT_DARK_CURRENT,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_enhance_restore(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_RESTORE,0u,0,0u);
}

/* z63.opengate v1: Open Gate (3:2 full-sensor) recording for N-RAW, ProRes
 * 422, ProRes RAW and H.265 8/10-bit, behind the default-off
 * "nraw_opengate" switch. Every exchange carries numbers only: a movie file
 * type code (N-RAW 6, ProRes 422 4, ProRes RAW 5, H.265 8-bit 2, 10-bit 3),
 * a plan kind (FX_Z63_OG_KIND_*) and a rate code (FX_Z63_OG_RATE_*). The
 * stock rate row and the MOV sample description object stay in the Port; a
 * plugin never receives an address. SELECT/CLEAR refuse while recording
 * (FX_BUSY) and when the switch is off for that file type
 * (FX_CAPABILITY). ProRes RAW 6K 30p and 50p/60p stay closed and answer
 * FX_CAPABILITY. Every request struct is a fixed 16-byte all-uint32 layout
 * so it needs no padding rule; bitrates travel as a little-endian
 * (low, high) uint32 pair. */
#define FX_Z63_OPENGATE_BINDING "z63.opengate"
#define FX_Z63_OPENGATE_VERSION 1u
#define FX_Z63_OG_FILE_H265_8BIT 2u
#define FX_Z63_OG_FILE_H265_10BIT 3u
#define FX_Z63_OG_FILE_PRORES_422 4u
#define FX_Z63_OG_FILE_PRORES_RAW 5u
#define FX_Z63_OG_FILE_NRAW 6u
#define FX_Z63_OG_KIND_OFF 0u
#define FX_Z63_OG_KIND_H265 2u
#define FX_Z63_OG_KIND_4K 4u
#define FX_Z63_OG_KIND_6K 6u
#define FX_Z63_OG_RATE_30 6u
#define FX_Z63_OG_RATE_25 7u
#define FX_Z63_OG_RATE_24 8u
enum { FX_Z63_OPENGATE_STATUS=0u, FX_Z63_OPENGATE_SELECT=1u, FX_Z63_OPENGATE_CLEAR=2u,
       FX_Z63_OPENGATE_FILE_ALLOWED=3u, FX_Z63_OPENGATE_RECORD_HEIGHT=4u,
       FX_Z63_OPENGATE_PRORES_ROW_BPS=5u };
typedef struct { uint32_t file_type,kind,rate,reserved; } FxZ63OpenGateSelect;
typedef struct { uint32_t file_type,kind,reserved,open_height; } FxZ63OpenGateHeight;
typedef struct { uint32_t file_type,kind; uint32_t bps[2]; } FxZ63OpenGateRowBps;
typedef struct {
    uint32_t file_type,allowed,kind,rate;
    uint32_t plan_kind,latched_file_type,reserved,reserved2;
} FxZ63OpenGateStatus;
_Static_assert(sizeof(FxZ63OpenGateSelect)==16u,"Z63 Open Gate select ABI");
_Static_assert(sizeof(FxZ63OpenGateHeight)==16u,"Z63 Open Gate height ABI");
_Static_assert(sizeof(FxZ63OpenGateRowBps)==16u,"Z63 Open Gate row ABI");
_Static_assert(sizeof(FxZ63OpenGateStatus)==32u,"Z63 Open Gate status ABI");
/* STATUS and FILE_ALLOWED both take a select-shaped request. */
static inline FxResult fx_sdk_z63_opengate_select(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file_type,uint32_t kind,uint32_t rate) {
    const FxZ63OpenGateSelect request={file_type,kind,rate,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_SELECT,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_opengate_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file_type) {
    const FxZ63OpenGateSelect request={file_type,0u,0u,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_STATUS,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_opengate_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_CLEAR,0u,0,0u);
}
static inline FxResult fx_sdk_z63_opengate_file_allowed(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file_type,uint32_t kind,uint32_t rate) {
    const FxZ63OpenGateSelect request={file_type,kind,rate,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_FILE_ALLOWED,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_opengate_record_height(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file_type,uint32_t kind) {
    const FxZ63OpenGateHeight request={file_type,kind,0u,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_RECORD_HEIGHT,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_opengate_prores_row_bps(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file_type,uint32_t kind,uint64_t stock_bps) {
    const FxZ63OpenGateRowBps request={
        file_type,kind,{(uint32_t)stock_bps,(uint32_t)(stock_bps>>32)}};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_PRORES_ROW_BPS,0u,&request,sizeof(request));
}

/* z63.dehaze is deferred. */
#endif
