#ifndef FENESTRA_PUBLIC_Z63_SDK_H
#define FENESTRA_PUBLIC_Z63_SDK_H
#include "fenestra_sdk.h"
#include "fenestra_nraw_service.h"
#include "fenestra_prores_service.h"
#include "fenestra_record_service.h"
#include "fenestra_opengate_service.h"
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

/* camera.video.color v2: single-owner color transaction shell. A plugin
 * stages a 229-point Log curve and/or a 280-byte View Assist record, then
 * commits the ten Log slots, the tone-2 Log carrier and the View Assist
 * record in one bounded Port transaction. RESTORE, module DETACH and PANIC
 * roll the whole transaction back. No address, pointer or callback crosses
 * this ABI. Tone 2 is the only accepted Log carrier (tone 3 is refused). */
#define FX_Z63_VIDEO_COLOR_BINDING "camera.video.color"
#define FX_Z63_VIDEO_COLOR_VERSION 2u
#define FX_Z63_VIDEO_COLOR_POINTS 229u
#define FX_Z63_VIDEO_COLOR_VA_BYTES 280u
#define FX_Z63_VIDEO_COLOR_NAME_BYTES 16u
#define FX_Z63_VIDEO_COLOR_TONE_LOG 2u
#define FX_Z63_VIDEO_COLOR_FILE_H265_10 3u
#define FX_Z63_VIDEO_COLOR_FILE_PRORES 4u
#define FX_Z63_VIDEO_COLOR_CURVE_CUSTOM 0u
#define FX_Z63_VIDEO_COLOR_CURVE_STOCK 1u
#define FX_Z63_VIDEO_COLOR_NAME_LUT 0u
#define FX_Z63_VIDEO_COLOR_NAME_STOCK 1u
enum {
    FX_Z63_VIDEO_COLOR_STAGE_CURVE=0u,
    FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST=1u,
    FX_Z63_VIDEO_COLOR_COMMIT=2u,
    FX_Z63_VIDEO_COLOR_RESTORE=3u,
    FX_Z63_VIDEO_COLOR_STATUS=4u,
    FX_Z63_VIDEO_COLOR_UI_VIEW=5u,
    FX_Z63_VIDEO_COLOR_UI_POLL=6u,
    FX_Z63_VIDEO_COLOR_UI_DIAG=7u
};
enum {
    FX_Z63_VIDEO_COLOR_STATUS_COMMITTED=1u<<0,
    FX_Z63_VIDEO_COLOR_STATUS_ATTACHED=1u<<1,
    FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED=1u<<2,
    FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED=1u<<3
};
enum {
    FX_Z63_VIDEO_COLOR_VIEW_ACTIVE=1u<<0,
    FX_Z63_VIDEO_COLOR_VIEW_GATE=1u<<1,
    FX_Z63_VIDEO_COLOR_VIEW_LUT_READY=1u<<2,
    FX_Z63_VIDEO_COLOR_VIEW_SCAN_DONE=1u<<3
};
enum {
    FX_Z63_VIDEO_COLOR_UI_SELECT_LOG=1u,
    FX_Z63_VIDEO_COLOR_UI_SELECT_LUT=2u,
    FX_Z63_VIDEO_COLOR_UI_PAGE_STEP=3u,
    FX_Z63_VIDEO_COLOR_UI_STRENGTH=4u,
    FX_Z63_VIDEO_COLOR_UI_ROUTE=5u,
    FX_Z63_VIDEO_COLOR_UI_KIND=6u,
    FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG=7u,
    FX_Z63_VIDEO_COLOR_UI_SCAN=8u,
    FX_Z63_VIDEO_COLOR_UI_RESTORE=9u,
    FX_Z63_VIDEO_COLOR_UI_SAVE=10u,
    FX_Z63_VIDEO_COLOR_UI_BOOT=11u,
    FX_Z63_VIDEO_COLOR_UI_REFRESH=12u,
    FX_Z63_VIDEO_COLOR_UI_STOCK=13u
};
typedef struct {
    uint32_t type,curve_kind,name_kind,reserved;
    uint16_t curve[FX_Z63_VIDEO_COLOR_POINTS];
    char name[FX_Z63_VIDEO_COLOR_NAME_BYTES];
} __attribute__((packed)) FxZ63VideoColorCurve;
typedef struct {
    uint32_t log_type,flags,reserved0,reserved1;
    uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES];
} FxZ63VideoColorViewAssist;
typedef struct {
    uint32_t file_type,log_type,tone,flags,expected_generation,reserved;
} FxZ63VideoColorCommit;
typedef struct { uint32_t generation,flags; } FxZ63VideoColorStatus;
typedef struct {
    uint32_t sequence,flags,log_type,log_selected,va_mode,va_selected;
    uint32_t lut_slot,lut_selected,lut_name_count,lut_file_count;
    uint32_t lut_page,lut_page_count,lut_file_idx;
    uint32_t lut_slots[3],lut_file_idx_by_log[3];
    uint32_t lut_kind_mask,lut_strength,lut_route,lut_photo_log,lut_error;
    uint32_t page_base,lut_active,lut_size,reserved[2];
    uint32_t supported_logs,format_type,curve_type,curve_active;
    uint32_t log_error,va_active;
    char slot_names[4][32];
    char page_names[4][64];
    char file_name[64];
} FxZ63VideoColorView;
typedef struct { uint32_t op,arg0,arg1,arg2; } FxZ63VideoColorCommand;
typedef struct {
    uint32_t step,err,retry,menu_state,menu_err,format_type,ready,flags;
    uint32_t loops,m2_ev,ui_cmd,last_cmd,rej,m2_polls;
    char svc[16];
} FxZ63VideoColorDiag;
_Static_assert(sizeof(FxZ63VideoColorDiag)==72u,"Z63 video color diag ABI");
_Static_assert(sizeof(FxZ63VideoColorDiag)<=FX_SERVICE_BYTES,"Z63 video color diag fits");
_Static_assert(sizeof(FxZ63VideoColorCurve)==490u,"Z63 video color curve ABI");
_Static_assert(sizeof(FxZ63VideoColorViewAssist)==296u,"Z63 video color view assist ABI");
_Static_assert(sizeof(FxZ63VideoColorCommit)==24u,"Z63 video color commit ABI");
_Static_assert(sizeof(FxZ63VideoColorStatus)==8u,"Z63 video color status ABI");
_Static_assert(sizeof(FxZ63VideoColorView)<=FX_SERVICE_BYTES,"Z63 video color view fits");
_Static_assert(sizeof(FxZ63VideoColorCommand)==16u,"Z63 video color command ABI");
_Static_assert(sizeof(FxZ63VideoColorCurve)<=FX_SERVICE_BYTES,"Z63 video color curve fits");
_Static_assert(sizeof(FxZ63VideoColorViewAssist)<=FX_SERVICE_BYTES,"Z63 video color view assist fits");
static inline FxResult fx_sdk_z63_video_color_stage_curve(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63VideoColorCurve *curve) {
    if(!curve || curve->reserved)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_STAGE_CURVE,0u,
                           curve,(uint32_t)sizeof(*curve));
}
static inline FxResult fx_sdk_z63_video_color_stage_view_assist(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63VideoColorViewAssist *record) {
    if(!record || record->flags || record->reserved0 || record->reserved1)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST,0u,
                           record,(uint32_t)sizeof(*record));
}
static inline FxResult fx_sdk_z63_video_color_commit(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63VideoColorCommit *commit) {
    if(!commit || commit->flags || commit->reserved)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_COMMIT,0u,
                           commit,(uint32_t)sizeof(*commit));
}
static inline FxResult fx_sdk_z63_video_color_restore(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_RESTORE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_video_color_status(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_video_color_ui_publish(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63VideoColorView *view) {
    if(!view || view->reserved[0] || view->reserved[1])return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_UI_VIEW,0u,
                           view,(uint32_t)sizeof(*view));
}
static inline FxResult fx_sdk_z63_video_color_ui_poll(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_UI_POLL,0u,0,0u);
}
static inline FxResult fx_sdk_z63_video_color_ui_diag(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63VideoColorDiag *diag) {
    if(!diag)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_COLOR_UI_DIAG,0u,
                           diag,(uint32_t)sizeof(*diag));
}
static inline FxResult fx_sdk_z63_video_color_ui_take_command(FxServiceReply *reply,
    FxZ63VideoColorCommand *out) {
    if(!reply || !out)return FX_ARGUMENT;
    *out=(FxZ63VideoColorCommand){0u,0u,0u,0u};
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    if(reply->bytes!=sizeof(*out))return FX_INTEGRITY;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=reply->data[i];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_video_color_take_status(FxServiceReply *reply,
    FxZ63VideoColorStatus *out) {
    if(!reply || !out)return FX_ARGUMENT;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    if(reply->bytes!=sizeof(*out))return FX_INTEGRITY;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=reply->data[i];
    return FX_OK;
}

/* camera.video.tone v1: canonical name for the closed tone whitelist. GET
 * and SET reuse the legacy 8-byte {key,value} request; CAS adds the
 * expected generation (16 bytes) so a stale ProRes/N-RAW/Log rollback is
 * refused with FX_STALE. Every op replies FxZ63VideoToneState. The photo
 * context and photo tone keys are readable/writable for plugin policy; the
 * Port does not decide conditions. */
#define FX_Z63_VIDEO_TONE_BINDING "camera.video.tone"
#define FX_Z63_VIDEO_TONE_VERSION 1u
#define FX_Z63_TONE_KEY_PHOTO_CONTEXT 0x06000016u
#define FX_Z63_TONE_KEY_PHOTO_TONE 0x07000593u
enum { FX_Z63_VIDEO_TONE_GET=0u,FX_Z63_VIDEO_TONE_SET=1u,FX_Z63_VIDEO_TONE_CAS=2u };
typedef struct { uint32_t key,value; } FxZ63VideoToneRequest;
typedef struct { uint32_t key,value,expected_generation,reserved; } FxZ63VideoToneCas;
typedef struct { uint32_t value,generation; } FxZ63VideoToneState;
_Static_assert(sizeof(FxZ63VideoToneRequest)==8u,"Z63 video tone request ABI");
_Static_assert(sizeof(FxZ63VideoToneCas)==16u,"Z63 video tone CAS ABI");
_Static_assert(sizeof(FxZ63VideoToneState)==8u,"Z63 video tone state ABI");
static inline FxResult fx_sdk_z63_video_tone_get(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t key) {
    const FxZ63VideoToneRequest request={key,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_TONE_GET,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_video_tone_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t key,uint32_t value) {
    const FxZ63VideoToneRequest request={key,value};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_TONE_SET,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_video_tone_cas(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t key,uint32_t value,uint32_t expected_generation) {
    const FxZ63VideoToneCas request={key,value,expected_generation,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_TONE_CAS,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_video_tone_take_state(FxServiceReply *reply,
    FxZ63VideoToneState *out) {
    if(!reply || !out)return FX_ARGUMENT;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    if(reply->bytes!=sizeof(*out))return FX_INTEGRITY;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=reply->data[i];
    return FX_OK;
}

/* camera.video.photo_log v1: publish or clear the 474-byte photo Log cache
 * (16-byte header + 229-point curve). The Port copies it into the inactive
 * RW slot and flips the active generation; Clear and DETACH/PANIC drop it. */
#define FX_Z63_VIDEO_PHOTO_LOG_BINDING "camera.video.photo_log"
#define FX_Z63_VIDEO_PHOTO_LOG_VERSION 1u
#define FX_Z63_VIDEO_PHOTO_LOG_POINTS 229u
enum { FX_Z63_VIDEO_PHOTO_LOG_PUBLISH=0u,FX_Z63_VIDEO_PHOTO_LOG_CLEAR=1u };
typedef struct {
    uint32_t enable,generation,reserved0,reserved1;
    uint16_t curve[FX_Z63_VIDEO_PHOTO_LOG_POINTS];
} __attribute__((packed)) FxZ63PhotoLogCache;
_Static_assert(sizeof(FxZ63PhotoLogCache)==474u,"Z63 photo log cache ABI");
_Static_assert(sizeof(FxZ63PhotoLogCache)<=FX_SERVICE_BYTES,"Z63 photo log cache fits");
static inline FxResult fx_sdk_z63_video_photo_log_publish(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63PhotoLogCache *cache) {
    if(!cache || cache->reserved0 || cache->reserved1)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_PHOTO_LOG_PUBLISH,0u,
                           cache,(uint32_t)sizeof(*cache));
}
static inline FxResult fx_sdk_z63_video_photo_log_clear(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_PHOTO_LOG_CLEAR,0u,0,0u);
}

/* camera.video.log_display v1: stage the 48-byte Config and up to four
 * bounded PNG assets (12-byte header + 752-byte data = 764 bytes each), then
 * Commit flips the published generation in one step. Clear drops it. */
#define FX_Z63_VIDEO_LOG_DISPLAY_BINDING "camera.video.log_display"
#define FX_Z63_VIDEO_LOG_DISPLAY_VERSION 1u
#define FX_Z63_VIDEO_LOG_DISPLAY_ASSETS 4u
#define FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES 16u
#define FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES 752u
enum {
    FX_Z63_VIDEO_LOG_DISPLAY_CONFIG=0u,
    FX_Z63_VIDEO_LOG_DISPLAY_ASSET=1u,
    FX_Z63_VIDEO_LOG_DISPLAY_COMMIT=2u,
    FX_Z63_VIDEO_LOG_DISPLAY_CLEAR=3u,
    FX_Z63_VIDEO_LOG_DISPLAY_STATUS=4u
};
typedef struct {
    uint32_t fill,selected,flags,reserved;
    uint8_t label[2][FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES];
} FxZ63LogDisplayConfig;
typedef struct {
    uint32_t index,bytes,reserved;
    uint8_t data[FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES];
} FxZ63LogDisplayAsset;
typedef struct { uint32_t generation,flags; } FxZ63LogDisplayStatus;
_Static_assert(sizeof(FxZ63LogDisplayConfig)==48u,"Z63 log display config ABI");
_Static_assert(sizeof(FxZ63LogDisplayAsset)==764u,"Z63 log display asset ABI");
_Static_assert(sizeof(FxZ63LogDisplayAsset)<=FX_SERVICE_BYTES,"Z63 log display asset fits");
static inline FxResult fx_sdk_z63_video_log_display_config(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63LogDisplayConfig *config) {
    if(!config || config->flags || config->reserved)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_LOG_DISPLAY_CONFIG,0u,
                           config,(uint32_t)sizeof(*config));
}
static inline FxResult fx_sdk_z63_video_log_display_asset(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63LogDisplayAsset *asset) {
    if(!asset || asset->reserved || !asset->bytes ||
       asset->bytes>FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_LOG_DISPLAY_ASSET,0u,
                           asset,(uint32_t)sizeof(*asset));
}
static inline FxResult fx_sdk_z63_video_log_display_commit(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_LOG_DISPLAY_COMMIT,0u,0,0u);
}
static inline FxResult fx_sdk_z63_video_log_display_clear(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_LOG_DISPLAY_CLEAR,0u,0,0u);
}
static inline FxResult fx_sdk_z63_video_log_display_status(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_VIDEO_LOG_DISPLAY_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_video_log_display_take_status(FxServiceReply *reply,
    FxZ63LogDisplayStatus *out) {
    if(!reply || !out)return FX_ARGUMENT;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    if(reply->bytes!=sizeof(*out))return FX_INTEGRITY;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=reply->data[i];
    return FX_OK;
}

/* camera.card.config v1: Read/Write of one 248-byte record: path 1 is
 * A:\FENESTRA\LUT.CFG; path 2 is the caller's own settings file, which the
 * Port names after the calling module (A:\FENESTRA\P_<ID>.CFG), so no module
 * reaches another one's. The path is an enum, never a string; both directions
 * carry one 16-byte header plus the record. Admitted only after APP_READY,
 * with the card mounted and no recording in progress. */
#define FX_Z63_CARD_CONFIG_BINDING "camera.card.config"
#define FX_Z63_CARD_CONFIG_VERSION 1u
#define FX_Z63_CARD_CONFIG_RECORD_BYTES 248u
#define FX_Z63_CARD_CONFIG_PATH_LUT_CFG 1u
#define FX_Z63_CARD_CONFIG_PATH_PLUGIN 2u
enum { FX_Z63_CARD_CONFIG_READ=0u,FX_Z63_CARD_CONFIG_WRITE=1u };
typedef struct {
    uint32_t path,bytes,step,rc;
    uint8_t record[FX_Z63_CARD_CONFIG_RECORD_BYTES];
} FxZ63CardConfigRecord;
_Static_assert(sizeof(FxZ63CardConfigRecord)==264u,"Z63 card config ABI");
_Static_assert(sizeof(FxZ63CardConfigRecord)<=FX_SERVICE_BYTES,"Z63 card config fits");
static inline FxResult fx_sdk_z63_card_config_read(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,FxZ63CardConfigRecord *out) {
    if(!out)return FX_ARGUMENT;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=0u;
    out->path=FX_Z63_CARD_CONFIG_PATH_LUT_CFG;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CARD_CONFIG_READ,0u,
                           out,(uint32_t)sizeof(*out));
}
static inline FxResult fx_sdk_z63_card_config_write(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63CardConfigRecord *record) {
    if(!record || record->path!=FX_Z63_CARD_CONFIG_PATH_LUT_CFG ||
       record->bytes!=FX_Z63_CARD_CONFIG_RECORD_BYTES ||
       record->step || record->rc)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CARD_CONFIG_WRITE,0u,
                           record,(uint32_t)sizeof(*record));
}

