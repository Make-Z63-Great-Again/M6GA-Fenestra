#include "table_footprint.h"
#include <assert.h>

int main(void) {
    FxZ63TableFootprint f={{0},0u,{0},0u};
    assert(fx_z63_footprint_add(&f,0u,0u));
    assert(!f.m2_count && !f.g1_count);
    /* Measured C2.01 core/port bounds: one 1 GiB block, two 2 MiB blocks. */
    assert(fx_z63_footprint_add(&f,0xa175a5000u,0xa175f1000u));
    assert(fx_z63_footprint_add(&f,0xa175f1000u,0xa175f2000u));
    assert(fx_z63_footprint_add(&f,0xa175f3000u,0xa17649000u));
    assert(fx_z63_footprint_add(&f,0xa17649000u,0xa176b5000u));
    assert(f.m2_count==2u && f.g1_count==1u && f.g1[0]==FX_Z63_SCOPE_WINDOW_1G);
    assert(fx_z63_footprint_add(&f,0x401ff000u,0x40201000u));
    assert(f.m2_count==4u && f.g1_count==2u);

    /* Distinct blocks are capped; overflow asks the caller for the conservative layout. */
    FxZ63TableFootprint m2={{0},0u,{0},0u};
    for(uint32_t i=0u;i<FX_Z63_FOOTPRINT_2M;++i)
        assert(fx_z63_footprint_add(&m2,(uintptr_t)i<<21,((uintptr_t)i<<21)+4096u));
    assert(!fx_z63_footprint_add(&m2,(uintptr_t)FX_Z63_FOOTPRINT_2M<<21,((uintptr_t)FX_Z63_FOOTPRINT_2M<<21)+4096u));
    FxZ63TableFootprint g1={{0},0u,{0},0u};
    for(uint32_t i=0u;i<FX_Z63_FOOTPRINT_1G;++i)
        assert(fx_z63_footprint_add(&g1,(uintptr_t)i<<30,((uintptr_t)i<<30)+4096u));
    assert(!fx_z63_footprint_add(&g1,(uintptr_t)FX_Z63_FOOTPRINT_1G<<30,((uintptr_t)FX_Z63_FOOTPRINT_1G<<30)+4096u));
    return 0;
}
