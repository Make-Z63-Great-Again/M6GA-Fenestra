#include "fenestra_card_payload.h"
#include "fenestra_memory.h"

enum { POLL_MS=5u, READ_CHUNK=65536u, HARD_LOAD_CAP_MS=60000u, INITIAL_BUF_CAP=512u*1024u };

#if defined(FX_RAM_TINY)
/* 16-entry nibble table (64 B .rodata): ~5x faster than bit-by-bit loop while
 * staying tiny inside the 8 KiB card loader reservation. */
static const uint32_t crc32_nibble[16]={
    UINT32_C(0x00000000),UINT32_C(0x1db71064),UINT32_C(0x3b6e20c8),UINT32_C(0x26d930ac),
    UINT32_C(0x76dc4190),UINT32_C(0x6b6b51f4),UINT32_C(0x4db26158),UINT32_C(0x5005713c),
    UINT32_C(0xedb88320),UINT32_C(0xf00f9344),UINT32_C(0xd6d6a3e8),UINT32_C(0xcb61b38c),
    UINT32_C(0x9b64c2b0),UINT32_C(0x86d3d2d4),UINT32_C(0xa00ae278),UINT32_C(0xbdbdf21c)
};

static uint32_t crc32_step(uint32_t crc,const void *data,uint32_t bytes) {
    const uint8_t *p=(const uint8_t *)data;
    for(uint32_t i=0u;i<bytes;++i) {
        crc^=p[i];
        crc=(crc>>4u)^crc32_nibble[crc&15u];
        crc=(crc>>4u)^crc32_nibble[crc&15u];
    }
    return crc;
}
#else
/* 256-entry IEEE 802.3 CRC-32 table (1 KiB .rodata) for non-tiny Core builds. */
static const uint32_t crc32_table[256]={
    UINT32_C(0x00000000),UINT32_C(0x77073096),UINT32_C(0xee0e612c),UINT32_C(0x990951ba),UINT32_C(0x076dc419),UINT32_C(0x706af48f),UINT32_C(0xe963a535),UINT32_C(0x9e6495a3),
    UINT32_C(0x0edb8832),UINT32_C(0x79dcb8a4),UINT32_C(0xe0d5e91e),UINT32_C(0x97d2d988),UINT32_C(0x09b64c2b),UINT32_C(0x7eb17cbd),UINT32_C(0xe7b82d07),UINT32_C(0x90bf1d91),
    UINT32_C(0x1db71064),UINT32_C(0x6ab020f2),UINT32_C(0xf3b97148),UINT32_C(0x84be41de),UINT32_C(0x1adad47d),UINT32_C(0x6ddde4eb),UINT32_C(0xf4d4b551),UINT32_C(0x83d385c7),
    UINT32_C(0x136c9856),UINT32_C(0x646ba8c0),UINT32_C(0xfd62f97a),UINT32_C(0x8a65c9ec),UINT32_C(0x14015c4f),UINT32_C(0x63066cd9),UINT32_C(0xfa0f3d63),UINT32_C(0x8d080df5),
    UINT32_C(0x3b6e20c8),UINT32_C(0x4c69105e),UINT32_C(0xd56041e4),UINT32_C(0xa2677172),UINT32_C(0x3c03e4d1),UINT32_C(0x4b04d447),UINT32_C(0xd20d85fd),UINT32_C(0xa50ab56b),
    UINT32_C(0x35b5a8fa),UINT32_C(0x42b2986c),UINT32_C(0xdbbbc9d6),UINT32_C(0xacbcf940),UINT32_C(0x32d86ce3),UINT32_C(0x45df5c75),UINT32_C(0xdcd60dcf),UINT32_C(0xabd13d59),
    UINT32_C(0x26d930ac),UINT32_C(0x51de003a),UINT32_C(0xc8d75180),UINT32_C(0xbfd06116),UINT32_C(0x21b4f4b5),UINT32_C(0x56b3c423),UINT32_C(0xcfba9599),UINT32_C(0xb8bda50f),
    UINT32_C(0x2802b89e),UINT32_C(0x5f058808),UINT32_C(0xc60cd9b2),UINT32_C(0xb10be924),UINT32_C(0x2f6f7c87),UINT32_C(0x58684c11),UINT32_C(0xc1611dab),UINT32_C(0xb6662d3d),
    UINT32_C(0x76dc4190),UINT32_C(0x01db7106),UINT32_C(0x98d220bc),UINT32_C(0xefd5102a),UINT32_C(0x71b18589),UINT32_C(0x06b6b51f),UINT32_C(0x9fbfe4a5),UINT32_C(0xe8b8d433),
    UINT32_C(0x7807c9a2),UINT32_C(0x0f00f934),UINT32_C(0x9609a88e),UINT32_C(0xe10e9818),UINT32_C(0x7f6a0dbb),UINT32_C(0x086d3d2d),UINT32_C(0x91646c97),UINT32_C(0xe6635c01),
    UINT32_C(0x6b6b51f4),UINT32_C(0x1c6c6162),UINT32_C(0x856530d8),UINT32_C(0xf262004e),UINT32_C(0x6c0695ed),UINT32_C(0x1b01a57b),UINT32_C(0x8208f4c1),UINT32_C(0xf50fc457),
    UINT32_C(0x65b0d9c6),UINT32_C(0x12b7e950),UINT32_C(0x8bbeb8ea),UINT32_C(0xfcb9887c),UINT32_C(0x62dd1ddf),UINT32_C(0x15da2d49),UINT32_C(0x8cd37cf3),UINT32_C(0xfbd44c65),
    UINT32_C(0x4db26158),UINT32_C(0x3ab551ce),UINT32_C(0xa3bc0074),UINT32_C(0xd4bb30e2),UINT32_C(0x4adfa541),UINT32_C(0x3dd895d7),UINT32_C(0xa4d1c46d),UINT32_C(0xd3d6f4fb),
    UINT32_C(0x4369e96a),UINT32_C(0x346ed9fc),UINT32_C(0xad678846),UINT32_C(0xda60b8d0),UINT32_C(0x44042d73),UINT32_C(0x33031de5),UINT32_C(0xaa0a4c5f),UINT32_C(0xdd0d7cc9),
    UINT32_C(0x5005713c),UINT32_C(0x270241aa),UINT32_C(0xbe0b1010),UINT32_C(0xc90c2086),UINT32_C(0x5768b525),UINT32_C(0x206f85b3),UINT32_C(0xb966d409),UINT32_C(0xce61e49f),
    UINT32_C(0x5edef90e),UINT32_C(0x29d9c998),UINT32_C(0xb0d09822),UINT32_C(0xc7d7a8b4),UINT32_C(0x59b33d17),UINT32_C(0x2eb40d81),UINT32_C(0xb7bd5c3b),UINT32_C(0xc0ba6cad),
    UINT32_C(0xedb88320),UINT32_C(0x9abfb3b6),UINT32_C(0x03b6e20c),UINT32_C(0x74b1d29a),UINT32_C(0xead54739),UINT32_C(0x9dd277af),UINT32_C(0x04db2615),UINT32_C(0x73dc1683),
    UINT32_C(0xe3630b12),UINT32_C(0x94643b84),UINT32_C(0x0d6d6a3e),UINT32_C(0x7a6a5aa8),UINT32_C(0xe40ecf0b),UINT32_C(0x9309ff9d),UINT32_C(0x0a00ae27),UINT32_C(0x7d079eb1),
    UINT32_C(0xf00f9344),UINT32_C(0x8708a3d2),UINT32_C(0x1e01f268),UINT32_C(0x6906c2fe),UINT32_C(0xf762575d),UINT32_C(0x806567cb),UINT32_C(0x196c3671),UINT32_C(0x6e6b06e7),
    UINT32_C(0xfed41b76),UINT32_C(0x89d32be0),UINT32_C(0x10da7a5a),UINT32_C(0x67dd4acc),UINT32_C(0xf9b9df6f),UINT32_C(0x8ebeeff9),UINT32_C(0x17b7be43),UINT32_C(0x60b08ed5),
    UINT32_C(0xd6d6a3e8),UINT32_C(0xa1d1937e),UINT32_C(0x38d8c2c4),UINT32_C(0x4fdff252),UINT32_C(0xd1bb67f1),UINT32_C(0xa6bc5767),UINT32_C(0x3fb506dd),UINT32_C(0x48b2364b),
    UINT32_C(0xd80d2bda),UINT32_C(0xaf0a1b4c),UINT32_C(0x36034af6),UINT32_C(0x41047a60),UINT32_C(0xdf60efc3),UINT32_C(0xa867df55),UINT32_C(0x316e8eef),UINT32_C(0x4669be79),
    UINT32_C(0xcb61b38c),UINT32_C(0xbc66831a),UINT32_C(0x256fd2a0),UINT32_C(0x5268e236),UINT32_C(0xcc0c7795),UINT32_C(0xbb0b4703),UINT32_C(0x220216b9),UINT32_C(0x5505262f),
    UINT32_C(0xc5ba3bbe),UINT32_C(0xb2bd0b28),UINT32_C(0x2bb45a92),UINT32_C(0x5cb36a04),UINT32_C(0xc2d7ffa7),UINT32_C(0xb5d0cf31),UINT32_C(0x2cd99e8b),UINT32_C(0x5bdeae1d),
    UINT32_C(0x9b64c2b0),UINT32_C(0xec63f226),UINT32_C(0x756aa39c),UINT32_C(0x026d930a),UINT32_C(0x9c0906a9),UINT32_C(0xeb0e363f),UINT32_C(0x72076785),UINT32_C(0x05005713),
    UINT32_C(0x95bf4a82),UINT32_C(0xe2b87a14),UINT32_C(0x7bb12bae),UINT32_C(0x0cb61b38),UINT32_C(0x92d28e9b),UINT32_C(0xe5d5be0d),UINT32_C(0x7cdcefb7),UINT32_C(0x0bdbdf21),
    UINT32_C(0x86d3d2d4),UINT32_C(0xf1d4e242),UINT32_C(0x68ddb3f8),UINT32_C(0x1fda836e),UINT32_C(0x81be16cd),UINT32_C(0xf6b9265b),UINT32_C(0x6fb077e1),UINT32_C(0x18b74777),
    UINT32_C(0x88085ae6),UINT32_C(0xff0f6a70),UINT32_C(0x66063bca),UINT32_C(0x11010b5c),UINT32_C(0x8f659eff),UINT32_C(0xf862ae69),UINT32_C(0x616bffd3),UINT32_C(0x166ccf45),
    UINT32_C(0xa00ae278),UINT32_C(0xd70dd2ee),UINT32_C(0x4e048354),UINT32_C(0x3903b3c2),UINT32_C(0xa7672661),UINT32_C(0xd06016f7),UINT32_C(0x4969474d),UINT32_C(0x3e6e77db),
    UINT32_C(0xaed16a4a),UINT32_C(0xd9d65adc),UINT32_C(0x40df0b66),UINT32_C(0x37d83bf0),UINT32_C(0xa9bcae53),UINT32_C(0xdebb9ec5),UINT32_C(0x47b2cf7f),UINT32_C(0x30b5ffe9),
    UINT32_C(0xbdbdf21c),UINT32_C(0xcabac28a),UINT32_C(0x53b39330),UINT32_C(0x24b4a3a6),UINT32_C(0xbad03605),UINT32_C(0xcdd70693),UINT32_C(0x54de5729),UINT32_C(0x23d967bf),
    UINT32_C(0xb3667a2e),UINT32_C(0xc4614ab8),UINT32_C(0x5d681b02),UINT32_C(0x2a6f2b94),UINT32_C(0xb40bbe37),UINT32_C(0xc30c8ea1),UINT32_C(0x5a05df1b),UINT32_C(0x2d02ef8d)
};

