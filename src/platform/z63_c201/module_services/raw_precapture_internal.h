/* Internal cross-TU interface for z63.raw.precapture v1 module service. */
#ifndef FX_Z63_RAW_PRECAPTURE_INTERNAL_H
#define FX_Z63_RAW_PRECAPTURE_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "raw_precapture_addrs.h"
#include "port_raw_precapture.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

/* HSFC TENC/TDEC channel 12 uses rate index 2 for both HE choices.
 * Encoded length is floor(width * height * 30 / 80 / 512) * 512.
 * Neither pool capacity nor E+0x48 is the TIFF StripByteCounts value. */
#define PC_RELEASE_C120         4u
#define PC_AREA_FX              0u
#define PC_AREA_DX              1u
#define PC_FX_DIMS              ((UINT32_C(4040) << 16) | UINT32_C(6064))
#define PC_DX_DIMS              ((UINT32_C(2664) << 16) | UINT32_C(4000))
#define PC_HE_BYTES_6064x4040   UINT32_C(9186816)
#define PC_HE_BYTES_4000x2664   UINT32_C(3995648)
#define PC_CROP_RECT(w, h)      (((uint64_t)((h) - 4u) << 48) | \
                                 ((uint64_t)((w) - 8u) << 32) | \
                                 (UINT64_C(4) << 16) | 8u)
#define PC_FX_RECT              PC_CROP_RECT(6064u, 4040u)
#define PC_DX_RECT              PC_CROP_RECT(4000u, 2664u)

#define PC_F_IDS                0x14u
#define PC_F_Y                  0x620u
#define PC_F_E                  0x6c0u
#define PC_F_M                  0x710u
#define PC_M_SEQ                0x120u
#define PC_M_MODE               0x294u
#define PC_M_Q                  0x26cu
#define PC_M_WRITE              0x2498u
#define PC_M_RAW_RECT           0x280u
#define PC_M_RELEASE            0x24a4u
#define PC_E_ALLOCATION         0x8u
#define PC_E_BLK                0x30u
#define PC_E_PAY                0x40u
#define PC_E_LEN                0x48u
#define PC_Y_DESC               0x58u
#define PC_Y_JPEG               0x38u
#define PC_Y_JFHD               0xa0u
#define PC_Y_JVGA               0xc0u
#define PC_Y_PFULL              0x100u
#define PC_Y_PFHD               0x120u
#define PC_Y_PVGA               0x140u
#define PC_ENTRY_WMODE          0x2b8u
#define PC_PREVIEW_TYPE         1u
#define PC_ID_RAW_NIBBLE        2u
#define PC_FRAME_M_KIND         3u

enum {
    PC_ADMIT_FAIL_NONE = 0u,
    PC_ADMIT_FAIL_PLAN_INVALID = 1u,
    PC_ADMIT_FAIL_CONTROL_OFF = 2u,
    PC_ADMIT_FAIL_NOT_HE_RELEASE = 3u,
    PC_ADMIT_FAIL_QUALITY = 4u,
    PC_ADMIT_FAIL_FRAME = 5u,
};

extern uint32_t fx_z63_pc_stock_hsfc(void);
uint32_t fx_z63_pc_ui_hsfc(void);
uint32_t fx_z63_pc_icon_read(uint32_t key);
uint32_t fx_z63_pc_preview_read(const uint32_t *keys, uint32_t *values, uint32_t count);
extern uint32_t fx_z63_pc_stock_display_get(const uint32_t *keys, uint32_t *values,
                                             uint32_t count);
int32_t fx_z63_pc_shot_read(const uint32_t *keys, uint32_t *values, uint32_t count);
extern int32_t fx_z63_pc_stock_shot_get(const uint32_t *keys, uint32_t *values, uint32_t count);
extern uint32_t fx_z63_pc_stock_setting_get(uint32_t key);
extern uint64_t fx_z63_pc_stock_mark(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_pc_stock_free(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_pc_stock_now(uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_pc_stock_fill(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);

__attribute__((visibility("hidden"))) uint32_t fxi_pc_plan_release(void);
__attribute__((visibility("hidden"))) uint32_t fxi_pc_epoch(void);
__attribute__((visibility("hidden"))) FxZ63PcRing *fxi_pc_ring_ptr(void);
__attribute__((visibility("hidden"))) void fxi_pc_note_strip(uint32_t dims, uint32_t raw48,
                                                             uint64_t pay, int refused);
__attribute__((visibility("hidden"))) void fxi_pc_note_mark_call(void);
__attribute__((visibility("hidden"))) void fxi_pc_note_admit_inputs(uint32_t rel, uint32_t qual,
                                                                    uint32_t comp);
__attribute__((visibility("hidden"))) void fxi_pc_note_admit_why(uint32_t why);
__attribute__((visibility("hidden"))) void fxi_pc_note_mode_not_jpeg(void);
__attribute__((visibility("hidden"))) void fxi_pc_note_mark_no_raw(void);
__attribute__((visibility("hidden"))) uint32_t fxi_pc_stock_hsfc_values(uint32_t hdr, uint32_t raw,
                                                                        uint32_t release);
__attribute__((visibility("hidden"))) int fxi_pc_he_release(uint32_t release, uint32_t compression);

#endif