/* The same two calls for the module's own file (path 2). */
static inline FxResult fx_sdk_z63_plugin_config_read(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,FxZ63CardConfigRecord *out) {
    if(!out)return FX_ARGUMENT;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=0u;
    out->path=FX_Z63_CARD_CONFIG_PATH_PLUGIN;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CARD_CONFIG_READ,0u,
                           out,(uint32_t)sizeof(*out));
}
static inline FxResult fx_sdk_z63_plugin_config_write(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63CardConfigRecord *record) {
    if(!record || record->path!=FX_Z63_CARD_CONFIG_PATH_PLUGIN ||
       record->bytes!=FX_Z63_CARD_CONFIG_RECORD_BYTES ||
       record->step || record->rc)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_CARD_CONFIG_WRITE,0u,
                           record,(uint32_t)sizeof(*record));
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

/* z63.menu v2: a plugin declares its own menu rows by value. The Port owns
 * the row and its text; no descriptor pointer, page address or raw page id
 * ever crosses the ABI. `place` must be one of the fixed places below; an
 * unsupported place answers FX_ARGUMENT and nothing is shown elsewhere.
 * In the camera the Fenestra menu is labelled "扩展功能" / "Extensions". */
#define FX_Z63_MENU2_VERSION 2u
#define FX_Z63_MENU2_TEXT_UTF16 24u
#define FX_Z63_MENU2_HELP_UTF16 48u
#define FX_Z63_MENU2_OPTION_UTF16 16u
#define FX_Z63_MENU2_OPTIONS 4u
#define FX_Z63_MENU2_ID_BYTES 32u
enum {
    FX_Z63_MENU_PLACE_CAT_PHOTO = 1u,   /* 扩展功能 › 照片功能 */
    FX_Z63_MENU_PLACE_CAT_VIDEO,        /* 扩展功能 › 视频功能 */
    FX_Z63_MENU_PLACE_CAT_FOCUS,        /* 扩展功能 › 对焦与模型 */
    FX_Z63_MENU_PLACE_CAT_SYSTEM,       /* 扩展功能 › 系统与调试 */
    FX_Z63_MENU_PLACE_OWN_PAGE,         /* the plugin's own sub page */
    FX_Z63_MENU_PLACE_NATIVE_SETUP,     /* camera Setup menu, after Fenestra */
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW,/* camera Movie menu, row 9 (0x31B5) */
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265,/* camera Movie menu, after N-RAW */
    /* Video file type page (one row per option the plugin contributes; the
     * option index is the effective value). Row text comes from the Port's
     * own native text bank so the page stays pixel-identical to stock. */
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
    FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,   /* camera Video tone page (0x117) */
    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,/* camera Monitor view-assist slot (0x193) */
    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW,  /* camera Monitor extra slot (0x193) */
    FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,    /* camera Sound menu extra slot (0x2EF) */
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,  /* camera photo image-area page (0x2B) */
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,   /* camera photo choose-area page (0x2C) */
    FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,   /* camera photo tone page (0x2D) */
    FX_Z63_MENU_PLACE_NATIVE_AF_ROW,       /* camera AF subject/area page (0x92) */
    FX_Z63_MENU_PLACE_COUNT
};
enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u,   /* value 0/1 */
    FX_Z63_MENU2_CONTROL_CHOICE,        /* value = option index */
    FX_Z63_MENU2_CONTROL_ACTION,        /* each press dispatches an event */
    FX_Z63_MENU2_CONTROL_STATUS,        /* read only; option_count=1, shows options[0] */
    FX_Z63_MENU2_CONTROL_SUBPAGE,       /* enters the plugin's own page */
    FX_Z63_MENU2_CONTROL_RADIO,         /* exclusive radio row on own page: 0=off, 1=selected, 2=failed */
    FX_Z63_MENU2_CONTROL_LIST           /* dynamic single-select list page populated via LIST_SET */
};
enum { FX_Z63_MENU2_REGISTER=0u,FX_Z63_MENU2_UPDATE=1u,FX_Z63_MENU2_UNREGISTER=2u,
       FX_Z63_MENU2_PLACE_INFO=3u,FX_Z63_MENU2_EVENT=4u,
       FX_Z63_MENU2_LIST_SET=5u,FX_Z63_MENU2_LIST_CLEAR=6u };
