#include "z63_debug_bridge.h"
#include "fenestra_memory.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint32_t reads, memory, modules, menus, time;
    uint8_t memory_pattern;
} Fake;

static uint32_t fake_time(void *context) {
    Fake *f = context;
    return ++f->time;
}
static uint32_t fake_registers(void *context, uint64_t values[10]) {
    (void)context;
    for (uint32_t i = 0; i < 10; ++i) values[i] = UINT64_C(0x1000) + i;
    return FX_Z63_DEBUG_OK;
}
static uint32_t fake_memory(void *context, uint64_t address, uint8_t *out, uint32_t bytes) {
    Fake *f = context;
    ++f->memory;
    for (uint32_t i = 0; i < bytes; ++i)
        out[i] = (uint8_t)(f->memory_pattern + (address & 0xffu) + i);
    return FX_Z63_DEBUG_OK;
}
static uint32_t fake_module_count(void *context) {
    (void)context;
    return 3u;
}
static uint32_t fake_module_get(void *context, uint32_t index, FxZ63DebugModule *out) {
    Fake *f = context;
    ++f->modules;
    if (index >= 3u) return FX_Z63_DEBUG_BOUNDS;
    memset(out, 0, sizeof(*out));
    out->name[0] = (char)('a' + index);
    out->digest[0] = (uint8_t)(0x40 + index);
    out->phase = index == 1u ? 1u : 2u;
    out->entered = index + 1u;
    out->ui_puts = index + 5u;
    out->bytes = 100u + index;
    return FX_Z63_DEBUG_OK;
}
static uint32_t fake_menu(void *context, FxZ63DebugMenu *out) {
    Fake *f = context;
    ++f->menus;
    out->installed = 1u;
    out->rows = 51u;
    out->catalog = 2u;
    out->page_identity = UINT64_C(0x0002000070000000);
    out->descriptor = UINT64_C(0xa1001234);
    return FX_Z63_DEBUG_OK;
}

static uint32_t r16(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}
static uint32_t r32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v) {
    for (uint32_t i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (i * 8u));
}
static void request(uint8_t raw[32], uint16_t op, uint32_t id, uint32_t arg0,
                    uint64_t address, uint32_t arg1) {
    memset(raw, 0, 32);
    memcpy(raw, "FDBG", 4);
    raw[4] = 1;
    raw[6] = (uint8_t)op;
    raw[7] = (uint8_t)(op >> 8);
    put32(raw + 8, id);
    put32(raw + 12, arg0);
    put32(raw + 16, (uint32_t)address);
    put32(raw + 20, (uint32_t)(address >> 32));
    put32(raw + 24, arg1);
}
static uint32_t send(FxZ63DebugState *state, const FxZ63DebugBackend *backend,
                     const uint8_t *req, uint32_t req_bytes, uint8_t *reply, uint32_t *bytes) {
    uint8_t copy[40];
    assert(req_bytes <= sizeof(copy));
    memcpy(copy, req, req_bytes);
    return fx_z63_debug_request(state, backend, copy, req_bytes, reply, 801u, bytes);
}
static uint32_t status_of(const uint8_t *reply) { return r32(reply + 12); }

