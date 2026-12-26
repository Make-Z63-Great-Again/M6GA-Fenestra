#include "port_common.h"
#include "fenestra_memory.h"
#include "platform_port_profile.h"
#include "fenestra_port_card_shim.h"
/* Independently pinned target identity generated from platform_port_profile.h. */
static const uint8_t target[32]=FX_PORT_TARGET_IDENTITY;
static int overlap(const void *a,uint32_t an,const void *b,uint32_t bn) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x>UINTPTR_MAX-an || y>UINTPTR_MAX-bn || (x<y+bn && y<x+an);
}
static int paths(const char *native,const char *module,char copy_native[96],char copy_logical[96]) {
    char a[]="A:\\FENESTRA\\";
    a[0]=fx_port_active_drive();
    const char b[]="FENESTRA/";
    const char nat_sub_s[]="PLUGINS\\",mod_sub_s[]="PLUGINS/";
    for(uint32_t i=0;i<sizeof(a)-1u;++i)if(native[i]!=a[i])return 0;
    for(uint32_t i=0;i<sizeof(b)-1u;++i)if(module[i]!=b[i])return 0;
    uint32_t npos=(uint32_t)(sizeof(a)-1u),mpos=(uint32_t)(sizeof(b)-1u);
    int nat_sub=!memcmp(native+npos,nat_sub_s,sizeof(nat_sub_s)-1u);
    int mod_sub=!memcmp(module+mpos,mod_sub_s,sizeof(mod_sub_s)-1u);
    if(nat_sub!=mod_sub)return 0;
    if(nat_sub){npos+=(uint32_t)(sizeof(nat_sub_s)-1u);mpos+=(uint32_t)(sizeof(mod_sub_s)-1u);}
    uint32_t i=0;
    for(;i<FX_MODULE_FILE_BYTES;++i) {
        char c=module[mpos+i];
        if(native[npos+i]!=c || c=='/' || c=='\\')return 0;
        if(!c)break;
    }
    if(i<5u || i>=FX_MODULE_FILE_BYTES || npos+i>=96u || mpos+i>=96u)return 0;
    memcpy(copy_native,native,npos+i+1u);
    memcpy(copy_logical,module,mpos+i+1u);
    return 1;
}
FxResult fx_port_module_stage(FxPortModuleStage *s,const char *native_path,const char *module_path,
                              uint32_t bytes,const uint8_t *digest,uint64_t capabilities,
                              uint8_t *file_buffer,uint32_t file_capacity,
                              uint8_t *package,uint32_t package_capacity,
                              uint8_t *image,uint32_t image_capacity,uint64_t now) {
    if(!s || !native_path || !module_path || !bytes || bytes>FX_CARD_LIMIT ||
       !file_buffer || file_capacity<=bytes || file_capacity>FX_CARD_LIMIT+1u ||
       !package || package_capacity<bytes || package_capacity>FX_CARD_LIMIT ||
       !image || !image_capacity || image_capacity>FX_MODULE_MEMORY_LIMIT ||
       ((uintptr_t)image&4095u) || now>UINT64_MAX-10000u ||
       (file_buffer!=package && overlap(file_buffer,file_capacity,package,package_capacity)) ||
       overlap(file_buffer,file_capacity,image,image_capacity) ||
       overlap(package,package_capacity,image,image_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),file_buffer,file_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),package,package_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),image,image_capacity))return FX_ARGUMENT;
    if(s->attempted)return FX_BUSY;
    /* Inputs may reside in discovery RAM beside this scope; snapshot them before
     * any native read or Loader initialization can change scratch storage. */
    char logical[96]={0},native[96]={0};uint8_t pin[32]={0};
    if(!paths(native_path,module_path,native,logical))return FX_ARGUMENT;
    int pinned=digest!=NULL;
    if(pinned)memcpy(pin,digest,sizeof(pin));
    s->attempted=1u;FxTextFiles files;FxCardIO io;
    memcpy(s->module_path,logical,sizeof(logical));memcpy(s->digest,pin,sizeof(pin));
    FxResult r=fx_port_card_files(&files,&s->native);
    if(r==FX_OK)r=fx_file_card_load_observed(&s->file,&files,native,s->module_path,file_buffer,file_capacity,bytes,s->file_observer);
    if(r==FX_OK) {
        fx_file_card_io(&s->file,&io);
        uint64_t budget=(uint64_t)package_capacity+image_capacity;
        fx_loader_init(&s->loader,capabilities,budget);
        r=pinned
            ? fx_loader_prepare(&s->loader,&io,s->module_path,bytes,s->digest,target,package,package_capacity,
                                image,image_capacity,now,10000u)
            : fx_loader_prepare_self_verified(&s->loader,&io,s->module_path,bytes,target,package,package_capacity,
                                              image,image_capacity,now,10000u);
        if(r==FX_OK && !pinned)memcpy(s->digest,s->loader.package_sha256,32u);
    }
    s->result=r;return r;
}
typedef struct {
    const uint8_t *data;
    const char *module_path;
    uint32_t bytes,position,opened;
} MemCardCtx;
static int mem_same_path(const char *a,const char *b) {
    if(!a || !b)return 0;
    for(uint32_t i=0u;i<96u;++i){if(a[i]!=b[i])return 0;if(!a[i])return 1;}
    return 0;
}
static int mem_open(void *context,const char *path,uint64_t *bytes) {
    MemCardCtx *m=context;
    if(!m || !bytes || m->opened || !mem_same_path(path,m->module_path))return 1;
    m->opened=1u;m->position=0u;*bytes=m->bytes;return 0;
}
static int mem_read(void *context,uint8_t *out,uint32_t requested,uint32_t *done) {
    MemCardCtx *m=context;
    if(!m || !out || !done || !m->opened || m->position>m->bytes)return 1;
    uint32_t n=m->bytes-m->position;
    if(n>requested)n=requested;
    if(n)memcpy(out,m->data+m->position,n);
    m->position+=n;*done=n;return 0;
}
static int mem_close(void *context) {
    MemCardCtx *m=context;
    if(!m || !m->opened)return 1;
    m->opened=0u;return 0;
}
FxResult fx_port_module_stage_mem(FxPortModuleStage *s,const char *native_path,const char *module_path,
                                  const uint8_t *mem_bytes,uint32_t bytes,const uint8_t *digest,
                                  uint64_t capabilities,uint8_t *package,uint32_t package_capacity,
                                  uint8_t *image,uint32_t image_capacity,uint64_t now) {
    if(!s || !native_path || !module_path || !mem_bytes || !bytes || bytes>FX_CARD_LIMIT ||
       !package || package_capacity<bytes || package_capacity>FX_CARD_LIMIT ||
       !image || !image_capacity || image_capacity>FX_MODULE_MEMORY_LIMIT ||
       ((uintptr_t)image&4095u) || now>UINT64_MAX-10000u ||
       overlap(mem_bytes,bytes,package,package_capacity) ||
       overlap(mem_bytes,bytes,image,image_capacity) ||
       overlap(package,package_capacity,image,image_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),mem_bytes,bytes) ||
       overlap(s,(uint32_t)sizeof(*s),package,package_capacity) ||
       overlap(s,(uint32_t)sizeof(*s),image,image_capacity))return FX_ARGUMENT;
    if(s->attempted)return FX_BUSY;
    char logical[96]={0},native[96]={0};uint8_t pin[32]={0};
    if(!paths(native_path,module_path,native,logical))return FX_ARGUMENT;
    int pinned=digest!=NULL;
    if(pinned)memcpy(pin,digest,sizeof(pin));
    s->attempted=1u;
    memcpy(s->module_path,logical,sizeof(logical));memcpy(s->digest,pin,sizeof(pin));
    MemCardCtx mc={mem_bytes,s->module_path,bytes,0u,0u};
    FxCardIO io={&mc,mem_open,mem_read,mem_close};
    uint64_t budget=(uint64_t)package_capacity+image_capacity;
    fx_loader_init(&s->loader,capabilities,budget);
    FxResult r=fx_loader_prepare_self_verified(&s->loader,&io,s->module_path,bytes,target,
                                               package,package_capacity,image,image_capacity,now,10000u);
    if(r==FX_OK) {
        if(pinned && memcmp(s->loader.package_sha256,pin,32u)!=0) {
            s->loader.card.verified=0u;
            r=FX_INTEGRITY;
        } else if(!pinned) {
            memcpy(s->digest,s->loader.package_sha256,32u);
        }
    }
    s->result=r;return r;
}