#define FX_Z63_MENU2_LIST_MAX 65u
#define FX_Z63_MENU2_LIST_LABEL_UTF16 24u
#define FX_Z63_MENU2_LIST_CHUNK 12u
#define FX_Z63_MENU2_LIST_NO_SELECTION UINT32_MAX
/* Chunked upload for a CONTROL_LIST row. total==0 clears and frees the buffer. */
typedef struct {
    uint32_t handle,total,offset,count,selected,reserved;
    uint16_t labels[FX_Z63_MENU2_LIST_CHUNK][FX_Z63_MENU2_LIST_LABEL_UTF16];
} FxZ63Menu2ListChunk;
/* All strings are UTF-16LE, NUL terminated, zero padded to the field. */
typedef struct {
    uint32_t size,version;
    char id[FX_Z63_MENU2_ID_BYTES];
    uint32_t place,control;
    int32_t order;
    uint16_t title_zh[FX_Z63_MENU2_TEXT_UTF16],title_en[FX_Z63_MENU2_TEXT_UTF16];
    uint16_t help_zh[FX_Z63_MENU2_HELP_UTF16],help_en[FX_Z63_MENU2_HELP_UTF16];
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
    uint32_t option_count,value,visible,enabled,reserved;
} FxZ63Menu2Row;
typedef struct {
    uint32_t handle,value,visible,enabled,reserved;
    uint16_t options[FX_Z63_MENU2_OPTIONS][FX_Z63_MENU2_OPTION_UTF16];
} FxZ63Menu2Update;
typedef struct { uint32_t handle,event,value,reserved; } FxZ63Menu2Event;
_Static_assert(sizeof(FxZ63Menu2Row)==488u,"Z63 menu2 row ABI");
_Static_assert(sizeof(FxZ63Menu2Update)==148u,"Z63 menu2 update ABI");
_Static_assert(sizeof(FxZ63Menu2Event)==16u,"Z63 menu2 event ABI");
_Static_assert(sizeof(FxZ63Menu2ListChunk)==600u,"Z63 menu2 list chunk ABI");
_Static_assert(sizeof(FxZ63Menu2Row)<=FX_SERVICE_BYTES,"Z63 menu2 row fits one exchange");
_Static_assert(sizeof(FxZ63Menu2ListChunk)<=FX_SERVICE_BYTES,"Z63 menu2 list chunk fits one exchange");
static inline FxResult fx_sdk_z63_menu2(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t op,const void *data,uint32_t bytes) {
    if(op>FX_Z63_MENU2_LIST_CLEAR)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MENU2_VERSION*256u+op,0u,data,bytes);
}
static inline FxResult fx_sdk_z63_menu2_list_set(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63Menu2ListChunk *chunk) {
    if(!chunk || !chunk->handle || chunk->reserved ||
       chunk->total>FX_Z63_MENU2_LIST_MAX || chunk->count>FX_Z63_MENU2_LIST_CHUNK)
        return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_LIST_SET,chunk,(uint32_t)sizeof(*chunk));
}
static inline FxResult fx_sdk_z63_menu2_list_clear(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t handle) {
    const uint32_t request[2]={handle,0u};
    if(!handle)return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_LIST_CLEAR,request,sizeof(request));
}
/* Like v1, every helper only submits (FX_OK = queued). Take the reply on a
 * later invocation with fx_sdk_take, then unwrap it with the matching
 * fx_sdk_z63_*_take helper below. */
static inline FxResult fx_sdk_z63_menu2_register(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63Menu2Row *row) {
    if(!row || row->size!=(uint32_t)sizeof(*row) || row->version!=FX_Z63_MENU2_VERSION)return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_REGISTER,row,(uint32_t)sizeof(*row));
}
static inline FxResult fx_sdk_z63_menu2_unregister(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t handle) {
    const uint32_t request[2]={handle,0u};
    if(!handle)return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_UNREGISTER,request,sizeof(request));
}
/* Change value/visible/enabled and option labels of a registered row.
 * reserved must be 0; options the row does not use are ignored. */