int main(void) {
    FxZ63DebugState state;
    fx_z63_debug_init(&state);
    Fake fake = {0, 0, 0, 0, 0, 0x30};
    const FxZ63DebugBackend backend = {
        &fake, fake_time, fake_registers, fake_memory,
        fake_module_count, fake_module_get, fake_menu,
    };
    uint8_t req[40], reply[801];
    uint32_t bytes = 0;

    request(req, FX_Z63_DEBUG_STATUS, 1, 0, 0, 0);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(bytes == 32 + 56 && status_of(reply) == FX_Z63_DEBUG_OK);
    assert(memcmp(reply, "FDBR", 4) == 0 && r16(reply + 4) == 1 && r32(reply + 8) == 1);
    assert(r32(reply + 20) == 1u && r32(reply + 16) == 56u);
    assert(r32(reply + 32 + 4) == 1u && r32(reply + 32 + 8) == 0u);
    assert(r32(reply + 32 + 20) == 3u && r32(reply + 32 + 24) == 1u);

    request(req, FX_Z63_DEBUG_REGISTERS, 2, 0, 0, 0);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == 0 && r32(reply + 16) == 80u);
    assert(r32(reply + 32) == 0x1000 && r32(reply + 32 + 72) == 0x1009);

    request(req, FX_Z63_DEBUG_READ_MEMORY, 3, 0, UINT64_C(0xa00010002), 16);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == 0 && r32(reply + 16) == 16u && fake.memory == 1u);
    assert(reply[32] == (uint8_t)(0x30 + 2));
    request(req, FX_Z63_DEBUG_READ_MEMORY, 4, 0, UINT64_C(0x40160000), 16);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_DENIED && fake.memory == 1u);
    request(req, FX_Z63_DEBUG_READ_MEMORY, 5, 0, UINT64_C(0xa3fffff0), 32);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_DENIED && fake.memory == 1u);
    request(req, FX_Z63_DEBUG_READ_MEMORY, 6, 0, UINT64_C(0xa00000000), 513);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_ARGUMENT && fake.memory == 1u);

    request(req, FX_Z63_DEBUG_WRITE_MEMORY, 7, 0, UINT64_C(0xa00000000), 4);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_DENIED && r32(reply + 16) == 0u);
    assert(fake.memory == 1u);

    request(req, FX_Z63_DEBUG_MODULES, 8, 0, 0, 2);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == 0 && r32(reply + 16) == 8u + 128u);
    assert(r32(reply + 32) == 3u && r32(reply + 36) == 2u);
    assert(reply[40] == 'a' && reply[40 + 64] == 'b');
    assert(reply[40 + 48] == 2u && reply[40 + 64 + 48] == 1u);
    request(req, FX_Z63_DEBUG_MODULES, 9, 2, 0, 2);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(r32(reply + 36) == 1u && reply[40] == 'c');
    request(req, FX_Z63_DEBUG_MODULES, 10, 0, 0, 9);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_ARGUMENT);

    for (uint32_t i = 0; i < 20; ++i) {
        char text[8] = {'l', 'o', 'g', (char)('0' + i), 0};
        fx_z63_debug_log(&state, i & 3u, i, text);
    }
    assert(state.log_count == 16u && state.log_dropped == 4u);
    request(req, FX_Z63_DEBUG_LOGS, 11, 0, 0, 4);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == 0 && r32(reply + 44) == 4u);
    uint32_t after = r32(reply + 32);
    assert(after == 8u && r32(reply + 48) == 5u);
    assert(reply[64] == 'l' && reply[67] == '4');
    request(req, FX_Z63_DEBUG_LOGS, 12, 0, after, 8);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(r32(reply + 44) == 8u && r32(reply + 32) == 16u);

    request(req, FX_Z63_DEBUG_MENU, 13, 0, 0, 0);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == 0 && r32(reply + 16) == 32u);
    assert(r32(reply + 32) == 1u && r32(reply + 36) == 51u);
    assert(r32(reply + 40) == 2u && r32(reply + 48) == 0x70000000u);

    request(req, FX_Z63_DEBUG_TRIGGER, 14, FX_Z63_DEBUG_TRIGGER_SELFTEST, 0, 0);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_NOT_READY);
    state.attached = state.enabled = state.preimage_ok = 1u;
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == 0 && r32(reply + 32) == 1u);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_BUSY);
    assert(fx_z63_debug_ack_trigger(&state, 2u, 0u) == FX_Z63_DEBUG_STALE);
    assert(fx_z63_debug_ack_trigger(&state, 1u, 0u) == FX_Z63_DEBUG_OK);
    request(req, FX_Z63_DEBUG_STATUS, 15, 0, 0, 0);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(r32(reply + 32 + 40) == 1u && r32(reply + 32 + 44) == 0u);

    request(req, FX_Z63_DEBUG_STATUS, 16, 0, 0, 0);
    req[0] = 0;
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_INTEGRITY);
    request(req, FX_Z63_DEBUG_STATUS, 17, 0, 0, 0);
    assert(send(&state, &backend, req, 33, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_ARGUMENT);
    request(req, FX_Z63_DEBUG_STATUS, 18, 0, 0, 0);
    put32(req + 28, 1u);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_INTEGRITY);
    request(req, 99u, 19, 0, 0, 0);
    assert(send(&state, &backend, req, 32, reply, &bytes) == FX_Z63_DEBUG_OK);
    assert(status_of(reply) == FX_Z63_DEBUG_UNSUPPORTED);

    printf("Z63_DEBUG_PROTOCOL_OK\n");
    return 0;
}
