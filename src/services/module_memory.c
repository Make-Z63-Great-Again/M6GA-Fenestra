#include "module_memory.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

/* A slot is taken by its `user` and counts from the moment `bytes` is set. Only the user's own task changes it. */
enum { SLOTS = 64u, PAGE = PORT_MEMORY_PAGE, BLOCK_HEADER = 32u };
typedef struct {
    _Atomic uint64_t user;
    FxPlatformOwner *owner;
    void *memory;
    uintptr_t address;
    _Atomic uint32_t bytes;
} Loan;
static Loan loans[SLOTS];
static _Atomic uint32_t refused;

/* what the reserve leaves of the pool, in all and in one piece; the page is lost to alignment */
static void spare(uint32_t *all, uint32_t *piece)
{
    uint32_t left = 0u, largest = 0u;
    module_memory_pool(&left, &largest);
    left = left > PORT_MEMORY_RESERVE ? left - PORT_MEMORY_RESERVE : 0u;
    /* cut from the largest piece, the rest of it has to do for the camera: another piece may be smaller */
    largest = largest > PORT_MEMORY_RESERVE_PIECE ? largest - PORT_MEMORY_RESERVE_PIECE : 0u;
    if (largest > left) largest = left;
    const uint32_t lost = PAGE + BLOCK_HEADER;
    *all = left > lost ? (left - lost) & ~(PAGE - 1u) : 0u;
    *piece = largest > lost ? (largest - lost) & ~(PAGE - 1u) : 0u;
    if (*piece > PORT_MEMORY_PIECE_MAX) *piece = PORT_MEMORY_PIECE_MAX;
}

/* card.files asks before it reads into or writes from an address outside the module's image */
static FxResult lent_range(FxPlatformOwner *owner, uint64_t address, uint32_t bytes)
{
    for (uint32_t i = 0u; i < SLOTS; ++i) {
        const uint32_t n = atomic_load_explicit(&loans[i].bytes, memory_order_acquire);
        if (n && loans[i].owner == owner && address >= loans[i].address && address - loans[i].address < n &&
            bytes <= n - (uint32_t)(address - loans[i].address))
            return FX_OK;
    }
    return FX_BOUNDS;
}

static FxResult end(Loan *l)
{
    const uint32_t bytes = atomic_exchange_explicit(&l->bytes, 0u, memory_order_acq_rel);
    const FxResult r = bytes ? module_memory_hide(l->owner, l->address, bytes) : FX_OK;
    /* still in the module's view: rather lost until the next start than used by two */
    if (r != FX_OK) return r;
    if (l->memory) module_memory_give(l->memory);
    l->memory = 0; l->address = 0u; l->owner = 0;
    atomic_store_explicit(&l->user, 0u, memory_order_release);
    return FX_OK;
}

static FxResult borrow(FxPlatformOwner *owner, uint64_t user, uint32_t bytes, FxServiceReply *a)
{
    uint32_t all, piece, mine = 0u, i;
    if (!bytes || bytes > PORT_MEMORY_PIECE_MAX) return FX_ARGUMENT;
    bytes = (bytes + PAGE - 1u) & ~(PAGE - 1u);
    for (i = 0u; i < SLOTS; ++i) mine += atomic_load_explicit(&loans[i].user, memory_order_relaxed) == user;
    spare(&all, &piece);
    if (mine >= PORT_MEMORY_PIECES || bytes > piece) return FX_BUDGET;
    for (i = 0u; i < SLOTS; ++i) {
        uint64_t idle = 0u;
        if (atomic_compare_exchange_strong_explicit(&loans[i].user, &idle, user, memory_order_acq_rel, memory_order_acquire)) break;
    }
    if (i == SLOTS) return FX_BUDGET;
    Loan *l = &loans[i];
    uint32_t left = 0u, largest = 0u;
    l->owner = owner;
    l->memory = module_memory_take(bytes + PAGE);
    /* somebody else may have taken memory meanwhile */
    if (l->memory) module_memory_pool(&left, &largest);
    if (!l->memory || left < PORT_MEMORY_RESERVE || largest < PORT_MEMORY_RESERVE_PIECE) { (void)end(l); return FX_BUDGET; }
    l->address = ((uintptr_t)l->memory + PAGE - 1u) & ~(uintptr_t)(PAGE - 1u);
    memset((void *)l->address, 0, bytes);
    const FxResult r = module_memory_show(owner, l->address, bytes);
    if (r != FX_OK) { (void)end(l); return r; }
    atomic_store_explicit(&l->bytes, bytes, memory_order_release);
    atomic_store_explicit(&owner->lent_range, (uintptr_t)lent_range, memory_order_release);
    a->value[0] = l->address;
    a->value[1] = bytes;
    return FX_OK;
}

FxResult module_memory_call(FxPlatformOwner *owner, uint64_t user, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !user) return FX_STALE;
    if (op == PORT_MEMORY_QUERY) {
        if (q->bytes) return FX_ARGUMENT;
        PortMemoryInfo info = {.abi = PORT_MEMORY_VERSION, .bytes = sizeof(info),
                               .refused = atomic_load_explicit(&refused, memory_order_relaxed)};
        spare(&info.lendable, &info.largest);
        for (uint32_t i = 0u; i < SLOTS; ++i)
            if (atomic_load_explicit(&loans[i].user, memory_order_relaxed) == user) {
                info.lent += atomic_load_explicit(&loans[i].bytes, memory_order_relaxed);
                ++info.pieces;
            }
        memcpy(a->data, &info, sizeof(info));
        a->bytes = sizeof(info);
        return FX_OK;
    }
    if (op == PORT_MEMORY_BORROW) {
        PortMemoryRequest want;
        if (q->bytes != sizeof(want)) return FX_ARGUMENT;
        memcpy(&want, q->data, sizeof(want));
        if (want.reserved) return FX_ARGUMENT;
        const FxResult r = borrow(owner, user, want.bytes, a);
        if (r == FX_BUDGET) atomic_fetch_add_explicit(&refused, 1u, memory_order_relaxed);
        return r;
    }
    if (op == PORT_MEMORY_RETURN) {
        PortMemoryReturn back;
        if (q->bytes != sizeof(back)) return FX_ARGUMENT;
        memcpy(&back, q->data, sizeof(back));
        for (uint32_t i = 0u; back.address && i < SLOTS; ++i)
            if (atomic_load_explicit(&loans[i].user, memory_order_relaxed) == user && loans[i].address == back.address &&
                atomic_load_explicit(&loans[i].bytes, memory_order_relaxed))
                return end(&loans[i]);
    }
    return FX_ARGUMENT;
}

FxResult module_memory_end(uint64_t user)
{
    FxResult result = FX_OK;
    for (uint32_t i = 0u; user && i < SLOTS; ++i)
        if (atomic_load_explicit(&loans[i].user, memory_order_acquire) == user) {
            const FxResult r = end(&loans[i]);
            if (r != FX_OK) result = r;
        }
    return result;
}
