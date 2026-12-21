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
#endif
