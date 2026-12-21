#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/sdk_services/z63_af_overlay.h"
#include "../src/platform/z63_c201/sdk_services/z63_af_overlay_menu_hook.h"
#include "fenestra_native_menu.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef memset
#undef memcpy
#undef memmove
#undef memcmp

static FxZ63PortState host_port;
static int host_master=1,host_gate=1,host_busy;
static uint32_t stock_context_calls,stock_context_mode,stock_keys[8],stock_key_count;
static uint32_t stock_result=77u;

FxZ63PortState *fx_z63_port_state(void){return &host_port;}
int fx_z63_item51_master(const FxZ63Item51 *s){(void)s;return host_master;}
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *p,const char *id){
    (void)p;return host_gate&&id&&strcmp(id,"af_subject_overlay")==0;
}
int fx_z63_item51_select_af_overlay(FxZ63PortState *p,uint32_t on){
    if(!p||!host_master||!host_gate||host_busy||on>1u)return 0;
    atomic_store_explicit(&p->item51.af_overlay,on,memory_order_release);return 1;
}
uint32_t fx_z63_item51_af_overlay(const FxZ63PortState *p){
    return p?atomic_load_explicit(&p->item51.af_overlay,memory_order_acquire):0u;
}
uint32_t fx_z63_af_overlay_stock_context(uint32_t mode,void *out){
    ++stock_context_calls;stock_context_mode=mode;if(out)*(uint8_t *)out=0x5au;return stock_result;
}
uint32_t fx_z63_af_overlay_stock_setting_get(uint32_t key){
    if(stock_key_count<8u)stock_keys[stock_key_count++]=key;
    return key==UINT32_C(0x0600056d)?1u:5u;
}
void *fx_card_boot_allocate(void *c,uint32_t bytes){(void)c;return calloc(1u,bytes?bytes:1u);}
void fx_card_boot_release(void *c,void *p){(void)c;free(p);}
void *fx_memset(void *d,int v,size_t n){return memset(d,v,n);}
void *fx_memcpy(void *d,const void *s,size_t n){return memcpy(d,s,n);}
void *fx_memmove(void *d,const void *s,size_t n){return memmove(d,s,n);}
int fx_memcmp(const void *a,const void *b,size_t n){return memcmp(a,b,n);}
void *fx_ram_copy(void *d,const void *s,size_t n){return memcpy(d,s,n);}
void fx_ram_zero(void *d,size_t n){memset(d,0,n);}
int fx_ram_equal(const void *a,const void *b,size_t n){return memcmp(a,b,n)==0;}

static FxNativePage g_page;
static FxNativeDescriptor g_desc;
static FxNativeRow g_rows[7];
static uintptr_t g_events[7];
static FxNativeEvent g_template[18];
static uint8_t g_header[272];
static uintptr_t g_callbacks[5]={1u,1u,1u,1u,1u};

static void reset_host(void)
{
    memset(&host_port,0,sizeof(host_port));
    memset(&g_page,0,sizeof(g_page));memset(&g_desc,0,sizeof(g_desc));
    memset(g_rows,0,sizeof(g_rows));memset(g_events,0,sizeof(g_events));
    memset(g_template,0,sizeof(g_template));
    atomic_init(&host_port.item51.master,FX_Z63_MASTER_ON);
    host_master=host_gate=1;host_busy=0;
    stock_context_calls=stock_context_mode=stock_key_count=0u;
    stock_result=77u;
    z63_svc_af_detach(0);
    static const uint32_t ids[7]={0x2d7fu,0x2d80u,0x2d81u,0x2e75u,0x2d82u,0x2e76u,0x2d83u};
    for(uint32_t i=0u;i<7u;++i)g_rows[i].word[6]=ids[i];
    g_page.identity=(0x92u<<16)|2u;g_page.descriptor=(uintptr_t)&g_desc;
    g_page.callbacks=(uintptr_t)g_callbacks;
    g_desc.count=7u;g_desc.header=(uintptr_t)g_header;
    g_desc.rows=(uintptr_t)g_rows;g_desc.events=(uintptr_t)g_events;
    g_events[0]=(uintptr_t)g_template;
    g_template[0].event=0x2b3u;g_template[1].event=0x2b8u;
    g_template[2].event=0x2ccu;g_template[3].event=0x2dbu;
    g_template[4].event=0x2abu;g_template[5].event=0x3f2u;
}
FxNativePage *fx_z63_page_original(uint32_t group,uint32_t id){
    return group==2u&&(id&0xffffu)==0x92u?&g_page:0;
}

