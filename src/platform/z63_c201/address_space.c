#include "address_space.h"
#include "fenestra_exec.h"
#include "fenestra_memory.h"
#define PAGE 4096u
#define LIMIT (UINT64_C(1)<<39)
#define ADDRESS UINT64_C(0x0000fffffffff000)
#define UXN (UINT64_C(1)<<54)
#define PXN (UINT64_C(1)<<53)

/* The next-level table an entry points at, taken from the owned pool when the
 * entry is still empty. A shared leaf table is outside the pool, so it can be
 * linked but never written through this view. */
static uint64_t *next_table(FxZ63AddressSpace *s,uint64_t *entry) {
    if(!*entry) {
        if(s->used>=s->capacity)return 0;
        *entry=(uintptr_t)s->tables[s->used++]|3u;
    }
    if((*entry&3u)!=3u)return 0;
    uintptr_t next=(uintptr_t)(*entry&ADDRESS),begin=(uintptr_t)s->tables;
    if(next<begin || next>=begin+(uintptr_t)s->used*PAGE || (next&(PAGE-1u)))return 0;
    return (uint64_t *)next;
}
static uint64_t *leaf(FxZ63AddressSpace *s,uintptr_t va) {
    uint64_t *table=s->tables[0];
    for(uint32_t shift=30u;shift>12u;shift-=9u) {
        table=next_table(s,&table[(va>>shift)&511u]);
        if(!table)return 0;
    }
    return &table[(va>>12)&511u];
}
FxResult fx_z63_space_init(FxZ63AddressSpace *s,void *tables,uint32_t capacity,
                         void *context,uintptr_t (*probe)(void *,uintptr_t,uint32_t)) {
    uintptr_t begin=(uintptr_t)tables;
    if(!s || !tables || (begin&(PAGE-1u)) || capacity<3u || capacity>FX_Z63_TABLES ||
       begin>=LIMIT || (uintptr_t)capacity*PAGE>LIMIT-begin || !probe)return FX_ARGUMENT;
    if((uintptr_t)s<begin+(uintptr_t)capacity*PAGE && begin<(uintptr_t)s+sizeof(*s))return FX_ARGUMENT;
    if(s->tables || s->used || s->capacity || s->sealed)return FX_BUSY;
    /* Probing is read-only; no page is cleared before the complete pool passes. */
    for(uint32_t i=0;i<capacity;++i)if(probe(context,begin+(uintptr_t)i*PAGE,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE)!=begin+(uintptr_t)i*PAGE)return FX_CAPABILITY;
    memset(tables,0,(size_t)capacity*PAGE);
    *s=(FxZ63AddressSpace){tables,1u,capacity,0u,0u,context,probe};return FX_OK;
}
FxResult fx_z63_space_map(FxZ63AddressSpace *s,uintptr_t begin,uint32_t bytes,uint32_t flags) {
    if(!s || !s->tables || !bytes || (begin&(PAGE-1u)) || (bytes&(PAGE-1u)) ||
       begin>=LIMIT || bytes>LIMIT-begin || !(flags&FX_Z63_MAP_READ) || (flags&~15u) ||
       ((flags&FX_Z63_MAP_WRITE) && (flags&FX_Z63_MAP_EXECUTE)))return FX_ARGUMENT;
    if(s->sealed)return FX_STATE;
    uintptr_t pool=(uintptr_t)s->tables,pool_end=pool+(uintptr_t)s->capacity*PAGE;
    if((flags&(FX_Z63_MAP_USER|FX_Z63_MAP_EXECUTE)) && begin<pool_end && pool<begin+bytes)return FX_CAPABILITY;
    /* Single-pass validate+map: one translation probe per page. */
    uint32_t used_before=s->used;
    /* Share the exact private leaf format checked by the PR #24 Core. */
    uint64_t attributes=FX_EXEC_RW_XN;
    if(!(flags&FX_Z63_MAP_WRITE))attributes|=UINT64_C(2)<<6;
    if(flags&FX_Z63_MAP_USER)attributes|=UINT64_C(1)<<6;
    if(flags&FX_Z63_MAP_EXECUTE)attributes&=~((flags&FX_Z63_MAP_USER)?UXN:PXN);
    for(uintptr_t va=begin;va<begin+bytes;va+=PAGE) {
        uintptr_t physical=s->owned_mapping(s->context,va,flags);
        if(!physical || (physical&(PAGE-1u)) || physical>ADDRESS) {
            /* Nothing was written yet: the view is still usable. */
            if(va!=begin || s->used!=used_before)s->sealed=2u;
            return FX_CAPABILITY;
        }
        uint64_t *pte=leaf(s,va);
        /* Failure poisons the unpublished view; the caller must discard it.
         * Never silently override an existing permission or keep building. */
        if(!pte || *pte){s->sealed=2u;return pte?FX_INTEGRITY:FX_BUDGET;}
        *pte=physical|attributes;
    }
    return FX_OK;
}
FxResult fx_z63_space_link(FxZ63AddressSpace *s,uintptr_t block,uintptr_t table) {
    if(!s || !s->tables || (block&(FX_Z63_BLOCK-1u)) || block>=LIMIT || !table ||
       (table&(PAGE-1u)) || table>ADDRESS)return FX_ARGUMENT;
    if(s->sealed)return FX_STATE;
    uint64_t *l2=next_table(s,&s->tables[0][(block>>30)&511u]);
    if(!l2){s->sealed=2u;return FX_BUDGET;}
    uint64_t *entry=&l2[(block>>21)&511u];
    if(*entry && *entry!=(table|3u)){s->sealed=2u;return FX_INTEGRITY;}
    *entry=table|3u;return FX_OK;
}
FxResult fx_z63_space_leaf_table(FxZ63AddressSpace *s,uintptr_t block,uintptr_t *table) {
    if(!s || !table || !s->tables || s->sealed!=1u)return FX_STATE;
    uint64_t entry=s->tables[0][(block>>30)&511u];
    if((entry&3u)!=3u)return FX_BOUNDS;
    entry=((uint64_t *)(uintptr_t)(entry&ADDRESS))[(block>>21)&511u];
    if((entry&3u)!=3u)return FX_BOUNDS;
    *table=(uintptr_t)(entry&ADDRESS);return FX_OK;
}
FxResult fx_z63_space_seal(FxZ63AddressSpace *s,uintptr_t *root) {
    if(!s || !root || !s->tables)return FX_ARGUMENT;
    if(s->sealed)return FX_STATE;
    s->sealed=1u;*root=(uintptr_t)s->tables;return FX_OK;
}
