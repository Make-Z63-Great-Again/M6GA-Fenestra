"""Host and AArch64 PIE build verification for audio_capture_filter and burst_c40."""
from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
PLUGIN_ABI = Path(os.path.join(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')), 'recfx', 'include', 'port_audio_capture_filter.h'))

CLANG_FALLBACK = Path(os.environ.get('FENESTRA_LLVM_BIN', '')) / 'clang.exe'
NM_FALLBACK = Path(os.environ.get('FENESTRA_LLVM_BIN', '')) / 'llvm-nm.exe'

MS_INCLUDES = [
    ROOT / 'include',
    ROOT / 'src',
    ROOT / 'src/platform/z63_c201',
    MS,
    MS / 'port_abi',
    MS / 'core',
]

HARNESS = r'''
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "audio_capture_filter_addrs.h"
#include "port_audio_capture_filter.h"
#include "burst_c40_addrs.h"
#include "port_burst_c40.h"

extern const FxZ63ModuleService fx_z63_audio_capture_filter_service;
extern void fx_z63_audio_filter_block(uint64_t message);
extern void fx_z63_audio_filter_set_enabled(int enabled);

static int g_master_on = 1;
int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }

/* --- burst_c40 mocks --- */
#define C40_SLOTS 11u
static const struct { uint64_t va; uint32_t stock, target; } k_slots[C40_SLOTS] = {
    {Z63_C40_PRE_COUNTS + 0u, 18u, 12u},
    {Z63_C40_PRE_COUNTS + 4u, 30u, 20u},
    {Z63_C40_PRE_COUNTS + 8u, 60u, 40u},
    {Z63_C40_SHOTS_COUNTS + 0u, 18u, 12u},
    {Z63_C40_SHOTS_COUNTS + 4u, 30u, 20u},
    {Z63_C40_SHOTS_COUNTS + 8u, 60u, 40u},
    {Z63_C40_OTHER_COUNTS + 0u, 18u, 12u},
    {Z63_C40_OTHER_COUNTS + 4u, 30u, 20u},
    {Z63_C40_OTHER_COUNTS + 8u, 60u, 40u},
    {Z63_C40_POST_W8_SITE, Z63_C40_POST_W8_STOCK, Z63_C40_POST_W8_TARGET},
    {Z63_C40_POST_W9_SITE, Z63_C40_POST_W9_STOCK, Z63_C40_POST_W9_TARGET},
};
enum { HALF, FULL, RELEASE, BURST, QUEUED, PEND_LOW, PEND_HIGH, FLAGS };
static const uint64_t k_flags[FLAGS] = {
    Z63_C40_HALF_CONTACT, Z63_C40_FULL_CONTACT, Z63_C40_RELEASE_STATE,
    Z63_C40_BURST_STATE, Z63_C40_BURST_QUEUED,
    Z63_C40_PENDING_LOW, Z63_C40_PENDING_HIGH,
};

static uint32_t c40_mem[C40_SLOTS], c40_flags[FLAGS], c40_reads, c40_writes;
static uint32_t fail_target_mask, fail_stock_mask, silent_mask, locked_mask;
static uint32_t g_c40_frame;
static uint32_t stock_calls, stock_result;
static uint64_t stock_args[8];

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == Z63_C40_FRAME_COUNTER) return (const volatile uint8_t *)&g_c40_frame;
    /* Any host heap/stack pointer passed by audio_capture_filter_block */
    return (const volatile uint8_t *)(uintptr_t)at;
}

uint64_t fx_z63_burst_stock_skip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    const uint64_t in[8] = {a0, a1, a2, a3, a4, a5, a6, a7};
    memcpy(stock_args, in, sizeof(in));
    ++stock_calls;
    return stock_result;
}

uint32_t fx_test_z63_c40_read32(void *ctx, uint64_t va) {
    (void)ctx;
    ++c40_reads;
    for (uint32_t i = 0u; i < C40_SLOTS; ++i)
        if (k_slots[i].va == va) return c40_mem[i];
    for (uint32_t i = 0u; i < FLAGS; ++i)
        if (k_flags[i] == va) return c40_flags[i];
    assert(!"read outside known burst_c40 words");
    return 0u;
}

int32_t fx_test_z63_c40_patch32(void *ctx, uint64_t va, uint32_t value) {
    (void)ctx;
    ++c40_writes;
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        if (k_slots[i].va != va) continue;
        assert(value == k_slots[i].stock || value == k_slots[i].target);
        if ((value == k_slots[i].target ? fail_target_mask : fail_stock_mask) & (1u << i)) return -1;
        if (value == k_slots[i].target && (silent_mask & (1u << i))) return 0;
        c40_mem[i] = value;
        return 0;
    }
    assert(!"write outside known burst_c40 words");
    return -1;
}

int fx_test_z63_c40_writable(void *ctx, uint64_t va, uint32_t len) {
    (void)ctx;
    assert(len == 4u);
    for (uint32_t i = 0u; i < C40_SLOTS; ++i)
        if (k_slots[i].va == va) return !(locked_mask & (1u << i));
    return 0;
}

static const FxBurstC40Io k_io = {
    .read32 = fx_test_z63_c40_read32,
    .patch32 = fx_test_z63_c40_patch32,
    .writable = fx_test_z63_c40_writable,
};

/* --- audio_capture_filter tests --- */
static const int32_t k_cascade[5][5] = {
    {1072055197, -2144110394, 1072055197, -2144105104, 1070373860},
    {1072578741, -2145142226, 1072578741, -2145142226, 1071415658},
    {1073165085, -2146210610, 1073165085, -2146210610, 1072588346},
    {1072065380, -2143686310, 1072065380, -2143686310, 1070388937},
    {1065785425, -2082141309, 1065785425, -2082141309, 1057829025},
};

typedef struct { uint32_t index, pad; uint64_t block; uint32_t bytes, tail; } Payload;
static int32_t g_pcm[480];
static uint32_t g_block_bytes = 1920u;
static FxPlatformOwner g_owner = {.owner = 7u, .generation = 3u, .capabilities = FX_SDK_BINDING};
static FxServiceRequest g_req;
static FxServiceReply g_rep;

static void run_block(void) {
    Payload payload = {.block = (uint64_t)(uintptr_t)g_pcm, .bytes = g_block_bytes};
    uint64_t message[8] = {0};
    message[5] = (uint64_t)(uintptr_t)&payload;
    fx_z63_audio_filter_block((uint64_t)(uintptr_t)message);
}

static FxResult af_call(uint32_t cmd, const void *data, uint32_t bytes) {
    memset(&g_req, 0, sizeof(g_req));
    memset(&g_rep, 0, sizeof(g_rep));
    g_req.arg[2] = cmd;
    g_req.bytes = bytes;
    if (bytes) memcpy(g_req.data, data, bytes);
    return fx_z63_audio_capture_filter_service.shared(FX_RESOURCE_CALL, &g_owner, 9u, &g_req, &g_rep);
}

static AudioFilterStatus af_status(void) {
    AudioFilterStatus s;
    assert(af_call(AUDIO_FILTER_STATUS, 0, 0u) == FX_OK && g_rep.bytes == sizeof(s));
    memcpy(&s, g_rep.data, sizeof(s));
    return s;
}

static AudioFilterSet af_preset(uint32_t stages) {
    AudioFilterSet set;
    memset(&set, 0, sizeof(set));
    set.revision = af_status().revision;
    set.active = 1u;
    set.stages = stages;
    memcpy(set.coefficients, k_cascade, sizeof(k_cascade));
    return set;
}

static double af_gain(double hz, double level) {
    AudioFilterSet set = af_preset(5u);
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_OK);
    double peak = 0.0;
    for (uint32_t b = 0u, n = 0u; b < 2000u; ++b) {
        for (uint32_t i = 0u; i < 240u; ++i, ++n)
            g_pcm[2u * i] = g_pcm[2u * i + 1u] = (int32_t)(level * sin(2.0 * 3.141592653589793 * hz * n / 48000.0));
        run_block();
        for (uint32_t i = 0u; b > 1600u && i < 240u; ++i) {
            assert(g_pcm[2u * i] == g_pcm[2u * i + 1u]);
            if (fabs((double)g_pcm[2u * i]) > peak) peak = fabs((double)g_pcm[2u * i]);
        }
    }
    return peak / level;
}

static void test_audio_filter(void) {
    _Static_assert(sizeof(AudioFilterSet) == 136u, "AudioFilterSet ABI");
    _Static_assert(sizeof(AudioFilterStatus) == 24u, "AudioFilterStatus ABI");
    _Static_assert(offsetof(AudioFilterSet, coefficients) == 16u, "coefficients offset");
    _Static_assert(offsetof(AudioFilterStatus, refused) == 20u, "refused offset");

    int32_t before[480];
    for (uint32_t i = 0u; i < 480u; ++i) g_pcm[i] = (int32_t)i * 1000003;
    memcpy(before, g_pcm, sizeof(g_pcm));
    run_block();
    assert(!memcmp(before, g_pcm, sizeof(g_pcm)));

    FxPlatformOwner bad_own = {.owner = 7u, .generation = 3u, .capabilities = 0u};
    assert(fx_z63_audio_capture_filter_service.shared(FX_RESOURCE_ATTACH, &bad_own, 9u, 0, 0) == FX_CAPABILITY);
    assert(fx_z63_audio_capture_filter_service.shared(FX_RESOURCE_ATTACH, &g_owner, 9u, 0, 0) == FX_OK);
    assert(fx_z63_audio_capture_filter_service.shared(FX_RESOURCE_ATTACH, &g_owner, 10u, 0, 0) == FX_BUSY);
    assert(fx_z63_audio_capture_filter_service.shared(FX_RESOURCE_CALL, &g_owner, 10u, &g_req, &g_rep) == FX_STALE);

    /* Refusals */
    AudioFilterSet set = af_preset(5u);
    set.revision++;
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_STALE);
    set = af_preset(5u);
    set.coefficients[2][4] = 1 << 30;
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    set = af_preset(5u);
    set.coefficients[0][3] = INT32_MIN;
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    set = af_preset(7u);
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    set = af_preset(5u);
    set.reserved = 1u;
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_ARGUMENT);
    assert(af_call(AUDIO_FILTER_SET, &set, 8u) == FX_ARGUMENT);
    assert(!af_status().active);

    /* Notch attenuation and voice band passband */
    const double k24 = 8388607.0 * 256.0;
    const double notches[] = {28.812, 80.635, 155.55, 1648.4};
    for (uint32_t i = 0u; i < 4u; ++i) {
        const double g = af_gain(notches[i], k24 / 8.0);
        assert(g < 0.05);
    }
    const double g1k = af_gain(1000.0, k24 / 8.0);
    const double g5k = af_gain(5000.0, k24 / 8.0);
    assert(g1k > 0.97 && g1k < 1.03 && g5k > 0.97 && g5k < 1.03);

    /* Full scale clamps without wrap */
    set = af_preset(5u);
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_OK);
    for (uint32_t b = 0u, n = 0u; b < 400u; ++b) {
        int32_t in[240];
        for (uint32_t i = 0u; i < 240u; ++i, ++n) {
            in[i] = ((n / 24u) & 1u) ? INT32_MIN : INT32_MAX;
            g_pcm[2u * i] = g_pcm[2u * i + 1u] = in[i];
        }
        run_block();
        for (uint32_t i = 0u; b > 200u && i < 240u; ++i) {
            const uint32_t phase = (n - 240u + i) % 24u;
            if (phase > 1u && phase < 22u) assert((g_pcm[2u * i] < 0) == (in[i] < 0));
        }
    }

    /* Silence decays without DC residue */
    for (uint32_t b = 0u; b < 4000u; ++b) {
        memset(g_pcm, 0, sizeof(g_pcm));
        run_block();
    }
    int32_t worst = 0;
    for (uint32_t i = 0u; i < 480u; ++i) {
        int32_t v = g_pcm[i] < 0 ? -g_pcm[i] : g_pcm[i];
        if (v > worst) worst = v;
    }
    assert(worst < 4096);

    /* Odd / oversized block sizes refused */
    memcpy(g_pcm, before, sizeof(g_pcm));
    const uint32_t ref0 = af_status().refused;
    g_block_bytes = 1924u; run_block();
    g_block_bytes = 12u;   run_block();
    g_block_bytes = 1920u;
    assert(af_status().refused == ref0 + 2u);

    /* Master switch and feature gate disable writable + bypass */
    g_master_on = 0;
    assert(!af_status().writable);
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_INTERRUPTED);
    g_master_on = 1;
    fx_z63_audio_filter_set_enabled(0);
    assert(!af_status().writable);
    run_block();
    assert(!memcmp(before, g_pcm, sizeof(g_pcm)));
    fx_z63_audio_filter_set_enabled(1);
    assert(af_status().writable);

    assert(af_call(AUDIO_FILTER_CLEAR, 0, 0u) == FX_OK);
    run_block();
    assert(!memcmp(before, g_pcm, sizeof(g_pcm)));

    set = af_preset(5u);
    assert(af_call(AUDIO_FILTER_SET, &set, sizeof(set)) == FX_OK);
    assert(fx_z63_audio_capture_filter_service.shared(FX_RESOURCE_DETACH, &g_owner, 9u, 0, 0) == FX_OK);
    run_block();
    assert(!memcmp(before, g_pcm, sizeof(g_pcm)));
    puts("PASS audio_capture_filter");
}

/* --- burst_c40 tests --- */
static int c40_all(int target) {
    for (uint32_t i = 0u; i < C40_SLOTS; ++i)
        if (c40_mem[i] != (target ? k_slots[i].target : k_slots[i].stock)) return 0;
    return 1;
}
static uint32_t c40_state(void) { FxZ63BurstC40Status s; fx_z63_burst_c40_status(&s); return s.state; }
static void c40_reset(void) {
    fail_target_mask = fail_stock_mask = silent_mask = locked_mask = 0u;
    g_master_on = 1;
    fx_z63_burst_c40_request(0);
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) c40_mem[i] = k_slots[i].stock;
    memset(c40_flags, 0, sizeof(c40_flags));
    assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_OFF && c40_all(0));
    c40_reads = c40_writes = 0u;
}
static uint64_t c40_skip(uint64_t idx, uint64_t mode) {
    return fx_z63_burst_c40_skip(idx, mode, 12, 13, 14, 15, 16, 17);
}
static void c40_ticks(uint32_t n, int enabled) {
    while (n--) fx_z63_burst_c40_tick(enabled);
}

static void test_burst_c40(void) {
    /* Foreign word refusal */
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        c40_reset();
        c40_mem[i] ^= 0x80u;
        const uint32_t odd = c40_mem[i];
        fx_z63_burst_c40_request(1);
        for (uint32_t n = 0u; n < 3u; ++n)
            assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_FOREIGN);
        assert(c40_writes == 0u && c40_mem[i] == odd);
        c40_mem[i] = k_slots[i].target;
        fx_z63_burst_c40_request(0);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_OFF);
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_FOREIGN && c40_writes == 0u);
    }
    /* Not writable refusal */
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        c40_reset();
        locked_mask = 1u << i;
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_NOT_WRITABLE && !c40_writes && c40_all(0));
    }
    /* Write failed / silent write rolls back all */
    for (uint32_t i = 0u; i < 2u * C40_SLOTS; ++i) {
        c40_reset();
        if (i < C40_SLOTS) fail_target_mask = 1u << i; else silent_mask = 1u << (i - C40_SLOTS);
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_WRITE_FAILED && c40_all(0));
        stock_calls = 0u;
        (void)c40_skip(2, 5);
        assert(stock_calls == 1u);
    }
    /* Restore failed stays stranded until retry succeeds */
    for (uint32_t i = 0u; i < C40_SLOTS; ++i) {
        c40_reset();
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_ACTIVE && c40_all(1));
        fail_stock_mask = 1u << i;
        fx_z63_burst_c40_request(0);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_RESTORE_FAILED);
        stock_calls = 0u;
        (void)c40_skip(2, 5);
        assert(stock_calls == 1u);
        fx_z63_burst_c40_request(1);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_RESTORE_FAILED && !c40_all(1));
        fail_stock_mask = 0u;
        fx_z63_burst_c40_request(0);
        assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_OFF && c40_all(0));
    }
    /* Master off restores stock once idle */
    c40_reset();
    fx_z63_burst_c40_request(1);
    assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_ACTIVE && c40_all(1));
    g_master_on = 0;
    assert(fx_z63_burst_c40_sync(&k_io, 0) == FX_Z63_C40_WAIT_IDLE && c40_all(1));
    assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_OFF && c40_all(0));

    /* Skip patterns */
    c40_reset();
    for (uint64_t mode = 0u; mode < 8u; ++mode) {
        stock_calls = 0u; stock_result = (uint32_t)mode;
        assert(c40_skip(2, mode) == mode && stock_calls == 1u);
        for (uint64_t k = 2u; k < 8u; ++k) assert(stock_args[k] == 10u + k);
    }
    fx_z63_burst_c40_request(1);
    assert(fx_z63_burst_c40_sync(&k_io, 1) == FX_Z63_C40_ACTIVE);
    stock_calls = 0u;
    for (uint64_t mode = 0u; mode < 8u; ++mode)
        if (mode != 5u) (void)c40_skip(2, mode);
    assert(stock_calls == 7u);
    (void)c40_skip(3, 5);
    assert(stock_calls == 8u);
    uint32_t kept = 0u, last = 0u;
    for (uint32_t f = 1u; f <= 1200u; ++f) {
        g_c40_frame = f;
        const uint64_t drop = c40_skip(2, 5);
        assert(c40_skip(2, 5) == drop);
        if (drop) continue;
        assert(!last || f - last == 3u);
        last = f; ++kept;
    }
    FxZ63BurstC40Status st;
    fx_z63_burst_c40_status(&st);
    assert(kept == 400u && st.kept == 400u && st.last_gap == 3u && st.last_base_index == 2u && st.stock == 1u);
    kept = last = 0u;
    for (uint32_t f = 1u; f <= 1200u; ++f) {
        g_c40_frame = f;
        if (c40_skip(4, 5)) continue;
        assert(!last || f - last == 1u || f - last == 2u);
        last = f; ++kept;
    }
    assert(kept == 800u && stock_calls == 8u);

    /* Tick default off touches nothing */
    c40_reset();
    c40_ticks(20u, 0);
    assert(!c40_reads && !c40_writes && c40_state() == FX_Z63_C40_OFF);

    /* Each release flag blocks both directions + requires 6 quiet ticks */
    static const uint32_t bits[FLAGS] = {1u, 1u, 1u, 3u, 2u, 0x100u, 1u};
    for (uint32_t i = 0u; i < FLAGS; ++i) {
        c40_reset();
        c40_flags[i] = bits[i];
        c40_ticks(10u, 1);
        assert(c40_state() == FX_Z63_C40_WAIT_IDLE && c40_all(0) && !c40_writes);
        c40_flags[i] = 0u;
        c40_ticks(5u, 1);
        assert(c40_all(0));
        c40_ticks(1u, 1);
        assert(c40_state() == FX_Z63_C40_ACTIVE && c40_all(1));
        c40_flags[i] = bits[i];
        c40_ticks(10u, 0);
        assert(c40_state() == FX_Z63_C40_WAIT_IDLE && c40_all(1));
        c40_flags[i] = 0u;
        c40_ticks(5u, 0);
        assert(c40_all(1));
        c40_ticks(1u, 0);
        assert(c40_state() == FX_Z63_C40_OFF && c40_all(0));
    }
    c40_reset();
    c40_flags[PEND_LOW] = 0xffu;
    c40_flags[PEND_HIGH] = 0xffffff00u;
    assert(fx_z63_burst_c40_idle(&k_io));

    /* Shutdown restores even mid-burst */
    c40_reset();
    c40_ticks(10u, 1);
    assert(c40_all(1));
    c40_flags[BURST] = 3u;
    fx_z63_burst_c40_shutdown();
    assert(c40_all(0) && c40_state() == FX_Z63_C40_OFF);
    c40_reset();
    fx_z63_burst_c40_shutdown();
    assert(!c40_writes && c40_all(0));
    puts("PASS burst_c40");
}

int main(void) {
    test_audio_filter();
    test_burst_c40();
    return 0;
}
'''


def _tool(name: str, fallback: Path) -> str | None:
    found = shutil.which(name)
    if found:
        return found
    return str(fallback) if fallback.exists() else None


class AudioFilterAndBurstC40Tests(unittest.TestCase):
    def test_r_arch_11_and_pie_jump_rules(self) -> None:
        raw_addr = re.compile(r'\b0x(?:4[0-9a-fA-F]{7}|a0[0-9a-fA-F]{7})\b')
        for rel in (
            'audio_capture_filter.c',
            'audio_capture_filter_gates.S',
            'burst_c40_svc.c',
            'burst_c40_gates.S',
        ):
            text = (MS / rel).read_text(encoding='utf-8')
            hits = raw_addr.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {rel}: {hits}')
        for rel in ('audio_capture_filter_gates.S', 'burst_c40_gates.S'):
            text = (MS / rel).read_text(encoding='utf-8')
            self.assertIn('.quad', text, f'{rel} must use 64-bit literal PIE_JUMP')

    def test_plugin_abi_header_alignment(self) -> None:
        if not PLUGIN_ABI.exists():
            self.skipTest('recfx plugin ABI header not present')
        local_text = (MS / 'port_abi/port_audio_capture_filter.h').read_text(encoding='utf-8')
        for needle in (
            'AUDIO_FILTER_NAME "camera.audio.capture_filter"',
            'AUDIO_FILTER_VERSION 1u',
            'AUDIO_FILTER_MAX_STAGES 6u',
            'sizeof(AudioFilterSet) == 136u',
            'sizeof(AudioFilterStatus) == 24u',
            'AUDIO_FILTER_STATUS = 0u',
            'AUDIO_FILTER_SET = 1u',
            'AUDIO_FILTER_CLEAR = 2u',
        ):
            self.assertIn(needle, local_text)

    def test_aarch64_pie_freestanding_compile_and_symbols(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        nm = _tool('llvm-nm', NM_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            objs = []
            for rel, is_c in (
                ('audio_capture_filter.c', True),
                ('audio_capture_filter_gates.S', False),
                ('burst_c40_svc.c', True),
                ('burst_c40_gates.S', False),
            ):
                out = Path(tmp) / f'{Path(rel).name}.o'
                flags = [
                    '-target', 'aarch64-none-elf',
                    '-fPIE', '-ffreestanding', '-DFX_FREESTANDING=1',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                ]
                if is_c:
                    flags += ['-std=c11', '-fvisibility=hidden', '-fno-builtin',
                              '-mgeneral-regs-only', '-Wconversion', '-Wshadow']
                cmd = [cc, *flags, *(f'-I{p}' for p in MS_INCLUDES), '-c', str(MS / rel), '-o', str(out)]
                res = subprocess.run(cmd, capture_output=True, text=True)
                self.assertEqual(res.returncode, 0, f'{rel} failed:\n{res.stderr}')
                objs.append(out)
            if nm:
                syms = subprocess.run([nm, '--defined-only', *(str(o) for o in objs)],
                                      capture_output=True, text=True, check=True).stdout
                for sym in (
                    'fx_z63_audio_capture_filter_service',
                    'fx_z63_audio_filter_block',
                    'fx_z63_audio_filter_set_enabled',
                    'fx_z63_audio_capture_gate',
                    'fx_z63_burst_c40_tick',
                    'fx_z63_burst_c40_shutdown',
                    'fx_z63_burst_c40_skip',
                    'fx_z63_burst_c40_sync',
                    'fx_z63_burst_c40_idle',
                    'fx_z63_burst_c40_status',
                    'fx_z63_burst_c40_request',
                    'fx_z63_burst_c40_skip_gate',
                    'fx_z63_burst_stock_skip',
                ):
                    self.assertIn(f' {sym}', syms, f'missing exported symbol {sym}')

    def test_host_dsp_abi_and_burst_c40_policy(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                *(f'-I{p}' for p in MS_INCLUDES),
                str(src),
                str(ROOT / 'src/memory.c'),
                str(MS / 'audio_capture_filter.c'),
                str(MS / 'burst_c40_svc.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'host compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'host test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS audio_capture_filter', run.stdout)
            self.assertIn('PASS burst_c40', run.stdout)


if __name__ == '__main__':
    unittest.main()
