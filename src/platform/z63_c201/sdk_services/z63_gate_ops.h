#ifndef FENESTRA_Z63_GATE_OPS_H
#define FENESTRA_Z63_GATE_OPS_H

#include <stdint.h>
#include "fenestra_weak.h"

struct FxZ63PortState;

/*
 * Generic feature lifecycle registry owned by each capability's service file.
 * fenestra_gate.c dispatches arm / rollback / reset / probe strictly through
 * this table without switching on feature names or IDs.
 *
 * Each entry uses a single control callback plus ops_mask to keep the
 * .data.rel.ro table compact (16 bytes and 1 PIE relocation per feature).
 */
enum z63_gate_op {
    Z63_GATE_OP_ARM        = 0u,
    Z63_GATE_OP_ROLLBACK   = 1u,
    Z63_GATE_OP_RESET      = 2u,
    Z63_GATE_OP_IS_ENABLED = 3u,
};

enum z63_gate_op_mask {
    Z63_GATE_HAS_ARM        = 1u << Z63_GATE_OP_ARM,
    Z63_GATE_HAS_ROLLBACK   = 1u << Z63_GATE_OP_ROLLBACK,
    Z63_GATE_HAS_RESET      = 1u << Z63_GATE_OP_RESET,
    Z63_GATE_HAS_IS_ENABLED = 1u << Z63_GATE_OP_IS_ENABLED,
};

enum z63_gate_feature_flags {
    Z63_GATE_FF_NONE                     = 0u,
    /* Refuse set_feature(on|off) while recording (returns Z63_GATE_ERR_STATE). */
    Z63_GATE_FF_BUSY_BLOCK_SET           = 1u << 0,
    /* Refuse set_feature(off) while recording and IS_ENABLED != 0. */
    Z63_GATE_FF_BUSY_BLOCK_OFF_IF_ACTIVE = 1u << 1,
    /* Defer arming while boot font loading is deferred. */
    Z63_GATE_FF_DEFER_FONT               = 1u << 2,
    /* Record explicit user-off so failed boots preserve the delivered font bit. */
    Z63_GATE_FF_USER_OFF_STICKY          = 1u << 3,
    /* Invoke ROLLBACK on set_feature(off) even if the entry was not armed. */
    Z63_GATE_FF_ROLLBACK_ON_OFF          = 1u << 4,
    /* Sync persistent LUT config after set_feature(on) / clear flag on off. */
    Z63_GATE_FF_LUT_CONFIG_SYNC          = 1u << 5,
};

typedef struct z63_gate_feature_ops {
    uint32_t id_code;
    uint16_t flags;
    uint16_t ops_mask;
    int (*control)(struct FxZ63PortState *port, uint32_t op);
} z63_gate_feature_ops_t;

static inline int z63_gate_ops_call(const z63_gate_feature_ops_t *ops,
                                    struct FxZ63PortState *port,
                                    uint32_t op)
{
    if (!ops || !ops->control || (ops->ops_mask & (1u << op)) == 0u)
        return 0;
    return ops->control(port, op);
}

int z63_gate_feature_register(const z63_gate_feature_ops_t *ops);
const z63_gate_feature_ops_t *z63_gate_feature_lookup(uint32_t id_code);
int z63_gate_feature_is_enabled(const struct FxZ63PortState *port, uint32_t id_code);
void z63_gate_feature_clear_dynamic(void);
uint32_t z63_gate_feature_count(void);
const z63_gate_feature_ops_t *z63_gate_feature_at(uint32_t index);

#if defined(__aarch64__) && defined(FX_Z63_EMBEDDED)
#define Z63_GATE_REGISTER_FEATURE(sym, ...)                                   \
    __attribute__((used, aligned(8), section(".data.rel.ro.z63_gate_ops." #sym))) \
    static const z63_gate_feature_ops_t z63_gate_ops_entry_##sym = __VA_ARGS__
#else
#ifndef Z63_GATE_OPS_IMPL
FX_WEAK_DECL(int, z63_gate_feature_register, (const z63_gate_feature_ops_t *ops));
#endif
#define Z63_GATE_REGISTER_FEATURE(sym, ...)                                   \
    static const z63_gate_feature_ops_t z63_gate_ops_entry_##sym = __VA_ARGS__; \
    __attribute__((constructor))                                              \
    static void z63_gate_ops_ctor_##sym(void) {                               \
        if (FX_WEAK_HOOK_PRESENT(z63_gate_feature_register))                                        \
            (void)z63_gate_feature_register(&z63_gate_ops_entry_##sym);       \
    }
#endif

#endif
