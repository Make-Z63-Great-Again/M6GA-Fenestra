#include "blacklevel_bridge.h"

#include "item51.h"
#include "port.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>

/* Thin C2.01 hook bridge. The plugin owns all black-level decisions; this
 * file only reads the published rule, performs stock calls and sends the
 * frame the plugin selected. */
#define FX_BL_CTX_ADDRESS   UINT64_C(0xa02b03f90)
#define FX_BL_STEP_ADDRESS  UINT64_C(0xa04ce57b8)
#define FX_BL_SKIP_ADDRESS  UINT64_C(0xa04ce5651)
#define FX_BL_WORDS (sizeof(FxZ63BlacklevelSet) / sizeof(uint32_t))

_Static_assert(sizeof(FxZ63BlacklevelSet) == FX_BL_WORDS * sizeof(uint32_t),
               "blacklevel config words");

typedef struct {
    _Atomic uint32_t lock, sequence, bound, owner, generation;
    _Atomic uint64_t lease;
    _Atomic uint32_t words[FX_BL_WORDS];
} FxZ63BlacklevelBridge;

static FxZ63BlacklevelBridge bridge;

extern uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx);
extern uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags);
extern uint32_t fx_z63_bl_stock_pass(void);
extern uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx);
extern uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens);
extern void fx_z63_bl_stock_cs_offset(uint32_t group, uint32_t offset);
extern uint64_t fx_z63_bl_stock_row_state(uint64_t window, uint32_t index, uint32_t state);
extern void *fx_z63_bl_stock_row_value(uint64_t window, uint32_t id, uint32_t widget);
extern uint32_t fx_z63_bl_stock_addable(uint32_t code);
extern int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id);
extern int fx_z63_menu_blacklevel_page_active(uint64_t window);

#if defined(FX_Z63_BLACKLEVEL_HOST)
extern uint8_t *fx_test_bl_context;
extern uint32_t *fx_test_bl_step;
extern uint8_t *fx_test_bl_skip;
static uint64_t bl_ctx_address(void) { return (uint64_t)(uintptr_t)fx_test_bl_context; }
static uint32_t *bl_step(void) { return fx_test_bl_step; }
static uint8_t *bl_skip(void) { return fx_test_bl_skip; }
#else
static uint64_t bl_ctx_address(void) { return FX_BL_CTX_ADDRESS; }
static volatile uint32_t *bl_step(void) {
    return (volatile uint32_t *)(uintptr_t)FX_BL_STEP_ADDRESS;
}
static volatile uint8_t *bl_skip(void) {
    return (volatile uint8_t *)(uintptr_t)FX_BL_SKIP_ADDRESS;
}
#endif

