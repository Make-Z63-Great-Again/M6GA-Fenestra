/* PIE-safe native AF & i-menu page override projection for Nikon Z6III C2.01.
 * Appends the AI model version switcher row to stock pages 0x92, 0x266, 0x169,
 * and 0x16A when camera.ai.model is active and master is ON. Returns stock pages
 * verbatim when disabled, master OFF, or any stock descriptor check fails.
 *
 * Raw firmware hex addresses live solely in ai_native_pages_addrs.h (R-ARCH-11).
 * Compiled with -fpie: zero absolute pointers in .data.rel.ro. */
#include "ai_native_pages_internal.h"
#include "port_ai_model.h"
#include "fenestra_memory.h"

#include <stdatomic.h>

typedef FxNativePage *(*FxAiPageOverrideFn)(void *owner, uint32_t page_id);

/* Supplied by Worker 1 (native_page_override.c) or host test fixtures. */
__attribute__((weak)) extern int fx_z63_menu_register_page_override(uint32_t page_id,
                                                                    FxAiPageOverrideFn fn);
__attribute__((weak)) extern FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);
__attribute__((weak)) extern int fx_z63_port_master_on(void);

static const uint32_t k_override_pages[5] = {
    Z63_AI_NATIVE_PAGE_IMENU_AF,
    Z63_AI_NATIVE_PAGE_VIDEO_169,
    Z63_AI_NATIVE_PAGE_VIDEO_16A,
    Z63_AI_NATIVE_MODEL_PAGE,
    Z63_AI_NATIVE_PAGE_PHOTO_AF,
};

static _Atomic uint32_t s_ai_nat_lock;
static _Atomic uint32_t s_ai_page_count;
static FxZ63AiNativeCallbacks s_ai_cbs;
static FxAiNativeState s_ai_nav;

