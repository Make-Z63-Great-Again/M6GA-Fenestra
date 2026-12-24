#include "module_session.h"
#include "fenestra_exec.h"
#include "fenestra_services.h"
#include "fenestra_memory.h"
#include "fenestra_module_load_buffer.h"
#include "fenestra_core_port.h"
#include "table_footprint.h"
#include "hot_resume.h"
#include <stdatomic.h>
#define FN(a,t) ((t)(uintptr_t)(a))
#define PACKAGE FX_NATIVE_MODULE_PACKAGE_LIMIT
#define IMAGE FX_NATIVE_MODULE_IMAGE_LIMIT
#define EXCHANGE FX_SERVICE_EXCHANGE_BYTES
_Static_assert(sizeof(FxServiceExchange)<=FX_SERVICE_EXCHANGE_BYTES,"service wire fits copied exchange pages");
enum {EMPTY,STAGED,READY,FAILED,CLOSED};
struct FxZ63ModuleSession {
    FxZ63ExecContext exec;FxZ63ModuleStage stage;FxExecArena arena;
    FxZ63AddressSpace private_space,user_space;FxLease lease;
    FxImageBounds image_bounds;FxZ63SpaceLoan loan;
    uintptr_t base,end,private_root,user_root;
    uint8_t *api,*exchange,*native_stack,*user_stack,*image;
    FxModuleLoadBuffer load_buffer;
    uint64_t (*private_tables)[512],(*user_tables)[512];volatile uint64_t *image_leaf;
    FxExecLayout layout;
    uint32_t phase,operation,busy,closed,retained,reserved;
    int module_result;
};
_Static_assert(offsetof(FxZ63ModuleSession,exec)==0,"trusted architecture context prefix");
FxResult fx_z63_session_account(FxZ63ModuleSession *s,FxAccountRow *row) {
    if(!s || s->busy)return FX_STATE;
    return fx_module_load_buffer_account(&s->load_buffer,row);
}
static uintptr_t align(uintptr_t n){return (n+4095u)&~(uintptr_t)4095u;}
FxResult fx_z63_session_file_observer(FxZ63ModuleSession *s,FxFileObserver observer) {
    if(!s || s->busy || s->closed || s->phase!=EMPTY)return FX_STATE;
    s->stage.file_observer=observer;return FX_OK;
}
static int overlaps(uintptr_t a,size_t an,uintptr_t b,size_t bn) {
    return a>UINTPTR_MAX-an || b>UINTPTR_MAX-bn || (a<b+bn && b<a+an);
}
static uint64_t now(void) {
    uint64_t count,freq;
    __asm__ volatile("mrs %0,cntpct_el0; mrs %1,cntfrq_el0":"=r"(count),"=r"(freq));
    if(!freq || freq>UINT32_MAX)return UINT64_MAX;
    return count/freq*1000u+count%freq*1000u/freq;
}
static FxResult fail(FxZ63ModuleSession *s,FxResult error) {
    s->closed=1u;s->phase=FAILED;s->retained=1u;
    if(!s->exec.diagnostics.error)s->exec.diagnostics.error=(uint32_t)error;
    (void)fx_panic(&s->stage.loader.runtime,error,s->exec.diagnostics.elr);
    return error;
}
static int in_rx_bounds(const FxImageBounds *b,uintptr_t va) {
    return (va>=b->core_rx_begin && va<b->core_rx_end) ||
           (va>=b->port_rx_begin && va<b->port_rx_end);
}
static int in_rw_bounds(const FxImageBounds *b,uintptr_t va) {
    return (va>=b->core_rw_begin && va<b->core_rw_end) ||
           (va>=b->port_rw_begin && va<b->port_rw_end);
}
static uintptr_t translate(uintptr_t base,uintptr_t end,const FxImageBounds *bounds,uintptr_t va,uint32_t flags) {
    uint64_t par;
    if(!((va>=base && va<=end-4096u) ||
         (!(flags&FX_Z63_MAP_WRITE) && in_rx_bounds(bounds,va)) ||
         (!(flags&(FX_Z63_MAP_USER|FX_Z63_MAP_EXECUTE)) && in_rw_bounds(bounds,va))))return 0;
    if(flags&FX_Z63_MAP_WRITE)
        __asm__ volatile("at s1e1w,%1; isb; mrs %0,par_el1":"=r"(par):"r"(va):"memory");
    else __asm__ volatile("at s1e1r,%1; isb; mrs %0,par_el1":"=r"(par):"r"(va):"memory");
    if((par&1u) || (par>>56)!=255u)return 0;
    uintptr_t physical=(uintptr_t)(par&FX_EXEC_PA_MASK);
    if(va>=base && va<=end-4096u && physical!=va)return 0;
    return physical;
}
/* Core and Port look the same to every module, so their leaf tables are built
 * once and linked into each view instead of being copied per module. Only the
 * blocks that also hold a module's own allocation keep a private copy. The
 * kernel view sees the tables read-only, because Core walks every table of a
 * view before it publishes module code; the user view does not see them. */