static void make_config(FxZ63AfConfig *c)
{
    memset(c,0,sizeof(*c));
    c->setting_af_area_key=0x0600056du;c->setting_subject_key=0x0600058du;
    c->stock_page_id=0x92u;c->option_page_id=0x7011u;
    c->row_text_base=3424u;c->menu_row_id=0x7f88u;
}
static FxResult call(FxPlatformOwner *o,uint32_t op,const void *data,uint32_t bytes,FxServiceReply *r)
{
    FxServiceRequest q;memset(&q,0,sizeof(q));q.arg[2]=op;q.bytes=bytes;
    if(data&&bytes)memcpy(q.data,data,bytes);
    return z63_svc_af_call(&host_port,o,&q,r);
}
static void publish_text(FxPlatformOwner *o)
{
    FxZ63FeatureTextBatch b;FxServiceReply r;
    memset(&b,0,sizeof(b));b.slot_count=10u;b.units=20u;
    for(uint32_t i=0u;i<10u;++i){b.text[i*2u]=(uint16_t)('0'+i);b.text[i*2u+1u]=0u;}
    assert(call(o,FX_Z63_AF_OP_TEXT,&b,sizeof(b),&r)==FX_OK);
}
static void test_service_gate_and_text(void)
{
    FxPlatformOwner o={0};FxServiceReply r;FxZ63AfConfig cfg;FxZ63AfStatus s;
    FxZ63AfRequest req;FxZ63FeatureEvent ev;uint8_t out=0u;
    reset_host();o.owner=7u;o.generation=3u;make_config(&cfg);
    assert(call(&o,FX_Z63_AF_OP_CONFIGURE,&cfg,sizeof(cfg),&r)==FX_OK);
    assert(fx_z63_af_overlay_gate_context(1u,&out)==stock_result);
    assert(out==0x5au&&stock_context_calls==1u&&stock_context_mode==1u);
    assert(stock_key_count==2u&&stock_keys[0]==0x0600056du&&stock_keys[1]==0x0600058du);
    assert(call(&o,FX_Z63_AF_OP_STATUS,0,0u,&r)==FX_OK&&r.bytes==sizeof(s));
    memcpy(&s,r.data,sizeof(s));
    assert(s.configured&&s.allowed&&!s.selected&&s.focus_mode==1u&&s.af_area==1u&&s.subject==5u);
    req.on=1u;req.reserved=0u;
    assert(call(&o,FX_Z63_AF_OP_SELECT,&req,sizeof(req),&r)==FX_OK);
    assert(fx_z63_item51_af_overlay(&host_port)==1u);
    assert(call(&o,FX_Z63_AF_OP_STATUS,0,0u,&r)==FX_OK);
    memcpy(&s,r.data,sizeof(s));assert(s.selected==1u);
    host_busy=1;req.on=0u;
    assert(call(&o,FX_Z63_AF_OP_SELECT,&req,sizeof(req),&r)==FX_CAPABILITY);
    assert(fx_z63_item51_af_overlay(&host_port)==1u);host_busy=0;
    assert(fx_z63_af_overlay_request(&host_port,0u)==1);
    assert(call(&o,FX_Z63_AF_OP_NEXT_EVENT,0,0u,&r)==FX_OK);
    memcpy(&ev,r.data,sizeof(ev));assert(ev.kind==FX_Z63_AF_EVENT_SELECT&&ev.value==0u);
    assert(call(&o,FX_Z63_AF_OP_ROLLBACK,0,0u,&r)==FX_OK);
    assert(fx_z63_item51_af_overlay(&host_port)==0u);
    fx_z63_af_overlay_port_reset(&host_port);
    assert(call(&o,FX_Z63_AF_OP_NEXT_EVENT,0,0u,&r)==FX_OK);
    memcpy(&ev,r.data,sizeof(ev));assert(ev.kind==FX_Z63_AF_EVENT_RESET);
    publish_text(&o);
    uint32_t n=0u;const uint16_t *t=fx_z63_af_overlay_text(0u,0u,&n);
    assert(t[0]=='0'&&t[1]==0u&&n==2u);
    z63_svc_af_detach(0);
}
static void test_menu_hook(void)
{
    FxPlatformOwner o={0};FxServiceReply r;FxZ63AfConfig cfg;
    reset_host();o.owner=7u;o.generation=4u;make_config(&cfg);
    assert(call(&o,FX_Z63_AF_OP_CONFIGURE,&cfg,sizeof(cfg),&r)==FX_OK);
    publish_text(&o);
    FxNativePage *page=fx_z63_af_overlay_menu_project(&host_port,0x92u);
    assert(page&&page!=&g_page);
    const FxNativeDescriptor *d=(const FxNativeDescriptor *)(uintptr_t)page->descriptor;
    assert(d&&d->count==8u);
    const FxNativeRow *rows=(const FxNativeRow *)(uintptr_t)d->rows;
    assert(rows[7].word[0]==cfg.row_text_base&&rows[7].word[6]==cfg.menu_row_id);
    assert((rows[7].word[4]&0x221du)==0u&&
           (rows[7].word[4]&0x40u)==0x40u&&rows[7].word[5]==0xffffu);
    FxNativePage *option=fx_z63_af_overlay_menu_project(&host_port,0x7011u);
    assert(option&&(option->identity>>16)==0x7011u);
    const uint16_t *t=0u;uint32_t n=0u;
    assert(fx_z63_af_overlay_menu_text_project(&host_port,1,(int32_t)cfg.row_text_base,&t,&n));
    assert(t[0]=='0'&&n==2u);
    assert(fx_z63_af_overlay_menu_text_project(&host_port,1,(int32_t)cfg.row_text_base+1,&t,&n));
    assert(t[0]=='2'&&n==2u);
    assert(fx_z63_af_overlay_request(&host_port,1u)==1);
    assert(call(&o,FX_Z63_AF_OP_NEXT_EVENT,0,0u,&r)==FX_OK);
    FxZ63FeatureEvent ev;memcpy(&ev,r.data,sizeof(ev));
    assert(ev.kind==FX_Z63_AF_EVENT_SELECT&&ev.value==1u);
    z63_svc_af_detach(0);
}
int main(void)
{
    test_service_gate_and_text();test_menu_hook();
    printf("ALL AF OVERLAY PORT SERVICE TESTS PASSED!\n");return 0;
}