static uint32_t crc32_step(uint32_t crc,const void *data,uint32_t bytes) {
    const uint8_t *p=(const uint8_t *)data;
    for(uint32_t i=0u;i<bytes;++i)
        crc=(crc>>8u)^crc32_table[(crc^p[i])&255u];
    return crc;
}

uint32_t fx_card_payload_crc32_step(uint32_t crc,const void *data,uint32_t bytes) {
    if(!data && bytes)return crc;
    return crc32_step(crc,data,bytes);
}
#endif

uint32_t fx_card_payload_crc32(const void *data,uint32_t bytes) {
    if(!data && bytes)return 0u;
    return ~crc32_step(UINT32_C(0xffffffff),data,bytes);
}

uint32_t fx_card_payload_file_crc32(const void *file,uint32_t file_bytes) {
    const uint8_t *p=(const uint8_t *)file;
    if(!p || file_bytes<FX_CARD_PAYLOAD_HEADER_BYTES)return 0u;
    uint32_t crc=crc32_step(UINT32_C(0xffffffff),p,20u);
    return ~crc32_step(crc,p+FX_CARD_PAYLOAD_HEADER_BYTES,file_bytes-FX_CARD_PAYLOAD_HEADER_BYTES);
}

uint32_t fx_card_payload_header_crc32(const FxCardPayloadHeader *header,const void *image) {
    if(!header || !image || header->header_bytes!=FX_CARD_PAYLOAD_HEADER_BYTES)return 0u;
    uint32_t crc=crc32_step(UINT32_C(0xffffffff),header,20u);
    return ~crc32_step(crc,image,header->image_bytes);
}

