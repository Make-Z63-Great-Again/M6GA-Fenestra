#include "z63_dehaze.h"
#include "../route_site.h"

#include <stdatomic.h>
#include <stdint.h>

extern uint32_t fx_z63_photo_setting_get(uint32_t);
extern uint32_t fx_z63_photo_setting_set(uint32_t,uint32_t);

#if defined(__aarch64__)
extern void fx_z63_photo_exposure_gate(void);
static int setting_preimage_ok(void)
{
    /* photo_enhance routes this leaf: accept the Port's own branch too. */
    return fx_z63_route_site_ok(
        (const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd4),
        UINT32_C(0x14337dbf), (uintptr_t)fx_z63_photo_exposure_gate);
}
#else
extern int fx_test_z63_dehaze_setting_preimage_ok __attribute__((weak));
static int setting_preimage_ok(void)
{
    return !&fx_test_z63_dehaze_setting_preimage_ok ||
           fx_test_z63_dehaze_setting_preimage_ok != 0;
}
#endif

static _Atomic uint32_t s_attached,s_toggle_pending;
static _Atomic uint32_t s_active,s_strength,s_preimage_checked,s_preimage_ok;
static _Atomic int32_t s_last_error = FX_CAPABILITY;

static void clear_report(void)
{
    atomic_store_explicit(&s_active,0u,memory_order_release);
    atomic_store_explicit(&s_strength,FX_Z63_DEHAZE_STRENGTH_OFF,memory_order_release);
    atomic_store_explicit(&s_preimage_checked,0u,memory_order_release);
    atomic_store_explicit(&s_preimage_ok,0u,memory_order_release);
    atomic_store_explicit(&s_last_error,(int32_t)FX_CAPABILITY,memory_order_release);
}

void z63_svc_dehaze_attach(void)
{
    clear_report();
    atomic_store_explicit(&s_toggle_pending,0u,memory_order_release);
    atomic_store_explicit(&s_attached,1u,memory_order_release);
}

void z63_svc_dehaze_detach(void)
{
    atomic_store_explicit(&s_attached,0u,memory_order_release);
    atomic_store_explicit(&s_toggle_pending,0u,memory_order_release);
    clear_report();
}

FxResult z63_svc_dehaze_preimage_check(void)
{
    return fx_z63_dehaze_preimage_check();
}

int z63_svc_dehaze_setting_preimage_ok(void)
{
    return setting_preimage_ok();
}

uint32_t z63_svc_dehaze_setting_get(void)
{
    return fx_z63_photo_setting_get(FX_Z63_DEHAZE_PICTURE_CONTROL_KEY);
}

void z63_svc_dehaze_setting_write(uint32_t value,uint32_t *set_result,uint32_t *readback)
{
    uint32_t result = fx_z63_photo_setting_set(FX_Z63_DEHAZE_PICTURE_CONTROL_KEY,value);
    uint32_t observed = fx_z63_photo_setting_get(FX_Z63_DEHAZE_PICTURE_CONTROL_KEY);
    if(set_result)*set_result = result;
    if(readback)*readback = observed;
}

void z63_svc_dehaze_report(const FxZ63DehazeReport *report)
{
    if(!report || !atomic_load_explicit(&s_attached,memory_order_acquire))
        return;
    atomic_store_explicit(&s_active,report->active,memory_order_release);
    atomic_store_explicit(&s_strength,report->strength,memory_order_release);
    atomic_store_explicit(&s_preimage_checked,report->preimage_checked,memory_order_release);
    atomic_store_explicit(&s_preimage_ok,report->preimage_ok,memory_order_release);
    atomic_store_explicit(&s_last_error,report->error,memory_order_release);
}

int fx_z63_dehaze_request_toggle(void)
{
    if(!atomic_load_explicit(&s_attached,memory_order_acquire))
        return 0;
    atomic_fetch_add_explicit(&s_toggle_pending,1u,memory_order_acq_rel);
    return 1;
}

uint32_t z63_svc_dehaze_take_toggle(void)
{
    uint32_t pending = atomic_load_explicit(&s_toggle_pending,memory_order_acquire);
    while(pending) {
        if(atomic_compare_exchange_weak_explicit(&s_toggle_pending,&pending,pending-1u,
                                                 memory_order_acq_rel,memory_order_acquire))
            return 1u;
    }
    return 0u;
}

uint32_t fx_z63_dehaze_strength(void)
{
    if(!atomic_load_explicit(&s_active,memory_order_acquire))
        return FX_Z63_DEHAZE_STRENGTH_OFF;
    return atomic_load_explicit(&s_strength,memory_order_acquire);
}

static const char *dehaze_route(void)
{
    return "picture_control";
}

void fx_z63_dehaze_diag(int *preimage,int *provider,int *error,
                        uint32_t *strength,const char **route)
{
    int checked = atomic_load_explicit(&s_preimage_checked,memory_order_acquire)!=0u;
    int ok = atomic_load_explicit(&s_preimage_ok,memory_order_acquire)!=0u;
    if(preimage)*preimage = checked ? (ok ? 1 : -1) : 0;
    if(provider)*provider = atomic_load_explicit(&s_active,memory_order_acquire)!=0u;
    if(error)*error = atomic_load_explicit(&s_last_error,memory_order_acquire);
    if(strength)*strength = fx_z63_dehaze_strength();
    if(route)*route = dehaze_route();
}

void fx_z63_dehaze_reset(void)
{
    atomic_store_explicit(&s_toggle_pending,0u,memory_order_release);
    clear_report();
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int dehaze_gate_ctrl(struct FxZ63PortState *port, uint32_t op)
{
    (void)port;
    (void)op;
    fx_z63_dehaze_reset();
    return 0;
}

Z63_GATE_REGISTER_FEATURE(dehaze, {
    .id_code = Z63_FEATURE_DEHAZE,
    .ops_mask = Z63_GATE_HAS_RESET,
    .control = dehaze_gate_ctrl,
});
