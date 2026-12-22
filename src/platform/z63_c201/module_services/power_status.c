/* camera.power.status on the Z6III, C2.01.
 *
 * The power task (0x40e99520) turns each report of the power controller into one record of 0x8c bytes. The camera's
 * own readers copy it with 0x40e9aeb8 under a lock; here it is read until two copies agree, without the lock, so that
 * a module that is stopped in between leaves nothing locked. What the words mean, from the code that uses them:
 *   +0x00 byte: the record is filled       +0x04 the kind of supply (table in `reading`)
 *   +0x10 which cell is in use, 0..2       +0x20/+0x48/+0x70 its level, 0 full .. 5 empty (0x40e9af08)
 *   +0x34/+0x5c/+0x84 its percentage: 0x405c7668 prints +0x34 with "%d%%" on the battery page, and 0x40399a04,
 *   "is more than n percent left", picks between them by kind as done below; the functions that need a charged
 *   battery, such as sensor cleaning, ask it.
 * From level 5 on the camera refuses functions of its own (0x4072ff7c, 0x4084f9ec, 0x408a84ec). */
#include "services.h"
#include "firmware.h"
#include "services/power_status.h"
#include "fenestra_memory.h"

#define RECORD UINT64_C(0xa03d48220)
enum { WORDS = 35 };

static int copy_record(uint32_t w[WORDS])
{
    const volatile uint32_t *at = (const volatile uint32_t *)(const volatile void *)fw_view(RECORD, WORDS * 4u);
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

void power_status_read(PowerReading *out)
{
    uint32_t w[WORDS];
    out->source = PORT_POWER_UNKNOWN; out->percent = PORT_POWER_NO_PERCENT; out->exhausted = 0u;
    if (!copy_record(w) || !(w[0] & 0xffu)) return;
    const uint32_t body = w[0x34 / 4], first = w[0x5c / 4], second = w[0x84 / 4];
    const uint32_t bay1 = w[0x44 / 4], bay2 = w[0x6c / 4];
    uint32_t percent;
    switch (w[1]) {
        case 1u: percent = body; break;                                      /* the battery in the camera */
        case 2u:                                                             /* the grip, two bays */
            if (bay2 == 2u) { out->source = PORT_POWER_EXTERNAL; return; }
            percent = bay2 == 1u ? larger(first, second) : first; break;
        case 3u: case 4u: out->source = PORT_POWER_EXTERNAL; return;
        case 6u: if (w[0x40 / 4] != 1u) return;
            percent = first; break;
        case 7u:
            if (bay1 == 2u) { out->source = PORT_POWER_EXTERNAL; return; }
            percent = bay1 == 1u ? larger(first, second) : second; break;
        default: return;
    }
    const uint32_t use = w[0x10 / 4];
    const uint32_t level = w[(use == 1u ? 0x48u : use == 2u ? 0x70u : 0x20u) / 4u];
    if (percent > 100u || level > 6u) return;
    out->source = PORT_POWER_BATTERY; out->percent = percent; out->exhausted = level >= 5u;
}

static FxResult shared(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (op == FX_RESOURCE_ATTACH) return power_status_attach(token);
    if (op == FX_RESOURCE_CALL) return power_status_call(token, (uint32_t)q->arg[2], q, a);
    power_status_detach(token);
    return FX_OK;
}
const FxZ63ModuleService fx_z63_power_status_service = {.shared = shared};

static int below_fenestra(const char *path)
{
    static const char name[] = "FENESTRA\\";
    if (!path || !path[0] || path[1] != ':' || path[2] != '\\') return 0;
    for (uint32_t i = 0u; name[i]; ++i) {
        char c = path[3u + i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != name[i]) return 0;
    }
    return 1;
}
/* Asked before every file the Port or a module creates. The small files below FENESTRA (start records, the record of
 * the switches) have to go on working, so only photo and movie folders count here; fx_z63_cfg_store asks for itself. */
int fx_z63_power_refuses_file(const char *path)
{
    return !below_fenestra(path) && power_status_refuses(POWER_WRITE_FILE);
}
int fx_z63_power_refuses_settings(void) { return power_status_refuses(POWER_WRITE_SETTINGS); }

/* The debug bridge's card writes: never on a battery the camera itself counts as empty, with or without a floor. */
int fx_z63_card_write_power_ok(void)
{
    PowerReading p;
    power_status_read(&p);
    return p.source != PORT_POWER_BATTERY || !p.exhausted;
}
