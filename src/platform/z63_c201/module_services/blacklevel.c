/* camera.sensor.black_level v1 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/thin-all-20261223 (blacklevel_bridge.c).
 * All raw firmware addresses reside in blacklevel_addrs.h (R-ARCH-11). */
#include "services.h"
#include "firmware.h"
#include "blacklevel_addrs.h"
#include "../native_menus/monitor_native_pages_addrs.h"
#include "port_blacklevel.h"
#include "fenestra_memory.h"
#include <stdatomic.h>
#include <stddef.h>

#define FX_BL_WORDS      (sizeof(FxZ63BlacklevelSet) / sizeof(uint32_t))
#define FX_BL_LOCK_TRIES 200000u

_Static_assert(sizeof(FxZ63BlacklevelSet) == FX_BL_WORDS * sizeof(uint32_t),
               "blacklevel config words");

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t sequence;
    _Atomic uint32_t stills_opt_in;
    _Atomic uint32_t words[FX_BL_WORDS];
} FxZ63BlacklevelState;

/* Pure zero-initialized .bss (no absolute pointer relocations, PIE-safe). */
static FxZ63BlacklevelState s_bl;
static _Atomic uintptr_t s_monitor_cb;

extern uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx);
extern uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags);
extern uint32_t fx_z63_bl_stock_pass(void);
extern uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx);
extern uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens);
extern void fx_z63_bl_stock_cs_offset(uint32_t group, uint32_t offset);
extern uint64_t fx_z63_bl_stock_row_state(uint64_t window, uint32_t index, uint32_t state);
extern void *fx_z63_bl_stock_row_value(uint64_t window, uint32_t id, uint32_t widget);
extern uint32_t fx_z63_bl_stock_addable(uint32_t code);

static const struct { uint64_t at; uint32_t stock; } k_bl_sites[11] = {
    {Z63_BL_GAIN_SITE,      Z63_BL_GAIN_STOCK},
    {Z63_BL_PUBLISH_SITE,   Z63_BL_PUBLISH_STOCK},
    {Z63_BL_PASS_SITE,      Z63_BL_PASS_STOCK},
    {Z63_BL_START0_SITE,    Z63_BL_START0_STOCK},
    {Z63_BL_START1_SITE,    Z63_BL_START1_STOCK},
    {Z63_BL_CAPTURE_SITE,   Z63_BL_CAPTURE_STOCK},
    {Z63_BL_ROW_SHOW_SITE,  Z63_BL_ROW_SHOW_STOCK},
    {Z63_BL_ROW_VALUE_SITE, Z63_BL_ROW_VALUE_STOCK},
    {Z63_BL_OFFSET_SITE,    Z63_BL_OFFSET_STOCK},
    {Z63_BL_ADDABLE0_SITE,  Z63_BL_ADDABLE0_STOCK},
    {Z63_BL_ADDABLE1_SITE,  Z63_BL_ADDABLE1_STOCK},
};

uint32_t fx_z63_blacklevel_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_bl_sites / sizeof *k_bl_sites); ++i) {
        const uint32_t r = fw_route(k_bl_sites[i].at, k_bl_sites[i].stock);
        if (r == FW_ROUTE_READY) continue;
        if (detail) *detail = (int32_t)i + 1;
        return r;
    }
    if (detail) *detail = 0;
    return FW_ROUTE_READY;
}

void fx_z63_blacklevel_set_monitor_cb(int (*cb)(uint64_t window))
{
    atomic_store_explicit(&s_monitor_cb, (uintptr_t)cb, memory_order_release);
}

static int monitor_page_active(uint64_t window)
{
    if (!window) return 0;
    uintptr_t cb_raw = atomic_load_explicit(&s_monitor_cb, memory_order_acquire);
    if (!cb_raw) return 0;
    return ((int (*)(uint64_t))cb_raw)(window) != 0;
}

static uint64_t bl_ctx_address(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return Z63_BL_CTX_ADDR;
#else
    const volatile uint8_t *p = fw_view(Z63_BL_CTX_ADDR, UINT64_C(0x190));
    return p ? (uint64_t)(uintptr_t)p : 0u;
#endif
}

static volatile uint32_t *bl_step(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return (volatile uint32_t *)(uintptr_t)Z63_BL_STEP_ADDR;
#else
    const volatile uint8_t *p = fw_view(Z63_BL_STEP_ADDR, sizeof(uint32_t));
    return p ? (volatile uint32_t *)(uintptr_t)p : 0;
#endif
}

