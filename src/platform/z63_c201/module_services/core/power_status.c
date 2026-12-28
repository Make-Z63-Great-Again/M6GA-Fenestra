#include "power_status.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

enum { USERS = 8u };
static struct { _Atomic uint64_t user; _Atomic uint32_t floor; } users[USERS];
static _Atomic uint32_t refused;

static uint32_t highest_floor(void)
{
    uint32_t floor = 0u;
    for (uint32_t i = 0u; i < USERS; ++i) {
        const uint32_t f = atomic_load_explicit(&users[i].floor, memory_order_acquire);
        if (f > floor) floor = f;
    }
    return floor;
}

/* A reading that is not a battery's never holds anything: not knowing is no reason to stop working. */
static uint32_t judge(const PowerReading *p, uint32_t floor)
{
    if (p->source != PORT_POWER_BATTERY) return 0u;
    uint32_t flags = p->exhausted ? PORT_POWER_EXHAUSTED : 0u;
    if (floor && (p->exhausted || p->percent < floor)) flags |= PORT_POWER_HOLD_FILES;
    if (floor && p->exhausted) flags |= PORT_POWER_HOLD_SETTINGS;
    return flags;
}

uint32_t power_status_holds(void)
{
    const uint32_t floor = highest_floor();
    if (!floor) return 0u;
    PowerReading p;
    power_status_read(&p);
    return judge(&p, floor) & (PORT_POWER_HOLD_SETTINGS | PORT_POWER_HOLD_FILES);
}

int power_status_refuses(uint32_t kind)
{
    if (!(power_status_holds() & (kind == POWER_WRITE_SETTINGS ? PORT_POWER_HOLD_SETTINGS : PORT_POWER_HOLD_FILES))) return 0;
    atomic_fetch_add_explicit(&refused, 1u, memory_order_relaxed);
    return 1;
}

FxResult power_status_attach(uint64_t user)
{
    for (uint32_t i = 0u; i < USERS; ++i) {
        uint64_t idle = 0u;
        if (atomic_compare_exchange_strong_explicit(&users[i].user, &idle, user, memory_order_acq_rel, memory_order_acquire) ||
            idle == user)
            return FX_OK;
    }
    return FX_BUDGET;
}

void power_status_stop(void)
{
    for (uint32_t i = 0u; i < USERS; ++i)
        atomic_store_explicit(&users[i].floor, 0u, memory_order_release);
}

void power_status_detach(uint64_t user)
{
    for (uint32_t i = 0u; user && i < USERS; ++i)
        if (atomic_load_explicit(&users[i].user, memory_order_acquire) == user) {
            atomic_store_explicit(&users[i].floor, 0u, memory_order_release);
            atomic_store_explicit(&users[i].user, 0u, memory_order_release);
        }
}

FxResult power_status_call(uint64_t user, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    uint32_t i = 0u;
    while (i < USERS && atomic_load_explicit(&users[i].user, memory_order_acquire) != user) ++i;
    if (!user || i == USERS) return FX_STALE;
    if (op == PORT_POWER_FLOOR) {
        PortPowerFloor want;
        if (q->bytes != sizeof(want)) return FX_ARGUMENT;
        memcpy(&want, q->data, sizeof(want));
        if (want.reserved || want.percent > PORT_POWER_FLOOR_MAX) return FX_ARGUMENT;
        atomic_store_explicit(&users[i].floor, want.percent, memory_order_release);
    } else if (op != PORT_POWER_READ || q->bytes) return FX_ARGUMENT;
    PowerReading p;
    power_status_read(&p);
    const uint32_t floor = highest_floor();
    const PortPowerInfo info = {
        .abi = PORT_POWER_VERSION, .bytes = sizeof(info), .source = p.source,
        .percent = p.source == PORT_POWER_BATTERY ? p.percent : PORT_POWER_NO_PERCENT,
        .flags = judge(&p, floor), .floor = floor,
        .refused = atomic_load_explicit(&refused, memory_order_relaxed),
    };
    memcpy(a->data, &info, sizeof(info));
    a->bytes = sizeof(info);
    return FX_OK;
}
