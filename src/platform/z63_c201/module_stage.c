#include "storage_paths.h"
#include "fenestra_weak.h"
#include "module_stage.h"
#include "boot_package_cache.h"
#include "sdk.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);

#if !defined(__aarch64__)
#if FX_Z63_DEV_DIAG
FX_WEAK_DEF(void, fx_z63_wt_note_op, (uint32_t kind, uint32_t dur_ms)) { (void)kind; (void)dur_ms; }
#endif
FX_WEAK_DEF(uint64_t, fx_card_boot_clock_ms, (void *context)) { (void)context; return 0u; }
#endif

static int32_t open_module(void *context,const char *path,uint32_t mode) {
    if(fx_card_port_boot_aborted() || !fx_card_port_card_mounted())return -1;
#if FX_Z63_DEV_DIAG
    uint64_t t0=fx_card_boot_clock_ms(0);
    int32_t fd=fx_card_boot_open(context,path,mode);
    fx_z63_wt_note_op(FX_Z63_CIO_OPEN,(uint32_t)(fx_card_boot_clock_ms(0)-t0));
    return fd;
#else
    return fx_card_boot_open(context,path,mode);
#endif
}
static uint32_t read_module(void *context,int32_t fd,void *out,uint32_t bytes,uint32_t *actual) {
    if(fx_card_port_boot_aborted() || !fx_card_port_card_mounted())return UINT32_C(0x80000001);
#if FX_Z63_DEV_DIAG
    uint64_t t0=fx_card_boot_clock_ms(0);
    uint32_t r=fx_card_boot_read_native(context,fd,out,bytes,actual);
    fx_z63_wt_note_op(FX_Z63_CIO_READ,(uint32_t)(fx_card_boot_clock_ms(0)-t0));
    return r;
#else
    return fx_card_boot_read_native(context,fd,out,bytes,actual);
#endif
}
static uint32_t close_module(void *context,int32_t fd) {
#if FX_Z63_DEV_DIAG
    uint64_t t0=fx_card_boot_clock_ms(0);
    uint32_t r=fx_card_boot_close(context,fd);
    fx_z63_wt_note_op(FX_Z63_CIO_CLOSE,(uint32_t)(fx_card_boot_clock_ms(0)-t0));
    return r;
#else
    return fx_card_boot_close(context,fd);
#endif
}
static int overlap(const void *a,uint32_t an,const void *b,uint32_t bn) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x>UINTPTR_MAX-an || y>UINTPTR_MAX-bn || (x<y+bn && y<x+an);
}
static int paths(const char *native,const char *module,char copy[48]) {
    const char a[]=FX_Z63_PLUGIN_PREFIX,af[]=FX_Z63_PLUGIN_FALLBACK_PREFIX,b[]="FENESTRA/";
    size_t ap=0u;
    int match_a=1,match_af=1;
    for(uint32_t i=0;i<sizeof(a)-1u;++i)if(native[i]!=a[i]){match_a=0;break;}
    if(match_a)ap=sizeof(a)-1u;
    else {
        for(uint32_t i=0;i<sizeof(af)-1u;++i)if(native[i]!=af[i]){match_af=0;break;}
        if(!match_af)return 0;
        ap=sizeof(af)-1u;
    }
    for(uint32_t i=0;i<sizeof(b)-1u;++i)if(module[i]!=b[i])return 0;
    uint32_t i=0;
    for(;i<32u;++i) {
        char c=module[sizeof(b)-1u+i];
        if(native[ap+i]!=c)return 0;
        copy[sizeof(b)-1u+i]=c;if(!c)break;
    }
    if(i<5u || i>=32u || memcmp(copy+sizeof(b)-1u+i-4u,".wlm",4u) ||
        !fx_service_name(copy+sizeof(b)-1u,32u,1))return 0;
    memcpy(copy,b,sizeof(b)-1u);return 1;
}
FxResult fx_z63_module_stage(FxZ63ModuleStage *s,const char *native_path,const char *module_path,
                          uint32_t bytes,const uint8_t digest[32],uint64_t capabilities,
                          uint8_t *file_buffer,uint32_t file_capacity,
                          uint8_t *package,uint32_t package_capacity,
                          uint8_t *image,uint32_t image_capacity,uint64_t now) {
    if(!s || !native_path || !module_path || !bytes || bytes>FX_CARD_LIMIT ||
       !file_buffer || file_capacity<=bytes || file_capacity>FX_CARD_LIMIT+1u ||
       !package || package_capacity<bytes || package_capacity>FX_CARD_LIMIT ||
       !image || !image_capacity || image_capacity>FX_MODULE_MEMORY_LIMIT ||
       ((uintptr_t)image&4095u) || now>UINT64_MAX-25000u || (capabilities&~(uint64_t)FX_Z63_SDK_CAPS) ||
       (file_buffer!=package && overlap(file_buffer,file_capacity,package,package_capacity)) ||
       overlap(file_buffer,file_capacity,image,image_capacity) ||
       overlap(package,package_capacity,image,image_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),file_buffer,file_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),package,package_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),image,image_capacity))return FX_ARGUMENT;
    if(s->attempted)return FX_BUSY;
    /* Inputs may reside in discovery RAM beside this scope; snapshot them before
     * any native read or Loader initialization can change scratch storage. */
    char logical[48]={0},native[64]={0};uint8_t pin[32];
    if(!paths(native_path,module_path,logical))return FX_ARGUMENT;
    size_t plen=0u;
    while(plen<sizeof(native) && native_path[plen])++plen;
    if(plen>=sizeof(native))return FX_ARGUMENT;
    memcpy(native,native_path,plen+1u);
    /* digest==NULL: header-preflighted discovery, so verify the embedded body
     * SHA-256 once on this private buffer instead of against a boot-time pin. */
    int pinned=digest!=NULL;
    if(pinned)memcpy(pin,digest,sizeof(pin));
    s->attempted=1u;
    const FxTextFiles files={0,open_module,0,read_module,close_module};
    FxCardIO io;
    memcpy(s->module_path,logical,sizeof(logical));
    FxResult r=fx_file_card_load_observed(&s->file,&files,native,s->module_path,file_buffer,file_capacity,bytes,s->file_observer);
    if(s->file.close_error)return FX_CLOSE;
    if(r==FX_OK) {
        fx_file_card_io(&s->file,&io);
        uint64_t budget=(uint64_t)package_capacity+image_capacity;
        fx_loader_init(&s->loader,capabilities,budget);
        r=pinned
            ? fx_loader_prepare(&s->loader,&io,s->module_path,bytes,pin,fx_z63_sdk_platform()->module_identity,package,package_capacity,
                                image,image_capacity,now,25000u)
            : fx_loader_prepare_self_verified(&s->loader,&io,s->module_path,bytes,fx_z63_sdk_platform()->module_identity,package,package_capacity,
                                              image,image_capacity,now,25000u);
        if(r==FX_OK)memcpy(s->digest,s->loader.package_sha256,sizeof(s->digest));
    }
    return r;
}

