#include "z63_af_overlay.h"
#include "fenestra_weak.h"
#include "z63_af_overlay_menu_hook.h"
#include "z63_menu_declare.h"
#include "z63_plugin_text.h"
#include "../fenestra_gate.h"
#include "fenestra_memory.h"
#include <stdatomic.h>
FX_WEAK_DECL(int, fx_z63_menu_register_page_override, (uint32_t, FxZ63PageOverrideFn));
#define AF_SPINS 200000u
#define AF_TEXT_DOMAIN 1u
typedef struct {
    _Atomic uint32_t lock,owner,owner_generation,event;
    _Atomic uint32_t observation_generation,focus_mode,af_area,subject;
} AfState;
static AfState af;
FxZ63AfConfig fx_z63_af_overlay_config_state;
static int take(uint32_t spin) {
    uint32_t n=0u;
    while(atomic_exchange_explicit(&af.lock,1u,memory_order_acquire)) {
        if(!spin||++n>=AF_SPINS)return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}
static void give(void){atomic_store_explicit(&af.lock,0u,memory_order_release);}
static int config_ok(const FxZ63AfConfig *c) {
    return c&&c->setting_af_area_key&&c->setting_subject_key&&c->stock_page_id&&
        c->option_page_id&&c->row_text_base&&c->menu_row_id;
}
static void clear_all(void) {
    uint32_t stock_id = fx_z63_af_overlay_config_state.stock_page_id;
    uint32_t option_id = fx_z63_af_overlay_config_state.option_page_id;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_menu_register_page_override)) {
        if (stock_id) (void)fx_z63_menu_register_page_override(stock_id, 0);
        if (option_id) (void)fx_z63_menu_register_page_override(option_id, 0);
    }
    memset(&fx_z63_af_overlay_config_state,0,sizeof(fx_z63_af_overlay_config_state));
    atomic_store_explicit(&af.event,0u,memory_order_release);
    z63_svc_text_clear(AF_TEXT_DOMAIN);
    atomic_fetch_add_explicit(&af.observation_generation,1u,memory_order_acq_rel);
}
int fx_z63_af_overlay_allowed_port(const FxZ63PortState *p) {
    return p&&fx_z63_item51_master(&p->item51)&&
        fx_z63_fenestra_feature_allowed(p,"af_subject_overlay");
}
uint32_t fx_z63_af_overlay_selected_port(const FxZ63PortState *p) {
    return p&&fx_z63_item51_master(&p->item51)&&fx_z63_item51_af_overlay(p)?1u:0u;
}
int fx_z63_af_overlay_request(FxZ63PortState *p,uint32_t on) {
    if(!fx_z63_af_overlay_allowed_port(p)||on>1u)return 0;
    atomic_store_explicit(&af.event,(FX_Z63_AF_EVENT_SELECT<<8u)|on,memory_order_release);
    return 1;
}
void fx_z63_af_overlay_port_reset(FxZ63PortState *p) {
    if(p)atomic_store_explicit(&p->item51.af_overlay,0u,memory_order_release);
    atomic_store_explicit(&af.event,FX_Z63_AF_EVENT_RESET<<8u,memory_order_release);
    atomic_fetch_add_explicit(&af.observation_generation,1u,memory_order_acq_rel);
}
const uint16_t *fx_z63_af_overlay_text(uint32_t slot,uint32_t lang,uint32_t *bytes) {
    return z63_svc_text_get(AF_TEXT_DOMAIN,slot,lang,bytes);
}
static FxResult op_status(FxZ63PortState *p,FxServiceReply *a) {
    FxZ63AfStatus s;
    memset(&s,0,sizeof(s));
    s.configured=fx_z63_af_overlay_config_state.setting_af_area_key!=0u;
    s.allowed=fx_z63_af_overlay_allowed_port(p)?1u:0u;
    s.selected=fx_z63_af_overlay_selected_port(p);
    s.focus_mode=atomic_load_explicit(&af.focus_mode,memory_order_acquire);
    s.af_area=atomic_load_explicit(&af.af_area,memory_order_acquire);
    s.subject=atomic_load_explicit(&af.subject,memory_order_acquire);
    s.observation_generation=atomic_load_explicit(&af.observation_generation,memory_order_acquire);
    memcpy(a->data,&s,sizeof(s));a->bytes=(uint32_t)sizeof(s);return FX_OK;
}
FxResult z63_svc_af_call(FxZ63PortState *p,FxPlatformOwner *o,
                         const FxServiceRequest *q,FxServiceReply *a) {
    if(!p||!o||!q||!a||q->arg[3]||q->arg[2]>FX_Z63_AF_OP_TEXT)return FX_ARGUMENT;
    a->bytes=0u;
    if(atomic_load_explicit(&af.owner,memory_order_acquire)!=o->owner||
       atomic_load_explicit(&af.owner_generation,memory_order_acquire)!=o->generation) {
        clear_all();atomic_store_explicit(&p->item51.af_overlay,0u,memory_order_release);
        atomic_store_explicit(&af.owner,o->owner,memory_order_release);
        atomic_store_explicit(&af.owner_generation,o->generation,memory_order_release);
    }
    switch((uint32_t)q->arg[2]) {
    case FX_Z63_AF_OP_STATUS:return q->bytes?FX_ARGUMENT:op_status(p,a);
    case FX_Z63_AF_OP_CONFIGURE: {
        if(q->bytes!=(uint32_t)sizeof(FxZ63AfConfig))return FX_ARGUMENT;
        FxZ63AfConfig c;memcpy(&c,q->data,sizeof(c));
        if(!config_ok(&c))return FX_ARGUMENT;
        if(!take(1u))return FX_BUSY;
        uint32_t old_stock=fx_z63_af_overlay_config_state.stock_page_id;
        uint32_t old_opt=fx_z63_af_overlay_config_state.option_page_id;
        fx_z63_af_overlay_config_state=c;give();
        if(FX_WEAK_HOOK_PRESENT(fx_z63_menu_register_page_override)) {
            if(old_stock&&old_stock!=c.stock_page_id)
                (void)fx_z63_menu_register_page_override(old_stock,0);
            if(old_opt&&old_opt!=c.option_page_id)
                (void)fx_z63_menu_register_page_override(old_opt,0);
            (void)fx_z63_menu_register_page_override(c.stock_page_id,fx_z63_af_overlay_menu_project);
            (void)fx_z63_menu_register_page_override(c.option_page_id,fx_z63_af_overlay_menu_project);
        }
        atomic_fetch_add_explicit(&af.observation_generation,1u,memory_order_acq_rel);
        return FX_OK;
    }
    case FX_Z63_AF_OP_NEXT_EVENT: {
        if(q->bytes)return FX_ARGUMENT;
        const uint32_t w=atomic_exchange_explicit(&af.event,0u,memory_order_acq_rel);
        if(!w)return FX_EMPTY;
        FxZ63FeatureEvent e={(w>>8u)&0xffu,w&0xffu};
        memcpy(a->data,&e,sizeof(e));a->bytes=(uint32_t)sizeof(e);return FX_OK;
    }
    case FX_Z63_AF_OP_SELECT: {
        if(q->bytes!=(uint32_t)sizeof(FxZ63AfRequest))return FX_ARGUMENT;
        if(!fx_z63_af_overlay_allowed_port(p))return FX_CAPABILITY;
        FxZ63AfRequest r;memcpy(&r,q->data,sizeof(r));
        if(r.reserved||r.on>1u)return FX_ARGUMENT;
        if(!fx_z63_af_overlay_config_state.setting_af_area_key)return FX_STATE;
        if(!fx_z63_item51_select_af_overlay(p,r.on))return FX_CAPABILITY;
        a->value[0]=1u;return FX_OK;
    }
    case FX_Z63_AF_OP_ROLLBACK:
        if(q->bytes)return FX_ARGUMENT;
        atomic_store_explicit(&p->item51.af_overlay,0u,memory_order_release);
        atomic_store_explicit(&af.event,0u,memory_order_release);return FX_OK;
    case FX_Z63_AF_OP_TEXT:return z63_svc_text_store(AF_TEXT_DOMAIN,q,a);
    default:return FX_ARGUMENT;
    }
}
void z63_svc_af_detach(FxZ63PortState *p) {
    clear_all();if(p)atomic_store_explicit(&p->item51.af_overlay,0u,memory_order_release);
}
uint32_t fx_z63_af_overlay_gate_context(uint32_t mode,void *out) {
    const uint32_t result=fx_z63_af_overlay_stock_context(mode,out);
    FxZ63PortState *p=fx_z63_port_state();
    const FxZ63AfConfig *c=&fx_z63_af_overlay_config_state;
    if(p&&fx_z63_item51_master(&p->item51)&&config_ok(c)) {
        atomic_store_explicit(&af.focus_mode,mode,memory_order_release);
        atomic_store_explicit(&af.af_area,
            fx_z63_af_overlay_stock_setting_get(c->setting_af_area_key),memory_order_release);
        atomic_store_explicit(&af.subject,
            fx_z63_af_overlay_stock_setting_get(c->setting_subject_key),memory_order_release);
        atomic_fetch_add_explicit(&af.observation_generation,1u,memory_order_acq_rel);
    }
    return result;
}
typedef struct { uint32_t (*gate_context)(uint32_t,void *); } FxZ63AfHookTable;
const FxZ63AfHookTable fx_z63_af_overlay_hooks={fx_z63_af_overlay_gate_context};

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int af_overlay_gate_ctrl(FxZ63PortState *p, uint32_t op)
{
    (void)op;
    fx_z63_af_overlay_port_reset(p);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(af_subject_overlay, {
    .id_code = Z63_FEATURE_AF_SUBJECT_OVERLAY,
    .ops_mask = Z63_GATE_HAS_ROLLBACK,
    .control = af_overlay_gate_ctrl,
});
