#include "r3d_ne.h"
#include <stddef.h>
#include <stdint.h>

#if defined(__aarch64__)
static uint32_t rd32(uintptr_t address) { return *(const volatile uint32_t *)address; }
#else
extern uint32_t fx_test_z63_r3d_word(uintptr_t address);
static uint32_t rd32(uintptr_t address) { return fx_test_z63_r3d_word(address); }
#endif

#define R3D_SLOTS 25u
#define R3D_CAVE_BASE (uintptr_t)(0x416f0000)
#define R3D_CAVE_BYTES 0x400u

/* Z63-Ultra 73f9c74 core/r3d_ne/r3d_ne.c fill_r3d_slots(): site and stock word. */
static const uintptr_t r3d_sites[R3D_SLOTS] = {
    (uintptr_t)(0x40519a20), (uintptr_t)(0x40519a28), (uintptr_t)(0x40519a30),
    (uintptr_t)(0x40519a38), (uintptr_t)(0x40519a44), (uintptr_t)(0x403b3d0c),
    (uintptr_t)(0x406ddc14), (uintptr_t)(0x406ddc38), (uintptr_t)(0x40e99364),
    (uintptr_t)(0x40761cd0), (uintptr_t)(0x40761d14), (uintptr_t)(0x407618ec),
    (uintptr_t)(0x40761944), (uintptr_t)(0x40762658), (uintptr_t)(0x40762674),
    (uintptr_t)(0x40d1b764), (uintptr_t)(0x40cf003c), (uintptr_t)(0x40cf007c),
    (uintptr_t)(0x40cf0080), (uintptr_t)(0x40cf0084), (uintptr_t)(0x40cf0088),
    (uintptr_t)(0x4035268c), (uintptr_t)(0x403526a8), (uintptr_t)(0x408bc518),
    (uintptr_t)(0x40ceb32c),
};

static const uint32_t r3d_stock[R3D_SLOTS] = {
    0xd2940c15u, 0xf2a88115u, 0xf2c00015u, 0xf2e00015u, 0x528000e1u,
    0x7100091fu, 0x7100181fu, 0x71001c1fu, 0xf9452c08u, 0x71001adfu,
    0xb876d908u, 0x71001d1fu, 0xb8687939u, 0x7100191fu, 0x3868692bu,
    0x350015c8u, 0x7100093fu, 0xd282b201u, 0xf2a856e1u, 0xf2c00001u,
    0xf2e00001u, 0x7100111fu, 0x3868692bu, 0x7100301fu, 0x54000220u,
};

int fx_z63_r3d_ne_state(void)
{
    for (uint32_t i = 0u; i < R3D_SLOTS; ++i)
        if (rd32(r3d_sites[i]) != r3d_stock[i]) return FX_Z63_R3D_FOREIGN;
    for (uintptr_t address = R3D_CAVE_BASE; address < R3D_CAVE_BASE + R3D_CAVE_BYTES;
         address += 4u)
        if (rd32(address) != 0u) return FX_Z63_R3D_CAVE;
    return FX_Z63_R3D_STOCK;
}