static volatile uint8_t *bl_skip(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return (volatile uint8_t *)(uintptr_t)Z63_BL_SKIP_ADDR;
#else
    const volatile uint8_t *p = fw_view(Z63_BL_SKIP_ADDR, sizeof(uint8_t));
    return p ? (volatile uint8_t *)(uintptr_t)p : 0;
#endif
}

static int bl_take(void)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&s_bl.lock, 1u, memory_order_acquire)) {
        if (++tries >= FX_BL_LOCK_TRIES)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void bl_give(void)
{
    atomic_store_explicit(&s_bl.lock, 0u, memory_order_release);
}

static uint32_t current_revision(void)
{
    uint32_t rev = atomic_load_explicit(&s_bl.words[0], memory_order_acquire);
    return rev ? rev : 1u;
}

static uint32_t next_revision(uint32_t rev)
{
    return rev >= UINT32_MAX ? 1u : rev + 1u;
}

static uint32_t cfg_word(const FxZ63BlacklevelSet *set, size_t offset)
{
    uint32_t raw[FX_BL_WORDS];
    memcpy(raw, set, sizeof(raw));
    return raw[offset / sizeof(uint32_t)];
}

static int config_valid(const FxZ63BlacklevelSet *set)
{
    return set && set->active <= 1u &&
        set->mode_first <= set->mode_last &&
        set->gain_action <= FX_Z63_BLACKLEVEL_SEND_SLOW &&
        set->publish_action <= FX_Z63_BLACKLEVEL_SEND_SLOW &&
        set->pass_action <= FX_Z63_BLACKLEVEL_SEND_SLOW &&
        set->start_action <= FX_Z63_BLACKLEVEL_SEND_SLOW &&
        set->capture_action <= FX_Z63_BLACKLEVEL_SEND_SLOW &&
        set->row_hide_limit <= 256u && set->lens_word != 0u;
}

static void publish_config(const FxZ63BlacklevelSet *set, uint32_t active, uint32_t rev)
{
    uint32_t raw[FX_BL_WORDS];
    uint32_t seq = atomic_load_explicit(&s_bl.sequence, memory_order_relaxed);
    if (seq >= UINT32_MAX - 2u) seq = 0u;
    atomic_store_explicit(&s_bl.sequence, seq + 1u, memory_order_release);
    if (set) memcpy(raw, set, sizeof(raw));
    else memset(raw, 0, sizeof(raw));
    for (uint32_t i = 0u; i < FX_BL_WORDS; ++i) {
        uint32_t v = (i == 0u) ? rev : ((i == 1u) ? active : raw[i]);
        atomic_store_explicit(&s_bl.words[i], v, memory_order_relaxed);
    }
    atomic_store_explicit(&s_bl.sequence, seq + 2u, memory_order_release);
}

void fx_z63_blacklevel_clear_policy(void)
{
    if (!bl_take()) {
        atomic_store_explicit(&s_bl.words[1], 0u, memory_order_release);
        return;
    }
    uint32_t rev = next_revision(current_revision());
    publish_config(0, 0u, rev);
    bl_give();
}

static int policy_active(FxZ63BlacklevelSet *out)
{
    if (!fx_z63_service_master_allowed())
        return 0;
    uint32_t seq = atomic_load_explicit(&s_bl.sequence, memory_order_acquire);
    if (!seq) return 0;
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        if (seq & 1u) {
            seq = atomic_load_explicit(&s_bl.sequence, memory_order_acquire);
            continue;
        }
        uint32_t raw[FX_BL_WORDS];
        for (uint32_t i = 0u; i < FX_BL_WORDS; ++i)
            raw[i] = atomic_load_explicit(&s_bl.words[i], memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&s_bl.sequence, memory_order_acquire) == seq) {
            if (out) memcpy(out, raw, sizeof(raw));
            return raw[1] != 0u;
        }
        seq = atomic_load_explicit(&s_bl.sequence, memory_order_acquire);
    }
    return 0;
}

static int mode_ok(uint64_t ctx, const FxZ63BlacklevelSet *cfg,
                   size_t mask_field, size_t allowed_field)
{
    if (!ctx) return 0;
    uint32_t mode = *(const volatile uint32_t *)(uintptr_t)ctx;
    uint8_t inhibit = *(const volatile uint8_t *)(uintptr_t)(ctx + UINT64_C(0x188));
    return mode >= cfg_word(cfg, offsetof(FxZ63BlacklevelSet, mode_first)) &&
        mode <= cfg_word(cfg, offsetof(FxZ63BlacklevelSet, mode_last)) &&
        (inhibit & (uint8_t)cfg_word(cfg, mask_field)) ==
        (uint8_t)cfg_word(cfg, allowed_field);
}

