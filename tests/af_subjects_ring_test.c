/* Host regression test for camera.af.subjects ring indexing and frame lookup. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "af_subjects.h"
#include "ms_addrs.h"

static uint8_t ring[8u + 6u * 0x1a0u];
static uint8_t table[0x850u];
static uint64_t table_ptr = (uint64_t)(uintptr_t)table;
static uint8_t luma[240 * 320];

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, sizeof v); }
static void put16(uint8_t *p, uint16_t v) { memcpy(p, &v, sizeof v); }

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at >= Z63_AF_RING_ADDR && at + bytes <= Z63_AF_RING_ADDR + sizeof ring)
        return ring + (at - Z63_AF_RING_ADDR);
    if (at == Z63_AF_TABLE_ADDR) return (const uint8_t *)&table_ptr;
    if (at >= (uint64_t)(uintptr_t)table && at + bytes <= (uint64_t)(uintptr_t)table + sizeof table)
        return table + (at - (uint64_t)(uintptr_t)table);
    if (at >= Z63_AF_REQUEST_ADDR + 0x180u && at < Z63_AF_REQUEST_ADDR + 0x200u) {
        static uint8_t req[0x200u];
        return req + (at - Z63_AF_REQUEST_ADDR);
    }
    if (at == Z63_AF_READY_ADDR) { static uint8_t ready = 1u; return &ready; }
    if (at == 0xa04b862f4ull) { static uint8_t cur[8]; return cur; }
    if (at >= Z63_AF_REGIONS_ADDR && at < Z63_AF_REGIONS_ADDR + (16 + 1u) * 16u) {
        static uint8_t regions[(16 + 1u) * 16u];
        put32(regions + 8u, 1u);                        /* i=0 region type at +8 */
        uint64_t end = 0x900000000ull;
        memcpy(regions + 16u, &end, sizeof end);         /* i=0 region end address at +16 */
        return regions + (at - Z63_AF_REGIONS_ADDR);
    }
    if (at >= Z63_AF_CPU_VIEW && at < Z63_AF_CPU_VIEW + sizeof luma) return luma + (at - Z63_AF_CPU_VIEW);
    return 0;
}
uint64_t fx_test_ticks(void) { return 1000000u; }
void fw_flush(uint64_t at, uint64_t bytes) { (void)at; (void)bytes; }
FxResult fx_platform_module_range(FxPlatformOwner *owner, uint64_t at, uint32_t bytes, uint32_t write) {
    (void)owner; (void)at; (void)bytes; (void)write;
    return FX_OK;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *owner, uint64_t at, void *src, uint32_t bytes, uint32_t write) {
    (void)owner; (void)write;
    memcpy((void *)(uintptr_t)at, src, bytes);
    return FX_OK;
}
void *fx_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void *fx_memset(void *d, int c, size_t n) { return memset(d, c, n); }

static void write_slot(unsigned slot, uint32_t frame) {
    /* Stock ring: +0 count, +4 next cursor, +8 entry[0] (stride 0x1a0). Port's
     * entry(i) points 8 bytes into the ring header, so e+8 is entry[i]+0. */
    uint8_t *e = ring + 8u + slot * 0x1a0u;
    memset(e, 0, 0x1a0u);
    put32(e, frame);              /* entry[i]+0 (Port reads it at entry(i)+8) */
    uint8_t *d = e + 0xc8;        /* array C copied at entry[i]+0xc8 (Port IMAGE=0xd0 minus header 8) */
    put16(d + 0x28, 320);         /* pitch */
    put16(d + 0x36, 320);         /* width */
    put16(d + 0x38, 240);         /* height */
    uint64_t addr = Z63_AF_DSP_VIEW;
    memcpy(d + 0x50, &addr, sizeof addr);
    for (unsigned i = 0; i < sizeof luma; ++i) luma[i] = (uint8_t)((i + frame) & 0xffu);
}

int main(void) {
    /* Simulate 14 stock writes (0x40fdde60): cursor advances mod 6 after each write. */
    unsigned cursor = 0, count = 0;
    for (unsigned step = 0; step < 14; ++step) {
        const uint32_t frame = 100u + step;
        write_slot(cursor, frame);
        cursor = (cursor + 1u) % 6u;
        count = count < 6u ? count + 1u : 6u;
        put32(ring, count);
        put32(ring + 4, cursor);

        SubjectsLook l;
        memset(&l, 0, sizeof l);
        assert(fx_subjects_state(&l) == 1);
        assert(l.frame == frame && l.width == 320 && l.height == 240);

        FxSubjectsImage im;
        assert(fx_subjects_image(frame, &im) == 1);
        assert(im.frame == frame && im.pitch == 320);
        /* Previous frames in the ring are found walking backwards from newest. */
        for (uint32_t back = 1; back < count; ++back)
            assert(fx_subjects_image(frame - back, &im) == 1 && im.frame == frame - back);
        /* A frame that is no longer in the ring must not fall back to a random slot. */
        assert(fx_subjects_image(frame + 1000u, &im) == 0);

        /* Full service path: LOOK reports frame; AREA for that frame succeeds. */
        Subject sub_buf[2];
        FxServiceRequest q = {0};
        FxServiceReply a = {0};
        SubjectsBuffer sb = {(uint64_t)(uintptr_t)sub_buf, sizeof sub_buf, 0};
        q.bytes = sizeof sb;
        memcpy(q.data, &sb, sizeof sb);
        assert(fx_subjects_call(0, SUBJECTS_LOOK, &q, &a) == FX_OK);
        SubjectsLook got;
        memcpy(&got, a.data, sizeof got);
        assert(got.frame == frame);
        uint8_t out[16 * 16];
        SubjectsArea area = {(uint64_t)(uintptr_t)out, sizeof out, got.frame, 0, 0, 16, 16, 1, 0};
        q.bytes = sizeof area;
        memcpy(q.data, &area, sizeof area);
        assert(fx_subjects_call(0, SUBJECTS_AREA, &q, &a) == FX_OK);
    }
    printf("af_subjects ring tests passed\n");
    return 0;
}
