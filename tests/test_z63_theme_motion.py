"""Exercise camera.ui.theme on synthetic tables and a deterministic C2.01 clock."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'

HARNESS = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "ui_theme.h"

/* Keep the actual service, route checks, table swaps and clock conversion. */
#define fx_theme_alloc unused_alloc
#define fx_theme_free unused_free
#define fx_theme_stock_crc unused_crc
#include "ui_theme.c"
#undef fx_theme_alloc
#undef fx_theme_free
#undef fx_theme_stock_crc
#include "ui_theme_internal.h"

static uint64_t vars[5], ms = 9000;
static uint32_t stock[40000], branch = 0x14000000, faded = 0x14000000, type, gradient = 0x2000;
static unsigned clocks;
static uint32_t skew, allocated;
uint64_t fx_test_ticks(void) { ++clocks; return ms * 24000; }
void *fx_theme_alloc(uint32_t n) {
    allocated = n;
    uint8_t *p = malloc(n + skew);
    assert(p);
    return p + skew;
}
void fx_theme_free(void *p) { free((uint8_t *)p - skew); }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t n) {
    for (unsigned i = 0; i < 5; ++i) {
        if (at == tables[i].variable) return (void *)&vars[i];
        if (at == tables[i].stock) { assert(n <= sizeof stock); return (void *)stock; }
    }
    if (at == Z63_THEME_COLOUR_TYPE) return (void *)&type;
    if (at == Z63_THEME_GRADIENT_TYPE) return (void *)&gradient;
    if (at == Z63_THEME_FADED_SITE) return (void *)&faded;
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i)
        if (at == sites[i].at) return (void *)&branch;
    return (void *)(uintptr_t)at;
}
uint32_t fx_theme_stock_crc(uint32_t t) {
    const uint32_t bytes[] = {ICONS * fx_theme_camera.icon_bytes, COLOURS * 4, GRADIENTS * 4, FONTS * 12};
    return fx_th_crc_of((void *)stock, bytes[t]);
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t at, void *p, uint32_t n, uint32_t w) {
    (void)o; (void)at; (void)p; (void)n; (void)w; abort();
}
static FxServiceReply reply;
static FxResult send_op(uint32_t op, const void *data, uint32_t n) {
    FxServiceRequest q = {.bytes = n};
    if (n) memcpy(q.data, data, n);
    return fx_z63_ui_theme_service.call(NULL, op, &q, &reply);
}
#define SEND(op, msg) send_op(op, &(msg), sizeof(msg))
static PortThemeInfo query(void) {
    PortThemeInfo info;
    assert(send_op(PORT_THEME_QUERY, NULL, 0) == FX_OK && reply.bytes == sizeof info);
    memcpy(&info, reply.data, sizeof info);
    return info;
}
static PortThemeMotion begin(uint32_t key) {
    PortThemeBegin b = {.key = key};
    assert(SEND(PORT_THEME_BEGIN, b) == FX_OK);
    PortThemeColours c = {.transaction = reply.value[0], .count = 3,
        .colour = {{39, 0xff008040}, {560, 0xffffffff}, {PORT_THEME_GRADIENT + 4, 0x12345678}}};
    assert(send_op(PORT_THEME_COLOURS, &c, 40) == FX_OK);
    return (PortThemeMotion){.transaction = c.transaction, .count = 2,
        .item = {{39, 0x00ff0000, 200, 0}, {560, 0, 200, 3}}};
}
static FxResult end(uint32_t op, PortThemeMotion m) {
    PortThemeEnd e = {m.transaction};
    return SEND(op, e);
}
static uint32_t *palette(void) { return (void *)(uintptr_t)vars[FX_THEME_COLOURS]; }
static void check_alignment(void) {
    for (skew = 0; skew <= 8; skew += 8) {
        PortThemeBegin b = {.key = 1, .data_bytes = PIXELS + 1};
        assert(SEND(PORT_THEME_BEGIN, b) == FX_OK);
        Look *l = fx_th_tx.look;
        assert(l->data - fx_th_tx.colour_set == 80);
        assert(!((uintptr_t)l->data % 16) && !((uintptr_t)l->work % 16));
        assert(l->work >= l->data + b.data_bytes && l->work + WORK <= (uint8_t *)l + allocated);
        assert(!((uintptr_t)l->font % 8) && !((uintptr_t)l->colour % 4));
        assert(!((uintptr_t)&l->motion % 8) && !((uintptr_t)l->target % 4) && !((uintptr_t)&l->start_ms % 8));
        PortThemeBackground bg = {.transaction = reply.value[0], .part = PORT_THEME_PICTURE_PIXELS, .bytes = PIXELS};
        assert(SEND(PORT_THEME_BACKGROUND, bg) == FX_OK && fx_th_tx.to == l->data);
        PortThemeEnd e = {bg.transaction};
        assert(SEND(PORT_THEME_ABORT, e) == FX_OK);
        assert(query().look == PORT_THEME_LOOK_STOCK); /* collect before changing the allocator offset */
    }
    skew = 0;
}
int main(void) {
    for (unsigned i = 0; i < 5; ++i) vars[i] = tables[i].stock;
    assert(PORT_THEME_MOTION == 13 && PORT_THEME_PART_MOTION == 32);
    assert(query().abi == 1 && query().parts == 63);
    check_alignment();
    fx_theme_tick(); assert(!clocks);
    PortThemeMotion m = begin(1);
    ++m.transaction; assert(SEND(PORT_THEME_MOTION, m) == FX_STALE); --m.transaction;
    assert(SEND(PORT_THEME_MOTION, m) == FX_OK);
    fx_theme_tick(); assert(!clocks && query().look == PORT_THEME_LOOK_STOCK);
    assert(end(PORT_THEME_COMMIT, m) == FX_OK);
    uint32_t *p = palette();
    assert(p[39] == 0x00ff0000 && p[560] == 0);
    ms += 50; fx_theme_tick(); assert(p[39] == 0x40bf2010 && p[560] == 0x28282828);
    m = begin(2); assert(SEND(PORT_THEME_MOTION, m) == FX_OK);
    assert(end(PORT_THEME_ABORT, m) == FX_OK && query().key == 1);
    ms += 50; fx_theme_tick(); assert(p[39] == 0x80804020 && p[560] == 0x80808080);
    m = begin(3); assert(SEND(PORT_THEME_MOTION, m) == FX_OK);
    faded = Z63_THEME_FADED_STOCK;
    assert(!(query().parts & (PORT_THEME_PART_COLOURS | PORT_THEME_PART_MOTION)));
    assert(end(PORT_THEME_COMMIT, m) == FX_CAPABILITY && palette() == p);
    m = begin(4); assert(SEND(PORT_THEME_MOTION, m) == FX_CAPABILITY);
    faded = branch;
    ms += 100; fx_theme_tick(); assert(p[39] == 0xff008040 && p[560] == 0xffffffff);
    ms += 150; fx_theme_tick(); assert(p[560] == 0x28282828);
    ms += 50; fx_theme_tick(); assert(p[560] == 0 && p[39] == 0xff008040);
    assert(((uint32_t *)(uintptr_t)vars[FX_THEME_GRADIENTS])[4] == 0x12345678);

#define REJECT(change) do { m = begin(5); change; assert(SEND(PORT_THEME_MOTION, m) == FX_ARGUMENT); \
    assert(end(PORT_THEME_COMMIT, m) == FX_STALE && palette() == p); } while (0)
    REJECT(m.count = 0); REJECT(m.count = 9); REJECT(m.reserved = 1);
    REJECT(m.item[1].slot = 39); REJECT(m.item[0].slot = 4);
    REJECT(m.item[0].slot = PORT_THEME_GRADIENT + 4); REJECT(m.item[0].slot = 561);
    REJECT(m.item[1].duration = 15); REJECT(m.item[0].duration = 3001); REJECT(m.item[0].flags = 4);
    REJECT(assert(SEND(PORT_THEME_MOTION, m) == FX_OK));
    m = begin(6); assert(send_op(PORT_THEME_MOTION, &m, 48) == FX_ARGUMENT);
    assert(end(PORT_THEME_COMMIT, m) == FX_STALE);
    m = begin(7); assert(SEND(PORT_THEME_MOTION, m) == FX_OK);
    type = 1; assert(end(PORT_THEME_COMMIT, m) == FX_STATE && palette() == p); type = 0;
    ms += 100; fx_theme_tick(); assert(p[560] == 0x80808080);

    m = begin(8); assert(end(PORT_THEME_COMMIT, m) == FX_OK); /* old client */
    clocks = 0; ms += 100; fx_theme_tick(); assert(!clocks && palette()[39] == 0xff008040);
    m = begin(9); m.item[0].duration = 16; m.item[1].duration = 3000; m.item[1].flags = 1;
    assert(SEND(PORT_THEME_MOTION, m) == FX_OK && end(PORT_THEME_COMMIT, m) == FX_OK);
    ms += 1500; fx_theme_tick(); assert(palette()[39] == 0xff008040 && palette()[560] == 0x80808080);
    ms += 1500; fx_theme_tick(); assert(palette()[560] == 0xffffffff);
    clocks = 0; fx_theme_tick(); assert(!clocks);
    for (int stop = 0; stop < 2; ++stop) {
        m = begin(10); assert(SEND(PORT_THEME_MOTION, m) == FX_OK && end(PORT_THEME_COMMIT, m) == FX_OK);
        if (stop) fx_z63_ui_theme_service.stop();
        else assert(send_op(PORT_THEME_REVERT, NULL, 0) == FX_OK);
        clocks = 0; ms += 100; fx_theme_tick(); assert(!clocks);
        for (unsigned i = 0; i < 5; ++i) assert(vars[i] == tables[i].stock);
        assert(query().look == PORT_THEME_LOOK_STOCK && !stock[39] && !stock[560]);
    }
    for (unsigned table = FX_THEME_COLOURS; table <= FX_THEME_GRADIENTS; ++table) {
        m = begin(11); assert(SEND(PORT_THEME_MOTION, m) == FX_OK && end(PORT_THEME_COMMIT, m) == FX_OK);
        uint32_t other[561] = {0};
        vars[table] = (uintptr_t)other;
        ms += 100; fx_theme_tick(); assert(!other[39] && !other[560]);
        m = begin(12); assert(SEND(PORT_THEME_MOTION, m) == FX_OK && end(PORT_THEME_COMMIT, m) == FX_STATE);
        assert(send_op(PORT_THEME_REVERT, NULL, 0) == FX_OK && vars[table] == (uintptr_t)other);
        vars[table] = tables[table].stock;
        for (unsigned i = 0; i < 5; ++i) assert(vars[i] == tables[i].stock);
    }
    for (int i = 0; i < 16; ++i) fx_theme_before_icon();
    assert(!query().key);
}
'''


class ThemeMotionTests(unittest.TestCase):
    def test_transaction_clock_and_rollback(self):
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang required')
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / 'motion.c'
            source.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / 'motion.exe'
            subprocess.run([cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-I', ROOT / 'include', '-I', MS, '-I', MS / 'port_abi', '-I', MS / 'core',
                            source, ROOT / 'src/memory.c', MS / 'core/ui_theme.c',
                            MS / 'core/ui_theme_assets.c', '-o', exe], check=True)
            subprocess.run([exe], check=True, timeout=10)


if __name__ == '__main__':
    unittest.main()