static int blocked(uint32_t value, const FxZ63BlacklevelSet *cfg,
                   size_t mask_field, size_t blocked_field)
{
    uint32_t mask = cfg_word(cfg, mask_field);
    return mask && (value & mask) == cfg_word(cfg, blocked_field);
}

static void send_action(uint32_t action, const FxZ63BlacklevelSet *cfg)
{
    if (action != FX_Z63_BLACKLEVEL_SEND_FAST &&
        action != FX_Z63_BLACKLEVEL_SEND_SLOW)
        return;
    volatile uint32_t frame[2];
    if (action == FX_Z63_BLACKLEVEL_SEND_FAST)
        frame[0] = cfg_word(cfg, offsetof(FxZ63BlacklevelSet, fast_packet));
    else
        frame[0] = cfg_word(cfg, offsetof(FxZ63BlacklevelSet, slow_packet));
    frame[1] = cfg_word(cfg, offsetof(FxZ63BlacklevelSet, lens_word));
    (void)fx_z63_bl_stock_send((uint64_t)(uintptr_t)&frame[0],
                               (uint64_t)(uintptr_t)&frame[1]);
}

uint32_t fx_z63_blacklevel_gain(uint32_t type, uint64_t ctx)
{
    uint32_t result = fx_z63_bl_stock_gain(type, ctx);
    FxZ63BlacklevelSet cfg;
    if (result == 0u && policy_active(&cfg))
        send_action(cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, gain_action)), &cfg);
    return result;
}

uint32_t fx_z63_blacklevel_publish(uint32_t sel, uint32_t flags)
{
    uint32_t result = fx_z63_bl_stock_publish(sel, flags);
    FxZ63BlacklevelSet cfg;
    if (result != 0u || !policy_active(&cfg)) return result;
    uint32_t action = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, publish_action));
    volatile uint32_t *step_p = bl_step();
    volatile uint8_t *skip_p = bl_skip();
    if (!action || !step_p || !skip_p ||
        sel != cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, publish_selector)) ||
        blocked(flags, &cfg, offsetof(FxZ63BlacklevelSet, publish_flags_mask),
                offsetof(FxZ63BlacklevelSet, publish_flags_blocked)) ||
        *step_p == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, publish_step_blocked)) ||
        blocked(*skip_p, &cfg, offsetof(FxZ63BlacklevelSet, publish_skip_mask),
                offsetof(FxZ63BlacklevelSet, publish_skip_blocked)))
        return result;
    uint64_t ctx = bl_ctx_address();
    if (!mode_ok(ctx, &cfg, offsetof(FxZ63BlacklevelSet, mode_inhibit_mask),
                 offsetof(FxZ63BlacklevelSet, mode_inhibit_allowed))) return result;
    uint32_t aux = *(const volatile uint32_t *)(uintptr_t)(ctx + UINT64_C(0x74));
    if (blocked(aux, &cfg, offsetof(FxZ63BlacklevelSet, publish_aux_mask),
                offsetof(FxZ63BlacklevelSet, publish_aux_blocked)))
        return result;
    send_action(action, &cfg);
    return result;
}

uint32_t fx_z63_blacklevel_pass(void)
{
    volatile uint32_t *step_p = bl_step();
    uint32_t before = step_p ? *step_p : 0u;
    uint32_t result = fx_z63_bl_stock_pass();
    FxZ63BlacklevelSet cfg;
    if (result != 0u || !step_p || !policy_active(&cfg)) return result;
    uint32_t action = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, pass_action));
    if (!action ||
        before != cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, pass_step_before)) ||
        *step_p != cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, pass_step_after)) ||
        !mode_ok(bl_ctx_address(), &cfg, offsetof(FxZ63BlacklevelSet, mode_inhibit_mask),
                 offsetof(FxZ63BlacklevelSet, mode_inhibit_allowed)))
        return result;
    send_action(action, &cfg);
    return result;
}

uint32_t fx_z63_blacklevel_start(uint32_t type, uint64_t ctx)
{
    uint32_t result = fx_z63_bl_stock_dispatch(type, ctx);
    FxZ63BlacklevelSet cfg;
    if (result == 0u && policy_active(&cfg) &&
        mode_ok(ctx, &cfg, offsetof(FxZ63BlacklevelSet, mode_inhibit_mask),
                offsetof(FxZ63BlacklevelSet, mode_inhibit_allowed))) {
        uint32_t action = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, start_action));
        send_action(action, &cfg);
    }
    return result;
}

