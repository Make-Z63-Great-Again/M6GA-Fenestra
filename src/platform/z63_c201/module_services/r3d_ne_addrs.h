/* Nikon Z6III C2.01 stock RAW recorder and file type property. */
#ifndef FENESTRA_Z63_R3D_NE_ADDRS_H
#define FENESTRA_Z63_R3D_NE_ADDRS_H

#ifdef __ASSEMBLER__
#define R3D_U64(x) x
#define R3D_U32(x) x
#else
#include <stdint.h>
#define R3D_U64(x) UINT64_C(x)
#define R3D_U32(x) UINT32_C(x)
#endif

#define Z63_R3D_VIDEO_GET        R3D_U64(0x41006700)
#define Z63_R3D_VIDEO_SET        R3D_U64(0x403ffcd4)
#define Z63_R3D_FILE_TYPE_KEY    R3D_U32(0x06000f06)
#define Z63_R3D_HUD_DRAW         R3D_U64(0x40435914)
#define Z63_R3D_PREPARE_SITE     R3D_U64(0x40757a20)
#define Z63_R3D_PREPARE_STOCK    R3D_U32(0xb9400348)
#define Z63_R3D_PREPARE_RESUME   R3D_U64(0x40757a24)
#define Z63_R3D_DESCRIBE_SITE    R3D_U64(0x40d1b81c)
#define Z63_R3D_DESCRIBE_STOCK   R3D_U32(0x97ff5200)
#define Z63_R3D_DESCRIBE         R3D_U64(0x40cf001c)
#define Z63_R3D_SPLIT_SITE       R3D_U64(0x40761e70)
#define Z63_R3D_SPLIT_STOCK      R3D_U32(0x940522f4)
#define Z63_R3D_SPLIT            R3D_U64(0x408aaa40)
#define Z63_R3D_CREATE_SITE      R3D_U64(0x408aa824)
#define Z63_R3D_CREATE_STOCK     R3D_U32(0x94002191)
#define Z63_R3D_CREATE           R3D_U64(0x408b2e68)
#define Z63_R3D_DCF_OK           R3D_U32(0x04350080)
#define Z63_R3D_DCF_INVALID      R3D_U32(0x04350089)
#define Z63_R3D_PATH             R3D_U64(0x408aa7bc)
#define Z63_R3D_PRIMARY_ID       R3D_U64(0xa048c27d8)
#define Z63_R3D_PRIMARY_PATH     R3D_U64(0xa048c27e0)
#define Z63_R3D_PRIMARY_SLOT     R3D_U64(0xa048c5828)

#endif
