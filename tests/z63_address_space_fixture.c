#include "address_space.h"
#include "fenestra_exec.h"
#include <assert.h>

static _Alignas(4096) uint64_t tables[FX_Z63_TABLES][512];
static _Alignas(4096) uint64_t module[4][512];

static uintptr_t mapping(void *context,uintptr_t va,uint32_t flags) {
    (void)context; (void)flags;
    if(va>=(uintptr_t)tables && va<(uintptr_t)tables+sizeof(tables))return va;
    if(va>=(uintptr_t)module && va<(uintptr_t)module+sizeof(module))return va;
    return va==0x401a0000u || va==0xa00000000u ? va : 0u;
}

static uint64_t descriptor(const FxZ63AddressSpace *space,uintptr_t va) {
    const uint64_t *p=space->tables[0];
    for(unsigned shift=30u;shift>12u;shift-=9u)
        p=(const uint64_t *)(uintptr_t)(p[(va>>shift)&511u]&FX_EXEC_PA_MASK);
    return p[(va>>12)&511u];
}

int main(void) {
    FxZ63AddressSpace space={0};
    uintptr_t root=0;
    assert(fx_z63_space_init(&space,tables,FX_Z63_TABLES,0,mapping)==FX_OK);
    const uintptr_t image=UINT64_C(0xa00000000);
    assert(fx_z63_space_map(&space,image,4096u,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE)==FX_OK);
    assert(descriptor(&space,image)==(image|FX_EXEC_RW_XN));
    assert(fx_z63_space_map(&space,(uintptr_t)tables,4096u,FX_Z63_MAP_READ|FX_Z63_MAP_USER)==FX_CAPABILITY);
    const uintptr_t code=0x401a0000u;
    assert(fx_z63_space_map(&space,code,4096u,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE|FX_Z63_MAP_EXECUTE)==FX_ARGUMENT);
    assert(fx_z63_space_map(&space,code,4096u,FX_Z63_MAP_READ|FX_Z63_MAP_EXECUTE|FX_Z63_MAP_USER)==FX_OK);
    assert(descriptor(&space,code)==((code|FX_EXEC_RW_XN|UINT64_C(3)<<6)&~FX_EXEC_UXN));
    assert(fx_z63_space_map(&space,code+4096u,4096u,FX_Z63_MAP_READ)==FX_CAPABILITY);
    assert(fx_z63_space_seal(&space,&root)==FX_OK && root==(uintptr_t)tables);
    assert(fx_z63_space_map(&space,code,4096u,FX_Z63_MAP_READ)==FX_STATE);

    /* A module view links the finished leaf table instead of copying it. */
    const uintptr_t block=code&~(FX_Z63_BLOCK-1u);
    uintptr_t shared=0,other=0;
    assert(fx_z63_space_leaf_table(&space,block,&shared)==FX_OK && shared);
    assert(fx_z63_space_leaf_table(&space,block+FX_Z63_BLOCK,&other)==FX_BOUNDS);
    FxZ63AddressSpace view={0};
    assert(fx_z63_space_init(&view,module,4u,0,mapping)==FX_OK);
    assert(fx_z63_space_leaf_table(&view,block,&other)==FX_STATE);
    assert(fx_z63_space_link(&view,code,shared)==FX_ARGUMENT);
    assert(fx_z63_space_link(&view,block,shared+8u)==FX_ARGUMENT);
    assert(fx_z63_space_link(&view,block,shared)==FX_OK && view.used==2u);
    assert(fx_z63_space_link(&view,block,shared)==FX_OK && view.used==2u);
    assert(descriptor(&view,code)==descriptor(&space,code));
    /* The shared table can never be written through the module view. */
    const uint64_t before=descriptor(&space,code);
    assert(fx_z63_space_map(&view,code,4096u,FX_Z63_MAP_READ)!=FX_OK);
    assert(descriptor(&space,code)==before && view.sealed==2u);
    assert(fx_z63_space_link(&view,block,shared)==FX_STATE);
    return 0;
}
