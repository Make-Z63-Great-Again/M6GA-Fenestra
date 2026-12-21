#include "z63_plugin_text.h"
#include "fenestra_memory.h"
static uint16_t pool[Z63_PLUGIN_TEXT_DOMAINS][2][Z63_PLUGIN_TEXT_WORDS];
static uint16_t offset[Z63_PLUGIN_TEXT_DOMAINS][Z63_PLUGIN_TEXT_SLOTS][2];
static uint8_t length[Z63_PLUGIN_TEXT_DOMAINS][Z63_PLUGIN_TEXT_SLOTS][2];
void z63_svc_text_clear(uint32_t d) {
    if(d>=Z63_PLUGIN_TEXT_DOMAINS)return;
    memset(pool[d],0,sizeof(pool[d]));memset(offset[d],0,sizeof(offset[d]));
    memset(length[d],0,sizeof(length[d]));
}
FxResult z63_svc_text_store(uint32_t d,const FxServiceRequest *q,FxServiceReply *a) {
    (void)a;
    if(d>=Z63_PLUGIN_TEXT_DOMAINS||!q||q->bytes!=(uint32_t)sizeof(FxZ63FeatureTextBatch))
        return FX_ARGUMENT;
    FxZ63FeatureTextBatch b;memcpy(&b,q->data,sizeof(b));
    if(b.reserved||b.language>1u||!b.slot_count||b.first_slot>=Z63_PLUGIN_TEXT_SLOTS||
       b.slot_count>Z63_PLUGIN_TEXT_SLOTS-b.first_slot||!b.units||
       b.units>Z63_PLUGIN_TEXT_WORDS)return FX_ARGUMENT;
    uint32_t pos=0u;
    for(uint32_t i=0u;i<b.slot_count;++i) {
        uint32_t n=0u;
        while(pos+n<b.units&&n+1u<Z63_PLUGIN_TEXT_WORDS&&b.text[pos+n])++n;
        if(!n||pos+n>=b.units||b.text[pos+n])return FX_ARGUMENT;
        offset[d][b.first_slot+i][b.language]=(uint16_t)pos;
        length[d][b.first_slot+i][b.language]=(uint8_t)n;
        pos+=n+1u;
    }
    if(pos!=b.units)return FX_ARGUMENT;
    memcpy(pool[d][b.language],b.text,b.units*sizeof(uint16_t));
    return FX_OK;
}
const uint16_t *z63_svc_text_get(uint32_t d,uint32_t slot,uint32_t lang,uint32_t *bytes) {
    static const uint16_t empty[1]={0u};
    if(bytes)*bytes=0u;
    if(d>=Z63_PLUGIN_TEXT_DOMAINS||slot>=Z63_PLUGIN_TEXT_SLOTS||lang>1u)return empty;
    const uint32_t n=length[d][slot][lang];
    if(!n)return empty;
    if(bytes)*bytes=n*(uint32_t)sizeof(uint16_t);
    return pool[d][lang]+offset[d][slot][lang];
}
