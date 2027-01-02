/* SB04 private scene operation. All sample paths are observational. */
#include "../firmware.h"
#include "../recording_state.h"
#if !defined(FX_CARD_PORT_ATTACH) && !defined(FX_FREESTANDING)
/* Standalone scene tests can omit the recorder. */
extern uint32_t fx_z63_recording_session(void) __attribute__((weak));
#endif
enum { SB_READ=0x534204u };
static atomic_flag sb_lock=ATOMIC_FLAG_INIT;
static _Atomic uint32_t sb_armed;
static uint32_t sb_cause;
static uint32_t sb_l,sb_r,sb_pending,sb_session;
static uint64_t sb_tick;
static int sb_video(void){
    return FW_AT(uint8_t,UINT64_C(0xa0343bdb0))==1u &&
        FW_AT(uint32_t,UINT64_C(0xa03475340))!=0u &&
        FW_AT(uint32_t,UINT64_C(0xa03ab981c))==1u;
}
/* At the factory shift, w0 is status and w8,w11 still have both words. */
void blue_event(uint32_t kind,uint32_t status,uint32_t l,uint32_t r){
    (void)kind;
    if(!atomic_load(&sb_armed)||atomic_flag_test_and_set_explicit(&sb_lock,memory_order_acquire))return;
    sb_cause=(status&65535u)?1u:(status>>16)!=16u?2u:(l>8388608u||r>8388608u)?3u:5u;
    uint32_t session=fx_z63_recording_session();
    uint64_t now=fw_ticks();
    if(!atomic_load(&sb_armed)||status!=(16u<<16)||l>8388608u||r>8388608u){
        sb_pending=0u;sb_tick=0u;
    }else{
        if(!sb_pending||session!=sb_session||now-sb_tick>fw_rate()/4u){sb_l=l;sb_r=r;}
        else {if(l>sb_l)sb_l=l;if(r>sb_r)sb_r=r;}
        sb_session=session;sb_tick=now;sb_pending=1u;
    }
    atomic_flag_clear_explicit(&sb_lock,memory_order_release);
}
static FxResult sb_read(FxServiceReply *a){
#if !defined(FX_CARD_PORT_ATTACH) && !defined(FX_FREESTANDING)
    if (!fx_z63_recording_session) return FX_CAPABILITY;
#endif
    if((FW_AT(uint32_t,UINT64_C(0x40c82210))>>26)!=5u)return FX_CAPABILITY;
    if(atomic_flag_test_and_set_explicit(&sb_lock,memory_order_acquire))return FX_BUSY;
    uint32_t first=!atomic_exchange(&sb_armed,1u);
    int video=sb_video();
    if(first||!video||sb_session!=fx_z63_recording_session()||!sb_tick||fw_ticks()-sb_tick>fw_rate()/4u){
        sb_pending=0u;sb_tick=0u;
    }
    if(first)sb_cause=0;
    a->value[0]=0x534204u;
    a->value[1]=!sb_tick?0u:sb_pending?2u:1u;
    a->value[2]=sb_tick?sb_l:(!video?4u:sb_cause);a->value[3]=sb_r;
    sb_pending=0u;
    atomic_flag_clear_explicit(&sb_lock,memory_order_release);
    return FX_OK;
}

typedef struct { DsArea at; uint8_t y, u, v, digits; } SbBox;
