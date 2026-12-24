#include "address_space.h"
#include "fenestra_exec.h"
#include <assert.h>
#include <string.h>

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

/* Memory lent to a sealed view: exact pages, no other entry touched, everything back at the end. */
static _Alignas(4096) uint64_t lent_view[4][512],lent_tables[FX_Z63_LOAN_BLOCKS][512],before_view[4][512];
static uintptr_t refuse_page;
static uintptr_t view_page(void *context,uintptr_t va,uint32_t flags) {
    (void)context;(void)flags;
    if(va>=(uintptr_t)lent_view && va<(uintptr_t)lent_view+sizeof(lent_view))return va;
    return va>=UINT64_C(0xa00000000) && va<UINT64_C(0xa40000000)?va:0u;
}
static uintptr_t lent_page(void *context,uintptr_t va,uint32_t flags) {
    (void)context;assert(flags==(FX_Z63_MAP_READ|FX_Z63_MAP_WRITE));return va==refuse_page?0u:va;
}
static uint64_t entry_of(const FxZ63AddressSpace *space,uintptr_t va) {
    const uint64_t *p=space->tables[0];
    for(unsigned shift=30u;shift>12u;shift-=9u) {
        const uint64_t e=p[(va>>shift)&511u];
        if(!e)return 0u;
        p=(const uint64_t *)(uintptr_t)(e&FX_EXEC_PA_MASK);
    }
    return p[(va>>12)&511u];
}
static void lending(void) {
    const uintptr_t own=UINT64_C(0xa17400000),linked=own+FX_Z63_BLOCK,empty=linked+FX_Z63_BLOCK;
    const uint64_t page=FX_EXEC_RW_XN|UINT64_C(1)<<6;
    static _Alignas(4096) uint64_t other[512],other_before[512];
    other[3]=linked+3u*4096u+3u;memcpy(other_before,other,sizeof(other));
    FxZ63AddressSpace v={0};FxZ63SpaceLoan loan={0};uintptr_t root;
    assert(fx_z63_space_init(&v,lent_view,4u,0,view_page)==FX_OK);
    assert(fx_z63_space_map(&v,own+8192u,4096u,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE)==FX_OK);
    assert(fx_z63_space_link(&v,linked,(uintptr_t)other)==FX_OK);
    loan.tables=lent_tables;
    assert(fx_z63_space_lend(&v,&loan,own,4096u,0,lent_page)==FX_STATE);
    assert(fx_z63_space_seal(&v,&root)==FX_OK);
    memcpy(before_view,lent_view,sizeof(lent_view));
    /* refused as a whole: a taken page, a page that is not ordinary memory, another 1 GiB, bad arguments */
    assert(fx_z63_space_lend(&v,&loan,own,16384u,0,lent_page)==FX_INTEGRITY);
    assert(fx_z63_space_lend(&v,&loan,linked,16384u,0,lent_page)==FX_INTEGRITY);
    refuse_page=empty+4096u;
    assert(fx_z63_space_lend(&v,&loan,empty,8192u,0,lent_page)==FX_CAPABILITY);
    refuse_page=0u;
    assert(fx_z63_space_lend(&v,&loan,UINT64_C(0xb00000000),4096u,0,lent_page)==FX_CAPABILITY);
    assert(fx_z63_space_lend(&v,&loan,own+8u,4096u,0,lent_page)==FX_ARGUMENT);
    assert(fx_z63_space_lend(&v,&loan,own,100u,0,lent_page)==FX_ARGUMENT);
    assert(!loan.pages && !loan.blocks && !memcmp(before_view,lent_view,sizeof(lent_view)));
    /* across an own, a linked and an empty block */
    const uintptr_t a=own+0x100000u,b=linked+0x100000u;
    const uint32_t an=0x104000u,bn=0x180000u;
    assert(fx_z63_space_lend(&v,&loan,a,an,0,lent_page)==FX_INTEGRITY);     /* meets the linked table's page 3 */
    assert(fx_z63_space_lend(&v,&loan,a,0x100000u,0,lent_page)==FX_OK && loan.blocks==0u);
    assert(fx_z63_space_lend(&v,&loan,b,bn,0,lent_page)==FX_OK && loan.blocks==2u);
    for(uintptr_t va=own;va<empty+FX_Z63_BLOCK;va+=4096u) {
        uint64_t want=va==own+8192u?(va|FX_EXEC_RW_XN):va==linked+3u*4096u?other[3]:0u;
        if((va>=a && va<a+0x100000u) || (va>=b && va<b+bn))want=va|page;
        assert(entry_of(&v,va)==want);
    }
    assert(!memcmp(other,other_before,sizeof(other)));
    assert(fx_z63_space_lend(&v,&loan,b,4096u,0,lent_page)==FX_INTEGRITY);
    assert(fx_z63_space_unlend(&v,&loan,b-4096u,8192u)==FX_INTEGRITY && entry_of(&v,b)==(b|page));
    assert(fx_z63_space_unlend(&v,&loan,b,bn)==FX_OK && loan.pages && !entry_of(&v,b));
    assert(fx_z63_space_unlend(&v,&loan,a,0x100000u)==FX_OK && !loan.pages && !loan.blocks);
    assert(!memcmp(before_view,lent_view,sizeof(lent_view)) && !memcmp(other,other_before,sizeof(other)));
}

int main(void) {
    lending();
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
