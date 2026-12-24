/* module.memory: what the camera needs stays free, every way out gives all of it back, one module never gets at
 * another one's piece. The pool is a counter and malloc here. */
#include "module_services/services.h"
#include "services/module_memory.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static uint32_t pool, largest_cap = UINT32_MAX, taken, blocks, shown, fail_show, fail_hide, thief;
static struct { void *p; uint32_t n; } live[80];
void module_memory_pool(uint32_t *f, uint32_t *l) { *f = pool; *l = pool < largest_cap ? pool : largest_cap; }
void *module_memory_take(uint32_t n)
{
    pool -= thief; thief = 0u;
    if (n > pool) return 0;
    for (uint32_t i = 0; i < 80u; ++i) if (!live[i].p) {
        live[i].p = malloc(n); live[i].n = n; memset(live[i].p, 0xa5, n);
        pool -= n; taken += n; ++blocks;
        return live[i].p;
    }
    return 0;
}
void module_memory_give(void *p)
{
    for (uint32_t i = 0; i < 80u; ++i) if (live[i].p == p) {
        pool += live[i].n; taken -= live[i].n; --blocks; free(p); live[i].p = 0;
        return;
    }
    assert(0);
}
FxResult module_memory_show(FxPlatformOwner *o, uintptr_t at, uint32_t n) { assert(o && !(at & 4095u)); if (fail_show) return FX_CAPABILITY; shown += n; return FX_OK; }
FxResult module_memory_hide(FxPlatformOwner *o, uintptr_t at, uint32_t n) { assert(o && at); if (fail_hide) return FX_INTEGRITY; shown -= n; return FX_OK; }

static FxPlatformOwner one, two;
static FxServiceReply a;
static FxResult ask(FxPlatformOwner *o, uint64_t user, uint32_t op, const void *data, uint32_t bytes)
{
    FxServiceRequest q;
    memset(&q, 0, sizeof q); memset(&a, 0, sizeof a);
    q.bytes = bytes; if (bytes) memcpy(q.data, data, bytes);
    return module_memory_call(o, user, op, &q, &a);
}
static FxResult borrow(FxPlatformOwner *o, uint64_t user, uint32_t n) { const PortMemoryRequest r = {n, 0u}; return ask(o, user, PORT_MEMORY_BORROW, &r, sizeof r); }
static FxResult back(FxPlatformOwner *o, uint64_t user, uint64_t at) { const PortMemoryReturn r = {at}; return ask(o, user, PORT_MEMORY_RETURN, &r, sizeof r); }
static PortMemoryInfo info(FxPlatformOwner *o, uint64_t user) { PortMemoryInfo i; assert(ask(o, user, PORT_MEMORY_QUERY, 0, 0u) == FX_OK); memcpy(&i, a.data, sizeof i); return i; }
static FxResult range(FxPlatformOwner *o, uint64_t at, uint32_t n)
{
    return o->lent_range ? ((FxResult (*)(FxPlatformOwner *, uint64_t, uint32_t))(uintptr_t)o->lent_range)(o, at, n) : FX_BOUNDS;
}

int main(void)
{
    /* not known, or only the reserve: nothing is lent */
    pool = 0u;
    assert(!info(&one, 1u).lendable && borrow(&one, 1u, 1u) == FX_BUDGET);
    pool = PORT_MEMORY_RESERVE + 4096u;
    assert(!info(&one, 1u).lendable && borrow(&one, 1u, 1u) == FX_BUDGET);
    pool = 3u << 20;
    PortMemoryInfo i = info(&one, 1u);
    assert(i.abi == 1u && i.bytes == sizeof i && i.lendable == (1u << 20) - 8192u && i.largest == i.lendable && i.refused == 2u);
    assert(borrow(&one, 1u, i.largest + 1u) == FX_BUDGET && !blocks);
    largest_cap = PORT_MEMORY_RESERVE_PIECE + 200000u;
    assert(info(&one, 1u).largest < 200000u && borrow(&one, 1u, 200000u) == FX_BUDGET);
    largest_cap = UINT32_MAX;
    /* zeroed, whole pages, and never below the reserve */
    assert(borrow(&one, 1u, 5000u) == FX_OK && a.value[1] == 8192u && !(a.value[0] & 4095u));
    const uint64_t first = a.value[0];
    for (uint32_t k = 0; k < 8192u; ++k) assert(!((uint8_t *)(uintptr_t)first)[k]);
    while (borrow(&one, 1u, 65536u) == FX_OK) {}
    assert(pool >= PORT_MEMORY_RESERVE && shown == info(&one, 1u).lent && info(&one, 1u).pieces == blocks);
    /* only the owner's pieces, only inside one */
    assert(range(&one, first, 8192u) == FX_OK && range(&one, first + 100u, 8092u) == FX_OK);
    assert(range(&one, first + 100u, 8093u) != FX_OK && range(&one, first - 1u, 10u) != FX_OK && range(&two, first, 1u) != FX_OK);
    assert(back(&two, 2u, first) == FX_ARGUMENT && back(&one, 1u, first + 4096u) == FX_ARGUMENT && back(&one, 1u, 0u) == FX_ARGUMENT);
    assert(back(&one, 1u, first) == FX_OK && back(&one, 1u, first) == FX_ARGUMENT && range(&one, first, 1u) != FX_OK);
    /* the module stops */
    assert(borrow(&two, 2u, 4096u) == FX_OK);
    const uint64_t other = a.value[0];
    assert(module_memory_end(1u) == FX_OK && blocks == 1u && shown == 4096u && range(&two, other, 4096u) == FX_OK);
    assert(module_memory_end(2u) == FX_OK && !blocks && !taken && !shown && pool == 3u << 20 && module_memory_end(2u) == FX_OK);
    /* memory went to somebody else while it was being lent */
    thief = 900000u;
    assert(borrow(&one, 1u, 600000u) == FX_BUDGET && !blocks && !shown);
    pool = 3u << 20;
    fail_show = 1u; assert(borrow(&one, 1u, 4096u) == FX_CAPABILITY && !blocks); fail_show = 0u;
    /* at most PIECES each */
    pool = 11u << 20;
    for (uint32_t k = 0; k < PORT_MEMORY_PIECES; ++k) assert(borrow(&one, 1u, 4096u) == FX_OK);
    assert(borrow(&one, 1u, 4096u) == FX_BUDGET && borrow(&two, 2u, 4096u) == FX_OK);
    assert(module_memory_end(1u) == FX_OK && module_memory_end(2u) == FX_OK && !blocks);
    assert(borrow(&one, 1u, 0u) == FX_ARGUMENT && borrow(&one, 1u, PORT_MEMORY_PIECE_MAX + 1u) == FX_ARGUMENT);
    assert(ask(&one, 1u, PORT_MEMORY_QUERY, "x", 1u) == FX_ARGUMENT && ask(&one, 1u, 9u, 0, 0u) == FX_ARGUMENT && ask(0, 1u, PORT_MEMORY_QUERY, 0, 0u) == FX_STALE);
    /* pages that cannot be taken out of the module's view are not given back to the camera */
    assert(borrow(&one, 1u, 4096u) == FX_OK);
    fail_hide = 1u;
    assert(module_memory_end(1u) == FX_INTEGRITY && blocks == 1u);
    return 0;
}
