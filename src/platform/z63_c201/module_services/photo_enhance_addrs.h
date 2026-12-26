/* Verified Nikon Z6III C2.01 addresses for camera.photo.enhance v2.
 * Shared by photo_enhance.c and photo_enhance_gates.S (R-ARCH-11). */
#ifndef FENESTRA_Z63_PHOTO_ENHANCE_ADDRS_H
#define FENESTRA_Z63_PHOTO_ENHANCE_ADDRS_H

#ifdef __ASSEMBLER__
#define PE_U64(x) x
#define PE_U32(x) x
#else
#include <stdint.h>
#define PE_U64(x) UINT64_C(x)
#define PE_U32(x) UINT32_C(x)
#endif

/* Stock DSID getter / setter tail-branch sites. */
#define Z63_PE_STOCK_SETTING_GET   PE_U64(0x403ffcd0)
#define Z63_PE_STOCK_SETTING_GET_W PE_U32(0x14337cfb)
#define Z63_PE_EXPOSURE_SITE       PE_U64(0x403ffcd4)
#define Z63_PE_EXPOSURE_STOCK      PE_U32(0x14337dbf)
#define Z63_PE_STOCK_SET           PE_U64(0x410df3d0)
#define Z63_PE_STOCK_SET_W         PE_U32(0xf81d0ffe)

/* Interval-duration CBZ deciding LENR dark-frame addition. */
#define Z63_PE_LENR_SITE           PE_U64(0x406294a8)
#define Z63_PE_LENR_STOCK          PE_U32(0x34000080)
#define Z63_PE_STOCK_LENR_RUN      PE_U64(0x406294ac)
#define Z63_PE_STOCK_LENR_SKIP     PE_U64(0x406294b8)

/* C2.01 DSID property keys. */
#define Z63_PE_KEY_EXPOSURE_SMOOTHING PE_U32(0x02000437)
#define Z63_PE_KEY_LONG_EXPOSURE_NR   PE_U32(0x07000f15)
#define Z63_PE_KEY_SHUTTER_SPEED      PE_U32(0x07000208)
#define Z63_PE_KEY_ISO                PE_U32(0x07000f08)
#define Z63_PE_KEY_FNUMBER            PE_U32(0x07000f09)
#define Z63_PE_KEY_RELEASE            PE_U32(0x00002026)

#endif
