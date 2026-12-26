#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "power_status.h"
#include "fenestra_memory.h"

enum { WORDS = 35 };

static int copy_record(uint32_t w[WORDS]) {
    const volatile uint32_t *at = (const volatile uint32_t *)(const volatile void *)fw_view(Z63_POWER_RECORD_ADDR, WORDS * 4u);
    if (!at) return 0;
    uint32_t again[WORDS];
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        for (uint32_t i = 0u; i < WORDS; ++i) w[i] = at[i];
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        for (uint32_t i = 0u; i < WORDS; ++i) again[i] = at[i];
        if (!memcmp(w, again, sizeof(again))) return 1;
    }
    return 0;
}

static uint32_t larger(uint32_t a, uint32_t b) { return a > b ? a : b; }

void power_status_read(PowerReading *out) {
    uint32_t w[WORDS];
    out->source = PORT_POWER_UNKNOWN;
    out->percent = PORT_POWER_NO_PERCENT;
    out->exhausted = 0u;
    if (!copy_record(w) || !(w[0] & 0xffu)) return;
    const uint32_t body = w[0x34 / 4], first = w[0x5c / 4], second = w[0x84 / 4];
    const uint32_t bay1 = w[0x44 / 4], bay2 = w[0x6c / 4];
    uint32_t percent;
    switch (w[1]) {
    case 1u: percent = body; break;
    case 2u:
        if (bay2 == 2u) { out->source = PORT_POWER_EXTERNAL; return; }
        percent = bay2 == 1u ? larger(first, second) : first;
        break;
    case 3u:
    case 4u:
        out->source = PORT_POWER_EXTERNAL;
        return;
    case 6u:
        if (w[0x40 / 4] != 1u) return;
        percent = first;
        break;
    case 7u:
        if (bay1 == 2u) { out->source = PORT_POWER_EXTERNAL; return; }
        percent = bay1 == 1u ? larger(first, second) : second;
        break;
    default: return;
    }
    const uint32_t use = w[0x10 / 4];
    const uint32_t level = w[(use == 1u ? 0x48u : use == 2u ? 0x70u : 0x20u) / 4u];
    if (percent > 100u || level > 6u) return;
    out->source = PORT_POWER_BATTERY;
    out->percent = percent;
    out->exhausted = level >= 5u;
}

static FxResult shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                       const FxServiceRequest *q, FxServiceReply *a) {
    (void)owner;
    if (op == FX_RESOURCE_ATTACH) return power_status_attach(token);
    if (op == FX_RESOURCE_CALL) return power_status_call(token, (uint32_t)q->arg[2], q, a);
    power_status_detach(token);
    return FX_OK;
}

const FxZ63ModuleService fx_z63_power_status_service = {.shared = shared, .stop = power_status_stop};
