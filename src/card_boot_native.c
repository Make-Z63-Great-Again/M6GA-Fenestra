#ifdef FX_BOOT_ROUTE_DRIVE
#include "platform/z63_c201/port_drive.h"
#endif
#include "card_boot_profile.h"
#include "fenestra_weak.h"
#include "card_boot_native.h"
#ifdef FX_HOT_RESUME
#include "platform/z63_c201/hot_resume.h"
#endif
#include "fenestra_memory.h"
#include "fenestra_mmu_context.h"
#include "native_translation_impl.h"
#include <stdatomic.h>

FX_WEAK_DECL(int, fx_z63_port_media_removed, (void));
FX_WEAK_DECL(void, fx_z63_port_card_io_rejected, (void));
#ifndef FX_Z63_DEV_DIAG
#if defined(__aarch64__)
#define FX_Z63_DEV_DIAG 0
#else
#define FX_Z63_DEV_DIAG 1
#endif
#endif
#if FX_Z63_DEV_DIAG
FX_WEAK_DECL(void, fx_z63_card_io_note, (uint32_t kind, uint32_t bytes, uint32_t ms));
#endif
static int runtime_media_removed(void) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_port_media_removed) && fx_z63_port_media_removed();
}
static void note_rejected_io(void) {
    if (FX_WEAK_HOOK_PRESENT(fx_z63_port_card_io_rejected)) fx_z63_port_card_io_rejected();
}
#if defined(FX_CARD_TEST_PACE_MS) && FX_CARD_TEST_PACE_MS > 0
static _Atomic uint32_t s_test_card_lock;
static void test_card_pace_enter(void) {
    while (atomic_exchange_explicit(&s_test_card_lock, 1u, memory_order_acquire))
        (void)fx_card_boot_wait_ms(0, 1u);
    (void)fx_card_boot_wait_ms(0, (uint32_t)FX_CARD_TEST_PACE_MS);
}
static void test_card_pace_exit(void) {
    atomic_store_explicit(&s_test_card_lock, 0u, memory_order_release);
}
#else
static inline void test_card_pace_enter(void) {}
static inline void test_card_pace_exit(void) {}
#endif
#ifdef FX_BOOT_Z63
#include "platform/z63_c201/z63_boot_read.h"
#endif

#define NATIVE(address,type) ((type)(uintptr_t)(address))

#ifndef FX_BOOT_MAX_DRIVE_INDEX
#define FX_BOOT_MAX_DRIVE_INDEX 7u
#endif
#ifndef FX_BOOT_MOUNT_PENDING_0
#define FX_BOOT_MOUNT_PENDING_0 UINT32_C(0x80001002)
#endif
#ifndef FX_BOOT_MOUNT_PENDING_1
#define FX_BOOT_MOUNT_PENDING_1 UINT32_C(0x80001003)
#endif
#ifndef FX_BOOT_MOUNT_PENDING_2
/* Verified in stock drive_status uninitialized path across EXPEED 7 firmwares:
 * ZR 0x40913678, Z9 0x408c066c, Z6III 0x4090cbac all execute
 * `add w0, w8, #2; ret` on w8 = 0x80001003, yielding 0x80001005. */
#define FX_BOOT_MOUNT_PENDING_2 UINT32_C(0x80001005)
#endif

#if defined(FX_BOOT_Z63) || defined(FX_BOOT_DRIVE_STATE_ADDRESS)
/* Z6III: early drive probes can report ready before the filesystem is live.
 * Poll the control-page latch set when the stock CardMountComplete event
 * arrives, so the worker never opens files prematurely. */
static FxCardMountState single_drive_state(char letter) {
    (void)letter;
    if(!fx_card_boot_control_ready())return FX_CARD_MOUNT_PENDING;
    const uintptr_t alias=fx_card_boot_active_alias();
    if(!alias)return FX_CARD_MOUNT_PENDING;
    const uint32_t latch=*(const volatile uint32_t *)(uintptr_t)(alias+48u);
    if(latch==FX_BOOT_MOUNT_READY)return FX_CARD_MOUNT_READY;
    if(latch==FX_BOOT_MOUNT_FAILED)return FX_CARD_MOUNT_FAILED;
    return FX_CARD_MOUNT_PENDING;
}
#else
static FxCardMountState single_drive_state(char letter) {
    const char spec[3]={letter,':','\0'};
    uint32_t drive=NATIVE(FX_BOOT_DRIVE_INDEX,uint32_t (*)(const char *))(spec);
    if((drive&UINT32_C(0x80000000)) || drive>FX_BOOT_MAX_DRIVE_INDEX)return FX_CARD_MOUNT_PENDING;
    uint32_t status=NATIVE(FX_BOOT_DRIVE_STATUS,uint32_t (*)(uint32_t))(drive);
    if(status==0u)return FX_CARD_MOUNT_READY;
    if(status==FX_BOOT_MOUNT_PENDING_0 || status==FX_BOOT_MOUNT_PENDING_1 ||
       status==FX_BOOT_MOUNT_PENDING_2)
        return FX_CARD_MOUNT_PENDING;
    return FX_CARD_MOUNT_FAILED;
}
#endif

/* Slot 0 exclusive boot: only query FX_BOOT_DRIVE; never probe or wait on secondary slots. */
FxCardMountState fx_card_boot_mount_state(void *context) {
    (void)context;
    return single_drive_state((char)FX_BOOT_DRIVE);
}

uint64_t fx_card_boot_clock_ms(void *unused) {
    (void)unused;
    uint64_t ticks,frequency;
    __asm__ volatile("isb; mrs %0,cntpct_el0; mrs %1,cntfrq_el0":"=&r"(ticks),"=r"(frequency));
    if(!frequency || frequency>UINT64_MAX/1000u)return 0u;
    return (ticks/frequency)*1000u+((ticks%frequency)*1000u)/frequency;
}

FxResult fx_card_boot_wait_ms(void *unused,uint32_t ticks) {
    (void)unused;
    return NATIVE(FX_BOOT_DELAY,int32_t (*)(uint32_t))(ticks)?FX_IO:FX_OK;
}