static inline FxResult fx_sdk_z63_menu2_update(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63Menu2Update *change) {
    if(!change || change->reserved)return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_UPDATE,change,(uint32_t)sizeof(*change));
}
/* Fetch one queued press event; the reply is unwrapped by fx_sdk_z63_menu2_take_event. */
static inline FxResult fx_sdk_z63_menu2_event(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t handle) {
    const uint32_t request[2]={handle,0u};
    if(!handle)return FX_ARGUMENT;
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_EVENT,request,sizeof(request));
}
/* Bitmask of places this Port accepts (bit n = FX_Z63_MENU_PLACE_* value n). */
static inline FxResult fx_sdk_z63_menu2_place_info(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_menu2(c,a,binding,FX_Z63_MENU2_PLACE_INFO,0,0u);
}
/* Unwrap a reply taken with fx_sdk_take. */
static inline FxResult fx_sdk_z63_menu2_take_register(FxServiceReply *reply,uint32_t *handle) {
    if(!reply || !handle)return FX_ARGUMENT;
    *handle=0u;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    if(!reply->value[0])return FX_INTEGRITY;
    *handle=(uint32_t)reply->value[0];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_menu2_take_event(FxServiceReply *reply,FxZ63Menu2Event *out) {
    if(!reply || !out)return FX_ARGUMENT;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    if(reply->bytes!=sizeof(*out))return FX_INTEGRITY;
    for(uint32_t i=0u;i<sizeof(*out);++i)((uint8_t *)out)[i]=reply->data[i];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_menu2_take_place_info(FxServiceReply *reply,uint32_t *mask) {
    if(!reply || !mask)return FX_ARGUMENT;
    *mask=0u;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    *mask=(uint32_t)reply->value[0];
    return FX_OK;
}

/* z63.gate v1: inspect and change registered feature switches by numeric id.
 * PERSIST keeps the service's own APP_READY and booted checks. */
#define FX_Z63_GATE_BINDING "z63.gate"
#define FX_Z63_GATE_VERSION 1u
enum { FX_Z63_GATE_GET=0u,FX_Z63_GATE_SET=1u,
       FX_Z63_GATE_PERSIST=2u,FX_Z63_GATE_RESTORE_FACTORY=3u,
       FX_Z63_GATE_EVENT_POLL=4u,
       /* v2 addition: resolve a feature id string (NUL padded, 32 bytes) to
        * the code GET/SET accept, including z63.menu v2 rows. */
       FX_Z63_GATE_LOOKUP=16u };
typedef struct { uint32_t id_code,value; } FxZ63GateRequest;
typedef struct { uint32_t sequence,kind,key,value; } FxZ63GateEvent;
#define FX_Z63_GATE_EVENT_SETTING 1u
_Static_assert(sizeof(FxZ63GateRequest)==8u,"Z63 gate request ABI");
_Static_assert(sizeof(FxZ63GateEvent)==16u,"Z63 gate event ABI");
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
static inline FxResult fx_sdk_z63_gate_lookup(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const char *id) {
    char request[FX_Z63_MENU2_ID_BYTES];
    if(!id || !id[0])return FX_ARGUMENT;
    for(uint32_t i=0u;i<sizeof(request);++i)request[i]=0;
    for(uint32_t i=0u;i<sizeof(request);++i) {
        request[i]=id[i];
        if(!id[i])break;
        if(i==sizeof(request)-1u)return FX_ARGUMENT;
    }
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_LOOKUP,0u,request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gate_take_lookup(FxServiceReply *reply,uint32_t *id_code) {
    if(!reply || !id_code)return FX_ARGUMENT;
    *id_code=0u;
    if(reply->result!=FX_OK)return (FxResult)reply->result;
    *id_code=(uint32_t)reply->value[0];
    return FX_OK;
}
static inline FxResult fx_sdk_z63_gate_persist(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_PERSIST,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gate_restore_factory(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_RESTORE_FACTORY,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gate_event_poll(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GATE_EVENT_POLL,0u,0,0u);
}

/* z63.prores v2: status, policy publication, bounded apply and restore. */
static inline FxResult fx_sdk_z63_prores_status(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_prores_policy(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63ProResPolicySet *policy) {
    if(!policy || policy->reserved[0] || policy->reserved[1] || policy->reserved[2])return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_POLICY,0u,policy,(uint32_t)sizeof(*policy));
}
static inline FxResult fx_sdk_z63_prores_apply(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63ProResApply *request) {
    if(!request || request->grade>=FX_Z63_PRO_RES_GRADE_COUNT)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_APPLY,0u,request,(uint32_t)sizeof(*request));
}
static inline FxResult fx_sdk_z63_prores_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63ProResRestore *request) {
    if(!request)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PRO_RES_RESTORE,0u,request,(uint32_t)sizeof(*request));
}

/* camera.video.record_session v2: STATUS/BEGIN/STOP plus one policy publish. */
static inline FxResult fx_sdk_z63_record_status(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RECORD_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_record_begin(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RECORD_BEGIN,0u,0,0u);
}
static inline FxResult fx_sdk_z63_record_stop(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RECORD_STOP,0u,0,0u);
}
static inline FxResult fx_sdk_z63_record_policy(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    const FxZ63RecordPolicySet *policy) {
    if(!policy || policy->reserved[0] || policy->reserved[1] || policy->reserved[2] || policy->reserved[3])
        return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RECORD_POLICY,0u,policy,(uint32_t)sizeof(*policy));
}

/* camera.video.codec_nraw v2: the WLM publishes the complete N-RAW policy
 * once; Port validates and mechanically applies it to the stock hook. */
static inline FxResult fx_sdk_z63_nraw_status(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NRAW_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_nraw_set(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
                                           const FxZ63NrawPolicySet *policy) {
    if(!policy || policy->reserved || policy->tier>=FX_Z63_NRAW_TIER_COUNT)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NRAW_SET,0u,policy,(uint32_t)sizeof(*policy));
}
static inline FxResult fx_sdk_z63_nraw_restore(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NRAW_CLEAR,0u,0,0u);
}

/* z63.nlog_nr v2: plugin-owned policy published as a scalar hook plan. */
#define FX_Z63_NLOG_NR_BINDING "z63.nlog_nr"
#define FX_Z63_NLOG_NR_VERSION 2u
enum { FX_Z63_NLOG_NR_CONFIGURE=0u,FX_Z63_NLOG_NR_TAKE_REQUEST=1u };
typedef struct {
    uint32_t active,r115_stock_result,r115_key0,r115_key1;
    uint32_t frame_tone,file_type_key,file_type0,file_type1;
    uint32_t level_key,level_count,rollback_level,rollback_valid;
    uint32_t mirror_allowed,mirror_selected,mirror_level,reserved;
} FxZ63NlogNrPlan;
_Static_assert(sizeof(FxZ63NlogNrPlan)==64u,"Z63 N-Log NR plan ABI");
static inline FxResult fx_sdk_z63_nlog_nr_configure(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63NlogNrPlan *plan) {
    if(!plan)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NLOG_NR_CONFIGURE,0u,plan,sizeof(*plan));
}
static inline FxResult fx_sdk_z63_nlog_nr_take_request(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NLOG_NR_TAKE_REQUEST,0u,0,0u);
}

/* z63.raw.precapture v1: inputs, plugin plan and scalar status. */
#define FX_Z63_RAW_PRECAPTURE_BINDING "z63.raw.precapture"
#define FX_Z63_RAW_PRECAPTURE_VERSION 1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG 0u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW 1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_JPEG 3u
enum {
    FX_Z63_RAW_PRECAPTURE_STATUS=0u,
    FX_Z63_RAW_PRECAPTURE_SNAPSHOT=1u,
    FX_Z63_RAW_PRECAPTURE_CONFIGURE=2u
};
typedef struct {
    uint32_t control_on,hdr_mode,raw_lossless,release;
    uint32_t quality,compression,jpeg_tier,star;
} FxZ63RawPrecaptureInputs;
_Static_assert(sizeof(FxZ63RawPrecaptureInputs)==32u,"Z63 RAW pre-capture inputs ABI");
typedef struct {
    uint32_t valid,control_on,hdr_mode,raw_lossless,release;
    uint32_t quality,compression,jpeg_tier,star;
    uint32_t hsfc_result,combo_enabled,display_valid,display_quality;
    uint32_t selected,selected_mode,status_hsfc,status_frame_mode,reserved;
} FxZ63RawPrecapturePlan;
_Static_assert(sizeof(FxZ63RawPrecapturePlan)==72u,"Z63 RAW pre-capture plan ABI");
typedef struct {
    uint32_t allowed,release,quality,compression,frame_mode,hsfc;
    uint32_t ring_used,ring_rejected,admitted,kept,published,refused,last_refused;
} FxZ63RawPrecaptureStatus;
_Static_assert(sizeof(FxZ63RawPrecaptureStatus)==52u,"Z63 RAW pre-capture status ABI");
static inline FxResult fx_sdk_z63_raw_precapture_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RAW_PRECAPTURE_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_raw_precapture_snapshot(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RAW_PRECAPTURE_SNAPSHOT,0u,0,0u);
}
static inline FxResult fx_sdk_z63_raw_precapture_configure(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63RawPrecapturePlan *plan) {
    if(!plan)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_RAW_PRECAPTURE_CONFIGURE,0u,plan,sizeof(*plan));
}

/* camera.photo.pixel_shift v2: the pixel_shift WLM owns group/selection,
 * policy and menu state. The Port exposes only bounded privileged helpers:
 * directory scan, selected scan-index handoff, one merge step per call and
 * a monotonic completion notification. No path, buffer or callback crosses
 * as a pointer; all records below are fixed all-uint32 layouts. */
