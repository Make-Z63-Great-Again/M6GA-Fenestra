#include "z63_af_overlay_menu_hook.h"
#include "z63_af_overlay.h"
#include "fenestra_memory.h"
#include "../../../card_boot_native.h"
#define AF_PAGE_ADDR UINT64_C(0xa02906210)
#define AF_DESC_ADDR UINT64_C(0xa028da590)
#define AF_HEADER_ADDR UINT64_C(0x43ec97a8)
#define AF_ROWS_ADDR UINT64_C(0x43ec98b8)
#define AF_EVENTS_ADDR UINT64_C(0x43ec99f0)
#define AF_CALLBACKS_ADDR UINT64_C(0xa028f45a0)
#define AF_STOCK_ROWS 7u
#define AF_ALL_ROWS 8u
typedef struct FxZ63AfOverlayMenu {
    FxNativePage page;FxNativeDescriptor descriptor;
    FxNativeRow rows[AF_ALL_ROWS];uintptr_t events[AF_ALL_ROWS];
    FxNativeEvent handlers[FX_NATIVE_EVENTS],navigation[FX_NATIVE_EVENTS];
    FxNativeMenu option_menu;uint32_t built;
} FxZ63AfOverlayMenu;
extern FxNativePage *fx_z63_page_original(uint32_t,uint32_t);
static uint32_t handled(void *c){(void)c;return 1u;}
static uint32_t choice_off(void *c) {
    (void)c;FxZ63PortState *p=fx_z63_port_state();if(p)(void)fx_z63_af_overlay_request(p,0u);return 1u;
}
static uint32_t choice_on(void *c) {
    (void)c;FxZ63PortState *p=fx_z63_port_state();if(p)(void)fx_z63_af_overlay_request(p,1u);return 1u;
}
static int stock_valid(const FxNativePage *page,const FxZ63AfConfig *c) {
    static const uint32_t ids[AF_STOCK_ROWS]={
        0x2d7fu,0x2d80u,0x2d81u,0x2e75u,0x2d82u,0x2e76u,0x2d83u};
    if(!page||(page->identity>>16)!=c->stock_page_id)return 0;
    const FxNativeDescriptor *d=(const FxNativeDescriptor *)(uintptr_t)page->descriptor;
    if(!d||d->count!=AF_STOCK_ROWS||!d->header||!d->rows||!d->events||!page->callbacks)
        return 0;
#if defined(__aarch64__)
    if((uintptr_t)page!=AF_PAGE_ADDR||page->descriptor!=AF_DESC_ADDR||
       page->callbacks!=AF_CALLBACKS_ADDR||d->flags!=UINT32_C(0x80001000)||
       d->header!=AF_HEADER_ADDR||d->rows!=AF_ROWS_ADDR||d->events!=AF_EVENTS_ADDR)
        return 0;
#endif
    const FxNativeRow *rows=(const FxNativeRow *)(uintptr_t)d->rows;
    for(uint32_t i=0u;i<AF_STOCK_ROWS;++i)if(rows[i].word[6]!=ids[i])return 0;
    return ((const uintptr_t *)(uintptr_t)d->events)[0]!=0u;
}
static FxZ63AfOverlayMenu *menu_state(FxZ63PortState *owner) {
    if(!owner)return 0;
    if(owner->af_overlay_menu)return (FxZ63AfOverlayMenu *)owner->af_overlay_menu;
    FxZ63AfOverlayMenu *s=fx_card_boot_allocate(0,(uint32_t)sizeof(*s));
    if(!s)return 0;
    memset(s,0,sizeof(*s));owner->af_overlay_menu=s;return s;
}
static int build_menu(FxZ63PortState *owner,FxZ63AfOverlayMenu *s,const FxZ63AfConfig *c) {
    if(!owner||!s||!c)return 0;
    if(s->built)return 1;
    const FxNativePage *stock=fx_z63_page_original(2u,c->stock_page_id);
    if(!stock_valid(stock,c))return 0;
    const FxNativeDescriptor *d=(const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    const FxNativeRow *rows=(const FxNativeRow *)(uintptr_t)d->rows;
    const uintptr_t *events=(const uintptr_t *)(uintptr_t)d->events;
    const FxNativeEvent *tpl=(const FxNativeEvent *)(uintptr_t)events[0];
    uint32_t nav=0u;
    while(nav<FX_NATIVE_EVENTS&&((uint32_t)tpl[nav].event&0xffffu)!=0x3f2u)++nav;
    if(nav>=FX_NATIVE_EVENTS)return 0;
    ++nav;
    s->page=*stock;s->descriptor=*d;
    memcpy(s->rows,rows,AF_STOCK_ROWS*sizeof(s->rows[0]));
    memcpy(s->events,events,AF_STOCK_ROWS*sizeof(s->events[0]));
    memcpy(s->navigation,tpl,nav*sizeof(s->navigation[0]));
    FxNativeRow *r=&s->rows[AF_STOCK_ROWS];*r=s->rows[1];
    r->word[0]=c->row_text_base;r->word[2]=0xffffu;
    r->word[4]=(r->word[4]&~UINT32_C(0x221d))|UINT32_C(0x40);
    r->word[5]=0xffffu;r->word[6]=c->menu_row_id;
    static const uint32_t sel[4]={0x2b3u,0x2b8u,0x2ccu,0x2dbu};
    if(fx_native_menu_link(s->handlers,s->navigation,0x3f2u,sel,
       (uintptr_t)handled,(uint64_t)c->option_page_id)!=FX_OK)return 0;
    s->events[AF_STOCK_ROWS]=(uintptr_t)s->handlers;
    s->descriptor.rows=(uintptr_t)s->rows;s->descriptor.events=(uintptr_t)s->events;
    s->descriptor.count=AF_ALL_ROWS;s->page.descriptor=(uintptr_t)&s->descriptor;
    const uintptr_t cbs[5]={(uintptr_t)handled,(uintptr_t)handled,0x403c32c8u,
        (uintptr_t)handled,(uintptr_t)handled};
    const FxNativeMenuProfile p={&s->page,&s->rows[1],s->navigation,0x3f2u,0x2abu,
        {sel[0],sel[1],sel[2],sel[3]},0x712u,0x713u};
    const FxNativeEntry entries[2]={
        {c->row_text_base+2u,0x7f89u,0u,0u,(uintptr_t)choice_off,0x712u},
        {c->row_text_base+3u,0x7f8au,0u,0u,(uintptr_t)choice_on,0x712u}};
    if(fx_native_menu_build(&s->option_menu,&p,c->option_page_id,
       c->row_text_base+1u,entries,2u,cbs)!=FX_OK)return 0;
    s->built=1u;return 1;
}
FxNativePage *fx_z63_af_overlay_menu_project(FxZ63PortState *owner,uint32_t page_id) {
    const FxZ63AfConfig *c=&fx_z63_af_overlay_config_state;
    if(!owner||!fx_z63_af_overlay_allowed_port(owner)||!c->stock_page_id)return 0;
    if(page_id!=c->stock_page_id&&page_id!=c->option_page_id)return 0;
    FxZ63AfOverlayMenu *s=menu_state(owner);
    if(!s||!build_menu(owner,s,c))return 0;
    return page_id==c->stock_page_id?&s->page:&s->option_menu.page;
}
int fx_z63_af_overlay_menu_text_project(const FxZ63PortState *p,int32_t language,
    int32_t id,const uint16_t **text,uint32_t *bytes) {
    const FxZ63AfConfig *c=&fx_z63_af_overlay_config_state;
    if(!text||!bytes||!c->row_text_base||id<(int32_t)c->row_text_base||
       id>=(int32_t)(c->row_text_base+5u))return 0;
    const uint32_t li=language==9?1u:0u,index=(uint32_t)id-c->row_text_base;
    const uint32_t on=fx_z63_af_overlay_selected_port(p);
    uint32_t slot;
    switch(index) {
    case 0u:slot=on?FX_Z63_AF_TEXT_ROW_ON:FX_Z63_AF_TEXT_ROW_OFF;break;
    case 1u:slot=FX_Z63_AF_TEXT_TITLE;break;
    case 2u:slot=FX_Z63_AF_TEXT_CHOICE_BASE+(on?1u:0u);break;
    case 3u:slot=FX_Z63_AF_TEXT_CHOICE_BASE+2u+(on?0u:1u);break;
    default:slot=FX_Z63_AF_TEXT_BACK;break;
    }
    uint32_t length=0u;*text=fx_z63_af_overlay_text(slot,li,&length);
    *bytes=length;return 1;
}