FxResult fx_card_payload_parse(const void *file,uint32_t bytes,uint32_t capacity,FxCardPayloadHeader *out) {
    if(!file || !out || bytes<sizeof(*out))return FX_ARGUMENT;
    FxCardPayloadHeader header;
    memcpy(&header,file,sizeof(header));
    if(header.magic!=FX_CARD_PAYLOAD_MAGIC ||
       header.header_bytes<sizeof(header) || header.header_bytes>FX_CARD_PAYLOAD_HEADER_MAX ||
       (header.header_bytes&3u))
        return FX_INTEGRITY;
    if(header.header_bytes>bytes || header.image_bytes!=bytes-header.header_bytes ||
       header.image_bytes<4u || header.image_bytes>capacity ||
       (header.entry_offset&3u) || header.entry_offset>header.image_bytes-4u)
        return FX_BOUNDS;
    if(fx_card_payload_file_crc32(file,bytes)!=header.crc32)
        return FX_INTEGRITY;
    if((header.flags & (FX_CARD_PAYLOAD_FLAG_MANDATORY_MASK & ~FX_CARD_PAYLOAD_KNOWN_MANDATORY))!=0u)
        return FX_CAPABILITY;
    if((header.flags & FX_CARD_PAYLOAD_FLAG_PIE)!=0u) {
        FxCardPieHeader pie;
        FxResult pr=fx_card_pie_parse(file,bytes,&header,&pie);
        if(pr!=FX_OK)return pr;
    }
    *out=header;
    return FX_OK;
}