uint32_t fx_z63_blacklevel_capture(uint32_t type, uint64_t ctx)
{
    uint32_t result = fx_z63_bl_stock_dispatch(type, ctx);
    FxZ63BlacklevelSet cfg;
    if (result != 0u || !policy_active(&cfg) ||
        !mode_ok(ctx, &cfg, offsetof(FxZ63BlacklevelSet, capture_inhibit_mask),
                 offsetof(FxZ63BlacklevelSet, capture_inhibit_allowed)))
        return result;
    uint32_t action = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, capture_action));
    send_action(action, &cfg);
    return result;
}

uint64_t fx_z63_bl_menu_row_show(uint64_t window, uint32_t index, uint32_t state)
{
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) && monitor_page_active(window) &&
        cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_hide_limit)) &&
        index < cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_hide_limit)))
        state = 0u;
    return fx_z63_bl_stock_row_state(window, index, state);
}

void *fx_z63_bl_menu_row_value(uint64_t window, uint32_t id, uint32_t widget)
{
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) && monitor_page_active(window) &&
        id == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_value_id)) &&
        widget == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_value_widget)))
        return 0;
    return fx_z63_bl_stock_row_value(window, id, widget);
}

void fx_z63_bl_menu_offset(uint32_t group, uint32_t offset)
{
    /* Projected rows may disappear before the next stock Custom Settings open. */
    if (group == Z63_MNP_LAST_GROUP && offset >= Z63_MNP_MONITOR_STOCK_ROWS - Z63_MNP_LAST_GROUP_FIRST)
        return;
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) &&
        group == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, offset_group)) &&
        offset == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, offset_from)))
        offset = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, offset_to));
    fx_z63_bl_stock_cs_offset(group, offset);
}

uint32_t fx_z63_bl_menu_addable(uint32_t code)
{
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) &&
        code == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, blocked_code)))
        return 0u;
    return fx_z63_bl_stock_addable(code);
}

static FxResult blacklevel_call(FxPlatformOwner *owner, uint32_t op,
                                const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (!bl_take()) return FX_BUSY;
    FxResult result = FX_OK;
    if (op == FX_Z63_BLACKLEVEL_STATUS) {
        if (q->bytes) {
            result = FX_ARGUMENT;
        } else {
            uint32_t stills = atomic_load_explicit(&s_bl.stills_opt_in, memory_order_acquire);
            FxZ63BlacklevelStatus status;
            status.revision = current_revision();
            status.active = atomic_load_explicit(&s_bl.words[1], memory_order_acquire);
            status.writable = fx_z63_service_master_allowed() ? 1u : 0u;
            status.stills_opt_in = stills <= 1u ? stills : 0u;
            memcpy(a->data, &status, sizeof(status));
            a->bytes = (uint32_t)sizeof(status);
        }
    } else if (op == FX_Z63_BLACKLEVEL_SET) {
        if (q->bytes != (uint32_t)sizeof(FxZ63BlacklevelSet)) {
            result = FX_ARGUMENT;
        } else {
            FxZ63BlacklevelSet set;
            memcpy(&set, q->data, sizeof(set));
            uint32_t rev = current_revision();
            if (!fx_z63_service_master_allowed())
                result = FX_INTERRUPTED;
            else if (set.revision != rev)
                result = FX_STALE;
            else if (!config_valid(&set))
                result = FX_ARGUMENT;
            else
                publish_config(&set, set.active, next_revision(rev));
        }
    } else if (op == FX_Z63_BLACKLEVEL_CLEAR) {
        if (q->bytes) {
            result = FX_ARGUMENT;
        } else {
            uint32_t rev = next_revision(current_revision());
            publish_config(0, 0u, rev);
        }
    } else if (op == FX_Z63_BLACKLEVEL_STILLS) {
        if (q->bytes != (uint32_t)sizeof(FxZ63BlacklevelChoice)) {
            result = FX_ARGUMENT;
        } else {
            FxZ63BlacklevelChoice choice;
            memcpy(&choice, q->data, sizeof(choice));
            if (choice.value > 1u || choice.reserved)
                result = FX_ARGUMENT;
            else if (!fx_z63_service_master_allowed())
                result = FX_INTERRUPTED;
            else
                atomic_store_explicit(&s_bl.stills_opt_in, choice.value, memory_order_release);
        }
    } else {
        result = FX_ARGUMENT;
    }
    bl_give();
    return result;
}

static void blacklevel_stop(void)
{
    atomic_store_explicit(&s_bl.stills_opt_in, 0u, memory_order_release);
    fx_z63_blacklevel_clear_policy();
}

const FxZ63ModuleService fx_z63_blacklevel_service = {
    .call = blacklevel_call,
    .stop = blacklevel_stop,
};
