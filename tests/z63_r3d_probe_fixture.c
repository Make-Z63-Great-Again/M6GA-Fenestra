#include "../src/platform/z63_c201/r3d_ne.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const uintptr_t sites[26] = {
    0x40519a20u, 0x40519a28u, 0x40519a30u, 0x40519a38u, 0x40519a44u,
    0x403b3d0cu, 0x406ddc14u, 0x406ddc38u, 0x40e99364u, 0x40761cd0u,
    0x40761d14u, 0x407618ecu, 0x40761944u, 0x40762658u, 0x40762674u,
    0x40d1b764u, 0x40cf003cu, 0x40cf007cu, 0x40cf0080u, 0x40cf0084u,
    0x40cf0088u, 0x4035268cu, 0x403526a8u, 0x408bc518u, 0x40ceb32cu,
    0x408bc4b0u,
};

static uint32_t words[26] = {
    0xd2940c15u, 0xf2a88115u, 0xf2c00015u, 0xf2e00015u, 0x528000e1u,
    0x7100091fu, 0x7100181fu, 0x71001c1fu, 0xf9452c08u, 0x71001adfu,
    0xb876d908u, 0x71001d1fu, 0xb8687939u, 0x7100191fu, 0x3868692bu,
    0x350015c8u, 0x7100093fu, 0xd282b201u, 0xf2a856e1u, 0xf2c00001u,
    0xf2e00001u, 0x7100111fu, 0x3868692bu, 0x7100301fu, 0x54000220u,
    0x7100329fu,
};

static uint32_t cave[0x400u / 4u];
static uint32_t nraw_template[(0x56u + 3u) / 4u];
static uint32_t name_table[7u * 16u / 4u];
static unsigned patch_calls;
static unsigned fail_patch_call;
static unsigned patch_block_calls;
static unsigned fail_patch_block_call;

static int in_range(uintptr_t address, uintptr_t base, uintptr_t bytes)
{
    return address >= base && address < base + bytes;
}

uint32_t fx_test_z63_r3d_word(uintptr_t address)
{
    for (unsigned i = 0u; i < 26u; ++i)
        if (address == sites[i]) return words[i];
    if (address >= 0x416f0000u && address < 0x416f0000u + 0x400u)
        return cave[(address - 0x416f0000u) / 4u];
    if (in_range(address, 0x42b71590u, 0x56u))
        return nraw_template[(address - 0x42b71590u) / 4u];
    if (in_range(address, 0x4408a060u, 7u * 16u))
        return name_table[(address - 0x4408a060u) / 4u];
    return 0u;
}

int32_t fx_test_z63_r3d_patch32(uintptr_t address, uint32_t value)
{
    ++patch_calls;
    if (fail_patch_call != 0u && patch_calls == fail_patch_call)
        return -1;
    for (unsigned i = 0u; i < 26u; ++i) {
        if (address == sites[i]) {
            words[i] = value;
            return 0;
        }
    }
    return -1;
}

int32_t fx_test_z63_r3d_patch_block(uintptr_t address, const void *bytes, uint32_t len)
{
    const uint8_t *src = (const uint8_t *)bytes;
    ++patch_block_calls;
    if (!bytes || len == 0u || (len & 3u) != 0u || !in_range(address, 0x416f0000u, 0x400u) ||
        !in_range(address + len - 1u, 0x416f0000u, 0x400u))
        return -1;
    if (fail_patch_block_call != 0u && patch_block_calls == fail_patch_block_call) {
        for (uint32_t off = 0u; off < 4u && off < len; off += 4u)
            cave[(address - 0x416f0000u + off) / 4u] =
                (uint32_t)src[off] | ((uint32_t)src[off + 1u] << 8) |
                ((uint32_t)src[off + 2u] << 16) | ((uint32_t)src[off + 3u] << 24);
        return -1;
    }
    for (uint32_t off = 0u; off < len; off += 4u)
        cave[(address - 0x416f0000u + off) / 4u] =
            (uint32_t)src[off] | ((uint32_t)src[off + 1u] << 8) |
            ((uint32_t)src[off + 2u] << 16) | ((uint32_t)src[off + 3u] << 24);
    return 0;
}