FxResult fx_card_pie_parse(const void *file,uint32_t bytes,const FxCardPayloadHeader *header,FxCardPieHeader *out) {
    if(!file || !header || !out || !(header->flags & FX_CARD_PAYLOAD_FLAG_PIE))return FX_ARGUMENT;
    if(header->header_bytes<FX_CARD_PAYLOAD_HEADER_BYTES+FX_CARD_PIE_HEADER_BYTES ||
       bytes<header->header_bytes || bytes-header->header_bytes!=header->image_bytes)
        return FX_INTEGRITY;
    FxCardPieHeader pie;
    memcpy(&pie,(const uint8_t *)file+FX_CARD_PAYLOAD_HEADER_BYTES,sizeof(pie));
    if(pie.magic!=FX_CARD_PIE_MAGIC)return FX_INTEGRITY;
    if(pie.rx_bytes<4096u || (pie.rx_bytes&4095u) || pie.rx_bytes>FX_CARD_PIE_MAX_BYTES ||
       (pie.rw_file_bytes&3u) || pie.rw_file_bytes>pie.rw_mem_bytes ||
       pie.rw_mem_bytes>FX_CARD_PIE_MAX_BYTES-pie.rx_bytes)
        return FX_BOUNDS;
    uint32_t total_mem=(pie.rx_bytes+pie.rw_mem_bytes+4095u)&~4095u;
    if(!total_mem || total_mem>FX_CARD_PIE_MAX_BYTES)return FX_BOUNDS;
    uint32_t file_data=pie.rx_bytes+pie.rw_file_bytes;
    if(header->entry_offset>=pie.rx_bytes || (header->entry_offset&3u) ||
       pie.reloc_offset!=file_data || pie.reloc_offset>header->image_bytes)
        return FX_BOUNDS;
    uint32_t rem=header->image_bytes-pie.reloc_offset;
    if((rem&3u) || pie.reloc_count!=rem/4u)return FX_BOUNDS;
    *out=pie;
    return FX_OK;
}

