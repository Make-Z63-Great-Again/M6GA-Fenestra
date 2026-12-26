/* Verified Nikon Z6III C2.01 addresses for camera.audio.capture_filter v1.
 * Shared by audio_capture_filter.c and audio_capture_filter_gates.S (R-ARCH-11). */
#ifndef FENESTRA_Z63_AUDIO_CAPTURE_FILTER_ADDRS_H
#define FENESTRA_Z63_AUDIO_CAPTURE_FILTER_ADDRS_H

#ifdef __ASSEMBLER__
#define ACF_U64(x) x
#define ACF_U32(x) x
#else
#include <stdint.h>
#define ACF_U64(x) UINT64_C(x)
#define ACF_U32(x) UINT32_C(x)
#endif

/* Stock audio-control message 0x111 capture-block arm.
 * Displaced range: 0x40c814c8..0x40c814d8 (5 instructions, 20 bytes):
 *   mov  x8, #0xfa58
 *   ldr  x9, [x19, #0x28]
 *   movk x8, #0x2e7, lsl #16
 *   movk x8, #0xa, lsl #32
 *   movk x8, #0, lsl #48
 * Resumes at 0x40c814dc. */
#define Z63_ACF_SITE            ACF_U64(0x40c814c8)
#define Z63_ACF_STOCK           ACF_U32(0xd29f4b08)
#define Z63_ACF_RESUME          ACF_U64(0x40c814dc)

#define Z63_ACF_MSG_PAYLOAD_OFF ACF_U32(0x28)
#define Z63_ACF_DISP_IMM0       0xfa58
#define Z63_ACF_DISP_IMM1       0x2e7
#define Z63_ACF_DISP_IMM2       0xa
#define Z63_ACF_DISP_IMM3       0

/* Largest stock capture block: 240 stereo frames of 32-bit words. */
#define Z63_ACF_BLOCK_BYTES_MAX ACF_U32(1920)
#define Z63_ACF_PAYLOAD_BLK_OFF ACF_U32(8)
#define Z63_ACF_PAYLOAD_LEN_OFF ACF_U32(16)

#endif
