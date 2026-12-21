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

/* z63.photo.tools v1: bounded still-photo tool state and selection. The Port
 * applies only the four stock image areas; retired/non-stock identities remain
 * fail-closed. */
#define FX_Z63_PHOTO_TOOLS_BINDING "z63.photo.tools"
#define FX_Z63_PHOTO_TOOLS_VERSION 1u
#define FX_Z63_PHOTO_TOOLS_SDR_JPEG 0u
#define FX_Z63_PHOTO_TOOLS_SDR_HEIF 1u
#define FX_Z63_PHOTO_TOOLS_AREA_FX 0u
#define FX_Z63_PHOTO_TOOLS_AREA_DX 1u
#define FX_Z63_PHOTO_TOOLS_AREA_16_9 4u
#define FX_Z63_PHOTO_TOOLS_AREA_1_1 8u
enum { FX_Z63_PHOTO_TOOLS_STATUS=0u,FX_Z63_PHOTO_TOOLS_SELECT_SDR=1u,
       FX_Z63_PHOTO_TOOLS_SELECT_AREA=2u,FX_Z63_PHOTO_TOOLS_TOGGLE_RAW=3u,
       FX_Z63_PHOTO_TOOLS_RESTORE=4u };
typedef struct { uint32_t value,reserved; } FxZ63PhotoToolsRequest;
typedef struct {
    uint32_t menu_allowed,sdr_heif,raw_uncropped,image_area;
    uint32_t ordinary_mode,routeb_active,sdr_route_ready,reserved;
} FxZ63PhotoToolsStatus;
_Static_assert(sizeof(FxZ63PhotoToolsRequest)==8u,"Z63 photo tools request ABI");
_Static_assert(sizeof(FxZ63PhotoToolsStatus)==32u,"Z63 photo tools status ABI");
static inline FxResult fx_sdk_z63_photo_tools_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_tools_select_sdr(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t mode) {
    const FxZ63PhotoToolsRequest request={mode,0u};
    if(mode>FX_Z63_PHOTO_TOOLS_SDR_HEIF)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_SELECT_SDR,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_tools_select_area(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t area) {
    const FxZ63PhotoToolsRequest request={area,0u};
    if(area>FX_Z63_PHOTO_TOOLS_AREA_1_1)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_SELECT_AREA,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_tools_toggle_raw(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_TOGGLE_RAW,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_tools_restore(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_TOOLS_RESTORE,0u,0,0u);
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

/* z63.callbacks v1: Port-originated lifecycle requests delivered to a plugin.
 * The plugin owns the work; Port keeps only a feature tag, request sequence,
 * ACK result and bounded wait. One feature may be attached by one live owner. */
#define FX_Z63_CALLBACK_BINDING "camera.plugin.callback"
#define FX_Z63_CALLBACK_VERSION 1u
enum { FX_Z63_CB_ZH_FONT=1u, FX_Z63_CB_AI_MODEL=2u, FX_Z63_CB_FN3=3u };
enum { FX_Z63_CB_ATTACH=0u, FX_Z63_CB_POLL=1u, FX_Z63_CB_ACK=2u, FX_Z63_CB_DETACH=3u };
enum { FX_Z63_CB_FONT_BOOT=1u, FX_Z63_CB_FONT_APPLY=2u, FX_Z63_CB_FONT_RESTORE=3u,
       FX_Z63_CB_AI_ROLLBACK=10u, FX_Z63_CB_FN3_BOOT=20u, FX_Z63_CB_FN3_RESTORE=21u,
       FX_Z63_CB_FN3_ARM=22u, FX_Z63_CB_FN3_ROLLBACK=23u, FX_Z63_CB_FN3_RESET=24u };
typedef struct { uint32_t feature,reserved; } FxZ63CallbackFeature;
typedef struct { uint32_t feature,sequence,result,reserved; } FxZ63CallbackAck;
_Static_assert(sizeof(FxZ63CallbackFeature)==8u,"Z63 callback feature ABI");
_Static_assert(sizeof(FxZ63CallbackAck)==16u,"Z63 callback ack ABI");
static inline FxResult fx_sdk_z63_callback_attach(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature) {
    const FxZ63CallbackFeature request={feature,0u};
    if(!feature)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_ATTACH,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_callback_poll(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature) {
    const FxZ63CallbackFeature request={feature,0u};
    if(!feature)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_POLL,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_callback_ack(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature,uint32_t sequence,int32_t result) {
    const FxZ63CallbackAck request={feature,sequence,(uint32_t)result,0u};
    if(!feature || !sequence)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_ACK,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_callback_detach(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t feature) {
    const FxZ63CallbackFeature request={feature,0u};
    if(!feature)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CB_DETACH,0u,&request,sizeof(request));
}

/* z63.fn3 v1: Port-side privileged word/cave/card primitives for the Fn3
 * plugin. Layout, preimage policy, config encoding, recovery and the switch
 * state machine live in the WLM; only bounded reads, preimage-checked writes,
 * the Port report blob copy and APP_READY card operations cross this ABI. */
#define FX_Z63_FN3_BINDING "camera.controls.fn3"
#define FX_Z63_FN3_VERSION 1u
enum { FX_Z63_FN3_READ=0u, FX_Z63_FN3_CODE_WRITABLE=1u, FX_Z63_FN3_CODE_WRITE=2u,
       FX_Z63_FN3_INSTALL_REPORT=3u, FX_Z63_FN3_STORE_WORDS=4u,
       FX_Z63_FN3_PATCH_MANY=5u, FX_Z63_FN3_SET_REPORT=6u,
       FX_Z63_FN3_CFG_LOAD=7u, FX_Z63_FN3_CFG_STORE=8u,
       FX_Z63_FN3_SETTINGS_GET=9u, FX_Z63_FN3_SETTINGS_SET=10u,
       FX_Z63_FN3_PUBLISH_STATUS=11u, FX_Z63_FN3_REPORT_SIZE=12u,
       FX_Z63_FN3_REPORT_STATE=13u, FX_Z63_FN3_BLOCK_STATE=14u };
typedef struct { uint64_t va; uint32_t count,reserved; } FxZ63Fn3Range;
typedef struct { uint64_t va; uint32_t value,reserved; } FxZ63Fn3Word;
typedef struct { uint64_t va; uint32_t expected,target; } FxZ63Fn3Patch;
typedef struct { uint64_t va; uint32_t offset,size; } FxZ63Fn3Block;
typedef struct { uint32_t key,value; } FxZ63Fn3Setting;
typedef struct { uint32_t enabled,latch,reserved[2]; } FxZ63Fn3ReportState;
typedef struct {
    int32_t state;
    uint32_t applied,cfg_enabled,cfg_valid_mask,cfg_values[3];
    uint32_t cfg_save_rc,cfg_save_count,cfg_ready,cfg_restoring;
    uint32_t diag_step,diag_rc,diag_bytes,reserved;
} FxZ63Fn3Status;
_Static_assert(sizeof(FxZ63Fn3Range)==16u,"Z63 Fn3 range ABI");
_Static_assert(sizeof(FxZ63Fn3Word)==16u,"Z63 Fn3 word ABI");
_Static_assert(sizeof(FxZ63Fn3Patch)==16u,"Z63 Fn3 patch ABI");
_Static_assert(sizeof(FxZ63Fn3Block)==16u,"Z63 Fn3 block ABI");
_Static_assert(sizeof(FxZ63Fn3Setting)==8u,"Z63 Fn3 setting ABI");
_Static_assert(sizeof(FxZ63Fn3Status)==60u,"Z63 Fn3 status ABI");
static inline FxResult fx_sdk_z63_fn3_read(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint64_t va,uint32_t count) {
    const FxZ63Fn3Range request={va,count,0u};
    if(!count || count>128u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_READ,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_fn3_code_writable(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint64_t va,uint32_t bytes) {
    const FxZ63Fn3Range request={va,bytes,0u};
    if(!bytes || bytes>4096u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_CODE_WRITABLE,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_fn3_install_report(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint64_t cave) {
    const FxZ63Fn3Range request={cave,0u,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_INSTALL_REPORT,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_fn3_code_write(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint64_t va,const void *bytes,uint32_t size) {
    uint8_t data[16u+512u]={0};
    if(!bytes || !size || size>512u || (va&3ULL))return FX_ARGUMENT;
    uint64_t v=va;uint32_t n=size,r=0u;
    for(uint32_t i=0;i<8u;++i)data[i]=(uint8_t)(v>>(8u*i));
    for(uint32_t i=0;i<4u;++i)data[8u+i]=(uint8_t)(n>>(8u*i));
    for(uint32_t i=0;i<4u;++i)data[12u+i]=(uint8_t)(r>>(8u*i));
    for(uint32_t i=0;i<size;++i)data[16u+i]=((const uint8_t *)bytes)[i];
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_CODE_WRITE,0u,data,16u+size);
}
static inline FxResult fx_sdk_z63_fn3_store_words(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63Fn3Word *words,uint32_t count) {
    if(!words || !count || count>32u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_STORE_WORDS,0u,words,count*(uint32_t)sizeof(*words));
}
static inline FxResult fx_sdk_z63_fn3_patch_many(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63Fn3Patch *patches,uint32_t count) {
    if(!patches || !count || count>32u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_PATCH_MANY,0u,patches,count*(uint32_t)sizeof(*patches));
}
static inline FxResult fx_sdk_z63_fn3_set_report(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t enabled,uint32_t latch) {
    const FxZ63Fn3ReportState request={enabled?1u:0u,latch?1u:0u,{0u,0u}};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_SET_REPORT,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_fn3_cfg_load(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_CFG_LOAD,0u,0,0u);
}
static inline FxResult fx_sdk_z63_fn3_cfg_store(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const void *data,uint32_t bytes) {
    if(!data || !bytes || bytes>64u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_CFG_STORE,0u,data,bytes);
}
static inline FxResult fx_sdk_z63_fn3_settings_get(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const uint32_t keys[3]) {
    if(!keys)return FX_ARGUMENT;
    uint8_t data[3u*sizeof(uint32_t)]={0};
    for(uint32_t i=0;i<3u;++i)
        for(uint32_t j=0;j<4u;++j)data[i*4u+j]=(uint8_t)(keys[i]>>(8u*j));
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_SETTINGS_GET,0u,data,sizeof(data));
}
static inline FxResult fx_sdk_z63_fn3_settings_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const uint32_t keys[3],const uint32_t values[3]) {
    if(!keys || !values)return FX_ARGUMENT;
    FxZ63Fn3Setting settings[3];
    for(uint32_t i=0;i<3u;++i){settings[i].key=keys[i];settings[i].value=values[i];}
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_SETTINGS_SET,0u,settings,sizeof(settings));
}
static inline FxResult fx_sdk_z63_fn3_publish_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63Fn3Status *status) {
    if(!status)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_PUBLISH_STATUS,0u,status,sizeof(*status));
}
static inline FxResult fx_sdk_z63_fn3_report_size(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_REPORT_SIZE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_fn3_report_state(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint64_t cave) {
    const FxZ63Fn3Range request={cave,0u,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_REPORT_STATE,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_fn3_block_state(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint64_t va,uint32_t offset,const void *bytes,uint32_t size) {
    uint8_t data[16u+512u]={0};
    if(!bytes || !size || size>512u)return FX_ARGUMENT;
    for(uint32_t i=0;i<8u;++i)data[i]=(uint8_t)(va>>(8u*i));
    for(uint32_t i=0;i<4u;++i)data[8u+i]=(uint8_t)(offset>>(8u*i));
    for(uint32_t i=0;i<4u;++i)data[12u+i]=(uint8_t)(size>>(8u*i));
    for(uint32_t i=0;i<size;++i)data[16u+i]=((const uint8_t *)bytes)[i];
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FN3_BLOCK_STATE,0u,
                           data,16u+size);
}

/* camera.ai.model v1: plugin-owned subject/variant policy backed by the
 * Port's privileged IPU detect/apply/restore primitives. The plugin supplies
 * the selected spec and expected model metadata; no model weights cross this
 * ABI. Paths are bounded card-relative names below FENESTRA\\MODELS\\. */
#define FX_Z63_AI_MODEL_BINDING "camera.ai.model"
#define FX_Z63_AI_MODEL_VERSION 1u
enum { FX_Z63_AI_STATUS=0u, FX_Z63_AI_DETECT=1u, FX_Z63_AI_APPLY=2u,
       FX_Z63_AI_RESTORE=3u, FX_Z63_AI_RESTORE_ALL=4u, FX_Z63_AI_PUBLISH=5u };
enum { FX_Z63_AI_AUTO=0u, FX_Z63_AI_PEOPLE, FX_Z63_AI_ANIMAL,
       FX_Z63_AI_BIRD, FX_Z63_AI_VEHICLE, FX_Z63_AI_AIRPLANE,
       FX_Z63_AI_OFF, FX_Z63_AI_SUBJECT_COUNT };
enum { FX_Z63_AI_SLOT_PEOPLE=0u, FX_Z63_AI_SLOT_ANIMAL, FX_Z63_AI_SLOT_BIRD,
       FX_Z63_AI_SLOT_VEHICLE, FX_Z63_AI_SLOT_AIRPLANE, FX_Z63_AI_SLOT_COUNT };
enum { FX_Z63_AI_VARIANT_STOCK=0u, FX_Z63_AI_VARIANT_OPT,
       FX_Z63_AI_VARIANT_BIRD_V2, FX_Z63_AI_VARIANT_BIRD_V3,
       FX_Z63_AI_VARIANT_BIRD_V3_CAL, FX_Z63_AI_VARIANT_BIRD_V4,
       FX_Z63_AI_VARIANT_COUNT };
typedef struct {
    uint64_t stock_va;
    uint32_t slot,model_id,hoff,plen;
    uint32_t stock_crc,opt_crc,alt_crc,v3_cal_crc,v4_crc,reserved;
} FxZ63AiSpec;
typedef struct {
    FxZ63AiSpec spec;
    uint32_t variant,version,payload_crc,reserved;
    char path[64];
} FxZ63AiApply;
typedef struct { uint32_t count,reserved; FxZ63AiSpec specs[FX_Z63_AI_SLOT_COUNT]; } FxZ63AiRestoreAll;
typedef struct {
    uint32_t subject,variants[FX_Z63_AI_SLOT_COUNT];
    uint32_t active_mask,last_result,last_detail,reserved;
} FxZ63AiMirror;
typedef struct {
    uint32_t revision,pool_id,pool_bytes,used_bytes;
    uint32_t active_slot,state,last_result,detail;
} FxZ63AiStatus;
_Static_assert(sizeof(FxZ63AiSpec)==48u,"Z63 AI spec ABI");
_Static_assert(sizeof(FxZ63AiApply)==128u,"Z63 AI apply ABI");
_Static_assert(sizeof(FxZ63AiRestoreAll)==248u,"Z63 AI restore-all ABI");
_Static_assert(sizeof(FxZ63AiMirror)==40u,"Z63 AI mirror ABI");
_Static_assert(sizeof(FxZ63AiStatus)==32u,"Z63 AI status ABI");
static inline FxResult fx_sdk_z63_ai_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_ai_detect(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiSpec *spec) {
    if(!spec)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_DETECT,0u,spec,sizeof(*spec));
}
static inline FxResult fx_sdk_z63_ai_apply(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiApply *request) {
    if(!request)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_APPLY,0u,request,sizeof(*request));
}
static inline FxResult fx_sdk_z63_ai_restore(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiSpec *spec) {
    if(!spec)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_RESTORE,0u,spec,sizeof(*spec));
}
static inline FxResult fx_sdk_z63_ai_restore_all(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiSpec *specs,uint32_t count) {
    if(!specs || !count || count>FX_Z63_AI_SLOT_COUNT)return FX_ARGUMENT;
    FxZ63AiRestoreAll request;
    {
        uint8_t *zero=(uint8_t *)&request;
        for(uint32_t i=0;i<sizeof(request);++i)zero[i]=0u;
    }
    request.count=count;
    for(uint32_t i=0;i<count;++i) {
        const uint8_t *p=(const uint8_t *)(specs+i);
        uint8_t *d=(uint8_t *)(request.specs+i);
        for(uint32_t j=0;j<sizeof(FxZ63AiSpec);++j)d[j]=p[j];
    }
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_RESTORE_ALL,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_ai_publish(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AiMirror *mirror) {
    if(!mirror)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AI_PUBLISH,0u,mirror,sizeof(*mirror));
}

/* z63.dehaze is deferred. */
#endif