FxResult fx_z63_module_stage_memory(FxZ63ModuleStage *s,const uint8_t *package_data,
                                    uint32_t bytes,const uint8_t expected_sha256[32],
                                    uint64_t capabilities,uint8_t *image,
                                    uint32_t image_capacity,uint64_t now) {
    if(!s || !package_data || !bytes || bytes>FX_CARD_LIMIT ||
       !image || !image_capacity || image_capacity>FX_MODULE_MEMORY_LIMIT ||
       ((uintptr_t)image&4095u) || now>UINT64_MAX-25000u ||
       (capabilities&~(uint64_t)FX_Z63_SDK_CAPS) ||
       overlap(package_data,bytes,image,image_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),package_data,bytes) ||
       overlap(s,(uint32_t)sizeof(*s),image,image_capacity))
        return FX_ARGUMENT;
    if(s->attempted)return FX_BUSY;
    s->attempted=1u;
    fx_loader_init(&s->loader,capabilities,(uint64_t)image_capacity);
    FxResult r=fx_loader_prepare_memory(&s->loader,package_data,bytes,expected_sha256,
        fx_z63_sdk_platform()->module_identity,image,image_capacity,now,25000u);
    if(r==FX_OK)memcpy(s->digest,s->loader.package_sha256,sizeof(s->digest));
    return r;
}