static int bridge_take(void)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&bridge.lock, 1u, memory_order_acquire)) {
        if (++tries >= 200000u)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void bridge_give(void)
{
    atomic_store_explicit(&bridge.lock, 0u, memory_order_release);
}

static uint32_t cfg_word(const FxZ63BlacklevelSet *set,
                         size_t offset)
{
    uint32_t raw[FX_BL_WORDS];
    memcpy(raw, set, sizeof(raw));
    return raw[offset / sizeof(uint32_t)];
}

static int owner_ok(const FxPlatformOwner *owner, uint64_t token)
{
    return owner && token && atomic_load_explicit(&bridge.bound, memory_order_acquire) &&
        atomic_load_explicit(&bridge.lease, memory_order_acquire) == token &&
        atomic_load_explicit(&bridge.owner, memory_order_relaxed) == owner->owner &&
        atomic_load_explicit(&bridge.generation, memory_order_relaxed) == owner->generation;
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

static void publish_config(const FxZ63BlacklevelSet *set, uint32_t active)
{
    uint32_t raw[FX_BL_WORDS];
    uint32_t seq = atomic_load_explicit(&bridge.sequence, memory_order_relaxed);
    if (seq >= UINT32_MAX - 2u) seq = 0u;
    atomic_store_explicit(&bridge.sequence, seq + 1u, memory_order_release);
    if (set) memcpy(raw, set, sizeof(raw));
    else memset(raw, 0, sizeof(raw));
    for (uint32_t i = 0u; i < FX_BL_WORDS; ++i)
        atomic_store_explicit(&bridge.words[i], i == 1u ? active : raw[i],
                              memory_order_relaxed);
    atomic_store_explicit(&bridge.sequence, seq + 2u, memory_order_release);
}

void fx_z63_blacklevel_clear_policy(void)
{
    if (!bridge_take()) {
        atomic_store_explicit(&bridge.words[1], 0u, memory_order_release);
        return;
    }
    uint32_t rev = atomic_load_explicit(&bridge.words[0], memory_order_acquire);
    publish_config(0, 0u);
    atomic_store_explicit(&bridge.words[0], rev + 1u, memory_order_relaxed);
    bridge_give();
}

static int policy_active(FxZ63BlacklevelSet *out)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        !fx_z63_fenestra_feature_allowed(port, "black_level"))
        return 0;
    if (!atomic_load_explicit(&bridge.bound, memory_order_acquire))
        return 0;
    uint32_t seq = atomic_load_explicit(&bridge.sequence, memory_order_acquire);
    if (!seq) return 0;
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        if (seq & 1u) {
            seq = atomic_load_explicit(&bridge.sequence, memory_order_acquire);
            continue;
        }
        uint32_t raw[FX_BL_WORDS];
        for (uint32_t i = 0u; i < FX_BL_WORDS; ++i)
            raw[i] = atomic_load_explicit(&bridge.words[i], memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&bridge.sequence, memory_order_acquire) == seq) {
            if (out) memcpy(out, raw, sizeof(raw));
            return raw[1] != 0u;
        }
        seq = atomic_load_explicit(&bridge.sequence, memory_order_acquire);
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
    if (!action || sel != cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, publish_selector)) ||
        blocked(flags, &cfg, offsetof(FxZ63BlacklevelSet, publish_flags_mask),
                offsetof(FxZ63BlacklevelSet, publish_flags_blocked)) ||
        *bl_step() == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, publish_step_blocked)) ||
        blocked(*bl_skip(), &cfg, offsetof(FxZ63BlacklevelSet, publish_skip_mask),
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
    uint32_t before = *bl_step();
    uint32_t result = fx_z63_bl_stock_pass();
    FxZ63BlacklevelSet cfg;
    if (result != 0u || !policy_active(&cfg)) return result;
    uint32_t action = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, pass_action));
    if (!action ||
        before != cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, pass_step_before)) ||
        *bl_step() != cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, pass_step_after)) ||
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
    if (policy_active(&cfg) && fx_z63_menu_blacklevel_page_active(window) &&
        cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_hide_limit)) &&
        index < cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_hide_limit)))
        state = 0u;
    return fx_z63_bl_stock_row_state(window, index, state);
}

void *fx_z63_bl_menu_row_value(uint64_t window, uint32_t id, uint32_t widget)
{
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) && fx_z63_menu_blacklevel_page_active(window) &&
        id == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_value_id)) &&
        widget == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, row_value_widget)))
        return 0;
    return fx_z63_bl_stock_row_value(window, id, widget);
}

void fx_z63_bl_menu_offset(uint32_t group, uint32_t offset)
{
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) &&
        group == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, offset_group)) &&
        offset == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, offset_from)))
        offset = cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, offset_to));
    (void)fx_z63_bl_stock_cs_offset(group, offset);
}

uint32_t fx_z63_bl_menu_addable(uint32_t code)
{
    FxZ63BlacklevelSet cfg;
    if (policy_active(&cfg) &&
        code == cfg_word(&cfg, offsetof(FxZ63BlacklevelSet, blocked_code)))
        return 0u;
    return fx_z63_bl_stock_addable(code);
}