#define FX_Z63_PIXEL_SHIFT_BINDING "camera.photo.pixel_shift"
#define FX_Z63_PIXEL_SHIFT_VERSION 2u
#define FX_Z63_PIXEL_SHIFT_MAX_FRAMES 32u
#define FX_Z63_PIXEL_SHIFT_PATH_BYTES 128u
#define FX_Z63_PIXEL_SHIFT_STEP_PIXELS 4096u
enum {
    FX_Z63_PIXEL_SHIFT_STATUS=0u,FX_Z63_PIXEL_SHIFT_SCAN_BEGIN=1u,
    FX_Z63_PIXEL_SHIFT_SCAN_NEXT=2u,FX_Z63_PIXEL_SHIFT_SCAN_END=3u,
    FX_Z63_PIXEL_SHIFT_SELECT=4u,FX_Z63_PIXEL_SHIFT_RUN=5u,
    FX_Z63_PIXEL_SHIFT_STEP=6u,FX_Z63_PIXEL_SHIFT_CANCEL=7u
};
enum {
    FX_Z63_PIXEL_SHIFT_IDLE=0u,FX_Z63_PIXEL_SHIFT_RUNNING=1u,
    FX_Z63_PIXEL_SHIFT_DONE=2u,FX_Z63_PIXEL_SHIFT_FAILED=3u,
    FX_Z63_PIXEL_SHIFT_CANCELLED=4u
};
typedef struct {
    uint32_t busy,merge_state,last_result,progress_staged,progress_total;
    uint32_t completion_sequence,runner_present,scan_active,reserved;
} FxZ63PixelShiftStatus;
typedef struct { uint32_t preferred_raw,reserved; } FxZ63PixelShiftScanBegin;
typedef struct { uint32_t max_entries,reserved; } FxZ63PixelShiftScanNext;
typedef struct {
    uint32_t bytes_low,bytes_high,has_entry,done,index,count,reserved0,reserved1;
    char path[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
} FxZ63PixelShiftScanEntry;
typedef struct {
    uint32_t count,reserved;
    uint32_t scan_index[FX_Z63_PIXEL_SHIFT_MAX_FRAMES];
} FxZ63PixelShiftSelection;
_Static_assert(sizeof(FxZ63PixelShiftStatus)==36u,"Z63 pixel shift status ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanBegin)==8u,"Z63 pixel shift scan begin ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanNext)==8u,"Z63 pixel shift scan next ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanEntry)==160u,"Z63 pixel shift scan entry ABI");
_Static_assert(sizeof(FxZ63PixelShiftSelection)==136u,"Z63 pixel shift selection ABI");
static inline FxResult fx_sdk_z63_pixel_shift_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_scan_begin(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_SCAN_BEGIN,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_scan_next(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,uint32_t max_entries) {
    const FxZ63PixelShiftScanNext request={max_entries,0u};
    if(!max_entries || max_entries>32u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_SCAN_NEXT,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_pixel_shift_scan_end(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_SCAN_END,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_select(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const FxZ63PixelShiftSelection *request) {
    if(!request || request->reserved ||
       request->count>FX_Z63_PIXEL_SHIFT_MAX_FRAMES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_SELECT,0u,
                           request,sizeof(*request));
}
static inline FxResult fx_sdk_z63_pixel_shift_run(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_RUN,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_step(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_STEP,0u,0,0u);
}
static inline FxResult fx_sdk_z63_pixel_shift_cancel(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PIXEL_SHIFT_CANCEL,0u,0,0u);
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

/* camera.photo.enhance v2: the WLM owns selection, rollback, config codec
 * and menu state. Port exposes only stock observation/writes, the hook
 * report, and raw 16-byte config file primitives after APP_READY. */
#define FX_Z63_PHOTO_ENHANCE_BINDING "camera.photo.enhance"
#define FX_Z63_PHOTO_ENHANCE_VERSION 2u
#define FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES 16u
#define FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED 1u
#define FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE 2u
#define FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY 4u
#define FX_Z63_PHOTO_ENHANCE_FLAG_BUSY 8u
#define FX_Z63_PHOTO_ENHANCE_FLAG_READY 16u
enum { FX_Z63_PHOTO_ENHANCE_STATUS=0u,FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING=1u,
       FX_Z63_PHOTO_ENHANCE_REPORT=2u,FX_Z63_PHOTO_ENHANCE_CLEAR=3u,
       FX_Z63_PHOTO_ENHANCE_CONFIG_READ=4u,FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE=5u };
typedef struct { uint32_t level,reserved; } FxZ63PhotoEnhanceRequest;
typedef struct {
    uint32_t flags,smoothing_stock,lenr_stock,release_stock;
} FxZ63PhotoEnhanceStatus;
typedef struct {
    uint32_t active,flicker_level,dark_level,flicker_limit_q8,
             lenr_units_floor,reserved;
} FxZ63PhotoEnhanceReport;
_Static_assert(sizeof(FxZ63PhotoEnhanceRequest)==8u,"Z63 photo enhance request ABI");
_Static_assert(sizeof(FxZ63PhotoEnhanceStatus)==16u,"Z63 photo enhance status ABI");
_Static_assert(sizeof(FxZ63PhotoEnhanceReport)==24u,"Z63 photo enhance report ABI");
static inline FxResult fx_sdk_z63_photo_enhance_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_enhance_write_smoothing(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,uint32_t stock) {
    const FxZ63PhotoEnhanceRequest request={stock,0u};
    if(stock>1u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_photo_enhance_report(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63PhotoEnhanceReport *report) {
    if(!report)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_REPORT,0u,
                           report,sizeof(*report));
}
static inline FxResult fx_sdk_z63_photo_enhance_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_CLEAR,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_enhance_config_read(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_CONFIG_READ,0u,0,0u);
}
static inline FxResult fx_sdk_z63_photo_enhance_config_write(FxSdkClient *c,
    const FxServiceModule *a,uint64_t binding,const uint8_t *raw,uint32_t bytes) {
    if(!raw || bytes!=FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE,0u,
                           raw,bytes);
}

/* z63.opengate v2: Open Gate (3:2 full-sensor) recording for N-RAW, ProRes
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
 * (low, high) uint32 pair. v2 adds POLICY: the plugin publishes the compact
 * format/tier policy once; Port validates it and fails closed until bound. */
#define FX_Z63_OPENGATE_BINDING "z63.opengate"
#define FX_Z63_OPENGATE_VERSION 2u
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
/* Op codes FX_Z63_OPENGATE_STATUS..FX_Z63_OPENGATE_POLICY live in
 * fenestra_opengate_service.h, included above. */
typedef struct { uint32_t file_type,kind,rate,reserved; } FxZ63OpenGateSelect;
typedef struct { uint32_t file_type,kind,reserved,open_height; } FxZ63OpenGateHeight;
typedef struct { uint32_t file_type,kind; uint32_t bps[2]; } FxZ63OpenGateRowBps;
typedef struct {
    uint32_t file_type,allowed,kind,rate;
    uint32_t plan_kind,latched_file_type,reserved,revision;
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
static inline FxResult fx_sdk_z63_opengate_policy(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63OpenGatePolicySet *policy) {
    if(!policy)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_OPENGATE_POLICY,0u,policy,(uint32_t)sizeof(*policy));
}

/* camera.sensor.black_level v1: plugin-owned C2.01 black-level settling and
 * stills-capture policy. The Port keeps only stock calls and mechanical
 * packet sends; every comparison and target comes from the copied SET record.
 * SEND_* references the plugin-supplied packet slot, never an address. */
#define FX_Z63_BLACKLEVEL_BINDING "camera.sensor.black_level"
#define FX_Z63_BLACKLEVEL_VERSION 1u
#define FX_Z63_BLACKLEVEL_SEND_NONE 0u
#define FX_Z63_BLACKLEVEL_SEND_FAST 1u
#define FX_Z63_BLACKLEVEL_SEND_SLOW 2u
enum {
    FX_Z63_BLACKLEVEL_STATUS=0u,
    FX_Z63_BLACKLEVEL_SET=1u,
    FX_Z63_BLACKLEVEL_CLEAR=2u,
    FX_Z63_BLACKLEVEL_STILLS=3u,
};
typedef struct { uint32_t value,reserved; } FxZ63BlacklevelChoice;
typedef struct {
    uint32_t revision,active;
    uint32_t mode_first,mode_last,mode_inhibit_mask,mode_inhibit_allowed;
    uint32_t capture_inhibit_mask,capture_inhibit_allowed;
    uint32_t gain_action,publish_action,pass_action,start_action,capture_action;
    uint32_t publish_selector,publish_step_blocked;
    uint32_t publish_flags_mask,publish_flags_blocked;
    uint32_t publish_skip_mask,publish_skip_blocked;
    uint32_t publish_aux_mask,publish_aux_blocked;
    uint32_t pass_step_before,pass_step_after;
    uint32_t fast_packet,slow_packet,lens_word;
    uint32_t row_hide_limit,row_value_id,row_value_widget;
    uint32_t offset_group,offset_from,offset_to,blocked_code;
} FxZ63BlacklevelSet;
typedef struct {
    uint32_t revision,active,writable,stills_opt_in;
} FxZ63BlacklevelStatus;
_Static_assert(sizeof(FxZ63BlacklevelSet)==132u,"Z63 blacklevel set ABI");
_Static_assert(sizeof(FxZ63BlacklevelStatus)==16u,"Z63 blacklevel status ABI");
_Static_assert(sizeof(FxZ63BlacklevelChoice)==8u,"Z63 blacklevel choice ABI");
static inline FxResult fx_sdk_z63_blacklevel_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_BLACKLEVEL_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_blacklevel_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63BlacklevelSet *set) {
    if(!set)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_BLACKLEVEL_SET,0u,
                           set,(uint32_t)sizeof(*set));
}
static inline FxResult fx_sdk_z63_blacklevel_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_BLACKLEVEL_CLEAR,0u,0,0u);
}
static inline FxResult fx_sdk_z63_blacklevel_stills(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t value) {
    const FxZ63BlacklevelChoice request={value,0u};
    if(value>1u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_BLACKLEVEL_STILLS,0u,
                           &request,sizeof(request));
}

/* camera.audio.capture_filter v1: biquad cascade on the 48 kHz stereo capture
 * block, applied before the recorder and the audio settings page read it.
 * Coefficients are Q2.30, a0 = 1, in the order b0,b1,b2,a1,a2. SET carries the
 * revision that STATUS returned; unstable stages are refused. */
/* camera.video.desqueeze v2: rows the rear monitor shows for an anamorphic
 * movie. One word: normal y0, normal y1, open-gate y0, open-gate y1, each
 * halved, in 7, 9, 7 and 9 bits from bit 0. The Port draws; the ratio table
 * and the menu belong to the plugin. Closing the binding restores stock. */
#define FX_Z63_DESQUEEZE_BINDING "camera.video.desqueeze"
#define FX_Z63_DESQUEEZE_VERSION 2u
enum { FX_Z63_DESQUEEZE_SET=1u, FX_Z63_DESQUEEZE_CLEAR=2u };
static inline FxResult fx_sdk_z63_desqueeze_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t rows) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DESQUEEZE_SET,0u,&rows,(uint32_t)sizeof(rows));
}
static inline FxResult fx_sdk_z63_desqueeze_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_DESQUEEZE_CLEAR,0u,0,0u);
}

