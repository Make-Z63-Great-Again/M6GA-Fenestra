/* Generic thread-safe native stock-page override registry for Z6III C2.01.
 * Pure zero-initialized .bss (PIE-safe, zero heap allocation, zero raw
 * firmware addresses). Lock is released before invoking any override callback
 * so callbacks may safely query fx_z63_page_original() or update overrides. */
#include "native_page_override.h"
#include "port_state.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define FX_Z63_OVERRIDE_SPINS 200000u

typedef struct {
    uint32_t page_id;
    FxZ63PageOverrideFn fn;
} FxZ63PageOverrideSlot;

static _Atomic uint32_t s_override_lock;
static FxZ63PageOverrideSlot s_override_slots[FX_Z63_PAGE_OVERRIDE_SLOTS];

static int override_lock(void)
{
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&s_override_lock, 1u, memory_order_acquire) != 0u) {
        if (++spins >= FX_Z63_OVERRIDE_SPINS)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void override_unlock(void)
{
    atomic_store_explicit(&s_override_lock, 0u, memory_order_release);
}

int fx_z63_menu_register_page_override(uint32_t page_id, FxZ63PageOverrideFn fn)
{
    if (page_id == 0u || page_id > UINT32_C(0xffff))
        return -1;
    if (!override_lock())
        return -3;

    int free_idx = -1;
    int rc = 0;
    for (uint32_t i = 0u; i < FX_Z63_PAGE_OVERRIDE_SLOTS; ++i) {
        if (s_override_slots[i].page_id == page_id) {
            if (!fn) {
                s_override_slots[i].page_id = 0u;
                s_override_slots[i].fn = NULL;
            } else {
                s_override_slots[i].fn = fn;
            }
            override_unlock();
            return 0;
        }
        if (free_idx < 0 && s_override_slots[i].page_id == 0u)
            free_idx = (int)i;
    }

    if (!fn) {
        /* Idempotent unregister for a valid page_id that is not present. */
        rc = 0;
    } else if (free_idx >= 0) {
        s_override_slots[free_idx].page_id = page_id;
        s_override_slots[free_idx].fn = fn;
        rc = 0;
    } else {
        rc = -2;
    }

    override_unlock();
    return rc;
}

FxNativePage *fx_z63_menu_lookup_page_override(void *owner, uint32_t group, uint32_t page_id)
{
    if (group != 2u)
        return NULL;
    const uint32_t id = page_id & UINT32_C(0xffff);
    if (id == 0u)
        return NULL;
    if (!override_lock())
        return NULL;

    FxZ63PageOverrideFn fn = NULL;
    for (uint32_t i = 0u; i < FX_Z63_PAGE_OVERRIDE_SLOTS; ++i) {
        if (s_override_slots[i].page_id == id) {
            fn = s_override_slots[i].fn;
            break;
        }
    }
    override_unlock();

    return fn ? fn(owner, id) : NULL;
}

void fx_z63_menu_clear_page_overrides(void)
{
    if (!override_lock())
        return;
    for (uint32_t i = 0u; i < FX_Z63_PAGE_OVERRIDE_SLOTS; ++i) {
        s_override_slots[i].page_id = 0u;
        s_override_slots[i].fn = NULL;
    }
    override_unlock();
}

FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id)
{
    return fx_port_stock_page(group, id);
}
