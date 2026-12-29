"""Exercise the actual start paths with failing task, service and worker backends."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tests.test_z63_milestone2_host import STUB_PROFILE

ROOT = Path(__file__).resolve().parents[1]
COMMON = ROOT / 'src/platform/common'


class StartRollback(unittest.TestCase):
    def test_ownership_boundaries(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        life = (COMMON / 'port_lifecycle.c').read_text(encoding='utf8')
        load = (COMMON / 'port_loader.c').read_text(encoding='utf8')
        start = life.index('void fx_port_ensure_loader_started(')
        funcs = life[start:life.index('\n}', start)+2]
        funcs += load[load.index('static FxResult publish_slot('):load.index('static int wait_workers_ready(', load.index('static FxResult publish_slot('))]
        load_fn = load[load.index('static FxResult read_boot_entry('):load.index('\n}', load.index('static void load_from_bootpkg('))+2]
        start = load.index('FxResult fx_port_start_deferred(')
        load_fn += load[start:load.index('\n}', start)+2]
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d/'platform_port_profile.h').write_text(STUB_PROFILE)
            exe = d/'test.exe'
            subprocess.run([cc, '-std=c11', '-DFX_Z63_SHUTDOWN_CLEANUP=1', f'-I{d}', '-Iinclude', f'-I{COMMON}', '-Isrc/platform/z63_c201',
                            'src/memory.c', '-x', 'c', '-', '-o', exe], input=STUB + funcs + LOAD_STUB + load_fn + MAIN, text=True,
                           cwd=ROOT, check=True)
            subprocess.run([exe], check=True)


STUB = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "port_state.h"
#include "fenestra_platform_native.h"
static FxSharedAccounts accounts;
static FxStartupService service;
static FxLoadTiming timing;
static unsigned mode, freed, charged;
static void *allocated[3];
static unsigned n;
static int wait_workers_ready(FxPortState *,uint32_t);
void *fx_port_allocate(uint32_t size){ assert(n<3);if(mode==5+n)return NULL;return allocated[n++]=calloc(1,size); }
void fx_port_release(void *p){assert(p);++freed;free(p);}
void *fx_port_allocate_session(FxPortState *s,uint32_t size){
    if(size<=s->session_heap_left)s->session_heap_left-=size;
    return fx_port_allocate(size);
}
const FxPortHal *fx_port_hal(void){static const FxPortHal hal={0};return &hal;}
FxSharedAccounts *fx_port_core_accounts(FxPortState *s){(void)s;return &accounts;}
FxCapacityRegistry *fx_port_core_capacity(FxPortState *s){(void)s;return NULL;}
FxNativeUiDispatch *fx_port_core_ui_dispatch(FxPortState *s){(void)s;return NULL;}
void *fx_port_map_allocate(void *c,uint32_t b){(void)c;(void)b;return NULL;}
void fx_port_map_release(void *c,void *p){(void)c;(void)p;}
FxResult fx_account_init(FxAccountState *a,uint32_t i,uint32_t g,FxIndexMemory m){
    (void)a;(void)i;(void)g;(void)m;return mode==0?FX_IO:FX_OK;
}
FxResult fx_account_register_static(FxAccountState *a,FxAccountRow *r,const char *s,uint32_t f,uint64_t b){
    (void)a;(void)r;(void)s;(void)f;(void)b;return FX_OK;
}
FxResult fx_port_services_init(FxPortServices *s,uint32_t i,uint32_t g,uint32_t c){
    (void)s;(void)i;(void)g;(void)c;return mode==1?FX_IO:FX_OK;
}
FxResult fx_platform_init(FxPlatformOwner *o,const FxPlatform *p,uint32_t i,uint32_t g,uint32_t c){
    (void)o;(void)p;(void)i;(void)g;(void)c;return FX_CAPABILITY;
}
void fx_account_owner_bind(FxPlatformOwner *o){(void)o;}
FxResult fx_ui_dispatch_register(FxNativeUiDispatch *d,FxPlatformOwner *o){
    (void)d;(void)o;return mode==2?FX_IO:FX_OK;
}
void fx_platform_destroy_ui(FxPlatformOwner *o){(void)o;}
FxResult fx_account_destroy(FxAccountState *a){(void)a;return FX_OK;}
FxResult fx_account_acquire(FxAccountRow *a,uint64_t b,uint64_t c,uint32_t d){
    (void)a;(void)b;(void)d;charged+=(unsigned)c;return FX_OK;
}
FxResult fx_account_release(FxAccountRow *a,uint64_t b,uint64_t c,uint32_t d){
    (void)a;(void)b;(void)d;charged-=(unsigned)c;return FX_OK;
}
#define fx_port_task_start(task,fn,s,sp,bytes) (assert((s)->task_stack==allocated[0]),(task)->id=mode?1:-1,FX_IO)
#define fx_port_core_startup(s) (&service)
#define fx_retained_account(...) (++charged)
#define fx_port_worker_restart(...) (mode==7?FX_BUDGET:FX_STATE)
#define fx_port_worker_bytes() 128u
#define fx_port_split_layout(a,b,c,p) ((p)->bytes=64u,(p)->image=16u,FX_OK)
#define fx_port_session_layout_stacks fx_port_split_layout
#define fx_port_core_load_timing(s) (&timing)
#define fx_port_worker_start_wait_mem(...) (worker=(mode==4||mode==8)?w:NULL,mode==8?FX_OK:FX_IO)
#define fx_port_worker_start_wait(...) fx_port_worker_start_wait_mem()
#define fx_native_module_fault(...) ((void)0)
#define fx_port_service_call NULL
#define fx_port_service_stop NULL
'''
LOAD_STUB = r'''
#include "port_bootpkg.h"
static unsigned drop_calls, advance_calls, wait_calls, rec_loads[2];
static FxResult drop_rc, advance_rc;
static uint8_t dummy_data[16];
void fx_port_bootpkg_mem_io(const FxBootPkg *p, FxModuleDirectory *io){(void)p;memset(io,0,sizeof(*io));}
FxResult fx_port_alloc_module_slots(FxPortState *s,FxSharedAccounts *a,uint32_t c){(void)s;(void)a;(void)c;return FX_OK;}
FxResult fx_port_match_retained(FxPortState *s,FxBootPkg *p,FxDiscoveredModule *d){(void)s;(void)p;(void)d;return FX_OK;}
FxResult fx_port_bootpkg_preload(FxBootPkg *p){(void)p;return FX_OK;}
void fx_port_bootpkg_release(FxBootPkg *p){(void)p;}
const uint8_t *fx_port_bootpkg_entry_data(const FxBootPkg *p,uint32_t i,uint32_t *sz){(void)i;if(sz)*sz=16u;return p->preload_pad||advance_calls?dummy_data:NULL;}
FxResult fx_port_bootpkg_advance(FxBootPkg *p,uint32_t i){(void)p;(void)i;++advance_calls;return advance_rc;}
FxResult fx_port_bootpkg_preflight(const FxBootPkg *p,uint32_t i,const uint8_t id[32],uint64_t caps,FxDiscoveredModule *out){
    (void)p;(void)i;(void)id;(void)caps;memset(out,0,sizeof(*out));out->entry_abi=FX_MODULE_ENTRY_SERVICES;return FX_OK;
}
FxResult fx_port_bootpkg_drop_preload(FxBootPkg *p){++drop_calls;p->preload_pad=0u;if(mode==5)mode=8;return drop_rc;}
FxResult fx_port_bootpkg_finish(FxBootPkg *p){(void)p;return FX_OK;}
static void record_load(FxPortState *s,uint32_t i,const char *id,FxResult r){(void)s;(void)id;if(i<2)rec_loads[i]=r;}
static int latch_guard(FxPortState *s){(void)s;return FX_OK;}
static int set_load_error(FxPortState *s,FxResult err){s->error=err;s->phase=3u;return 1;}
static int wait_workers_ready(FxPortState *s,uint32_t c){(void)s;(void)c;++wait_calls;return 0;}
static FxResult start_resident_module(FxPortState *s,const FxPlatform *pl,uint32_t i,FxDiscoveredModule *e,FxModuleDirectory *io){
    (void)s;(void)pl;(void)i;(void)e;(void)io;return FX_OK;
}
static int valid(FxPortState *s,uint32_t i,uint32_t ticket){return ticket==1;}
#define demand_live(s,epoch) 1
#define fx_port_worker_phase(w) FX_PORT_WORKER_QUIESCED
#define fx_port_platform() ((const FxPlatform *)0)
#define fx_port_bootpkg_reopen(p,...) (*(p)=(FxBootPkg){.count=1,.raw=dummy_data},FX_OK)
#define fx_port_bootpkg_selected(p,s,i,updated,e) fx_port_bootpkg_preflight(p,i,NULL,0,e)
'''
MAIN = r'''
int main(void){
    accounts.ready=1;
    for(mode=0;mode<2;++mode){
        FxPortState s={0};n=freed=charged=0;
        fx_port_ensure_loader_started(&s);
        assert(s.task_start_error==FX_IO && s.boot_settled && n==1);
        assert(!!s.task_stack==mode && charged==mode && freed==1-mode);
        if(mode) free(allocated[0]);
    }
    for(mode=0;mode<=7;++mode){
        _Atomic(FxPortModuleWorker*) workers[1]={0};
        _Atomic(FxPlatformOwner*) owners[1]={0};FxPortServices *services[1]={0};
        FxPortState s={.workers=workers,.owners=owners,.services=services,.session_heap_left=8192};
        FxDiscoveredModule e={0};n=freed=charged=0;
        FxResult result=start_worker_module(&s,0,&e,NULL,0);
        assert(s.modules==1);
        if(mode>=5){
            assert(result==FX_BUDGET && s.error==FX_BUDGET && n==mode-5 && freed==n);
            assert(!owners[0] && !services[0] && !workers[0] && !charged && s.session_heap_left==8192);
            continue;
        }
        assert(result==FX_IO && n==3);
        assert(s.error==(mode<2?FX_IO:FX_OK));
        assert(freed==(mode<2?3:mode==4?0:2) && charged==3-freed);
        assert(!!workers[0]==(mode==4) && !!owners[0]==(mode>=2) && !!services[0]==(mode>=2));
        assert(s.session_heap_left==(mode==4?4032:8192));
        if(mode>=2) free(allocated[1]);
        if(mode==4){free(allocated[0]);free(allocated[2]);}
    }
    /* Initial activation uses the same bounded session allowance at boot and from a switch. */
    for(unsigned phase=1;phase<=2;++phase) for(unsigned rec=0;rec<=1;++rec){
        _Atomic(FxPortModuleWorker*) workers[1]={0};
        _Atomic(FxPlatformOwner*) owners[1]={0};FxPortServices *services[1]={0};
        FxPortState s={.workers=workers,.owners=owners,.services=services,.static_gates=1u,
                       .reclaim_slots=rec?1u:0u,.session_heap_left=8192,.phase=phase};
        FxDiscoveredModule e={0};uint8_t pkg[8]={0};mode=4;n=freed=charged=0;
        assert(start_worker_module(&s,0,&e,pkg,sizeof(pkg))==FX_IO);
        assert(s.session_heap_left==(rec?8192u:4032u));
        free(allocated[0]);free(allocated[1]);free(allocated[2]);
    }
    /* Retry only before a worker takes ownership, including a reclaimed worker. */
    for(unsigned fail=3;fail<=7;++fail){
        _Atomic(FxPortModuleWorker*) workers[1]={0}; FxResident *residents[1]={0};
        _Atomic(FxPlatformOwner*) owners[1]={0}; FxPortServices *services[1]={0};
        FxPortState s={.workers=workers,.owners=owners,.services=services,.residents=residents,.capacity=1,
                       .static_gates=1,.deferred_slots=1,.phase=2};
        mode=fail; n=freed=charged=0;
        FxResult r=fx_port_start_deferred(&s,0,1,valid);
        assert(!s.error && !s.pending_bootpkg);
        if(fail<5){
            assert(r==FX_IO && owners[0] && !s.deferred_slots);
            assert(fx_port_start_deferred(&s,0,1,valid)==FX_STATE);
            if(workers[0]){free(allocated[0]);free(allocated[2]);}
            free(allocated[1]);continue;
        }
        assert(r==FX_BUDGET && !owners[0] && !workers[0] && n==freed && s.deferred_slots==1);
        mode=8;n=freed=0;
        assert(fx_port_start_deferred(&s,0,1,valid)==FX_OK);
        assert(s.pending_bootpkg==dummy_data && !s.deferred_slots && workers[0]);
        s.pending_bootpkg=NULL;s.deferred_slots=1;mode=7;
        assert(fx_port_start_deferred(&s,0,1,valid)==FX_BUDGET && s.deferred_slots==1);
        free(allocated[0]);free(allocated[1]);free(allocated[2]);
    }
    /* A failed sparse reopen or read must not look like a second allocation failure. */
    for(unsigned failure=0;failure<5;++failure){
        _Atomic(FxPortModuleWorker*) workers[1]={0};
        _Atomic(FxPlatformOwner*) owners[1]={0};FxPortServices *services[1]={0};
        FxPortState s={.workers=workers,.owners=owners,.services=services,.phase=1u,.session_heap_left=8192};
        FxPlatform plat={0};
        FxBootPkg pkg={.count=1u,.preload_pad=64u,.launch=1u};
        drop_rc=failure==1?FX_IO:FX_OK;
        advance_rc=failure==2?FX_INTEGRITY:FX_OK;
        s.error=failure==4?FX_CAPABILITY:FX_OK;
        timing=(FxLoadTiming){0};
        drop_calls=advance_calls=wait_calls=0;mode=failure==3?7:5;n=freed=charged=0;
        load_from_bootpkg(&s,&plat,&pkg);
        assert(drop_calls==1u && advance_calls==(failure!=1) && wait_calls>=1u && !pkg.preload_pad);
        FxResult want=failure==1?FX_IO:failure==2?FX_INTEGRITY:failure==3?FX_BUDGET:FX_OK;
        assert(rec_loads[0]==want && s.error==(failure==4?FX_CAPABILITY:want));
        assert(s.phase==((failure==1||failure==2)?3u:2u));
        assert(!!workers[0]==(want==FX_OK) && timing.modules_accepted==1u);
        if(want==FX_OK){free(allocated[0]);free(allocated[1]);free(allocated[2]);}
    }
}
'''