FxResult fx_card_pie_relocate(uint8_t *image_rw,uint32_t file_data_bytes,uint64_t runtime_base,
                              const void *relocs_le32,uint32_t reloc_count) {
    if(!image_rw || file_data_bytes<8u || (reloc_count && !relocs_le32))return FX_ARGUMENT;
    const uint8_t *r=(const uint8_t *)relocs_le32;
    uint32_t prev=0u;
    for(uint32_t i=0u;i<reloc_count;++i) {
        uint32_t off;
        memcpy(&off,r+(size_t)i*4u,4u);
        if((off&7u) || off>file_data_bytes-8u || (i && off<=prev))return FX_INTEGRITY;
        prev=off;
        uint64_t val;
        memcpy(&val,image_rw+off,8u);
        val+=runtime_base;
        memcpy(image_rw+off,&val,8u);
    }
    return FX_OK;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static uint64_t elapsed(const FxCardBootIO *io,uint64_t began) {
    const uint64_t now=io->clock_ms(io->context);
    return now<began?0u:now-began;
}

static FxResult wait_for_mount(const FxCardBootIO *io,uint32_t timeout) {
    const uint64_t began=io->clock_ms(io->context);
    /* Also bound polling if the native clock stops advancing. */
    const uint32_t attempts=(timeout-1u)/POLL_MS+1u;
    for(uint32_t i=0;i<=attempts;++i) {
        const FxCardMountState state=io->mount_state(io->context);
        if(state==FX_CARD_MOUNT_READY)return FX_OK;
        if(state!=FX_CARD_MOUNT_PENDING)return FX_IO;
        const uint64_t spent=elapsed(io,began);
        if(spent>=timeout || i==attempts)return FX_TIMEOUT;
        const uint32_t remaining=timeout-(uint32_t)spent;
        const FxResult result=io->wait_ms(io->context,remaining<POLL_MS?remaining:POLL_MS);
        if(result!=FX_OK)return result;
    }
    return FX_TIMEOUT;
}

static FxResult read_body(const FxCardBootIO *io,uint32_t minimum,uint32_t maximum,int32_t fd,
                          uint64_t began,uint32_t timeout,uint8_t **buffer_io,uint32_t *cap_io,uint32_t *size) {
    uint32_t loaded=0u;
    uint64_t last_progress=began;
    const uint32_t hard_cap=timeout>HARD_LOAD_CAP_MS?timeout:HARD_LOAD_CAP_MS;
    for(uint32_t i=0;i<FX_READ_CALL_LIMIT;++i) {
        uint64_t now=io->clock_ms(io->context);
        if((now>=last_progress && now-last_progress>=timeout) ||
           (now>=began && now-began>=hard_cap))return FX_TIMEOUT;
        if((i&7u)==0u && io->mount_state(io->context)!=FX_CARD_MOUNT_READY)return FX_IO;
        uint32_t requested=maximum+1u-loaded,actual=0u;
        if(requested>READ_CHUNK)requested=READ_CHUNK;
        if(loaded+requested>*cap_io) {
            uint32_t next_cap=*cap_io;
            uint32_t limit=maximum+1u;
            while(next_cap<loaded+requested) {
                next_cap=(next_cap>limit/2u)?limit:next_cap*2u;
            }
            uint8_t *grown=io->allocate(io->context,next_cap);
            if(!grown)return FX_BUDGET;
            if(loaded)memcpy(grown,*buffer_io,loaded);
            io->release(io->context,*buffer_io);
            *buffer_io=grown;
            *cap_io=next_cap;
        }
        if(io->files.read(io->files.context,fd,(*buffer_io)+loaded,requested,&actual))return FX_IO;
        now=io->clock_ms(io->context);
        if((now>=last_progress && now-last_progress>=timeout) ||
           (now>=began && now-began>=hard_cap))return FX_TIMEOUT;
        if(actual>requested || actual>maximum-loaded)return FX_BOUNDS;
        if(!actual) {
            *size=loaded;
            return loaded>=minimum?FX_OK:FX_BOUNDS;
        }
        loaded+=actual;
        /* Progress lease (SL-10): renew idle timeout on forward bytes while
         * still enforcing hard_cap so slow large cards never false-timeout. */
        last_progress=now;
        if(io->progress)io->progress(io->context);
    }
    return FX_IO;
}

FxResult fx_card_boot_read(const FxCardBootIO *io,const char *path,uint32_t minimum,uint32_t maximum,
    uint32_t mount_timeout,uint32_t load_timeout,
    FxResult (*accept)(void *,const void *,uint32_t),void *context) {
    if(!io || !path || !minimum || minimum>maximum || maximum>FX_CARD_READ_MAX ||
       !mount_timeout || !load_timeout || !io->mount_state || !io->clock_ms || !io->wait_ms ||
       !io->allocate || !io->release || !accept || !io->files.open || !io->files.read || !io->files.close)
        return FX_ARGUMENT;
    FxResult result=wait_for_mount(io,mount_timeout);
    if(result!=FX_OK)return result;

    const uint64_t began=io->clock_ms(io->context);
    const uint32_t hard_cap=load_timeout>HARD_LOAD_CAP_MS?load_timeout:HARD_LOAD_CAP_MS;
    const int32_t fd=io->files.open(io->files.context,path,FX_TEXT_READ);
    if(fd<0)return (uint32_t)fd==io->missing_file_error?FX_EMPTY:FX_IO;

    uint8_t *buffer=0;
    uint32_t loaded=0u;
    uint32_t buf_cap=(maximum+1u<=INITIAL_BUF_CAP)?(maximum+1u):INITIAL_BUF_CAP;
    if(elapsed(io,began)>=load_timeout)result=FX_TIMEOUT;
    else {
        buffer=io->allocate(io->context,buf_cap);
        result=buffer?read_body(io,minimum,maximum,fd,began,load_timeout,&buffer,&buf_cap,&loaded):FX_BUDGET;
    }
    if(io->files.close(io->files.context,fd) && result==FX_OK)result=FX_CLOSE;
    if(result==FX_OK) {
        if(elapsed(io,began)>=hard_cap)result=FX_TIMEOUT;
        else if(io->mount_state(io->context)!=FX_CARD_MOUNT_READY)result=FX_IO;
        else if(elapsed(io,began)>=hard_cap)result=FX_TIMEOUT;
        else result=accept(context,buffer,loaded);
    }
    if(buffer)io->release(io->context,buffer);
    return result;
}
