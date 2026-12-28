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
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d/'platform_port_profile.h').write_text(STUB_PROFILE)
            exe = d/'test.exe'
            subprocess.run([cc, '-std=c11', f'-I{d}', '-Iinclude', f'-I{COMMON}', '-Isrc/platform/z63_c201',
                            'src/memory.c', '-x', 'c', '-', '-o', exe], input=STUB + funcs + MAIN, text=True,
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
void *fx_port_allocate(uint32_t size){ assert(n<3);if(mode==5+n)return NULL;return allocated[n++]=calloc(1,size); }
void fx_port_release(void *p){assert(p);++freed;free(p);}
void *fx_port_allocate_session(FxPortState *s,uint32_t size){s->session_heap_left-=size;return fx_port_allocate(size);}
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
#define fx_port_worker_restart(...) FX_STATE
#define fx_port_worker_bytes() 128u
#define fx_port_split_layout(a,b,c,p) ((p)->bytes=64u,(p)->image=16u,FX_OK)
#define fx_port_session_layout_stacks fx_port_split_layout
#define fx_port_core_load_timing(s) (&timing)
#define fx_port_worker_start_wait_mem(...) (worker=mode==4?w:NULL,FX_IO)
#define fx_port_worker_start_wait(...) fx_port_worker_start_wait_mem()
#define fx_native_module_fault(...) ((void)0)
#define fx_port_service_call NULL
#define fx_port_service_stop NULL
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
}
'''