int fx_test_z63_r3d_writable(uintptr_t address, uint32_t bytes)
{
    return bytes != 0u &&
           ((in_range(address, 0x416f0000u, 0x400u) &&
             in_range(address + bytes - 1u, 0x416f0000u, 0x400u)) ||
            (in_range(address, sites[0], 4u) || in_range(address, sites[1], 4u) ||
             in_range(address, sites[2], 4u) || in_range(address, sites[3], 4u) ||
             in_range(address, sites[4], 4u) || in_range(address, sites[5], 4u) ||
             in_range(address, sites[6], 4u) || in_range(address, sites[7], 4u) ||
             in_range(address, sites[8], 4u) || in_range(address, sites[9], 4u) ||
             in_range(address, sites[10], 4u) || in_range(address, sites[11], 4u) ||
             in_range(address, sites[12], 4u) || in_range(address, sites[13], 4u) ||
             in_range(address, sites[14], 4u) || in_range(address, sites[15], 4u) ||
             in_range(address, sites[16], 4u) || in_range(address, sites[17], 4u) ||
             in_range(address, sites[18], 4u) || in_range(address, sites[19], 4u) ||
             in_range(address, sites[20], 4u) || in_range(address, sites[21], 4u) ||
             in_range(address, sites[22], 4u) || in_range(address, sites[23], 4u) ||
             in_range(address, sites[24], 4u) || in_range(address, sites[25], 4u)));
}

int fx_z63_port_admits_modules(void) { return 1; }
int fx_z63_item51_record_busy(void) { return 0; }
struct FxZ63PortState;
struct FxZ63PortState *fx_z63_port_state(void) { return 0; }
int fx_z63_fenestra_gate_r3d_clear(struct FxZ63PortState *port)
{
    (void)port;
    return -1;
}
int fx_z63_fenestra_gate_r3d_restore(struct FxZ63PortState *port)
{
    (void)port;
    return -1;
}
uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    (void)key;
    if (!value) return 0u;
    *value = 6u;
    return 1u;
}
uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    (void)key;
    (void)value;
    return 1u;
}

int main(void)
{
    uint8_t *template_bytes = (uint8_t *)nraw_template;
    template_bytes[4] = 'N';
    template_bytes[5] = 'R';
    template_bytes[6] = 'A';
    template_bytes[7] = 'W';
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    words[7] ^= 1u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_FOREIGN);
    words[7] ^= 1u;
    cave[3] = 1u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_CAVE);
    cave[3] = 0u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);

    z63_mem_io_t io;
    assert(fx_z63_r3d_ne_io(&io) == 1);
    assert(fx_z63_r3d_ne_apply(&io, 1) == 0);
    assert(fx_z63_r3d_ne_detect(&io) == FX_Z63_R3D_ARMED);
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_ARMED);
    /* The two tag tests: movz w8, movk w8 for "NRAW", then for "NR3D". */
    {
        unsigned tags = 0u;
        for (unsigned i = 0x240u / 4u; i + 1u < 0x280u / 4u; ++i) {
            if ((cave[i] & 0xffe0001fu) != 0x52800008u || (cave[i + 1u] & 0xffe0001fu) != 0x72a00008u) continue;
            const uint32_t tag = ((cave[i] >> 5) & 0xffffu) | (((cave[i + 1u] >> 5) & 0xffffu) << 16);
            assert(tag == (tags++ ? 0x4e523344u : 0x4e524157u));
        }
        assert(tags == 2u);
    }
    assert(fx_z63_r3d_ne_apply(&io, 0) == 0);
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);

    cave[3] = 1u;
    assert(fx_z63_r3d_ne_apply(&io, 1) != 0);
    assert(fx_z63_r3d_ne_apply(&io, 0) != 0);
    cave[3] = 0u;

    patch_calls = 0u;
    fail_patch_call = 5u;
    assert(fx_z63_r3d_ne_apply(&io, 1) != 0);
    fail_patch_call = 0u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    for (unsigned i = 0u; i < 26u; ++i)
        assert(words[i] != 0u);

    /* A block backend may leave a prefix behind. The install path clears it. */
    patch_block_calls = 0u;
    fail_patch_block_call = 1u;
    assert(fx_z63_r3d_ne_apply(&io, 1) != 0);
    fail_patch_block_call = 0u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);

    /* Rollback failure is surfaced and an unknown mixed cave stays fail-closed. */
    patch_calls = 0u;
    patch_block_calls = 0u;
    fail_patch_call = 5u;
    fail_patch_block_call = 2u;
    assert(fx_z63_r3d_ne_apply(&io, 1) != 0);
    fail_patch_call = 0u;
    fail_patch_block_call = 0u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_CAVE);
    assert(fx_z63_r3d_ne_apply(&io, 0) != 0);
    memset(cave, 0, sizeof(cave));
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    puts("fixture: R3D NE install/armed/rollback/unknown-cave");
    return 0;
}
