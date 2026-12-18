#include "../src/platform/z63_c201/r3d_ne.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static const uintptr_t sites[25] = {
    0x40519a20u, 0x40519a28u, 0x40519a30u, 0x40519a38u, 0x40519a44u,
    0x403b3d0cu, 0x406ddc14u, 0x406ddc38u, 0x40e99364u, 0x40761cd0u,
    0x40761d14u, 0x407618ecu, 0x40761944u, 0x40762658u, 0x40762674u,
    0x40d1b764u, 0x40cf003cu, 0x40cf007cu, 0x40cf0080u, 0x40cf0084u,
    0x40cf0088u, 0x4035268cu, 0x403526a8u, 0x408bc518u, 0x40ceb32cu,
};

static uint32_t words[25] = {
    0xd2940c15u, 0xf2a88115u, 0xf2c00015u, 0xf2e00015u, 0x528000e1u,
    0x7100091fu, 0x7100181fu, 0x71001c1fu, 0xf9452c08u, 0x71001adfu,
    0xb876d908u, 0x71001d1fu, 0xb8687939u, 0x7100191fu, 0x3868692bu,
    0x350015c8u, 0x7100093fu, 0xd282b201u, 0xf2a856e1u, 0xf2c00001u,
    0xf2e00001u, 0x7100111fu, 0x3868692bu, 0x7100301fu, 0x54000220u,
};

static uint32_t cave[0x400u / 4u];

uint32_t fx_test_z63_r3d_word(uintptr_t address)
{
    for (unsigned i = 0u; i < 25u; ++i)
        if (address == sites[i]) return words[i];
    if (address >= 0x416f0000u && address < 0x416f0000u + 0x400u)
        return cave[(address - 0x416f0000u) / 4u];
    return 0u;
}

int main(void)
{
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    words[7] ^= 1u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_FOREIGN);
    words[7] ^= 1u;
    cave[3] = 1u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_CAVE);
    cave[3] = 0u;
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    puts("fixture: R3D NE stock/foreign/cave states");
    return 0;
}