void *fx_card_boot_allocate(void *unused,uint32_t bytes) {
    (void)unused;
#ifdef FX_HOT_RESUME
    void *memory=fx_hot_heap_reuse(bytes);
    if(memory)return memory;
    memory=NATIVE(FX_BOOT_ALLOCATE,void *(*)(uint32_t,uint32_t))(bytes,0u);
    fx_hot_heap_note(memory,bytes);
    return memory;
#else
    return NATIVE(FX_BOOT_ALLOCATE,void *(*)(uint32_t,uint32_t))(bytes,0u);
#endif
}

void fx_card_boot_release(void *unused,void *memory) {
    (void)unused;
#ifdef FX_HOT_RESUME
    fx_hot_heap_forget(memory);
#endif
    NATIVE(FX_BOOT_FREE,void (*)(void *))(memory);
}

int32_t fx_card_boot_open(void *context,const char *path,uint32_t mode) {
    (void)context;
    if (runtime_media_removed()) { note_rejected_io(); return -1; }
    if(mode!=FX_TEXT_READ || !path)return -1;
#ifdef FX_BOOT_ROUTE_DRIVE
    const char active = z63_port_drive();
    const char drv = (path[0] >= 'a' && path[0] <= 'z') ? (char)(path[0] - 32) : path[0];
    if ((drv != active && drv != (char)FX_BOOT_DRIVE) || path[1] != ':') return -1;
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(active, path, routed);
    if (!path) return -1;
    const char final_drv = (path[0] >= 'a' && path[0] <= 'z') ? (char)(path[0] - 32) : path[0];
    if (final_drv != active) return -1;
#else
    /* Reject any non-slot-0 boot path during loader/Core bootstrap. */
    if(path[0]!=(char)FX_BOOT_DRIVE || path[1]!=':')return -1;
#endif
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) ? fx_card_boot_clock_ms(0) : 0u;
#endif
    test_card_pace_enter();
    const int32_t fd=NATIVE(FX_BOOT_OPEN,int32_t (*)(const char *,uint32_t,uint32_t))(path,0u,0u);
    test_card_pace_exit();
#if FX_Z63_DEV_DIAG
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note))
        fx_z63_card_io_note(0u, 0u, (uint32_t)(fx_card_boot_clock_ms(0) - t0));
#endif
#ifdef FX_BOOT_TRACE_STAGE
    {   const uintptr_t a=fx_card_boot_active_alias();
        if(a) *(volatile uint32_t *)(uintptr_t)(a+60u)=(uint32_t)fd; }
#endif
    return fd;
}

uint32_t fx_card_boot_read_native(void *unused,int32_t fd,void *buffer,uint32_t bytes,uint32_t *actual) {
    (void)unused;
    if (runtime_media_removed()) {
        note_rejected_io();
        if (actual) *actual = 0u;
        return UINT32_C(0x80000001);
    }
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) ? fx_card_boot_clock_ms(0) : 0u;
#endif
    test_card_pace_enter();
#ifdef FX_BOOT_Z63
    Z63NativeCardRead read=NATIVE(FX_BOOT_READ,Z63NativeCardRead);
    const uint32_t r=z63_boot_read(&read,fd,buffer,bytes,actual);
#else
    const uint32_t r=NATIVE(FX_BOOT_READ,uint32_t (*)(int32_t,void *,uint32_t,uint32_t *))(fd,buffer,bytes,actual);
#endif
    test_card_pace_exit();
#if FX_Z63_DEV_DIAG
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note))
        fx_z63_card_io_note(1u, (r == 0u && actual) ? *actual : 0u,
                            (uint32_t)(fx_card_boot_clock_ms(0) - t0));
#endif
#ifdef FX_BOOT_TRACE_STAGE
    {   const uintptr_t a=fx_card_boot_active_alias();
        volatile uint32_t *t=(volatile uint32_t *)(uintptr_t)(a+80u);
        if(a && !t[3]) { t[0]=r; t[1]=actual?*actual:0xffffffffu; t[2]=bytes; t[3]=1u; t[4]=(uint32_t)(uintptr_t)buffer; }
    }
#endif
    return r;
}

#ifdef FX_CARD_PORT_INPUTS
/* Port-only single-call read up to 4 MiB for BOOTPKG.BIN: C2.01 ipc_read
 * (0x402e3774) and direct_read (0x402e63b0) have no 64 KiB cap; stock itself
 * reads up to ~11 MiB in one call (0x40e484c4). Loader stays on z63_boot_read. */
uint32_t fx_card_boot_read_large(void *unused,int32_t fd,void *buffer,uint32_t bytes,uint32_t *actual) {
    (void)unused;
    if (actual) *actual = 0u;
    if (runtime_media_removed()) {
        note_rejected_io();
        return UINT32_C(0x80000001);
    }
    if (fd < 0 || !buffer || !bytes || bytes > (4u * 1024u * 1024u) || !actual)
        return UINT32_C(0x80000001);
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) ? fx_card_boot_clock_ms(0) : 0u;
#endif
    test_card_pace_enter();
    uint32_t got = UINT32_MAX;
    const uint32_t r=NATIVE(FX_BOOT_READ,uint32_t (*)(int32_t,void *,uint32_t,uint32_t *))(fd,buffer,bytes,&got);
    test_card_pace_exit();
    if (r == 0u && got <= bytes) *actual = got;
    else if (r == 0u) return UINT32_C(0x80000001);
#if FX_Z63_DEV_DIAG
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note))
        fx_z63_card_io_note(1u, (r == 0u) ? *actual : 0u,
                            (uint32_t)(fx_card_boot_clock_ms(0) - t0));
#endif
    return r;
}
#endif

uint32_t fx_card_boot_close(void *unused,int32_t fd) {
    (void)unused;
    if (runtime_media_removed()) { note_rejected_io(); return UINT32_C(0x80000001); }
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) ? fx_card_boot_clock_ms(0) : 0u;
#endif
    test_card_pace_enter();
    const uint32_t r = NATIVE(FX_BOOT_CLOSE,uint32_t (*)(int32_t))(fd);
    test_card_pace_exit();
#if FX_Z63_DEV_DIAG
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note))
        fx_z63_card_io_note(2u, 0u, (uint32_t)(fx_card_boot_clock_ms(0) - t0));
#endif
    return r;
}

#define PHYS_MASK UINT64_C(0x0000fffffffff000)

#ifndef FX_BOOT_DDR_MIN
#define FX_BOOT_DDR_MIN UINT64_C(0xa00000000)
#endif
#ifndef FX_BOOT_DDR_MAX
#define FX_BOOT_DDR_MAX UINT64_C(0xa40000000)
#endif