static int ai_lock(void) {
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&s_ai_nat_lock, 1u, memory_order_acquire)) {
        if (++spins >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void ai_unlock(void) {
    atomic_store_explicit(&s_ai_nat_lock, 0u, memory_order_release);
}

static int ai_allowed(void *owner) {
    if (fx_z63_port_master_on && !fx_z63_port_master_on())
        return 0;
    if (!s_ai_cbs.is_allowed)
        return 0;
    return s_ai_cbs.is_allowed(owner) != 0;
}

FXI_AI_HIDDEN int fxi_ai_subject_slot(uint32_t subject) {
    switch (subject) {
    case FX_Z63_AI_PEOPLE:   return (int)FX_Z63_AI_SLOT_PEOPLE;
    case FX_Z63_AI_ANIMAL:   return (int)FX_Z63_AI_SLOT_ANIMAL;
    case FX_Z63_AI_BIRD:     return (int)FX_Z63_AI_SLOT_BIRD;
    case FX_Z63_AI_VEHICLE:  return (int)FX_Z63_AI_SLOT_VEHICLE;
    case FX_Z63_AI_AIRPLANE: return (int)FX_Z63_AI_SLOT_AIRPLANE;
    default:                 return -1;
    }
}

FXI_AI_HIDDEN FxNativePage *fxi_ai_stock_original(uint32_t page_id) {
    return fx_z63_page_original ? fx_z63_page_original(Z63_AI_NATIVE_MENU_GROUP, page_id) : 0;
}

FXI_AI_HIDDEN uint32_t fxi_ai_action_handled(void *context) {
    (void)context;
    return 1u;
}

FXI_AI_HIDDEN uint32_t fxi_ai_action_open_model(void *context) {
    (void)context;
    return 1u;
}

FXI_AI_HIDDEN uint32_t fxi_ai_current_subject(void) {
    return s_ai_cbs.get_subject ? s_ai_cbs.get_subject(s_ai_nav.active_owner) : FX_Z63_AI_AUTO;
}

static void select_variant(uint32_t variant) {
    if (!ai_allowed(s_ai_nav.active_owner) || !s_ai_cbs.on_variant_selected)
        return;
    int slot = fxi_ai_subject_slot(fxi_ai_current_subject());
    if (slot >= 0)
        s_ai_cbs.on_variant_selected(s_ai_nav.active_owner, (uint32_t)slot, variant);
}

FXI_AI_HIDDEN uint32_t fxi_ai_pick_stock(void *context) {
    (void)context;
    select_variant(FX_Z63_AI_VARIANT_STOCK);
    return 1u;
}

FXI_AI_HIDDEN uint32_t fxi_ai_pick_opt_or_v2(void *context) {
    (void)context;
    int slot = fxi_ai_subject_slot(fxi_ai_current_subject());
    if (slot >= 0) {
        uint32_t variant = (slot == (int)FX_Z63_AI_SLOT_BIRD)
                               ? FX_Z63_AI_VARIANT_BIRD_V2
                               : FX_Z63_AI_VARIANT_OPT;
        select_variant(variant);
    }
    return 1u;
}

FXI_AI_HIDDEN uint32_t fxi_ai_pick_bird_v3(void *context) {
    (void)context;
    if (fxi_ai_subject_slot(fxi_ai_current_subject()) == (int)FX_Z63_AI_SLOT_BIRD)
        select_variant(FX_Z63_AI_VARIANT_BIRD_V3);
    return 1u;
}

FXI_AI_HIDDEN uint32_t fxi_ai_pick_bird_v3_cal(void *context) {
    (void)context;
    if (fxi_ai_subject_slot(fxi_ai_current_subject()) == (int)FX_Z63_AI_SLOT_BIRD)
        select_variant(FX_Z63_AI_VARIANT_BIRD_V3_CAL);
    return 1u;
}

FXI_AI_HIDDEN uint32_t fxi_ai_pick_bird_v4(void *context) {
    (void)context;
    if (fxi_ai_subject_slot(fxi_ai_current_subject()) == (int)FX_Z63_AI_SLOT_BIRD)
        select_variant(FX_Z63_AI_VARIANT_BIRD_V4);
    return 1u;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define AI_SUBJECT_WRAP(fn, cbaddr, page_id, subj) \
    static uint32_t fn(void *context) { \
        uint32_t result = ((uint32_t (*)(void *))(uintptr_t)(cbaddr))(context); \
        if (s_ai_cbs.on_subject_selected) \
            s_ai_cbs.on_subject_selected(s_ai_nav.active_owner, (subj)); \
        return result; \
    }
#else
#define AI_SUBJECT_WRAP(fn, cbaddr, page_id, subj) \
    static uint32_t fn(void *context) { \
        (void)(cbaddr); \
        (void)context; \
        uint32_t result = s_ai_cbs.stock_subject_cb \
                              ? s_ai_cbs.stock_subject_cb((page_id), (subj)) \
                              : 1u; \
        if (s_ai_cbs.on_subject_selected) \
            s_ai_cbs.on_subject_selected(s_ai_nav.active_owner, (subj)); \
        return result; \
    }
#endif

#define AI_DEFINE_WRAPPERS(prefix, cbaddr, page_id) \
    AI_SUBJECT_WRAP(prefix##_0, cbaddr, page_id, FX_Z63_AI_AUTO) \
    AI_SUBJECT_WRAP(prefix##_1, cbaddr, page_id, FX_Z63_AI_PEOPLE) \
    AI_SUBJECT_WRAP(prefix##_2, cbaddr, page_id, FX_Z63_AI_ANIMAL) \
    AI_SUBJECT_WRAP(prefix##_3, cbaddr, page_id, FX_Z63_AI_BIRD) \
    AI_SUBJECT_WRAP(prefix##_4, cbaddr, page_id, FX_Z63_AI_VEHICLE) \
    AI_SUBJECT_WRAP(prefix##_5, cbaddr, page_id, FX_Z63_AI_AIRPLANE) \
    AI_SUBJECT_WRAP(prefix##_6, cbaddr, page_id, FX_Z63_AI_OFF)

AI_DEFINE_WRAPPERS(photo_wrap, Z63_AI_NAT_PHOTO_STOCK_CB, Z63_AI_NATIVE_PAGE_PHOTO_AF)
AI_DEFINE_WRAPPERS(imenu_wrap, Z63_AI_NAT_IMENU_STOCK_CB, Z63_AI_NATIVE_PAGE_IMENU_AF)
AI_DEFINE_WRAPPERS(video_wrap, Z63_AI_NAT_VIDEO_STOCK_CB, Z63_AI_NATIVE_PAGE_VIDEO_16A)

/* Switch-based lookup avoids function-pointer tables in .data.rel.ro (PIE-safe). */
FXI_AI_HIDDEN uintptr_t fxi_ai_subject_wrapper(uint32_t kind, uint32_t row) {
    if (kind == AI_KIND_PHOTO) {
        switch (row) {
        case 0u: return (uintptr_t)photo_wrap_0;
        case 1u: return (uintptr_t)photo_wrap_1;
        case 2u: return (uintptr_t)photo_wrap_2;
        case 3u: return (uintptr_t)photo_wrap_3;
        case 4u: return (uintptr_t)photo_wrap_4;
        case 5u: return (uintptr_t)photo_wrap_5;
        case 6u: return (uintptr_t)photo_wrap_6;
        default: return 0u;
        }
    }
    if (kind == AI_KIND_IMENU) {
        switch (row) {
        case 0u: return (uintptr_t)imenu_wrap_0;
        case 1u: return (uintptr_t)imenu_wrap_1;
        case 2u: return (uintptr_t)imenu_wrap_2;
        case 3u: return (uintptr_t)imenu_wrap_3;
        case 4u: return (uintptr_t)imenu_wrap_4;
        case 5u: return (uintptr_t)imenu_wrap_5;
        case 6u: return (uintptr_t)imenu_wrap_6;
        default: return 0u;
        }
    }
    if (kind == AI_KIND_VIDEO16A) {
        switch (row) {
        case 0u: return (uintptr_t)video_wrap_0;
        case 1u: return (uintptr_t)video_wrap_1;
        case 2u: return (uintptr_t)video_wrap_2;
        case 3u: return (uintptr_t)video_wrap_3;
        case 4u: return (uintptr_t)video_wrap_4;
        case 5u: return (uintptr_t)video_wrap_5;
        case 6u: return (uintptr_t)video_wrap_6;
        default: return 0u;
        }
    }
    return 0u;
}

void fx_z63_ai_native_set_callbacks(const FxZ63AiNativeCallbacks *cbs) {
    if (!ai_lock()) return;
    if (cbs) memcpy(&s_ai_cbs, cbs, sizeof(s_ai_cbs));
    else memset(&s_ai_cbs, 0, sizeof(s_ai_cbs));
    memset(&s_ai_nav, 0, sizeof(s_ai_nav));
    ai_unlock();
}

int fx_z63_ai_native_init(void) {
    if (!ai_lock()) return 0;
    uint32_t n = (uint32_t)(sizeof(k_override_pages) / sizeof(k_override_pages[0]));
    /* A read-only bridge must not shadow AF rows or add an inert second picker. */
    if (!s_ai_cbs.is_allowed || !s_ai_cbs.on_variant_selected) n = 0u;
    if (!fx_z63_menu_register_page_override) {
        atomic_store_explicit(&s_ai_page_count, n, memory_order_release);
        ai_unlock();
        return 1;
    }
    for (uint32_t i = 0u; i < n; ++i) {
        if (fx_z63_menu_register_page_override(k_override_pages[i],
                                               fx_z63_ai_native_project) != 0) {
            for (uint32_t j = 0u; j < i; ++j)
                (void)fx_z63_menu_register_page_override(k_override_pages[j], 0);
            ai_unlock();
            return 0;
        }
    }
    atomic_store_explicit(&s_ai_page_count, n, memory_order_release);
    ai_unlock();
    return 1;
}

void fx_z63_ai_native_stop(void) {
    if (!ai_lock()) return;
    if (fx_z63_menu_register_page_override) {
        uint32_t n = atomic_load_explicit(&s_ai_page_count, memory_order_relaxed);
        for (uint32_t i = 0u; i < n; ++i)
            (void)fx_z63_menu_register_page_override(k_override_pages[i], 0);
    }
    memset(&s_ai_nav, 0, sizeof(s_ai_nav));
    atomic_store_explicit(&s_ai_page_count, 0u, memory_order_release);
    ai_unlock();
}

FxNativePage *fx_z63_ai_native_project(void *owner, uint32_t page_id) {
    if (!atomic_load_explicit(&s_ai_page_count, memory_order_acquire))
        return page_id == Z63_AI_NATIVE_MODEL_PAGE ? 0 : fxi_ai_stock_original(page_id);
    if (!ai_allowed(owner))
        return page_id == Z63_AI_NATIVE_MODEL_PAGE ? 0 : fxi_ai_stock_original(page_id);

    uint32_t kind = AI_KIND_COUNT;
    if (page_id == Z63_AI_NATIVE_PAGE_PHOTO_AF)       kind = AI_KIND_PHOTO;
    else if (page_id == Z63_AI_NATIVE_PAGE_IMENU_AF)  kind = AI_KIND_IMENU;
    else if (page_id == Z63_AI_NATIVE_PAGE_VIDEO_169) kind = AI_KIND_VIDEO169;
    else if (page_id == Z63_AI_NATIVE_PAGE_VIDEO_16A) kind = AI_KIND_VIDEO16A;
    else if (page_id != Z63_AI_NATIVE_MODEL_PAGE)     return fxi_ai_stock_original(page_id);

    if (!ai_lock())
        return page_id == Z63_AI_NATIVE_MODEL_PAGE ? 0 : fxi_ai_stock_original(page_id);

    s_ai_nav.active_owner = owner;
    FxNativePage *result = 0;
    if (page_id == Z63_AI_NATIVE_MODEL_PAGE) {
        if (fxi_ai_build_model_page(&s_ai_nav)) result = &s_ai_nav.model.page;
    } else if (fxi_ai_build_stock_page(&s_ai_nav, kind)) {
        result = &s_ai_nav.pages[kind].page;
    }
    ai_unlock();

    if (result) return result;
    return page_id == Z63_AI_NATIVE_MODEL_PAGE ? 0 : fxi_ai_stock_original(page_id);
}
