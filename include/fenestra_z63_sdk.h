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
    FX_Z63_VIDEO_COLOR_STATUS=4u
};
enum {
    FX_Z63_VIDEO_COLOR_STATUS_COMMITTED=1u<<0,
    FX_Z63_VIDEO_COLOR_STATUS_ATTACHED=1u<<1,
    FX_Z63_VIDEO_COLOR_STATUS_CURVE_STAGED=1u<<2,
    FX_Z63_VIDEO_COLOR_STATUS_VIEW_ASSIST_STAGED=1u<<3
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
_Static_assert(sizeof(FxZ63VideoColorCurve)==490u,"Z63 video color curve ABI");
_Static_assert(sizeof(FxZ63VideoColorViewAssist)==296u,"Z63 video color view assist ABI");
_Static_assert(sizeof(FxZ63VideoColorCommit)==24u,"Z63 video color commit ABI");
_Static_assert(sizeof(FxZ63VideoColorStatus)==8u,"Z63 video color status ABI");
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

/* camera.card.config v1: Read/Write of the single fixed A:\FENESTRA\LUT.CFG
 * record (248 bytes). The path is an enum, never a string; both directions
 * carry one 16-byte header plus the record. Admitted only after APP_READY,
 * with the card mounted and no recording in progress. */
#define FX_Z63_CARD_CONFIG_BINDING "camera.card.config"
#define FX_Z63_CARD_CONFIG_VERSION 1u
#define FX_Z63_CARD_CONFIG_RECORD_BYTES 248u
#define FX_Z63_CARD_CONFIG_PATH_LUT_CFG 1u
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
    FX_Z63_MENU_PLACE_COUNT
};
enum {
    FX_Z63_MENU2_CONTROL_TOGGLE = 1u,   /* value 0/1 */
    FX_Z63_MENU2_CONTROL_CHOICE,        /* value = option index */
    FX_Z63_MENU2_CONTROL_ACTION,        /* each press dispatches an event */
    FX_Z63_MENU2_CONTROL_STATUS,        /* read only; option_count=1, shows options[0] */
    FX_Z63_MENU2_CONTROL_SUBPAGE        /* enters the plugin's own page */
};
enum { FX_Z63_MENU2_REGISTER=0u,FX_Z63_MENU2_UPDATE=1u,FX_Z63_MENU2_UNREGISTER=2u,
       FX_Z63_MENU2_PLACE_INFO=3u,FX_Z63_MENU2_EVENT=4u };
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
_Static_assert(sizeof(FxZ63Menu2Row)<=FX_SERVICE_BYTES,"Z63 menu2 row fits one exchange");
static inline FxResult fx_sdk_z63_menu2(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,
    uint32_t op,const void *data,uint32_t bytes) {
    if(op>FX_Z63_MENU2_EVENT)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_MENU2_VERSION*256u+op,0u,data,bytes);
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
       /* v2 addition: resolve a feature id string (NUL padded, 32 bytes) to
        * the code GET/SET accept, including z63.menu v2 rows. */
       FX_Z63_GATE_LOOKUP=16u };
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

/* camera.video.codec_nraw v1: set or clear the bounded N-RAW tier using the
 * binding's own owner/token lease. The raw stock-budget callback is
 * intentionally not part of the EL0 ABI. */
#define FX_Z63_NRAW_BINDING "camera.video.codec_nraw"
#define FX_Z63_NRAW_VERSION 1u
#define FX_Z63_NRAW_TIER_BASIC 0u
#define FX_Z63_NRAW_TIER_FINE 1u
#define FX_Z63_NRAW_TIER_NORMAL 2u
#define FX_Z63_NRAW_TIER_HIGH 3u
enum { FX_Z63_NRAW_STATUS=0u,FX_Z63_NRAW_SET=1u,FX_Z63_NRAW_CLEAR=2u,
       FX_Z63_NRAW_TIER=FX_Z63_NRAW_SET,FX_Z63_NRAW_RESTORE=FX_Z63_NRAW_CLEAR };
typedef struct { uint32_t tier,reserved; } FxZ63NrawRequest;
_Static_assert(sizeof(FxZ63NrawRequest)==8u,"Z63 N-RAW request ABI");
static inline FxResult fx_sdk_z63_nraw_tier(FxSdkClient *c,const FxServiceModule *a,uint64_t binding,uint32_t tier) {
    if(tier>FX_Z63_NRAW_TIER_HIGH)return FX_ARGUMENT;
    return fx_sdk_platform(c,a,FX_BIND_CALL,binding,FX_Z63_NRAW_SET,tier,0,0u);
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

/* z63.dehaze is deferred. */
/* camera.video.quality v2: plugin-owned H.265 policy published as a bounded
 * scaling rule and selector mask. The Port hook only applies the published
 * parameters to a copied stock row; no row tables or tier percentages live
 * on the camera side of this ABI. */
#define FX_Z63_H265_QUALITY_BINDING "camera.video.quality"
#define FX_Z63_H265_LEGACY_BINDING "z63.h265.quality"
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
#endif