static int is_ddr_pa(uint64_t pa) {
    return pa>=FX_BOOT_DDR_MIN && pa<FX_BOOT_DDR_MAX;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static uint64_t boot_probe(uintptr_t va,uint64_t access) {
    return fx_translation_probe(va,access);
}

int fx_card_boot_control_ready(void) {
    uint64_t r=boot_probe(FX_BOOT_CONTROL_ADDRESS,FX_TRANSLATE_EL1_READ);
    return !(r&1u) && is_ddr_pa(r&PHYS_MASK);
}

uintptr_t fx_card_boot_active_alias(void) {
    if(fx_card_boot_control_ready()) {
        uint64_t stored=atomic_load_explicit(
            (const _Atomic uint64_t *)(uintptr_t)FX_BOOT_ALIAS_SLOT_ADDRESS,memory_order_acquire);
        if(stored && !(stored&(FX_BOOT_PAGE-1u)))return (uintptr_t)stored;
    }
    return (uintptr_t)FX_BOOT_ALIAS_ADDRESS;
}

static int is_aliased(uintptr_t address,uintptr_t alias) {
    uint64_t src=boot_probe(address,FX_TRANSLATE_EL1_READ);
    uint64_t dst=boot_probe(alias,FX_TRANSLATE_EL1_WRITE);
    return !(src&1u) && !(dst&1u) && is_ddr_pa(src&PHYS_MASK) && (src&PHYS_MASK)==(dst&PHYS_MASK);
}

int fx_card_boot_alias_live(uintptr_t address,uintptr_t alias) {
    if((address|alias)&(FX_BOOT_PAGE-1u))return 0;
    return is_aliased(address,alias);
}

uintptr_t fx_card_boot_select_alias(void) {
    if(fx_card_boot_control_ready()) {
        uint64_t stored=atomic_load_explicit(
            (const _Atomic uint64_t *)(uintptr_t)FX_BOOT_ALIAS_SLOT_ADDRESS,memory_order_acquire);
        if(stored && !(stored&(FX_BOOT_PAGE-1u)))return (uintptr_t)stored;
    }
    for(uint32_t i=0u;i<8u;++i) {
        uintptr_t cand=(uintptr_t)FX_BOOT_ALIAS_ADDRESS+(uintptr_t)i*UINT32_C(0x02000000);
        if(is_aliased(FX_BOOT_CONTROL_ADDRESS,cand))return cand;
        if((boot_probe(cand,FX_TRANSLATE_EL1_READ)&1u) &&
           (boot_probe(cand+FX_BOOT_PAGE,FX_TRANSLATE_EL1_READ)&1u) &&
           (boot_probe(cand+UINT32_C(0x10000),FX_TRANSLATE_EL1_READ)&1u) &&
           (boot_probe(cand+UINT32_C(0x50000),FX_TRANSLATE_EL1_READ)&1u) &&
           (boot_probe(cand+UINT32_C(0x100000),FX_TRANSLATE_EL1_READ)&1u))
            return cand;
    }
    return 0u;
}

void fx_card_boot_invalidate_tlb(void) {
    NATIVE(FX_BOOT_INVALIDATE_ALL,void (*)(void))();
}

enum { MMU_OP_ATTR=0u, MMU_OP_MAP=1u, MMU_OP_UNMAP=2u, MMU_OP_PROTECT=3u };

static uint64_t boot_irq_save(void) {
#if defined(__aarch64__)
    uint64_t daif;
    __asm__ volatile("mrs %0,daif; msr daifset,#3":"=r"(daif)::"memory");
    return daif;
#else
    return 0u;
#endif
}
static void boot_irq_restore(uint64_t daif) {
#if defined(__aarch64__)
    __asm__ volatile("msr daif,%0"::"r"(daif):"memory");
#else
    (void)daif;
#endif
}

#if defined(FX_BOOT_CTX_MAP) && defined(FX_BOOT_CTX_UNMAP) && defined(FX_BOOT_CTX_PROTECT) && defined(FX_BOOT_CTX_ATTRIBUTES)
static uint32_t norm_protect_mode(uint32_t a) {
    uint32_t mode=a&UINT32_C(0x9fffffff);
    if(mode&0x20u){if(mode&4u)mode&=~0x20u;else if(mode&8u)mode&=~8u;}
    return mode;
}
static int32_t ctx_op_one(uint32_t op,FxNativeMmuContext *src,uintptr_t root,
                          uintptr_t va,uint64_t len,uint64_t pa,uint32_t a,uint32_t *attr_io) {
    FxNativeMmuContext view=*src;
    uint32_t before[5];
    memcpy(before,src->allocated,sizeof(before));
    view.root=root;view.private_roots=0u;view.pages=fx_native_mmu_view_pages(src);
    uint32_t mode=(op==MMU_OP_PROTECT)?norm_protect_mode(a):(a&UINT32_C(0x9fffffff));
    uint32_t dev=(a>>30u)&1u;
    int32_t st;
    if(op==MMU_OP_ATTR)
        st=NATIVE(FX_BOOT_CTX_ATTRIBUTES,int32_t (*)(void *,uint64_t,uint32_t *,int32_t))(&view,va,attr_io,-1);
    else if(op==MMU_OP_MAP)
        st=NATIVE(FX_BOOT_CTX_MAP,int32_t (*)(void *,uint64_t,uint64_t,uint64_t,uint32_t,uint32_t,int32_t))(&view,va,len,pa,mode,dev,-1);
    else if(op==MMU_OP_UNMAP)
        st=NATIVE(FX_BOOT_CTX_UNMAP,int32_t (*)(void *,uint64_t,uint64_t,uint32_t,int32_t))(&view,va,len,1u,-1);
    else
        st=NATIVE(FX_BOOT_CTX_PROTECT,int32_t (*)(void *,uint64_t,uint64_t,uint32_t,uint32_t,int32_t))(&view,va,len,mode,0u,-1);
    if(op!=MMU_OP_ATTR) {
        /* Once fx_card_port_phase != 0, FX_BOOT_CTX_* is hooked by fx_card_nor_mmu_*_gate,
         * which already copies view.allocated back under the unified MMU spinlock.
         * Never XOR back: that flips concurrent 0->1 bits and deterministically undoes
         * hooked writes (C-03). Unhooked <2 MiB ops only set bits, so atomic OR is safe. */
        int hooked=0;
#ifdef FX_CARD_PORT_INPUTS
        extern _Atomic uint32_t fx_card_port_phase;
        hooked=(atomic_load_explicit(&fx_card_port_phase,memory_order_acquire)!=0u);
#endif
        if(!hooked) {
            uint32_t after[5];
            memcpy(after,view.allocated,sizeof(after));
            _Static_assert(sizeof(view.allocated)==sizeof(after),"allocated bitmap size");
            _Static_assert((offsetof(FxNativeMmuContext,allocated)%4u)==0u,"allocated bitmap alignment");
            for(uint32_t k=0u;k<5u;++k) {
                uint32_t added=after[k]&~before[k];
                if(added)__atomic_fetch_or((uint32_t *)(void *)&src->allocated[k*4u],added,__ATOMIC_RELEASE);
            }
        }
    }
    return st;
}
#endif

/* Unified multi-root MMU dispatcher (supports private_roots != 0, SL-09). */
static int32_t mmu_op(uint32_t op,uintptr_t va,uint64_t len,uint64_t pa,uint32_t *attr_io) {
#ifdef FX_BOOT_Z63
    if (op == MMU_OP_ATTR)
        return NATIVE(FX_BOOT_ATTRIBUTES,int32_t (*)(uintptr_t,uint32_t *))(va,attr_io);
    if (op == MMU_OP_MAP)
        return NATIVE(FX_BOOT_MAP,int32_t (*)(uintptr_t,uint64_t,uint64_t,uint32_t))(va,len,pa,*attr_io);
    if (op == MMU_OP_UNMAP)
        return NATIVE(FX_BOOT_UNMAP,int32_t (*)(uintptr_t,uint64_t))(va,len);
    for (uint64_t off = 0u; off < len; off += FX_BOOT_PAGE) {
        uint64_t translated = fx_translation_probe(va + off,FX_TRANSLATE_EL1_READ);
        uint64_t physical = translated & PHYS_MASK;
        if ((translated & 1u) || !is_ddr_pa(physical)) return -1;
        if (NATIVE(FX_BOOT_UNMAP,int32_t (*)(uintptr_t,uint64_t))(va + off,FX_BOOT_PAGE))
            return -1;
        if (NATIVE(FX_BOOT_MAP,int32_t (*)(uintptr_t,uint64_t,uint64_t,uint32_t))
                (va + off,FX_BOOT_PAGE,physical,*attr_io))
            return -1;
    }
    fx_card_boot_invalidate_tlb();
    return 0;
#else
    FxNativeMmuContext *src=(FxNativeMmuContext *)(uintptr_t)FX_BOOT_MMU_CONTEXT;
    if(!src->root || (src->root&(FX_BOOT_PAGE-1u)))return -1;
    uintptr_t roots[4]={src->root,0u,0u,0u};
    uint32_t count=1u;
    if(src->private_roots) {
        for(uint32_t i=0u;i<3u;++i) {
            uintptr_t r=src->roots[i];
            if(!r)continue;
            if(r&(FX_BOOT_PAGE-1u))return -1;
            uint32_t dup=0u;
            for(uint32_t j=0u;j<count;++j)if(roots[j]==r)dup=1u;
            if(!dup)roots[count++]=r;
        }
    }
    uint32_t n=(op==MMU_OP_ATTR)?1u:count;
    uint32_t a=attr_io?*attr_io:0u;
    uint32_t prev_attrs[4]={0u,0u,0u,0u};
#if defined(FX_BOOT_CTX_MAP) && defined(FX_BOOT_CTX_UNMAP) && defined(FX_BOOT_CTX_PROTECT) && defined(FX_BOOT_CTX_ATTRIBUTES)
    if(op==MMU_OP_PROTECT && n>1u) {
        for(uint32_t i=0u;i<n;++i)
            if(ctx_op_one(MMU_OP_ATTR,src,roots[i],va,0u,0u,0u,&prev_attrs[i]))return -1;
    }
#endif
    int32_t err=0;
    for(uint32_t i=0u;i<n;++i) {
#if defined(FX_BOOT_CTX_MAP) && defined(FX_BOOT_CTX_UNMAP) && defined(FX_BOOT_CTX_PROTECT) && defined(FX_BOOT_CTX_ATTRIBUTES)
        int32_t st=ctx_op_one(op,src,roots[i],va,len,pa,a,attr_io);
#else
        (void)prev_attrs;
        int32_t st=-1;
        if(count>1u)return -1;
        if(op==MMU_OP_ATTR)st=NATIVE(FX_BOOT_ATTRIBUTES,int32_t (*)(uintptr_t,uint32_t *))(va,attr_io);
        else if(op==MMU_OP_MAP)st=NATIVE(FX_BOOT_MAP,int32_t (*)(uintptr_t,uint64_t,uint64_t,uint32_t))(va,len,pa,a);
        else if(op==MMU_OP_UNMAP)st=NATIVE(FX_BOOT_UNMAP,int32_t (*)(uintptr_t,uint64_t))(va,len);
#ifdef FX_BOOT_PROTECT
        else if(op==MMU_OP_PROTECT)st=NATIVE(FX_BOOT_PROTECT,int32_t (*)(uintptr_t,uint64_t,uint32_t))(va,len,a);
#endif
#endif
        if(st) {
            if(op==MMU_OP_UNMAP){if(!err)err=st;}
            else {
#if defined(FX_BOOT_CTX_MAP) && defined(FX_BOOT_CTX_UNMAP) && defined(FX_BOOT_CTX_PROTECT) && defined(FX_BOOT_CTX_ATTRIBUTES)
                for(uint32_t rb=i;rb>0u;--rb) {
                    int32_t rbs=ctx_op_one(op==MMU_OP_MAP?MMU_OP_UNMAP:MMU_OP_PROTECT,src,roots[rb-1u],va,len,0u,
                                           prev_attrs[rb-1u],0);
                    if(rbs)st=rbs;
                }
#endif
                return st;
            }
        }
    }
    return err;
#endif
}

static int32_t mmu_attr_query(uintptr_t va,uint32_t *attr) { return mmu_op(MMU_OP_ATTR,va,0u,0u,attr); }
static int32_t mmu_map_all(uintptr_t va,uint64_t len,uint64_t pa,uint32_t attr) { return mmu_op(MMU_OP_MAP,va,len,pa,&attr); }
static int32_t mmu_unmap_all(uintptr_t va,uint64_t len) { return mmu_op(MMU_OP_UNMAP,va,len,0u,0); }
static int32_t mmu_protect_all(uintptr_t va,uint64_t len,uint32_t attr) { return mmu_op(MMU_OP_PROTECT,va,len,0u,&attr); }

/* Point one live page at another physical page. Other cores keep executing in
 * these pages, so there must be no moment without a valid translation: an
 * instruction fetch in that gap is a translation fault, which the stock kernel
 * answers with a register dump and power-off.
 *
 * The C2.01 map call (0x40170194 -> 0x40174ccc) splits a block if needed, then
 * overwrites the valid leaf with a single 64-bit store and broadcasts the TLB
 * invalidation. The stock protect call changes live pages the same way, so no
 * unmap comes first. Each core sees the old page or the new one. Callers have
 * the new page complete and cleaned to memory before the call. */
static int32_t mmu_replace_page(uintptr_t va,uint64_t pa,uint32_t attr) {
#ifndef FX_BOOT_Z63
    /* Overwriting a valid leaf is not verified for the other bodies. */
    int32_t st=mmu_unmap_all(va,FX_BOOT_PAGE);
    if(st)return st;
    fx_card_boot_invalidate_tlb();
#endif
    return mmu_map_all(va,FX_BOOT_PAGE,pa,attr);
}

static int overlaps_page(uintptr_t address,uint32_t bytes,uintptr_t target) {
    uintptr_t page=target&~(uintptr_t)(FX_BOOT_PAGE-1u);
    return page>=address && page<address+bytes;
}

/* Migrate a contiguous non-DDR range [address, address+bytes) to DDR backing.
 * Caller guarantees all pages in [address, address+bytes) are non-DDR. */
static FxResult migrate_span(uintptr_t address,uint32_t bytes,uint32_t executable,
                             const void *src_data,uint32_t src_bytes,int copy_existing) {
    if(copy_existing) {
        static const uintptr_t guarded[]={
            FX_BOOT_UNMAP,FX_BOOT_MAP,FX_BOOT_INVALIDATE_ALL
#ifdef FX_BOOT_CTX_MAP
            ,FX_BOOT_CTX_MAP,FX_BOOT_CTX_UNMAP,FX_BOOT_CTX_PROTECT
#endif
        };
        for(uint32_t g=0u;g<(uint32_t)(sizeof(guarded)/sizeof(guarded[0]));++g)
            if(overlaps_page(address,bytes,guarded[g]))return FX_CAPABILITY;
    }
    uint32_t orig_attr=0u;
    if(mmu_attr_query(address,&orig_attr))
        return FX_CAPABILITY;
    void *raw=fx_card_boot_allocate(0,bytes+FX_BOOT_PAGE-1u);
    if(!raw)return FX_BUDGET;
    uintptr_t ddr=((uintptr_t)raw+(FX_BOOT_PAGE-1u))&~(uintptr_t)(FX_BOOT_PAGE-1u);
    for(uint32_t off=0u;off<bytes;off+=FX_BOOT_PAGE) {
        uint64_t w=boot_probe(ddr+off,FX_TRANSLATE_EL1_WRITE);
        if((w&1u) || !is_ddr_pa(w&PHYS_MASK)){fx_card_boot_release(0,raw);return FX_CAPABILITY;}
    }
    /* Query normal kernel DDR attributes from `ddr` (NOT SPI NOR XIP `address`)
     * to prevent mismatched cacheability/shareability aliasing (P1-02). */
    uint32_t ddr_attr=0u;
    if(mmu_attr_query(ddr,&ddr_attr)) {
        fx_card_boot_release(0,raw);return FX_CAPABILITY;
    }
    if(src_data) {
        memcpy((void *)ddr,src_data,src_bytes);
        if(src_bytes<bytes)memset((void *)(ddr+src_bytes),0,bytes-src_bytes);
    } else if(copy_existing) {
        memcpy((void *)ddr,(const void *)address,bytes);
    } else {
        memset((void *)ddr,0,bytes);
    }
    fx_card_boot_clean(ddr,bytes);
    uint64_t irq_state=boot_irq_save();
    if(mmu_unmap_all(address,bytes)) {
        boot_irq_restore(irq_state);
        fx_card_boot_release(0,raw);return FX_IO;
    }
    fx_card_boot_invalidate_tlb();
    uint32_t perm=(ddr_attr&~3u)|(executable?3u:1u);
    /* Coalesce physically contiguous DDR runs to minimize map calls. */
    for(uint32_t off=0u;off<bytes;) {
        uint64_t run_pa=boot_probe(ddr+off,FX_TRANSLATE_EL1_READ)&PHYS_MASK;
        uint32_t run_len=FX_BOOT_PAGE;
        while(off+run_len<bytes) {
            uint64_t next_pa=boot_probe(ddr+off+run_len,FX_TRANSLATE_EL1_READ)&PHYS_MASK;
            if(next_pa!=run_pa+run_len)break;
            run_len+=FX_BOOT_PAGE;
        }
        if(mmu_map_all(address+off,run_len,run_pa,perm)) {
            /* Unmap any already-remapped DDR prefix before restoring identity XIP PA (C-03). */
            int32_t rb=0;
            if(off>0u) {
                rb=mmu_unmap_all(address,off);
                fx_card_boot_invalidate_tlb();
            }
            if(!rb)rb=mmu_map_all(address,bytes,(uint64_t)address,orig_attr);
            fx_card_boot_invalidate_tlb();
            if(executable)fx_card_boot_sync_instructions();
            boot_irq_restore(irq_state);
            if(!rb)fx_card_boot_release(0,raw);
            return FX_IO;
        }
        off+=run_len;
    }
    fx_card_boot_invalidate_tlb();
    if(executable)fx_card_boot_sync_instructions();
    boot_irq_restore(irq_state);
    return FX_OK;
}

static FxResult ensure_ddr_common(uintptr_t address,uint32_t bytes,uint32_t executable,
                                  const void *src_data,uint32_t src_bytes,int copy_existing) {
    if(!bytes || ((address|bytes)&(FX_BOOT_PAGE-1u)) || (src_data && src_bytes>bytes))return FX_ARGUMENT;
    uint32_t ddr_pages=0u,total_pages=bytes/FX_BOOT_PAGE;
    for(uint32_t off=0u;off<bytes;off+=FX_BOOT_PAGE) {
        uint64_t r=boot_probe(address+off,FX_TRANSLATE_EL1_READ);
        if(!(r&1u) && is_ddr_pa(r&PHYS_MASK))++ddr_pages;
    }
    if(ddr_pages==total_pages)return src_data?FX_BUSY:FX_OK;
    if(ddr_pages==0u)return migrate_span(address,bytes,executable,src_data,src_bytes,copy_existing);
    /* Mixed span: refuse direct src_data write so copy_at() falls back to
     * per-page alias writes without wiping XIP pages. */
    if(src_data)return FX_BUSY;
    for(uint32_t off=0u;off<bytes;off+=FX_BOOT_PAGE) {
        uint64_t r=boot_probe(address+off,FX_TRANSLATE_EL1_READ);
        if(!(r&1u) && is_ddr_pa(r&PHYS_MASK))continue;
        FxResult mr=migrate_span(address+off,FX_BOOT_PAGE,executable,0,0u,copy_existing);
        if(mr!=FX_OK)return mr;
    }
    return FX_OK;
}

#ifndef FX_BOOT_PAGE_UNDO_LIMIT
#define FX_BOOT_PAGE_UNDO_LIMIT 384u
#endif

typedef struct {
    uintptr_t va;
    uint64_t pa;
    uint32_t attr;
    uint8_t restored;
} FxBootPageUndo;

static FxBootPageUndo k_page_undo[FX_BOOT_PAGE_UNDO_LIMIT];
static uint32_t k_page_undo_count;
static _Atomic uint32_t k_page_undo_lock;
static _Atomic uint32_t k_page_undo_restoring;

/* Bounded: shutdown must never spin forever behind a stuck writer. */
static int page_undo_lock(void) {
    for(uint32_t i=0u;i<50u;++i) {
        if(!atomic_exchange_explicit(&k_page_undo_lock,1u,memory_order_acquire))return 1;
        if(fx_card_boot_wait_ms(0,1u)!=FX_OK)break;
    }
    return !atomic_exchange_explicit(&k_page_undo_lock,1u,memory_order_acquire);
}

static void page_undo_unlock(void) {
    atomic_store_explicit(&k_page_undo_lock,0u,memory_order_release);
}

static int page_is_mmu_primitive(uintptr_t address) {
    return overlaps_page(address,FX_BOOT_PAGE,FX_BOOT_UNMAP) ||
           overlaps_page(address,FX_BOOT_PAGE,FX_BOOT_MAP) ||
           overlaps_page(address,FX_BOOT_PAGE,FX_BOOT_INVALIDATE_ALL)
#ifdef FX_BOOT_CTX_MAP
           || overlaps_page(address,FX_BOOT_PAGE,FX_BOOT_CTX_MAP)
           || overlaps_page(address,FX_BOOT_PAGE,FX_BOOT_CTX_UNMAP)
           || overlaps_page(address,FX_BOOT_PAGE,FX_BOOT_CTX_PROTECT)
#endif
           ;
}

/* Move one writable code page to a private DDR copy and save the original
 * mapping. Later code_write changes land in that copy, so restoring the
 * original PA/attr also restores already-DDR pages without a byte journal. */
static FxResult claim_code_page(uintptr_t address,uint32_t executable) {
    if(address&(FX_BOOT_PAGE-1u))return FX_ARGUMENT;
    if(atomic_load_explicit(&k_page_undo_restoring,memory_order_acquire))
        return FX_INTERRUPTED;
    if(!page_undo_lock())return FX_BUSY;
    if(atomic_load_explicit(&k_page_undo_restoring,memory_order_acquire)) {
        page_undo_unlock();
        return FX_INTERRUPTED;
    }
    for(uint32_t i=0u;i<k_page_undo_count;++i) {
        if(k_page_undo[i].va==address) {
            FxResult found=k_page_undo[i].restored?FX_INTERRUPTED:FX_OK;
            page_undo_unlock();
            return found;
        }
    }
    if(k_page_undo_count>=FX_BOOT_PAGE_UNDO_LIMIT || page_is_mmu_primitive(address)) {
        page_undo_unlock();
        return k_page_undo_count>=FX_BOOT_PAGE_UNDO_LIMIT?FX_BUDGET:FX_CAPABILITY;
    }
    uint64_t origin=boot_probe(address,FX_TRANSLATE_EL1_READ);
    if(origin&1u) {
        page_undo_unlock();
        return FX_CAPABILITY;
    }
    const uint64_t origin_pa=origin&PHYS_MASK;
    uint32_t origin_attr=0u;
    if(mmu_attr_query(address,&origin_attr)) {
        page_undo_unlock();
        return FX_CAPABILITY;
    }
    void *raw=fx_card_boot_allocate(0,FX_BOOT_PAGE+FX_BOOT_PAGE-1u);
    if(!raw) {
        page_undo_unlock();
        return FX_BUDGET;
    }
    const uintptr_t ddr=((uintptr_t)raw+(FX_BOOT_PAGE-1u))&~(uintptr_t)(FX_BOOT_PAGE-1u);
    const uint64_t ddr_write=boot_probe(ddr,FX_TRANSLATE_EL1_WRITE);
    uint32_t ddr_attr=0u;
    if((ddr_write&1u) || !is_ddr_pa(ddr_write&PHYS_MASK) ||
       mmu_attr_query(ddr,&ddr_attr)) {
        fx_card_boot_release(0,raw);
        page_undo_unlock();
        return FX_CAPABILITY;
    }
    memcpy((void *)ddr,(const void *)address,FX_BOOT_PAGE);
    fx_card_boot_clean(ddr,FX_BOOT_PAGE);
    const uint32_t perm=(ddr_attr&~3u)|(executable?3u:1u);
    if(mmu_replace_page(address,ddr_write&PHYS_MASK,perm)) {
        (void)mmu_map_all(address,FX_BOOT_PAGE,origin_pa,origin_attr);
        fx_card_boot_invalidate_tlb();
        fx_card_boot_sync_instructions();
        fx_card_boot_release(0,raw);
        page_undo_unlock();
        return FX_IO;
    }
    fx_card_boot_invalidate_tlb();
    if(executable)fx_card_boot_sync_instructions();
    k_page_undo[k_page_undo_count++] = (FxBootPageUndo){
        .va=address,.pa=origin_pa,.attr=origin_attr,.restored=0u
    };
    page_undo_unlock();
    return FX_OK;
}

FxResult fx_card_boot_restore_code_pages(void) {
    atomic_store_explicit(&k_page_undo_restoring,1u,memory_order_release);
    if(!page_undo_lock())return FX_BUSY;
    FxResult result=FX_OK;
    int changed=0;
    for(uint32_t i=0u;i<k_page_undo_count;++i) {
        FxBootPageUndo *page=&k_page_undo[i];
        if(page->restored)continue;
        uint64_t current=boot_probe(page->va,FX_TRANSLATE_EL1_READ);
        uint32_t current_attr=0u;
        const int have_current=!(current&1u) && !mmu_attr_query(page->va,&current_attr);
        if(mmu_replace_page(page->va,page->pa,page->attr)) {
            if(have_current)
                (void)mmu_map_all(page->va,FX_BOOT_PAGE,current&PHYS_MASK,current_attr);
            if(result==FX_OK)result=FX_IO;
            changed=1;
            continue;
        }
        page->restored=1u;
        changed=1;
    }
    if(changed) {
        fx_card_boot_invalidate_tlb();
        fx_card_boot_sync_instructions();
    }
    page_undo_unlock();
    return result;
}

FxResult fx_card_boot_ensure_ddr(uintptr_t address,uint32_t bytes,uint32_t executable) {
    return ensure_ddr_common(address,bytes,executable,0,0u,0);
}

FxResult fx_card_boot_ensure_ddr_data(uintptr_t address,uint32_t bytes,uint32_t executable,
                                      const void *data,uint32_t data_bytes) {
    if(!data || !data_bytes)return FX_ARGUMENT;
    return ensure_ddr_common(address,bytes,executable,data,data_bytes,0);
}

FxResult fx_card_boot_ensure_ddr_copy(uintptr_t address,uint32_t bytes,uint32_t executable) {
    if(!bytes || ((address|bytes)&(FX_BOOT_PAGE-1u)))return FX_ARGUMENT;
    for(uint32_t off=0u;off<bytes;off+=FX_BOOT_PAGE) {
        FxResult r=claim_code_page(address+off,executable);
        if(r!=FX_OK)return r;
    }
    return FX_OK;
}

static uintptr_t code_alias_slot(uint32_t index) {
    return fx_card_boot_active_alias() + (uintptr_t)(index + 1u) * FX_BOOT_PAGE;
}

static int code_page_direct(uintptr_t page) {
    return !(fx_translation_probe(page,FX_TRANSLATE_EL1_WRITE)&1u);
}

static int code_page_alias(uintptr_t page,uintptr_t *alias) {
    uint64_t readable=fx_translation_probe(page,FX_TRANSLATE_EL1_READ);
    if((readable&1u) || !is_ddr_pa(readable&PHYS_MASK))return 0;
    for(uint32_t i=0u;i<7u;++i) {
        uintptr_t candidate=code_alias_slot(i);
        if(fx_translation_probe(candidate,FX_TRANSLATE_EL1_READ)&1u) {
            *alias=candidate;
            return 1;
        }
    }
    return 0;
}

int fx_card_boot_code_writable(uintptr_t address,uint32_t bytes) {
    if(!bytes)return 0;
    for(uint32_t off=0u;off<bytes;) {
        uintptr_t current=address+off,page=current&~(uintptr_t)(FX_BOOT_PAGE-1u);
        uint32_t chunk=FX_BOOT_PAGE-(uint32_t)(current-page);
        uintptr_t alias=0u;
        if(chunk>bytes-off)chunk=bytes-off;
        if(!code_page_direct(page) && !code_page_alias(page,&alias))return 0;
        off+=chunk;
    }
    return 1;
}

uint64_t fx_card_boot_translation(uintptr_t address,uint32_t write) {
    return fx_translation_probe(address,write?FX_TRANSLATE_EL1_WRITE:FX_TRANSLATE_EL1_READ);
}

int fx_card_boot_is_ddr(uintptr_t address) {
    uint64_t read=boot_probe(address,FX_TRANSLATE_EL1_READ);
    return !(read&1u) && is_ddr_pa(read&PHYS_MASK);
}

FxResult fx_card_boot_page_origin(uintptr_t address,uint64_t *physical,uint32_t *attributes) {
    if(!physical || !attributes)return FX_ARGUMENT;
    uint64_t read=boot_probe(address,FX_TRANSLATE_EL1_READ);
    if(read&1u)return FX_CAPABILITY;
    uint32_t attr=0u;
    if(mmu_attr_query(address,&attr))return FX_CAPABILITY;
    *physical=read&PHYS_MASK;
    *attributes=attr;
    return FX_OK;
}

FxResult fx_card_boot_restore_page_origin(uintptr_t address,uint64_t physical,uint32_t attributes) {
    if((address&(FX_BOOT_PAGE-1u)) || (physical&(FX_BOOT_PAGE-1u)))return FX_ARGUMENT;
    uint64_t current=boot_probe(address,FX_TRANSLATE_EL1_READ);
    uint32_t current_attr=0u;
    const int remap_current=!(current&1u) && !mmu_attr_query(address,&current_attr);
    if(mmu_replace_page(address,physical,attributes)) {
        if(remap_current)
            (void)mmu_map_all(address,FX_BOOT_PAGE,current&PHYS_MASK,current_attr);
        fx_card_boot_invalidate_tlb();
        fx_card_boot_sync_instructions();
        return FX_IO;
    }
    fx_card_boot_invalidate_tlb();
    fx_card_boot_sync_instructions();
    return FX_OK;
}

FxResult fx_card_boot_code_write(uintptr_t address,const void *bytes,uint32_t len) {
    if(!bytes || !len || (address&3u) || (len&3u))return FX_ARGUMENT;
    const uint8_t *source=bytes;
    for(uint32_t off=0u;off<len;) {
        uintptr_t current=address+off,page=current&~(uintptr_t)(FX_BOOT_PAGE-1u);
        uint32_t in_page=(uint32_t)(current-page);
        uint32_t chunk=FX_BOOT_PAGE-in_page;
        if(chunk>len-off)chunk=len-off;
        FxResult claimed=claim_code_page(page,1u);
        if(claimed!=FX_OK)return claimed;
        if(code_page_direct(page)) {
            for(uint32_t i=0u;i<chunk;i+=4u) {
                const uint8_t *p=source+off+i;
                uint32_t w=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
                atomic_store_explicit((_Atomic uint32_t *)(current+i),w,memory_order_relaxed);
            }
            fx_card_boot_clean(current&~(uintptr_t)63u,(chunk+63u)&~(uint32_t)63u);
        } else {
            uintptr_t alias=0u;
            if(!code_page_alias(page,&alias))return FX_CAPABILITY;
            FxResult mapped=fx_card_boot_map_alias(page,alias);
            if(mapped!=FX_OK)return mapped;
            for(uint32_t i=0u;i<chunk;i+=4u) {
                const uint8_t *p=source+off+i;
                uint32_t w=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
                atomic_store_explicit((_Atomic uint32_t *)(alias+in_page+i),w,memory_order_relaxed);
            }
            fx_card_boot_clean((alias+in_page)&~(uintptr_t)63u,(chunk+63u)&~(uint32_t)63u);
            FxResult unmapped=fx_card_boot_unmap_alias(alias);
            if(unmapped!=FX_OK)return FX_IO;
        }
        off+=chunk;
    }
    fx_card_boot_sync_instructions();
    return FX_OK;
}

FxResult fx_card_boot_protect_rx(uintptr_t base,uint32_t rx_bytes,uint32_t rw_bytes) {
    if(!base || !rx_bytes || ((base|rx_bytes|rw_bytes)&(FX_BOOT_PAGE-1u)) ||
       rx_bytes>FX_CARD_PIE_MAX_BYTES || rw_bytes>FX_CARD_PIE_MAX_BYTES-rx_bytes)
        return FX_ARGUMENT;
    uint32_t total=rx_bytes+rw_bytes;
    if(base>UINTPTR_MAX-total)return FX_ARGUMENT;
    for(uint32_t off=0u;off<total;off+=FX_BOOT_PAGE) {
        uint64_t r=boot_probe(base+off,FX_TRANSLATE_EL1_READ);
        if((r&1u) || !is_ddr_pa(r&PHYS_MASK))return FX_CAPABILITY;
    }
    uint32_t ddr_attr=0u;
    if(mmu_attr_query(base,&ddr_attr))return FX_CAPABILITY;
    fx_card_boot_clean(base,total);
    int32_t st=mmu_protect_all(base,rx_bytes,(ddr_attr&~3u)|3u);
    if(!st && rw_bytes)st=mmu_protect_all(base+rx_bytes,rw_bytes,ddr_attr&~3u);
    fx_card_boot_invalidate_tlb();
    if(st)return FX_IO;
    fx_card_boot_sync_instructions();
    return FX_OK;
}

FxResult fx_card_boot_map_alias_raw(uintptr_t address,uintptr_t alias) {
    if((address|alias)&(FX_BOOT_PAGE-1u))return FX_ARGUMENT;
    uint64_t read=boot_probe(address,FX_TRANSLATE_EL1_READ);
    uint64_t physical=read&PHYS_MASK;
    if((read&1u) || !is_ddr_pa(physical) ||
       !(boot_probe(address,FX_TRANSLATE_EL1_WRITE)&1u))return FX_CAPABILITY;
    if(!(boot_probe(alias,FX_TRANSLATE_EL1_READ)&1u))return FX_BUSY;
    uint32_t attributes=0u;
    if(mmu_attr_query(address,&attributes))return FX_CAPABILITY;
    if(mmu_map_all(alias,FX_BOOT_PAGE,physical,attributes&~3u))return FX_IO;
    return FX_OK;
}

FxResult fx_card_boot_unmap_alias_raw(uintptr_t alias) {
    return mmu_unmap_all(alias,FX_BOOT_PAGE)?FX_CLOSE:FX_OK;
}

FxResult fx_card_boot_map_alias(uintptr_t address,uintptr_t alias) {
    FxResult r=fx_card_boot_map_alias_raw(address,alias);
    if(r!=FX_OK)return r;
    fx_card_boot_invalidate_tlb();
    if(is_aliased(address,alias))return FX_OK;
    return fx_card_boot_unmap_alias(alias)!=FX_OK?FX_CLOSE:FX_CAPABILITY;
}

FxResult fx_card_boot_ensure_alias(uintptr_t address,uintptr_t alias) {
    if((address|alias)&(FX_BOOT_PAGE-1u))return FX_ARGUMENT;
    /* Check existing writable DDR alias FIRST so post-boot private_roots activation
     * never blocks notify_shutdown() or state_publish() on an already-live alias (P1-02). */
    if(is_aliased(address,alias))return FX_OK;
    FxResult r=fx_card_boot_map_alias(address,alias);
    if(r!=FX_BUSY)return r;
    return is_aliased(address,alias)?FX_OK:FX_BUSY;
}

FxResult fx_card_boot_unmap_alias(uintptr_t alias) {
    FxResult r=fx_card_boot_unmap_alias_raw(alias);
    fx_card_boot_invalidate_tlb();
    return r;
}

void fx_card_boot_clean(uintptr_t alias,uint32_t bytes) {
    uint64_t ctr;
    __asm__ volatile("mrs %0,ctr_el0":"=r"(ctr));
    uintptr_t line=(uintptr_t)4u<<((ctr>>16u)&15u);
    uintptr_t end=alias+bytes;
    for(uintptr_t p=alias&~(line-1u);p<end;p+=line)
        __asm__ volatile("dc cvau,%0"::"r"(p):"memory");
}

void fx_card_boot_clean_poc(uintptr_t alias,uint32_t bytes) {
    uint64_t ctr;
    __asm__ volatile("mrs %0,ctr_el0":"=r"(ctr));
    uintptr_t line=(uintptr_t)4u<<((ctr>>16u)&15u);
    uintptr_t end=alias+bytes;
    __asm__ volatile("dsb ish":::"memory");
    for(uintptr_t p=alias&~(line-1u);p<end;p+=line)
        __asm__ volatile("dc cvac,%0"::"r"(p):"memory");
    __asm__ volatile("dsb sy":::"memory");
}

void fx_card_boot_sync_instructions(void) {
    __asm__ volatile("dsb ish; ic ialluis; dsb ish; isb":::"memory");
}