FxResult fx_z63_blacklevel_resource(uint32_t op, FxPlatformOwner *owner,
                                    uint64_t token, uint64_t *cookie,
                                    const FxServiceRequest *request,
                                    FxServiceReply *reply)
{
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie) return FX_BUSY;
        if (!bridge_take()) return FX_BUSY;
        FxResult result = FX_OK;
        if (!(owner->capabilities & FX_SDK_BINDING)) {
            result = FX_CAPABILITY;
        } else if (atomic_load_explicit(&bridge.bound, memory_order_acquire)) {
            result = FX_BUSY;
        } else {
            atomic_store_explicit(&bridge.owner, owner->owner, memory_order_relaxed);
            atomic_store_explicit(&bridge.generation, owner->generation, memory_order_relaxed);
            atomic_store_explicit(&bridge.lease, token, memory_order_relaxed);
            FxZ63BlacklevelSet empty;
            memset(&empty, 0, sizeof(empty));
            empty.revision = 1u;
            publish_config(&empty, 0u);
            atomic_store_explicit(&bridge.bound, 1u, memory_order_release);
            *cookie = token;
        }
        bridge_give();
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (!bridge_take()) return FX_BUSY;
        if (*cookie == token || op == FX_RESOURCE_PANIC) {
            publish_config(0, 0u);
            atomic_store_explicit(&bridge.bound, 0u, memory_order_release);
            atomic_store_explicit(&bridge.owner, 0u, memory_order_relaxed);
            atomic_store_explicit(&bridge.generation, 0u, memory_order_relaxed);
            atomic_store_explicit(&bridge.lease, 0u, memory_order_relaxed);
            *cookie = 0u;
        }
        bridge_give();
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !request || !reply) return FX_ARGUMENT;
    if (!owner_ok(owner, token) || *cookie != token) return FX_STALE;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_INTERRUPTED;
    if (!bridge_take()) return FX_BUSY;
    FxResult result = FX_OK;
    uint32_t command = (uint32_t)request->arg[2];
    if (command == FX_Z63_BLACKLEVEL_STATUS) {
        FxZ63BlacklevelStatus status;
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            status.revision = atomic_load_explicit(&bridge.words[0], memory_order_acquire);
            status.active = atomic_load_explicit(&bridge.words[1], memory_order_acquire);
            status.writable = atomic_load_explicit(&bridge.bound, memory_order_acquire) &&
                atomic_load_explicit(&port->app_ready, memory_order_acquire) &&
                fx_z63_item51_master(&port->item51) &&
                fx_z63_fenestra_feature_allowed(port, "black_level") ? 1u : 0u;
            status.stills_opt_in =
                atomic_load_explicit(&port->item51.blacklevel_stills, memory_order_acquire) <= 1u
                ? atomic_load_explicit(&port->item51.blacklevel_stills, memory_order_acquire) : 0u;
            memcpy(reply->data, &status, sizeof(status));
            reply->bytes = (uint32_t)sizeof(status);
        }
    } else if (command == FX_Z63_BLACKLEVEL_SET) {
        if (request->bytes != sizeof(FxZ63BlacklevelSet)) {
            result = FX_ARGUMENT;
        } else {
            FxZ63BlacklevelSet set;
            memcpy(&set, request->data, sizeof(set));
            uint32_t revision = atomic_load_explicit(&bridge.words[0], memory_order_acquire);
            if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
                !fx_z63_item51_master(&port->item51) ||
                !fx_z63_fenestra_feature_allowed(port, "black_level"))
                result = FX_INTERRUPTED;
            else if (set.revision != revision)
                result = FX_STALE;
            else if (!config_valid(&set))
                result = FX_ARGUMENT;
            else {
                publish_config(&set, set.active);
                atomic_store_explicit(&bridge.words[0], revision + 1u, memory_order_release);
            }
        }
    } else if (command == FX_Z63_BLACKLEVEL_CLEAR) {
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            FxZ63BlacklevelSet empty;
            memset(&empty, 0, sizeof(empty));
            uint32_t revision = atomic_load_explicit(&bridge.words[0], memory_order_acquire);
            empty.revision = revision + 1u;
            publish_config(&empty, 0u);
            atomic_store_explicit(&bridge.words[0], revision + 1u, memory_order_release);
        }
    } else if (command == FX_Z63_BLACKLEVEL_STILLS) {
        FxZ63BlacklevelChoice choice;
        if (request->bytes != sizeof(choice)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&choice, request->data, sizeof(choice));
            if (choice.value > 1u || choice.reserved) {
                result = FX_ARGUMENT;
            } else if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
                       !fx_z63_item51_master(&port->item51) ||
                       !fx_z63_fenestra_feature_allowed(port, "black_level")) {
                result = FX_INTERRUPTED;
            } else if (!fx_z63_item51_select_blacklevel(port, choice.value)) {
                result = FX_BUSY;
            }
        }
    } else {
        result = FX_ARGUMENT;
    }
    bridge_give();
    return result;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int blacklevel_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    (void)op;
    atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
    fx_z63_blacklevel_clear_policy();
    return 0;
}

Z63_GATE_REGISTER_FEATURE(blacklevel, {
    .id_code = Z63_FEATURE_BLACKLEVEL,
    .ops_mask = Z63_GATE_HAS_RESET,
    .control = blacklevel_gate_ctrl,
});