enum {VIEW_KERNEL,VIEW_USER,VIEWS,SHARED_BLOCKS=16};
enum {SHARED_NONE,SHARED_BUILDING,SHARED_READY};
typedef struct {
    _Atomic uint32_t state;uint32_t count;
    FxImageBounds bounds;uintptr_t base,end;
    uintptr_t block[SHARED_BLOCKS],table[VIEWS][SHARED_BLOCKS];
} SharedTables;
static FX_HOT_KEEP SharedTables shared;

static uintptr_t identity(void *context,uintptr_t va,uint32_t flags) {
    const FxZ63ModuleSession *s=context;
    if(flags==FX_Z63_MAP_READ && va>=shared.base && va<shared.end)
        return translate(shared.base,shared.end,&s->image_bounds,va,flags);
    return translate(s->base,s->end,&s->image_bounds,va,flags);
}
static uintptr_t shared_probe(void *context,uintptr_t va,uint32_t flags) {
    (void)context;return translate(shared.base,shared.end,&shared.bounds,va,flags);
}
/* Maps [begin,end) of Core or Port page by page into one view. */
static FxResult map_image_pages(FxZ63AddressSpace *space,uint32_t view,uintptr_t begin,uintptr_t end,uint32_t flags) {
    const uintptr_t trampoline=(uintptr_t)fx_z63_user_return;
    if(view!=VIEW_USER || trampoline<begin || trampoline>=end)
        return fx_z63_space_map(space,begin,(uint32_t)(end-begin),flags);
    FxResult r=begin<trampoline?fx_z63_space_map(space,begin,(uint32_t)(trampoline-begin),flags):FX_OK;
    if(r==FX_OK)r=fx_z63_space_map(space,trampoline,4096u,flags|FX_Z63_MAP_USER);
    if(r==FX_OK && trampoline+4096u<end)
        r=fx_z63_space_map(space,trampoline+4096u,(uint32_t)(end-trampoline-4096u),flags);
    return r;
}
static FxResult link_shared(FxZ63AddressSpace *space,uint32_t view,uintptr_t block) {
    for(uint32_t i=0u;i<shared.count;++i)
        if(shared.block[i]==block)return fx_z63_space_link(space,block,shared.table[view][i]);
    return FX_INTEGRITY;
}
/* s is NULL while the shared tables themselves are being built. */
static FxResult map_images(FxZ63AddressSpace *space,uint32_t view,const FxImageBounds *b,const FxZ63ModuleSession *s) {
    const struct {uintptr_t begin,end;uint32_t flags;} part[]={
        {b->core_rx_begin,b->core_rx_end,FX_Z63_MAP_READ|FX_Z63_MAP_EXECUTE},
        {b->port_rx_begin,b->port_rx_end,FX_Z63_MAP_READ|FX_Z63_MAP_EXECUTE},
        {b->core_rw_begin,b->core_rw_end,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE},
        {b->port_rw_begin,b->port_rw_end,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE},
        {shared.base,view==VIEW_KERNEL?shared.end:shared.base,FX_Z63_MAP_READ}};
    for(uint32_t i=0u;i<sizeof(part)/sizeof(*part);++i) {
        for(uintptr_t at=part[i].begin;at<part[i].end;) {
            const uintptr_t block=at&~(FX_Z63_BLOCK-1u);
            uintptr_t next=block+FX_Z63_BLOCK;
            if(next>part[i].end)next=part[i].end;
            const int own=!s || (block<s->end && s->base<block+FX_Z63_BLOCK);
            FxResult r=own?map_image_pages(space,view,at,next,part[i].flags):link_shared(space,view,block);
            if(r!=FX_OK)return r;
            at=next;
        }
    }
    return FX_OK;
}
static int image_footprint(const FxImageBounds *b,FxZ63TableFootprint *f) {
    return fx_z63_footprint_add(f,b->core_rx_begin,b->core_rx_end) &&
           fx_z63_footprint_add(f,b->core_rw_begin,b->core_rw_end) &&
           fx_z63_footprint_add(f,b->port_rx_begin,b->port_rx_end) &&
           fx_z63_footprint_add(f,b->port_rw_begin,b->port_rw_end);
}
static FxResult build_shared(void) {
    FxZ63TableFootprint f={{0},0u,{0},0u};
    if(!image_footprint(&shared.bounds,&f) ||
       !fx_z63_footprint_remember(f.g1,&f.g1_count,FX_Z63_FOOTPRINT_1G,FX_Z63_SCOPE_WINDOW_1G))return FX_BUDGET;
    /* The tables map themselves too and may straddle one block boundary. */
    const uint32_t tables=1u+f.g1_count+f.m2_count+2u,bytes=VIEWS*tables*4096u;
    void *memory=fx_card_boot_allocate(0,bytes+4096u);
    if(!memory)return FX_BUDGET;
    shared.base=align((uintptr_t)memory);shared.end=shared.base+bytes;
    FxResult r=fx_z63_footprint_add(&f,shared.base,shared.end) && f.g1_count+f.m2_count<tables &&
               f.m2_count<=SHARED_BLOCKS?FX_OK:FX_BUDGET;
    shared.count=f.m2_count;
    for(uint32_t view=0u;view<VIEWS && r==FX_OK;++view) {
        FxZ63AddressSpace space={0};uintptr_t root=0u;
        r=fx_z63_space_init(&space,(void *)(shared.base+view*tables*4096u),tables,0,shared_probe);
        if(r==FX_OK)r=map_images(&space,view,&shared.bounds,0);
        if(r==FX_OK)r=fx_z63_space_seal(&space,&root);
        for(uint32_t i=0u;i<f.m2_count && r==FX_OK;++i) {
            shared.block[i]=(uintptr_t)f.m2[i]<<21;
            shared.table[view][i]=0u;
            r=fx_z63_space_leaf_table(&space,shared.block[i],&shared.table[view][i]);
            if(r==FX_BOUNDS && view==VIEW_USER)r=FX_OK; /* tables only: never linked */
        }
    }
#ifdef FX_HOT_RESUME
    /* Parked workers may still hold views that point here: never recycle. */
    if(r==FX_OK)fx_hot_heap_forget(memory);
#endif
    if(r!=FX_OK)fx_card_boot_release(0,memory);
    return r;
}
static FxResult prepare_shared(void) {
    FxImageBounds bounds;memset(&bounds,0,sizeof(bounds));fx_core_image_bounds(&bounds);
    uint32_t seen=SHARED_NONE;
    if(atomic_compare_exchange_strong_explicit(&shared.state,&seen,SHARED_BUILDING,
                                               memory_order_acq_rel,memory_order_acquire)) {
        shared.bounds=bounds;
        const FxResult r=build_shared();
        atomic_store_explicit(&shared.state,r==FX_OK?SHARED_READY:SHARED_NONE,memory_order_release);
        return r;
    }
    if(seen!=SHARED_READY)return FX_BUSY;
    const FxImageBounds *a=&shared.bounds,*b=&bounds;
    return a->core_rx_begin==b->core_rx_begin && a->core_rx_end==b->core_rx_end &&
           a->core_rw_begin==b->core_rw_begin && a->core_rw_end==b->core_rw_end &&
           a->port_rx_begin==b->port_rx_begin && a->port_rx_end==b->port_rx_end &&
           a->port_rw_begin==b->port_rw_begin && a->port_rw_end==b->port_rw_end?FX_OK:FX_INTEGRITY;
}
static volatile uint64_t *image_leaf(FxZ63ModuleSession *s) {
    uint64_t *table=s->private_tables[0];uintptr_t va=(uintptr_t)s->image;
    for(uint32_t shift=30u;shift>12u;shift-=9u) {
        uint64_t pte=table[(va>>shift)&511u];uintptr_t p=(uintptr_t)(pte&FX_EXEC_PA_MASK);
        if((pte&3u)!=3u || p<(uintptr_t)s->private_tables ||
           p>=(uintptr_t)s->private_tables+(uintptr_t)s->private_space.used*4096u)return 0;
        table=(uint64_t *)p;
    }
    volatile uint64_t *first=&table[(va>>12)&511u];
    /* The shared backend walks and validates every distinct L3 table. */
    return first;
}
FxResult fx_z63_session_layout(uint32_t package,uint32_t image,FxExecLayout *layout) {
    return fx_z63_session_layout_stacks(package,image,
        (FxModuleStacks){FX_MODULE_STACK_DEFAULT,FX_MODULE_STACK_DEFAULT},layout);
}
FxResult fx_z63_session_layout_stacks(uint32_t package,uint32_t image,FxModuleStacks stacks,FxExecLayout *layout) {
    if(!layout)return FX_ARGUMENT;
    if(package>PACKAGE || image>IMAGE)return FX_BOUNDS;
    /* One private root, one table per distinct 1 GiB block and one per 2 MiB
     * block the allocation itself may touch; Core and Port leaf tables outside
     * those blocks are shared. The shift window in init_stacks keeps every
     * scope in the single 1 GiB block 0xa00000000..0xa3ffffff; allow for an
     * unaligned crossing of one more 2 MiB block. */
    FxImageBounds b;fx_core_image_bounds(&b);
    FxZ63TableFootprint f={{0},0u,{0},0u};
    if(image_footprint(&b,&f) &&
       fx_z63_footprint_remember(f.g1,&f.g1_count,FX_Z63_FOOTPRINT_1G,FX_Z63_SCOPE_WINDOW_1G)) {
        uint32_t base=1u+f.g1_count;
        for(uint32_t tables=base+1u;tables<=FX_Z63_TABLES;) {
            FxExecLayout p;
            FxResult r=fx_exec_layout_stacks_tables((uint32_t)sizeof(FxZ63ModuleSession),
                package,image,EXCHANGE,0u,stacks,tables,&p);
            if(r!=FX_OK)return r;
            uint32_t spans=(p.bytes+2093055u)/2097152u+1u;
            uint32_t want=base+spans;
            if(want==tables){*layout=p;return FX_OK;}
            tables=want;
        }
        return FX_BUDGET;
    }
    return fx_exec_layout_stacks((uint32_t)sizeof(FxZ63ModuleSession),package,image,EXCHANGE,0u,stacks,layout);
}
FxResult fx_z63_session_init(void *allocation,uint32_t bytes,uint32_t package,uint32_t image,
                             FxZ63ModuleSession **out,FxZ63SessionBuffers *buffers) {
    return fx_z63_session_init_stacks(allocation,bytes,package,image,
        (FxModuleStacks){FX_MODULE_STACK_DEFAULT,FX_MODULE_STACK_DEFAULT},out,buffers);
}
FxResult fx_z63_session_init_stacks(void *allocation,uint32_t bytes,uint32_t package,uint32_t image,
                             FxModuleStacks stacks,FxZ63ModuleSession **out,FxZ63SessionBuffers *buffers) {
    FxExecLayout layout;FxResult planned=fx_z63_session_layout_stacks(package,image,stacks,&layout);
    if(planned!=FX_OK)return planned;
    if(!allocation || !out || *out || !buffers || bytes<layout.bytes+4096u || bytes>layout.bytes+8192u ||
       (uintptr_t)allocation<UINT64_C(0xa00000000) ||
       (uintptr_t)allocation>UINT64_C(0xa40000000)-bytes ||
       overlaps((uintptr_t)allocation,bytes,(uintptr_t)out,sizeof(*out)) ||
       overlaps((uintptr_t)allocation,bytes,(uintptr_t)buffers,sizeof(*buffers)) ||
       overlaps((uintptr_t)out,sizeof(*out),(uintptr_t)buffers,sizeof(*buffers)))return FX_ARGUMENT;
    uintptr_t base=align((uintptr_t)allocation),end=base+layout.bytes;
    if(end>(uintptr_t)allocation+bytes)return FX_BOUNDS;
    planned=prepare_shared();if(planned!=FX_OK)return planned;
    FxZ63ModuleSession *s=(FxZ63ModuleSession *)base;
    if(s->exec.diagnostics.magic==0x465a3953u && s->exec.diagnostics.version==1u)return FX_BUSY;
    memset(s,0,sizeof(*s));s->base=base;s->end=end;s->layout=layout;
    s->private_tables=(uint64_t (*)[512])(base+layout.private_tables);
    s->user_tables=(uint64_t (*)[512])(base+layout.user_tables);
    s->native_stack=(uint8_t *)(base+layout.native_stack);s->api=(uint8_t *)(base+layout.api);
    s->exchange=(uint8_t *)(base+layout.exchange);s->user_stack=(uint8_t *)(base+layout.user_stack);
    s->image=(uint8_t *)(base+layout.image);
    /* The caller hands over cleared memory. A thread kept across a quick
     * power-off already stands on its native stack, so that part stays as it is. */
#ifndef FX_HOT_RESUME
    memset(s->native_stack,0,layout.native_stack_bytes);
#endif
    memset(s->user_stack,0,layout.user_stack_bytes);
    memset(s->api,0,4096u);memset(s->exchange,0,EXCHANGE);
    s->exec.diagnostics.magic=0x465a3953u;s->exec.diagnostics.version=1u;
    *buffers=(FxZ63SessionBuffers){s->api,s->exchange,s->native_stack,EXCHANGE,layout.native_stack_bytes,&s->stage.loader.module,s->image,layout.image_bytes};
    *out=s;return FX_OK;
}
static FxResult user_view(FxZ63ModuleSession *s) {
    FxResult r=fx_z63_space_init(&s->user_space,s->user_tables,s->layout.tables,s,identity);
    if(r!=FX_OK)return r;
    uintptr_t trampoline=(uintptr_t)fx_z63_user_return;
    if((trampoline&4095u) || trampoline<s->image_bounds.port_rx_begin ||
       trampoline>s->image_bounds.port_rx_end-4096u)return FX_CAPABILITY;
    for(uintptr_t va=s->base;va<s->end;va+=4096u) {
        uint32_t flags=FX_Z63_MAP_READ|FX_Z63_MAP_WRITE;
        if(va==(uintptr_t)s->user_stack-4096u || va==(uintptr_t)s->user_stack+s->layout.user_stack_bytes)continue;
        if(va==(uintptr_t)s->api)flags=FX_Z63_MAP_READ|FX_Z63_MAP_USER;
        else if((va>=(uintptr_t)s->exchange && va<(uintptr_t)s->exchange+EXCHANGE) ||
                (va>=(uintptr_t)s->user_stack && va<(uintptr_t)s->user_stack+s->layout.user_stack_bytes))flags|=FX_Z63_MAP_USER;
        else if(va>=(uintptr_t)s->image && va<(uintptr_t)s->image+s->layout.image_bytes) {
            uint64_t pte=s->arena.expected[(va-(uintptr_t)s->image)/4096u];if(!pte)continue;
            flags=FX_Z63_MAP_READ|FX_Z63_MAP_USER;
            if(!(pte&(UINT64_C(1)<<7)))flags|=FX_Z63_MAP_WRITE;
            if(!(pte&FX_EXEC_PXN))flags|=FX_Z63_MAP_EXECUTE;
        }
        r=fx_z63_space_map(&s->user_space,va,4096u,flags);if(r!=FX_OK)return r;
    }
    r=map_images(&s->user_space,VIEW_USER,&s->image_bounds,s);if(r!=FX_OK)return r;
    return fx_z63_space_seal(&s->user_space,&s->user_root);
}
static int operation(FxZ63ExecContext *context) {
    FxZ63ModuleSession *s=(FxZ63ModuleSession *)context;FxResult r;
    if(s->operation==0u) {
        r=fx_exec_bind(&s->arena,(uintptr_t)s->image,(uintptr_t)s->image,s->layout.image_bytes,s->image_leaf,
            (FxExecStorage){(uint64_t *)(s->base+s->layout.expected),(uint64_t *)(s->base+s->layout.staging),s->layout.image_bytes/4096u});
        if(r==FX_OK)r=fx_loader_activate_mapped(&s->stage.loader,&s->arena,now());
        if(r==FX_OK)r=user_view(s);
        if(r==FX_OK)r=fx_execution_idle(&s->stage.loader.runtime,now());
        return (int)r;
    }
    uint64_t clock=now();if(clock==UINT64_MAX)return FX_CAPABILITY;
    if(s->exec.active_ticks>=s->exec.active_limit)return FX_TIMEOUT;
    r=fx_exec_live(&s->arena);if(r!=FX_OK)return (int)r;
    r=fx_heartbeat(&s->stage.loader.runtime,clock);if(r!=FX_OK)return (int)r;
    s->module_result=fx_z63_user_call((uintptr_t)s->image+s->stage.loader.module.entry_offset,
        s->api,s->user_root,(uintptr_t)s->user_stack+s->layout.user_stack_bytes,&s->exec);
    if(s->exec.active_ticks>=s->exec.active_limit)return FX_TIMEOUT;
    if(s->exec.continuation[34])return FX_INTERRUPTED;
    clock=now();
    r=fx_release(&s->stage.loader.runtime,s->lease,clock);
    if(r==FX_OK)r=fx_execution_idle(&s->stage.loader.runtime,clock);
    return (int)r;
}
static int worker_stack(const FxZ63ModuleSession *s) {
    uintptr_t sp;__asm__ volatile("mov %0,sp":"=r"(sp));
    /* The private view contains only this owned native stack. Check while
     * the original tables are active, before entering the architectural gate.
     * Reserve room for nested plan/walk/exception frames, not just the SP. */
    return !(sp&15u) && sp>=(uintptr_t)s->native_stack+16384u &&
           sp<=(uintptr_t)s->native_stack+s->layout.native_stack_bytes;
}
static void *load_allocate(void *context,uint32_t bytes) {
    /* The original Heap pool (index 1) holds temporary, non-executable file
     * bytes. Retained sessions/images keep the separate General pool. */
    (void)context;return FN(UINT64_C(0x40d32d00),void *(*)(uint32_t,uint32_t))(bytes,1u);
}
static void load_release(void *context,void *data) {
    (void)context;FN(UINT64_C(0x40d32d40),void (*)(void *))(data);
}
static FxResult finish_session_load(FxZ63ModuleSession *s,FxResult r,uint64_t caps) {
    if(r==FX_OK)r=fx_loader_source_released(&s->stage.loader);
    if(r==FX_OK && s->stage.loader.module.entry_abi!=FX_MODULE_ENTRY_SERVICES)r=FX_CAPABILITY;
    if(r==FX_OK && s->stage.loader.module.explicit_stacks &&
       (s->stage.loader.module.stacks.native_bytes!=s->layout.native_stack_bytes ||
        s->stage.loader.module.stacks.user_bytes!=s->layout.user_stack_bytes))r=FX_INTEGRITY;
    if(r==FX_OK) {
        fx_core_image_bounds(&s->image_bounds);
        r=fx_z63_space_init(&s->private_space,s->private_tables,s->layout.tables,s,identity);
    }
    if(r==FX_OK)r=fx_z63_space_map(&s->private_space,s->base,s->layout.bytes,FX_Z63_MAP_READ|FX_Z63_MAP_WRITE);
    if(r==FX_OK)r=map_images(&s->private_space,VIEW_KERNEL,&s->image_bounds,s);
    if(r==FX_OK) {s->image_leaf=image_leaf(s);if(!s->image_leaf)r=FX_CAPABILITY;}
    if(r==FX_OK)r=fx_z63_space_seal(&s->private_space,&s->private_root);
    /* Q0..Q31 are saved and restored around every EL0 call in any case; EL0 may
     * use them only when the module asks for them and the Port offers them. */
    s->exec.simd_enabled=(((s->stage.loader.module.required_capabilities|s->stage.loader.module.optional_capabilities)&caps&FX_SDK_SIMD)!=0u)?1u:0u;
    if(r==FX_OK){s->phase=STAGED;s->operation=0u;r=fx_z63_exec_call(&s->exec,s->private_root,operation);}
    if(r==FX_OK && !s->exec.diagnostics.faults)s->phase=READY;else r=fail(s,r==FX_OK?FX_INTEGRITY:r);
    s->busy=0u;return r;
}
FxResult fx_z63_session_load(FxZ63ModuleSession *s,const char *native_path,const char *logical_path,
                           uint32_t bytes,const uint8_t digest[32],uint64_t caps) {
    if(!s || s->closed || s->busy || s->phase!=EMPTY)return FX_STATE;
    if(!worker_stack(s))return fail(s,FX_CAPABILITY);
    s->busy=1u;uint64_t clock=now();
    FxResult r=clock==UINT64_MAX?FX_CAPABILITY:fx_module_load_buffer_open(&s->load_buffer,
        (FxIndexMemory){0,load_allocate,load_release},s->layout.package_bytes);
    if(r==FX_OK)r=fx_z63_module_stage(&s->stage,native_path,logical_path,bytes,digest,caps,
        s->load_buffer.data,s->load_buffer.bytes,s->load_buffer.data,s->layout.package_bytes,s->image,s->layout.image_bytes,clock);
    FxResult cleanup=fx_module_load_buffer_finish(&s->load_buffer,&s->stage.file,&s->stage.loader.card,r);
    if(r==FX_OK)r=cleanup;
    return finish_session_load(s,r,caps);
}
FxResult fx_z63_session_load_memory(FxZ63ModuleSession *s,const uint8_t *package_data,
                                  uint32_t bytes,const uint8_t expected_sha256[32],
                                  uint64_t caps) {
    if(!s || s->closed || s->busy || s->phase!=EMPTY)return FX_STATE;
    if(!worker_stack(s))return fail(s,FX_CAPABILITY);
    s->busy=1u;uint64_t clock=now();
    FxResult r=clock==UINT64_MAX?FX_CAPABILITY:fx_z63_module_stage_memory(
        &s->stage,package_data,bytes,expected_sha256,caps,s->image,s->layout.image_bytes,clock);
    return finish_session_load(s,r,caps);
}
FxResult fx_z63_session_retry_load(FxZ63ModuleSession *s) {
    if(!s || s->closed || s->busy || s->phase==READY || s->exec.continuation[34])
        return FX_STATE;
    if(s->stage.file.close_error!=0)
        return FX_CLOSE;
    memset(&s->stage,0,sizeof(s->stage));
    memset(&s->load_buffer,0,sizeof(s->load_buffer));
    memset(&s->exec.diagnostics,0,sizeof(s->exec.diagnostics));
    s->phase=EMPTY;
    s->private_root=0u;
    s->user_root=0u;
    s->image_leaf=0;
    return FX_OK;
}
static FxResult arm_budget(FxZ63ModuleSession *s,uint64_t allowance_ms) {
    if(!allowance_ms)allowance_ms=1u;
    /* Deadlines are short (worker grace is 200 ms); cap so the frequency
     * multiply below cannot overflow even with an unexpected caller value. */
    if(allowance_ms>1000u)allowance_ms=1000u;
    uint64_t frequency;__asm__ volatile("mrs %0,cntfrq_el0":"=r"(frequency));
    if(!frequency || frequency>UINT32_MAX)return FX_CAPABILITY;
    uint64_t ticks=frequency*allowance_ms/1000u;
    if(!ticks)ticks=1u;
    if(!s->exec.continuation[34])s->exec.active_ticks=0u;
    if(ticks>UINT64_MAX-s->exec.active_ticks)ticks=UINT64_MAX-s->exec.active_ticks;
    s->exec.active_limit=s->exec.active_ticks+ticks;
    return FX_OK;
}
static int lease_live(const FxRuntime *r,FxLease lease) {
    if(!lease.id || lease.generation!=r->generation)return 0;
    for(uint32_t i=0u;i<FX_MAX_LEASES;++i)
        if(r->leases[i].id==lease.id && r->leases[i].generation==lease.generation)return 1;
    return 0;
}
static FxResult session_invoke_ex(FxZ63ModuleSession *s,uint32_t budget,uint64_t grace_deadline,
                                  int has_grace,int *result) {
    if(!s || !result || (!has_grace && (!budget || budget>100u)))return FX_ARGUMENT;
    *result=0;if(s->closed || s->busy || s->phase!=READY)return FX_STATE;
    if(!worker_stack(s))return fail(s,FX_CAPABILITY);
    const FxModuleServices *api=(const FxModuleServices *)s->api;
    if(api->abi!=FX_ABI || api->bytes<sizeof(*api) || api->bytes>4096u || api->context || api->log)return fail(s,FX_ARGUMENT);
    uint64_t clock=now();if(clock==UINT64_MAX || (!has_grace && clock>UINT64_MAX-budget))return fail(s,FX_CAPABILITY);
    if(has_grace && clock>=grace_deadline)return FX_TIMEOUT;
    s->busy=1u;FxResult r=FX_OK;
    int entered=0;
    if(!s->exec.continuation[34]) {
        r=fx_execution_resume(&s->stage.loader.runtime,clock);
        if(r==FX_OK)
            r=fx_acquire(&s->stage.loader.runtime,s->stage.loader.runtime.generation,clock,&s->lease);
        if(r==FX_OK)r=arm_budget(s,has_grace?(grace_deadline>clock?grace_deadline-clock:1u):(uint64_t)budget);
    } else if(has_grace) {
        r=arm_budget(s,grace_deadline>clock?grace_deadline-clock:1u);
    }
    s->operation=1u;
    if(r==FX_OK) {entered=1;r=fx_z63_exec_call(&s->exec,s->private_root,operation);}
    if(r==FX_OK && s->exec.diagnostics.faults)r=FX_INTEGRITY;
    if(r==FX_OK)*result=s->module_result;
    else if(has_grace && entered && r==FX_TIMEOUT && s->stage.loader.runtime.phase!=FX_PANIC) {
        /* Grace deadline expired: treat a slow cooperative return as a clean
         * stop. Release the lease only when no continuation remains; a live
         * continuation keeps its invocation state retained until reboot. */
        if(!s->exec.continuation[34] && lease_live(&s->stage.loader.runtime,s->lease)) {
            uint64_t rel_clock=now();
            FxResult cr=rel_clock==UINT64_MAX?FX_CAPABILITY:fx_release(&s->stage.loader.runtime,s->lease,rel_clock);
            if(cr==FX_OK)cr=fx_execution_idle(&s->stage.loader.runtime,rel_clock);
            if(cr!=FX_OK)r=fail(s,cr);
        }
    } else if(r!=FX_INTERRUPTED)r=fail(s,r);
    s->busy=0u;return r;
}
FxResult fx_z63_session_invoke(FxZ63ModuleSession *s,uint32_t budget,int *result) {
    return session_invoke_ex(s,budget,0u,0,result);
}
FxResult fx_z63_session_invoke_grace(FxZ63ModuleSession *s,uint64_t deadline_ms,int *result) {
    return session_invoke_ex(s,0u,deadline_ms,1,result);
}
int fx_z63_session_pending(const FxZ63ModuleSession *s){return s && s->exec.continuation[34]!=0;}
const uint8_t *fx_z63_session_package_digest(const FxZ63ModuleSession *s) {
    return s && s->phase>=READY?s->stage.digest:0;
}
FxResult fx_z63_session_close(FxZ63ModuleSession *s) {
    if(!s)return FX_ARGUMENT;
    if(s->busy)return FX_BUSY;
    s->closed=1u;s->retained=1u;if(s->phase!=FAILED)s->phase=CLOSED;
    return FX_OK; /* Admission closed; native services/DMA still require their own stop ACK. */
}
typedef struct {const FxImageBounds *bounds;uintptr_t begin,end;} LentPages;
static uintptr_t lent_page(void *context,uintptr_t va,uint32_t flags) {
    const LentPages *p=context;return translate(p->begin,p->end,p->bounds,va,flags);
}
FxResult fx_z63_session_lend(FxZ63ModuleSession *s,uintptr_t address,uint32_t bytes,int add) {
    if(!s || !bytes || ((address|bytes)&4095u))return FX_ARGUMENT;
    if(s->busy || !s->user_root)return FX_STATE;
    if(!add) {
        const FxResult r=fx_z63_space_unlend(&s->user_space,&s->loan,address,bytes);
        if(r==FX_OK && !s->loan.pages && s->loan.memory) {
            fx_card_boot_release(0,s->loan.memory);s->loan.memory=0;s->loan.tables=0;
        }
        return r;
    }
    if(s->closed || s->phase!=READY)return FX_STATE;
    if(!s->loan.memory) {
        /* Room for the leaf tables; goes back with the last page. */
        s->loan.memory=fx_card_boot_allocate(0,(FX_Z63_LOAN_BLOCKS+1u)*4096u);
        if(!s->loan.memory)return FX_BUDGET;
        s->loan.tables=(uint64_t (*)[512])align((uintptr_t)s->loan.memory);
    }
    LentPages pages={&s->image_bounds,address,address+bytes};
    const FxResult r=fx_z63_space_lend(&s->user_space,&s->loan,address,bytes,&pages,lent_page);
    if(r!=FX_OK && !s->loan.pages) {
        fx_card_boot_release(0,s->loan.memory);s->loan.memory=0;s->loan.tables=0;
    }
    return r;
}
const uint32_t fx_native_load_buffer_metadata[]={0x46584c42u,1u,
    offsetof(FxZ63ModuleSession,load_buffer),offsetof(FxModuleLoadBuffer,data),offsetof(FxModuleLoadBuffer,bytes),
    offsetof(FxModuleLoadBuffer,peak),offsetof(FxModuleLoadBuffer,released_bytes),offsetof(FxModuleLoadBuffer,releases),
    offsetof(FxModuleLoadBuffer,retained),offsetof(FxZ63ModuleSession,layout)+offsetof(FxExecLayout,bytes),
    offsetof(FxZ63ModuleSession,layout)+offsetof(FxExecLayout,package_bytes),sizeof(FxModuleLoadBuffer),
    offsetof(FxZ63ModuleSession,stage)+offsetof(FxZ63ModuleStage,loader)+offsetof(FxLoader,runtime)+offsetof(FxRuntime,reserved_bytes),
    offsetof(FxZ63ModuleSession,stage)+offsetof(FxZ63ModuleStage,loader)+offsetof(FxLoader,source_reserved),
    offsetof(FxZ63ModuleSession,stage)+offsetof(FxZ63ModuleStage,loader)+offsetof(FxLoader,card)+offsetof(FxCardReceipt,verified)};
const FxZ63ExecDiagnostics *fx_z63_session_diagnostics(const FxZ63ModuleSession *s){return s?&s->exec.diagnostics:0;}
uint64_t fx_z63_session_source_error(const FxZ63ModuleSession *s) {
    return s?((uint64_t)s->stage.file.native_error<<32)|s->stage.file.close_error:UINT64_MAX;
}

/* Read-only stack high-water estimate. Both stacks were zeroed at init and
 * grow downwards, so the lowest non-zero byte is the deepest write seen; a
 * slot later overwritten with zero makes this a lower bound, never a
 * candidate for shrinking below the measured value without headroom. */
static uint32_t water(const uint8_t *stack,uint32_t bytes) {
    if(!stack || !bytes)return 0u;
    for(uint32_t at=0u;at<bytes;++at)if(stack[at])return bytes-at;
    return 0u;
}
void fx_z63_session_stack_water(const FxZ63ModuleSession *s,uint32_t *native_used,uint32_t *user_used) {
    if(!s)return;
    if(native_used)*native_used=water(s->native_stack,s->layout.native_stack_bytes);
    if(user_used)*user_used=water(s->user_stack,s->layout.user_stack_bytes);
}
