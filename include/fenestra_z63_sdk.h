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
/* z63.dehaze v1: C2.01 preimage checks and the single verified stock
 * Picture Control setting. Policy and menu cycling stay in the WLM. */
#define FX_Z63_DEHAZE_BINDING "z63.dehaze"
#define FX_Z63_DEHAZE_VERSION 1u
#define FX_Z63_DEHAZE_STRENGTH_COUNT 4u
enum {
    FX_Z63_DEHAZE_PREIMAGE=0u,
    FX_Z63_DEHAZE_SETTING_PREIMAGE=1u,
    FX_Z63_DEHAZE_GET=2u,
    FX_Z63_DEHAZE_WRITE=3u,
    FX_Z63_DEHAZE_TAKE_TOGGLE=4u,
    FX_Z63_DEHAZE_REPORT=5u,
};
typedef struct { uint32_t value,reserved; } FxZ63DehazeWrite;
typedef struct {
    uint32_t active,strength,preimage_checked,preimage_ok;
    int32_t error,reserved;
} FxZ63DehazeReport;
_Static_assert(sizeof(FxZ63DehazeWrite)==8u,"Z63 dehaze write ABI");
_Static_assert(sizeof(FxZ63DehazeReport)==24u,"Z63 dehaze report ABI");
static inline FxResult fx_sdk_z63_dehaze_preimage(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DEHAZE_PREIMAGE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_dehaze_setting_preimage(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DEHAZE_SETTING_PREIMAGE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_dehaze_get(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DEHAZE_GET,0u,0,0u);
}
static inline FxResult fx_sdk_z63_dehaze_write(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t value) {
    const FxZ63DehazeWrite request={value,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DEHAZE_WRITE,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_dehaze_take_toggle(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DEHAZE_TAKE_TOGGLE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_dehaze_report(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t active,uint32_t strength,uint32_t preimage_checked,uint32_t preimage_ok,int32_t error) {
    const FxZ63DehazeReport request={active,strength,preimage_checked,preimage_ok,error,0};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DEHAZE_REPORT,0u,&request,sizeof(request));
}
#endif