#define FX_Z63_AUDIO_FILTER_BINDING "camera.audio.capture_filter"
#define FX_Z63_AUDIO_FILTER_VERSION 1u
#define FX_Z63_AUDIO_FILTER_STAGES 6u
enum { FX_Z63_AUDIO_FILTER_STATUS=0u, FX_Z63_AUDIO_FILTER_SET=1u, FX_Z63_AUDIO_FILTER_CLEAR=2u };
typedef struct {
    uint32_t revision,active,stages,reserved;
    int32_t coefficients[FX_Z63_AUDIO_FILTER_STAGES][5];
} FxZ63AudioFilterSet;
typedef struct { uint32_t revision,active,writable,blocks,filtered,refused; } FxZ63AudioFilterStatus;
_Static_assert(sizeof(FxZ63AudioFilterSet)==136u,"Z63 audio filter set ABI");
_Static_assert(sizeof(FxZ63AudioFilterStatus)==24u,"Z63 audio filter status ABI");
static inline FxResult fx_sdk_z63_audio_filter_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AUDIO_FILTER_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_audio_filter_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AudioFilterSet *set) {
    if(!set)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AUDIO_FILTER_SET,0u,
                           set,(uint32_t)sizeof(*set));
}
static inline FxResult fx_sdk_z63_audio_filter_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_AUDIO_FILTER_CLEAR,0u,0,0u);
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

/* camera.motion.gyro v1: the Port keeps the e-VR sample ring, APP_READY
 * route gate and raw video-path event; the plugin owns .gcsv policy, path
 * derivation, formatting, timeline and clip lifecycle. Op 0 stays the legacy
 * 16-byte status for existing callers; new callers use op 1+. File commands
 * are narrow privileged primitives admitted only after APP_READY.
 * Ops 11-13 keep recordings apart: each has its own name, start time and
 * samples, so one can be written while the next is recorded. A Port without
 * them answers FX_ARGUMENT. Use either these or ops 2-4, not both. */
#define FX_Z63_GYRO_BINDING "camera.motion.gyro"
#define FX_Z63_GYRO_VERSION 1u
enum {
    FX_Z63_GYRO_STATUS=0u,
    FX_Z63_GYRO_STATUS_V2=1u,
    FX_Z63_GYRO_SAMPLE_READ=2u,
    FX_Z63_GYRO_VIDEO_PATH=3u,
    FX_Z63_GYRO_CLIP_DONE=4u,
    FX_Z63_GYRO_PUBLISH=5u,
    FX_Z63_GYRO_FILE_OPEN=6u,
    FX_Z63_GYRO_FILE_WRITE=7u,
    FX_Z63_GYRO_FILE_CLOSE=8u,
    FX_Z63_GYRO_FILE_REMOVE=9u,
    FX_Z63_GYRO_FILE_RENAME=10u,
    FX_Z63_GYRO_CLIP_GET=11u,     /* the oldest finished recording; value[0]=1, or 0 for none */
    FX_Z63_GYRO_CLIP_SAMPLES=12u, /* its samples in order; value[0]=count, 0 at the end */
    FX_Z63_GYRO_CLIP_RELEASE=13u, /* done with it; samples not read are dropped */
};
/* FILE_CLOSE with this handle closes the file this binding has open, for a
 * caller that lost the reply to its FILE_OPEN. */
