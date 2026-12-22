#include "z63_wav_shutter.h"
#include "z63_plugin_text.h"
#include "../fenestra_gate.h"
#include "fenestra_memory.h"
#include "../../../card_boot_native.h"
#include <stdatomic.h>
#define WAV_SPINS 200000u
#define WAV_TEXT_DOMAIN 0u
typedef struct {
    _Atomic uint32_t lock,selected,active,event,owner,owner_generation;
    _Atomic(FxZ63WavShutterSink) sink;
    uint8_t *buffer;
    uint32_t capacity,rate,channels,frame_bytes,frames,duration,pcm_bytes;
} WavState;
static WavState wav;
FxZ63WavConfig fx_z63_wav_shutter_config_state;
static int take(uint32_t spin) {
    uint32_t n=0u;
    while(atomic_exchange_explicit(&wav.lock,1u,memory_order_acquire)) {
        if(!spin||++n>=WAV_SPINS)return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}
static void give(void){atomic_store_explicit(&wav.lock,0u,memory_order_release);}
static void clear_locked(void) {
    wav.rate=wav.channels=wav.frame_bytes=wav.frames=wav.duration=wav.pcm_bytes=0u;
    atomic_store_explicit(&wav.selected,0u,memory_order_release);
    atomic_store_explicit(&wav.active,0u,memory_order_release);
}
static void release_buffer(void) {
    if(wav.buffer){fx_card_boot_release(0,wav.buffer);wav.buffer=0;wav.capacity=0u;}
}
static void clear_all(void) {
    if(take(1u)) {
        clear_locked();
        release_buffer();give();
    } else {
        atomic_store_explicit(&wav.selected,0u,memory_order_release);
        atomic_store_explicit(&wav.active,0u,memory_order_release);
    }
    fx_z63_wav_shutter_config_state.sound_id=0u;
    atomic_store_explicit(&wav.event,0u,memory_order_release);
    z63_svc_text_clear(WAV_TEXT_DOMAIN);
}
static int config_ok(const FxZ63WavConfig *c) {
    return c&&c->sound_id&&c->row_id&&c->row_text_id&&c->page_id&&
        c->title_text_id&&c->option_row_base&&c->option_text_base;
}
int fx_z63_wav_shutter_allowed(const FxZ63PortState *p) {
    return p&&fx_z63_item51_master(&p->item51)&&
        fx_z63_fenestra_feature_allowed(p,"wav_shutter");
}
void fx_z63_wav_shutter_bind_sink(FxZ63WavShutterSink s) {
    atomic_store_explicit(&wav.sink,s,memory_order_release);
}
uint32_t fx_z63_wav_shutter_selected_port(const FxZ63PortState *p) {
    if(!fx_z63_wav_shutter_allowed(p)||!fx_z63_wav_shutter_config_state.sound_id)return 0u;
    const uint32_t s=atomic_load_explicit(&wav.selected,memory_order_acquire);
    return s<=FX_Z63_WAV_SHUTTER_PRESETS?s:0u;
}
int fx_z63_wav_shutter_request(FxZ63PortState *p,uint32_t preset) {
    if(!fx_z63_wav_shutter_allowed(p)||preset>FX_Z63_WAV_SHUTTER_PRESETS)return 0;
    atomic_store_explicit(&wav.event,(FX_Z63_WAV_EVENT_SELECT<<8u)|(preset&0xffu),
                          memory_order_release);
    return 1;
}
void fx_z63_wav_shutter_port_reset(FxZ63PortState *p) {
    (void)p;
    if(take(1u)){clear_locked();release_buffer();give();}
    else{atomic_store_explicit(&wav.selected,0u,memory_order_release);
         atomic_store_explicit(&wav.active,0u,memory_order_release);}
    atomic_store_explicit(&wav.event,FX_Z63_WAV_EVENT_RESET<<8u,memory_order_release);
}
const uint16_t *fx_z63_wav_shutter_text(uint32_t slot,uint32_t language,uint32_t *b) {
    return z63_svc_text_get(WAV_TEXT_DOMAIN,slot,language,b);
}
static FxResult op_query(FxZ63PortState *p,FxServiceReply *a) {
    FxZ63WavStatus s;
    memset(&s,0,sizeof(s));
    s.configured=fx_z63_wav_shutter_config_state.sound_id!=0u;
    s.allowed=fx_z63_wav_shutter_allowed(p)?1u:0u;
    s.selected=atomic_load_explicit(&wav.selected,memory_order_acquire);
    s.active=atomic_load_explicit(&wav.active,memory_order_acquire);
    memcpy(a->data,&s,sizeof(s));a->bytes=(uint32_t)sizeof(s);return FX_OK;
}
static FxResult op_publish(FxZ63PortState *p,FxPlatformOwner *o,const FxServiceRequest *q) {
    if(q->bytes!=(uint32_t)sizeof(FxZ63WavPublish)||!fx_z63_wav_shutter_config_state.sound_id)
        return FX_ARGUMENT;
    FxZ63WavPublish r;memcpy(&r,q->data,sizeof(r));
    if(r.reserved||!r.preset||r.preset>FX_Z63_WAV_SHUTTER_PRESETS||
       !r.sample_rate_hz||r.sample_rate_hz>48000u||
       (r.channels!=1u&&r.channels!=2u)||r.bytes_per_frame!=r.channels*2u||
       !r.frame_count||!r.pcm_bytes||r.pcm_bytes>FX_Z63_WAV_MAX_PCM_BYTES||
       (uint64_t)r.pcm_bytes!=(uint64_t)r.frame_count*r.bytes_per_frame||
       r.duration_ms_floor>3000u||!r.module_address)return FX_ARGUMENT;
    if(!fx_z63_wav_shutter_allowed(p)||!o)return FX_CAPABILITY;
    if(!take(1u))return FX_BUSY;
    if(wav.capacity<r.pcm_bytes) {
        uint8_t *n=(uint8_t *)fx_card_boot_allocate(0,r.pcm_bytes);
        if(!n){clear_locked();give();return FX_BUDGET;}
        release_buffer();wav.buffer=n;wav.capacity=r.pcm_bytes;
    }
    clear_locked();
    const uintptr_t base=(uintptr_t)o->module_image;
    FxResult out=FX_BOUNDS;
    if(base&&r.module_address>=base&&r.module_address-base<=o->module_bytes&&
       r.pcm_bytes<=o->module_bytes-(uint32_t)(r.module_address-base)) {
        memcpy(wav.buffer,(const void *)(uintptr_t)r.module_address,r.pcm_bytes);
        out=FX_OK;
    }
    if(out==FX_OK) {
        wav.rate=r.sample_rate_hz;wav.channels=r.channels;wav.frame_bytes=r.bytes_per_frame;
        wav.frames=r.frame_count;wav.duration=r.duration_ms_floor;wav.pcm_bytes=r.pcm_bytes;
        atomic_store_explicit(&wav.selected,r.preset,memory_order_release);
        atomic_store_explicit(&wav.active,1u,memory_order_release);
    }
    give();return out;
}
FxResult z63_svc_wav_call(FxZ63PortState *p,FxPlatformOwner *o,
                          const FxServiceRequest *q,FxServiceReply *a) {
    if(!p||!o||!q||!a||q->arg[3]||q->arg[2]>FX_Z63_WAV_OP_TEXT)return FX_ARGUMENT;
    a->bytes=0u;
    if(atomic_load_explicit(&wav.owner,memory_order_acquire)!=o->owner||
       atomic_load_explicit(&wav.owner_generation,memory_order_acquire)!=o->generation) {
        clear_all();atomic_store_explicit(&wav.owner,o->owner,memory_order_release);
        atomic_store_explicit(&wav.owner_generation,o->generation,memory_order_release);
    }
    switch((uint32_t)q->arg[2]) {
    case FX_Z63_WAV_OP_QUERY:return q->bytes?FX_ARGUMENT:op_query(p,a);
    case FX_Z63_WAV_OP_CONFIGURE: {
        if(q->bytes!=(uint32_t)sizeof(FxZ63WavConfig))return FX_ARGUMENT;
        FxZ63WavConfig c;memcpy(&c,q->data,sizeof(c));
        if(!config_ok(&c))return FX_ARGUMENT;
        if(!take(1u))return FX_BUSY;
        fx_z63_wav_shutter_config_state=c;give();return FX_OK;
    }
    case FX_Z63_WAV_OP_NEXT_EVENT: {
        if(q->bytes)return FX_ARGUMENT;
        const uint32_t w=atomic_exchange_explicit(&wav.event,0u,memory_order_acq_rel);
        if(!w)return FX_EMPTY;
        FxZ63FeatureEvent e={(w>>8u)&0xffu,w&0xffu};
        memcpy(a->data,&e,sizeof(e));a->bytes=(uint32_t)sizeof(e);return FX_OK;
    }
    case FX_Z63_WAV_OP_PUBLISH:return op_publish(p,o,q);
    case FX_Z63_WAV_OP_CLEAR:
        if(q->bytes)return FX_ARGUMENT;
        if(!take(1u))return FX_BUSY;
        clear_locked();give();return FX_OK;
    case FX_Z63_WAV_OP_TEXT:return z63_svc_text_store(WAV_TEXT_DOMAIN,q,a);
    default:return FX_ARGUMENT;
    }
}
void z63_svc_wav_detach(FxZ63PortState *p) {
    (void)p;clear_all();
}
uint64_t fx_z63_wav_shutter_play(uint64_t id,uint64_t cb,uint64_t a2,uint64_t a3,
    uint64_t a4,uint64_t a5,uint64_t a6,uint64_t a7) {
    FxZ63PortState *p=fx_z63_port_state();
    if(fx_z63_wav_shutter_allowed(p)&&fx_z63_wav_shutter_config_state.sound_id&&
       atomic_load_explicit(&wav.active,memory_order_acquire)&&take(0u)) {
        int played=0;
        if(fx_z63_wav_shutter_config_state.sound_id==id&&wav.buffer&&wav.pcm_bytes) {
            const FxZ63WavPcmView v={wav.buffer,(size_t)wav.pcm_bytes,wav.rate,
                wav.frames,wav.duration,(uint16_t)wav.channels,(uint16_t)wav.frame_bytes};
            FxZ63WavShutterSink s=atomic_load_explicit(&wav.sink,memory_order_acquire);
            if(s)played=s(&v,(uint32_t)id);
        }
        give();if(played)return 1u;
    }
    return fx_z63_wav_stock_play(id,cb,a2,a3,a4,a5,a6,a7);
}
int fx_z63_wav_shutter_sound_layout_hook(FxNativeRow rows[7],uintptr_t events[7],
    FxNativeEvent extra[FX_NATIVE_EVENTS],const FxNativeRow *stock_rows,
    const uintptr_t *stock_events,uint32_t count,uintptr_t action) {
    const FxZ63WavConfig *c=&fx_z63_wav_shutter_config_state;
    if(!rows||!events||!extra||!stock_rows||!stock_events||!action||
       count!=FX_Z63_SOUND_STOCK_ROWS||!c->sound_id||
       stock_rows[2u].word[6]!=0x3be1u||!stock_events[2u])return FX_ARGUMENT;
    memcpy(rows,stock_rows,(size_t)count*sizeof(*rows));
    memcpy(events,stock_events,(size_t)count*sizeof(*events));
    static const uint32_t events4[4]={0x2b3u,0x2b8u,0x2ccu,0x2dbu};
    FxNativeRow *r=&rows[count];*r=rows[1u];r->word[0]=c->row_text_id;
    r->word[2]=0xffffu;r->word[4]=(r->word[4]&~UINT32_C(0x221d))|UINT32_C(0x40);
    r->word[5]=0xffffu;r->word[6]=c->row_id;
    if(fx_native_menu_link(extra,(const FxNativeEvent *)(uintptr_t)stock_events[2u],
       0x3f2u,events4,action,c->page_id)!=FX_OK)return FX_INTEGRITY;
    events[count]=(uintptr_t)extra;return FX_OK;
}
typedef struct {
    uint64_t (*play)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
} FxZ63WavHookTable;
const FxZ63WavHookTable fx_z63_wav_shutter_hooks={fx_z63_wav_shutter_play};

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int wav_shutter_gate_ctrl(FxZ63PortState *p, uint32_t op)
{
    (void)op;
    fx_z63_wav_shutter_port_reset(p);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(wav_shutter, {
    .id_code = Z63_FEATURE_WAV_SHUTTER,
    .ops_mask = Z63_GATE_HAS_ROLLBACK,
    .control = wav_shutter_gate_ctrl,
});