#define FX_Z63_GYRO_HANDLE_ANY UINT32_C(0xffffffff)
#define FX_Z63_GYRO_VIDEO_PATH_BYTES 260u
#define FX_Z63_GYRO_PATH_BYTES 96u
#define FX_Z63_GYRO_WRITE_BYTES 752u
typedef struct {
    uint64_t start_ticks;
    uint32_t revision,writable,enabled,app_ready,route_installed,hook_armed;
    uint32_t recording,clips_done,rows,last_error,movie_state;
    uint32_t samples,ring_dropped,ring_count,tick_hz;
    uint32_t path_sequence,video_start_events,video_end_events,path_captured;
    uint32_t open_rc,write_rc,close_rc,commit_rc,last_movie_state,last_live;
    uint32_t reserved;
} FxZ63GyroStatus;
typedef struct { uint64_t ticks; int16_t v[3]; } FxZ63GyroSampleWire;
typedef struct { uint32_t max_samples,reserved; } FxZ63GyroReadRequest;
typedef struct {
    uint32_t clips_done,rows,recording,last_error;
    uint32_t open_rc,write_rc,close_rc,commit_rc;
    uint32_t video_start_events,video_end_events,path_captured;
    uint32_t last_movie_state,last_live,route_installed;
} FxZ63GyroPublish;
typedef struct {
    char path[FX_Z63_GYRO_PATH_BYTES];
    uint32_t flags,attributes;
} FxZ63GyroFileOpen;
typedef struct {
    uint32_t handle,bytes;
    uint8_t data[FX_Z63_GYRO_WRITE_BYTES];
} FxZ63GyroFileWrite;
typedef struct { uint32_t handle,reserved; } FxZ63GyroFileHandle;
typedef struct { char path[FX_Z63_GYRO_PATH_BYTES]; } FxZ63GyroFilePath;
typedef struct {
    char from[FX_Z63_GYRO_PATH_BYTES],to[FX_Z63_GYRO_PATH_BYTES];
} FxZ63GyroFileRename;
typedef struct {
    uint64_t start_ticks;          /* UINT64_MAX when it has no samples */
    uint32_t id,tick_hz,samples;   /* samples kept for it when it ended */
    uint32_t dropped;              /* samples that found the buffer full */
    char path[FX_Z63_GYRO_VIDEO_PATH_BYTES]; /* first video file; empty if none was seen */
    uint32_t reserved;
} FxZ63GyroClip;
typedef struct { uint32_t id,max_samples; } FxZ63GyroClipRequest;
_Static_assert(sizeof(FxZ63GyroStatus)==112u,"Z63 gyro status ABI");
_Static_assert(sizeof(FxZ63GyroSampleWire)==16u,"Z63 gyro sample ABI");
_Static_assert(sizeof(FxZ63GyroFileOpen)==104u,"Z63 gyro file open ABI");
_Static_assert(sizeof(FxZ63GyroFileWrite)==760u,"Z63 gyro file write ABI");
_Static_assert(sizeof(FxZ63GyroFileRename)==192u,"Z63 gyro file rename ABI");
_Static_assert(sizeof(FxZ63GyroClip)==288u,"Z63 gyro clip ABI");
static inline FxResult fx_sdk_z63_gyro_clip_get(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_CLIP_GET,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gyro_clip_samples(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t id,uint32_t max_samples) {
    const FxZ63GyroClipRequest request={id,max_samples};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_CLIP_SAMPLES,0u,
                           &request,(uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_clip_release(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t id) {
    const FxZ63GyroClipRequest request={id,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_CLIP_RELEASE,0u,
                           &request,(uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gyro_status_v2(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_STATUS_V2,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gyro_samples(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t max_samples) {
    const FxZ63GyroReadRequest request={max_samples,0u};
    if(!max_samples || max_samples>48u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_SAMPLE_READ,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_video_path(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_VIDEO_PATH,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gyro_clip_done(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_CLIP_DONE,0u,0,0u);
}
static inline FxResult fx_sdk_z63_gyro_publish(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63GyroPublish *publish) {
    if(!publish)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_PUBLISH,0u,
                           publish,(uint32_t)sizeof(*publish));
}
static inline FxResult fx_sdk_z63_gyro_file_open(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const char *path,uint32_t flags,uint32_t attributes) {
    FxZ63GyroFileOpen request={{0},flags,attributes};
    if(!path)return FX_ARGUMENT;
    uint32_t n=0u;while(n<FX_Z63_GYRO_PATH_BYTES && path[n]){request.path[n]=path[n];++n;}
    if(!n || n==FX_Z63_GYRO_PATH_BYTES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_FILE_OPEN,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_write(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle,const void *data,uint32_t bytes) {
    if(!data || !bytes || bytes>FX_Z63_GYRO_WRITE_BYTES)return FX_ARGUMENT;
    FxZ63GyroFileWrite request;
    request.handle=handle;request.bytes=bytes;
    const uint8_t *p=(const uint8_t *)data;
    for(uint32_t i=0u;i<bytes;++i)request.data[i]=p[i];
    for(uint32_t i=bytes;i<FX_Z63_GYRO_WRITE_BYTES;++i)request.data[i]=0u;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_FILE_WRITE,0u,
                           &request,(uint32_t)sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_close(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle) {
    const FxZ63GyroFileHandle request={handle,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_FILE_CLOSE,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_remove(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const char *path) {
    FxZ63GyroFilePath request={{0}};
    if(!path)return FX_ARGUMENT;
    uint32_t n=0u;while(n<FX_Z63_GYRO_PATH_BYTES && path[n]){request.path[n]=path[n];++n;}
    if(!n || n==FX_Z63_GYRO_PATH_BYTES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_FILE_REMOVE,0u,
                           &request,sizeof(request));
}
static inline FxResult fx_sdk_z63_gyro_file_rename(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const char *from,const char *to) {
    FxZ63GyroFileRename request={{0},{0}};
    if(!from || !to)return FX_ARGUMENT;
    uint32_t n=0u;while(n<FX_Z63_GYRO_PATH_BYTES && from[n]){request.from[n]=from[n];++n;}
    if(!n || n==FX_Z63_GYRO_PATH_BYTES)return FX_ARGUMENT;
    n=0u;while(n<FX_Z63_GYRO_PATH_BYTES && to[n]){request.to[n]=to[n];++n;}
    if(!n || n==FX_Z63_GYRO_PATH_BYTES)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_GYRO_FILE_RENAME,0u,
                           &request,sizeof(request));
}

/* camera.video.movie_trace v1: Port observes C2.01 recording facts and
 * executes plugin-published flush/stop commands. Thermal thresholds,
 * watermark math, sleeping/safe-stop state and recording-tier limits live in
 * the gyro_sidecar plugin; no address or pointer crosses this ABI. */
#define FX_Z63_MOVIE_TRACE_BINDING "camera.video.movie_trace"
#define FX_Z63_MOVIE_TRACE_VERSION 1u
enum {
    FX_Z63_MOVIE_TRACE_STATUS=0u,
    FX_Z63_MOVIE_TRACE_SET=1u,
    FX_Z63_MOVIE_TRACE_COMMAND=2u,
    FX_Z63_MOVIE_TRACE_CLEAR=3u,
};
typedef struct {
    uint32_t revision,writable,recording,movie_state;
    uint32_t recording_epoch,writes,bytes_lo,errors,last_result;
    uint32_t write_while_recording,first_write_movie_state,handle_count,handle_drops;
    uint32_t suspended,tick,file_type,rec_size,tier,thermal_policy;
    int32_t temp[4];
    uint32_t temp_sequence,thermal_event_sequence;
    uint32_t track_mask,thermal_armed,thermal_profile,thermal_state;
    uint32_t thermal_samples,thermal_alarms;
    int32_t thermal_peak_c,thermal_last_c;
    uint32_t flush_requested,flush_claimed,flush_done,flush_tick,flush_result;
    uint32_t stop_pending,stop_started,stop_result;
    uint32_t watermark_limit,watermark_alarm;
} FxZ63MovieTraceStatus;
typedef struct {
    uint32_t revision,track_mask,thermal_armed,thermal_profile;
    uint32_t thermal_state,thermal_samples,thermal_alarms;
    int32_t thermal_peak_c,thermal_last_c;
    uint32_t watermark_limit,watermark_alarm;
} FxZ63MovieTraceSet;
typedef struct {
    uint32_t flush_request,stop_request,reserved,reserved2;
} FxZ63MovieTraceCommand;
_Static_assert(sizeof(FxZ63MovieTraceStatus)==172u,"Z63 movie trace status ABI");
_Static_assert(sizeof(FxZ63MovieTraceSet)==44u,"Z63 movie trace set ABI");
_Static_assert(sizeof(FxZ63MovieTraceCommand)==16u,"Z63 movie trace command ABI");
static inline FxResult fx_sdk_z63_movie_trace_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MOVIE_TRACE_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_movie_trace_set(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63MovieTraceSet *set) {
    if(!set)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MOVIE_TRACE_SET,0u,
                           set,(uint32_t)sizeof(*set));
}
static inline FxResult fx_sdk_z63_movie_trace_command(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t flush_request,uint32_t stop_request) {
    const FxZ63MovieTraceCommand command={flush_request,stop_request,0u,0u};
    if(flush_request>1u || stop_request>2u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MOVIE_TRACE_COMMAND,0u,
                           &command,sizeof(command));
}
static inline FxResult fx_sdk_z63_movie_trace_clear(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MOVIE_TRACE_CLEAR,0u,0,0u);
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

/* camera.assets.font v1: plugin-owned HIF validation, load state machine,
 * retry policy and stock fallback. Port keeps only aligned persistent block
 * allocation, table publication, cache-safe restore and bounded file reads. */
#define FX_Z63_FONT_BINDING "camera.assets.font"
#define FX_Z63_FONT_VERSION 1u
enum { FX_Z63_FONT_STATUS=0u, FX_Z63_FONT_ALLOC=1u, FX_Z63_FONT_WRITE=2u,
       FX_Z63_FONT_PREPARE=3u, FX_Z63_FONT_CLEAN=4u, FX_Z63_FONT_PUBLISH=5u,
       FX_Z63_FONT_FREE=6u, FX_Z63_FONT_RESTORE=7u, FX_Z63_FONT_FILE_OPEN=8u,
       FX_Z63_FONT_FILE_SIZE=9u, FX_Z63_FONT_FILE_READ=10u,
       FX_Z63_FONT_FILE_CLOSE=11u };
typedef struct { uint32_t handle,reserved; } FxZ63FontHandle;
typedef struct { uint32_t bytes,reserved; } FxZ63FontAlloc;
typedef struct { uint32_t handle,offset,size,reserved; } FxZ63FontChunk;
typedef struct { uint32_t handle,hif_size,reserved,reserved2; } FxZ63FontPrepare;
typedef struct { uint32_t file,offset,size,reserved; } FxZ63FontRead;
typedef struct { uint32_t active,cache_count,handle,active_size; } FxZ63FontStatus;
_Static_assert(sizeof(FxZ63FontHandle)==8u,"Z63 font handle ABI");
_Static_assert(sizeof(FxZ63FontChunk)==16u,"Z63 font chunk ABI");
_Static_assert(sizeof(FxZ63FontRead)==16u,"Z63 font read ABI");
_Static_assert(sizeof(FxZ63FontStatus)==16u,"Z63 font status ABI");
static inline FxResult fx_sdk_z63_font_status(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_font_alloc(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t bytes) {
    const FxZ63FontAlloc request={bytes,0u};
    if(!bytes || bytes>4u*1024u*1024u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_ALLOC,0u,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_font_write(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle,uint32_t offset,const void *data,uint32_t size) {
    uint8_t payload[16u+512u]={0};
    if(!handle || !data || !size || size>512u)return FX_ARGUMENT;
    uint32_t h=handle,o=offset,n=size;
    for(uint32_t i=0;i<4u;++i){payload[i]=(uint8_t)(h>>(8u*i));payload[4u+i]=(uint8_t)(o>>(8u*i));payload[8u+i]=(uint8_t)(n>>(8u*i));}
    for(uint32_t i=0;i<size;++i)payload[16u+i]=((const uint8_t *)data)[i];
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_WRITE,0u,payload,16u+size);
}
static inline FxResult fx_sdk_z63_font_prepare(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle,uint32_t hif_size) {
    FxZ63FontPrepare q={handle,hif_size,0u,0u};
    if(!handle || !hif_size)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_PREPARE,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_clean(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle) {
    FxZ63FontHandle q={handle,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_CLEAN,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_publish(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle) {
    FxZ63FontHandle q={handle,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_PUBLISH,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_free(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle) {
    FxZ63FontHandle q={handle,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_FREE,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_restore(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t handle) {
    FxZ63FontHandle q={handle,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_RESTORE,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_file_open(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_FILE_OPEN,0u,0,0u);
}
static inline FxResult fx_sdk_z63_font_file_size(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file) {
    FxZ63FontHandle q={file,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_FILE_SIZE,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_file_read(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file,uint32_t offset,uint32_t size) {
    FxZ63FontRead q={file,offset,size,0u};
    if(!file || !size || size>512u)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_FILE_READ,0u,&q,sizeof(q));
}
static inline FxResult fx_sdk_z63_font_file_close(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t file) {
    FxZ63FontHandle q={file,0u};
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_FONT_FILE_CLOSE,0u,&q,sizeof(q));
}

/* z63.dehaze is deferred. */
/* camera.video.quality v2: plugin-owned H.265 policy published as a bounded
 * scaling rule and selector mask. The Port hook only applies the published
 * parameters to a copied stock row; no row tables or tier percentages live
 * on the camera side of this ABI. */
#define FX_Z63_H265_QUALITY_BINDING "camera.video.quality"
#define FX_Z63_H265_QUALITY_VERSION 2u
enum { FX_Z63_H265_STATUS=0u,FX_Z63_H265_SET=1u,FX_Z63_H265_CLEAR=2u };
enum {
    FX_Z63_H265_TIER_100=0u,FX_Z63_H265_TIER_60=1u,FX_Z63_H265_TIER_45=2u,
    FX_Z63_H265_TIER_30=3u,FX_Z63_H265_TIER_20=4u,FX_Z63_H265_TIER_COUNT=5u,
};
typedef struct {
    uint32_t revision,readable,writable,tier,active;
    uint32_t last_index,last_source_bps,last_target_bps,last_result,applied;
} FxZ63H265QualityStatus;
typedef struct {
    uint32_t expected_revision,tier,reserved;
    uint32_t scale_numerator,scale_denominator;
    uint32_t rate_min_inclusive,rate_max_exclusive,selector_key_expected;
    uint64_t eligible_rows;
} FxZ63H265QualitySet;
_Static_assert(sizeof(FxZ63H265QualityStatus)==40u,"Z63 H265 status ABI");
_Static_assert(sizeof(FxZ63H265QualitySet)==40u,"Z63 H265 set ABI");
static inline FxResult fx_sdk_z63_h265_status(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_H265_STATUS,0u,0,0u);
}
static inline FxResult fx_sdk_z63_h265_set(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
                                           const FxZ63H265QualitySet *request) {
    if(!request || request->tier==0u || request->tier>=FX_Z63_H265_TIER_COUNT)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_H265_SET,0u,request,(uint32_t)sizeof(*request));
}
static inline FxResult fx_sdk_z63_h265_clear(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_H265_CLEAR,0u,0,0u);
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

#define FX_Z63_TEXT_WORDS 340u
typedef struct {
    uint32_t first_slot,slot_count,language,units,reserved;
    uint16_t text[FX_Z63_TEXT_WORDS];
} FxZ63FeatureTextBatch;
_Static_assert(sizeof(FxZ63FeatureTextBatch)<=FX_SERVICE_BYTES,"Z63 text batch ABI");

#define FX_Z63_WAV_SHUTTER_BINDING "camera.photo.wav_shutter"
#define FX_Z63_WAV_SHUTTER_VERSION 1u
#define FX_Z63_WAV_SHUTTER_PRESETS 4u
#define FX_Z63_WAV_MAX_PCM_BYTES 524288u
enum {
    FX_Z63_WAV_OP_QUERY=0u,FX_Z63_WAV_OP_CONFIGURE=1u,
    FX_Z63_WAV_OP_NEXT_EVENT=2u,FX_Z63_WAV_OP_PUBLISH=3u,
    FX_Z63_WAV_OP_CLEAR=4u,FX_Z63_WAV_OP_TEXT=5u
};
enum { FX_Z63_WAV_EVENT_NONE=0u,FX_Z63_WAV_EVENT_SELECT=1u,
       FX_Z63_WAV_EVENT_RESET=2u };
enum {
    FX_Z63_WAV_TEXT_TITLE=0u,
    FX_Z63_WAV_TEXT_ROW_BASE=1u,
    FX_Z63_WAV_TEXT_CHOICE_BASE=6u,
    FX_Z63_WAV_TEXT_LABEL=16u,
    FX_Z63_WAV_TEXT_HELP=17u,
    FX_Z63_WAV_TEXT_COUNT=18u
};
typedef struct {
    uint32_t sound_id,row_id,row_text_id,page_id,title_text_id;
    uint32_t option_row_base,option_text_base;
} FxZ63WavConfig;
_Static_assert(sizeof(FxZ63WavConfig)<=FX_SERVICE_BYTES,"Z63 WAV config ABI");
typedef struct { uint32_t configured,allowed,selected,active; } FxZ63WavStatus;
_Static_assert(sizeof(FxZ63WavStatus)==16u,"Z63 WAV status ABI");
typedef struct { uint32_t kind,value; } FxZ63FeatureEvent;
_Static_assert(sizeof(FxZ63FeatureEvent)==8u,"Z63 feature event ABI");
typedef struct {
    uint64_t module_address;
    uint32_t preset,sample_rate_hz,channels,bytes_per_frame;
    uint32_t frame_count,duration_ms_floor,pcm_bytes,reserved;
} FxZ63WavPublish;
_Static_assert(sizeof(FxZ63WavPublish)==40u,"Z63 WAV publish ABI");
static inline FxResult fx_sdk_z63_wav_call(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t op,const void *data,uint32_t bytes) {
    if(op>FX_Z63_WAV_OP_TEXT)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,op,0u,data,bytes);
}
static inline FxResult fx_sdk_z63_wav_query(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_wav_call(c,a,binding,FX_Z63_WAV_OP_QUERY,0,0u);
}
static inline FxResult fx_sdk_z63_wav_configure(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63WavConfig *config) {
    return config?fx_sdk_z63_wav_call(c,a,binding,FX_Z63_WAV_OP_CONFIGURE,config,
                                      (uint32_t)sizeof(*config)):FX_ARGUMENT;
}
static inline FxResult fx_sdk_z63_wav_next_event(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_wav_call(c,a,binding,FX_Z63_WAV_OP_NEXT_EVENT,0,0u);
}
static inline FxResult fx_sdk_z63_wav_publish(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63WavPublish *publish) {
    return publish?fx_sdk_z63_wav_call(c,a,binding,FX_Z63_WAV_OP_PUBLISH,publish,
                                       (uint32_t)sizeof(*publish)):FX_ARGUMENT;
}
static inline FxResult fx_sdk_z63_wav_clear(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_wav_call(c,a,binding,FX_Z63_WAV_OP_CLEAR,0,0u);
}
static inline FxResult fx_sdk_z63_wav_text(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63FeatureTextBatch *batch) {
    return batch?fx_sdk_z63_wav_call(c,a,binding,FX_Z63_WAV_OP_TEXT,batch,
                                     (uint32_t)sizeof(*batch)):FX_ARGUMENT;
}

#define FX_Z63_AF_OVERLAY_BINDING "camera.af.subject_overlay"
#define FX_Z63_AF_OVERLAY_VERSION 1u
enum {
    FX_Z63_AF_OP_STATUS=0u,FX_Z63_AF_OP_CONFIGURE=1u,
    FX_Z63_AF_OP_NEXT_EVENT=2u,FX_Z63_AF_OP_SELECT=3u,
    FX_Z63_AF_OP_ROLLBACK=4u,FX_Z63_AF_OP_TEXT=5u
};
enum { FX_Z63_AF_EVENT_NONE=0u,FX_Z63_AF_EVENT_SELECT=1u,
       FX_Z63_AF_EVENT_RESET=2u };
enum {
    FX_Z63_AF_TEXT_ROW_OFF=0u,FX_Z63_AF_TEXT_ROW_ON=1u,
    FX_Z63_AF_TEXT_TITLE=2u,FX_Z63_AF_TEXT_CHOICE_BASE=3u,
    FX_Z63_AF_TEXT_BACK=7u,FX_Z63_AF_TEXT_LABEL=8u,
    FX_Z63_AF_TEXT_HELP=9u,FX_Z63_AF_TEXT_COUNT=10u
};
typedef struct {
    uint32_t setting_af_area_key,setting_subject_key;
    uint32_t stock_page_id,option_page_id;
    uint32_t row_text_base,menu_row_id;
} FxZ63AfConfig;
_Static_assert(sizeof(FxZ63AfConfig)==24u,"Z63 AF config ABI");
typedef struct {
    uint32_t configured,allowed,selected,focus_mode;
    uint32_t af_area,subject,observation_generation,reserved;
} FxZ63AfStatus;
_Static_assert(sizeof(FxZ63AfStatus)==32u,"Z63 AF status ABI");
typedef struct { uint32_t on,reserved; } FxZ63AfRequest;
_Static_assert(sizeof(FxZ63AfRequest)==8u,"Z63 AF request ABI");
static inline FxResult fx_sdk_z63_af_call(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t op,const void *data,uint32_t bytes) {
    if(op>FX_Z63_AF_OP_TEXT)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,op,0u,data,bytes);
}
static inline FxResult fx_sdk_z63_af_status(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_STATUS,0,0u);
}
static inline FxResult fx_sdk_z63_af_configure(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63AfConfig *config) {
    return config?fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_CONFIGURE,config,
                                     (uint32_t)sizeof(*config)):FX_ARGUMENT;
}
static inline FxResult fx_sdk_z63_af_next_event(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_NEXT_EVENT,0,0u);
}
static inline FxResult fx_sdk_z63_af_select(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,uint32_t on) {
    const FxZ63AfRequest request={on,0u};
    if(on>1u)return FX_ARGUMENT;
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_SELECT,&request,sizeof(request));
}
static inline FxResult fx_sdk_z63_af_rollback(FxSdkClient *c,const FxServiceModule *a,uint64_t binding) {
    return fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_ROLLBACK,0,0u);
}
static inline FxResult fx_sdk_z63_af_text(FxSdkClient *c,const FxServiceModule *a,
    uint64_t binding,const FxZ63FeatureTextBatch *batch) {
    return batch?fx_sdk_z63_af_call(c,a,binding,FX_Z63_AF_OP_TEXT,batch,
                                    (uint32_t)sizeof(*batch)):FX_ARGUMENT;
}
#endif
