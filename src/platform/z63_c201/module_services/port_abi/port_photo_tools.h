/* "camera.photo.tools" version 2 wire ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/photo_tools/include/fenestra_z63_sdk.h
 * byte-for-byte. All messages are little-endian without pointers. */
#ifndef PORT_PHOTO_TOOLS_H
#define PORT_PHOTO_TOOLS_H

#include "fenestra_platform.h"
#include <stddef.h>
#include <stdint.h>

#define FX_Z63_PHOTO_TOOLS_BINDING       "camera.photo.tools"
#define FX_Z63_PHOTO_TOOLS_VERSION       2u
#define FX_Z63_PHOTO_TOOLS_SDR_JPEG      0u
#define FX_Z63_PHOTO_TOOLS_SDR_HEIF      1u
#define FX_Z63_PHOTO_TOOLS_AREA_FX       0u
#define FX_Z63_PHOTO_TOOLS_AREA_DX       1u
#define FX_Z63_PHOTO_TOOLS_AREA_4_3      2u /* retired: never written */
#define FX_Z63_PHOTO_TOOLS_AREA_239      3u
#define FX_Z63_PHOTO_TOOLS_AREA_16_9     4u
#define FX_Z63_PHOTO_TOOLS_AREA_6524     6u
#define FX_Z63_PHOTO_TOOLS_AREA_1_1      8u
#define FX_Z63_PHOTO_TOOLS_XMP_CHUNK     512u
#define FX_Z63_PHOTO_TOOLS_XMP_MAX       4096u

enum {
    FX_Z63_PHOTO_TOOLS_STATUS = 0u,
    FX_Z63_PHOTO_TOOLS_WRITE_AREA = 1u,
    FX_Z63_PHOTO_TOOLS_WRITE_TONE = 2u,
    FX_Z63_PHOTO_TOOLS_RESTORE = 3u,
    FX_Z63_PHOTO_TOOLS_REPORT = 4u,
    FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG = 5u,
    FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP = 6u,
    FX_Z63_PHOTO_TOOLS_XMP_COMMIT = 7u
};

#define FX_Z63_PT_F_ADMITTED            1u
#define FX_Z63_PT_F_PREIMAGE            2u
#define FX_Z63_PT_F_SDR_PREIMAGE        4u
#define FX_Z63_PT_F_ROUTEB_PREIMAGE     8u
#define FX_Z63_PT_F_ORDINARY            16u
#define FX_Z63_PT_F_RECORD_BUSY         32u
#define FX_Z63_PT_F_ROUTEB_BUFFER_BUSY  64u
#define FX_Z63_PT_F_BOOTED              128u
#define FX_Z63_PT_F_SDR_WIRED           256u
#define FX_Z63_PT_F_RAW_WIRED           512u /* Full-frame capture, not metadata alone. */
/* Retire bit 1024 so a legacy selector cannot use the new menu protocol. */
#define FX_Z63_PT_F_SDR_CONFIRMED       8192u /* Native SDR child, compressed output and cancellable events. */
#define FX_Z63_PT_F_SDR_ULTRA           16384u /* Three-choice SDR selector and per-shot HEIF quality. */
#define FX_Z63_PT_F_SDR_BURST           32768u /* Port supports SDR HEIF in C15..C120. */
#define FX_Z63_PT_F_SDR_FAILED          2048u /* Synchronous encode or copy failed on our latest shot. */

#define FX_Z63_PT_R_SDR_HEIF            1u
#define FX_Z63_PT_R_RAW_UNCROPPED       2u
#define FX_Z63_PT_R_ROUTEB_ACTIVE       4u
#define FX_Z63_PT_R_WIDE_DIRTY          8u
#define FX_Z63_PT_R_SDR_READY           16u
#define FX_Z63_PT_R_SDR_BURST           64u /* Only while HEIF and READY are set for a burst. */
#define FX_Z63_PT_R_SDR_ULTRA           32u /* Requires HEIF. READY still controls capture. */

#define FX_Z63_PHOTO_TOOLS_FEATURE_ID   21u
#define FX_Z63_PHOTO_SDR_MODE_JPEG      0u
#define FX_Z63_PHOTO_SDR_MODE_HEIF      1u
#define FX_Z63_PHOTO_CTX_COMBO_OFFSET   0x294u
#define FX_Z63_PHOTO_CTX_MODE_OFFSET    0x2fcu

#define FX_Z63_ROUTE_B_JPEG             0u
#define FX_Z63_ROUTE_B_HEIF             1u

#define FX_Z63_WIDE_STAGE_GEOMETRY_RECORD (1u << 1)
#define FX_Z63_WIDE_STAGE_SHOT_RECORD     (1u << 2)
#define FX_Z63_WIDE_STAGE_ENCODER_CONFIG  (1u << 3)
#define FX_Z63_WIDE_STAGE_LIVEVIEW        (1u << 4)
#define FX_Z63_WIDE_STAGE_AF              (1u << 5)
#define FX_Z63_WIDE_STAGE_SNOR_DESCRIPTOR (1u << 6)

#define FX_Z63_PHOTO_ROI_FX_L_W         6048u
#define FX_Z63_PHOTO_ROI_FX_L_H         4032u
#define FX_Z63_PHOTO_ROI_FX_BASE_X      8u
#define FX_Z63_PHOTO_ROI_FX_BASE_Y      4u
#define FX_Z63_PHOTO_ROI_ALIGN          8u

#define FX_Z63_NEF_CROP45_BYTES         8u
#define FX_Z63_NEF_INFO0B_BYTES         16u
#define FX_Z63_NEF_INFO0B_CRC_AT        12u
#define FX_Z63_NEF_INFO0B_CRC_SPAN      12u

typedef struct {
    uint32_t flags, stock_area, tone_mode, release_mode, stock_sdr_heif, reserved;
} FxZ63PhotoToolsStatus;

typedef struct {
    uint32_t flags, image_area, selected_custom, wide_stage, wide_failed_stage, sdr_ack;
} FxZ63PhotoToolsReport;

typedef struct {
    uint32_t selector;
    uint32_t roi_x, roi_y, roi_w, roi_h;
    uint32_t lv_num, lv_den;
    uint32_t af_x, af_y, af_w, af_h;
} FxZ63PhotoToolsRouteB;

typedef struct {
    uint32_t offset, total, aspect, width, height;
    uint8_t data[FX_Z63_PHOTO_TOOLS_XMP_CHUNK];
} FxZ63PhotoToolsXmpChunk;

typedef struct {
    uint32_t value, reserved;
} FxZ63PhotoToolsRequest;

typedef struct {
    uint16_t x0, y0, width, height;
} FxZ63PhotoCropRect;

_Static_assert(sizeof(FxZ63PhotoToolsStatus) == 24u, "Z63 photo tools status ABI");
_Static_assert(sizeof(FxZ63PhotoToolsReport) == 24u, "Z63 photo tools report ABI");
_Static_assert(sizeof(FxZ63PhotoToolsRouteB) == 44u, "Z63 photo tools routeb ABI");
_Static_assert(sizeof(FxZ63PhotoToolsXmpChunk) == 532u, "Z63 photo tools xmp ABI");
_Static_assert(sizeof(FxZ63PhotoToolsRequest) == 8u, "Z63 photo tools request ABI");

/* Shared state & hooks between photo_tools_svc.c and photo_nef_writer.c */
void fx_z63_photo_tools_set_enabled(int enabled);
void fx_z63_photo_tools_tick(void);
int fx_z63_photo_tools_admitted(void);
int fx_z63_photo_tools_menu_preimage_ok(void);
int fx_z63_photo_tools_sdr_preimage_ok(void);
int fx_z63_photo_tools_routeb_preimage_ok(void);
int fx_z63_photo_tools_sdr_wired(void);
/* Port-local callbacks can revoke a selection, never authorize a capture. */
void fx_z63_photo_tools_sdr_revoke(void);
void fx_z63_photo_tools_sdr_input(int queued);
void fx_z63_photo_tools_sdr_detach(void);
uint32_t fx_z63_photo_tools_sdr_epoch(void);
#define FX_Z63_PT_SDR_PAUSED 2
int fx_z63_photo_tools_sdr_shown(void);
uint32_t fx_z63_photo_tools_release_mode(void);
int fx_z63_photo_tools_record_busy(void);
const FxZ63PhotoToolsReport *fx_z63_photo_tools_report(void);
const FxZ63PhotoToolsRouteB *fx_z63_photo_tools_routeb(void);
const uint8_t *fx_z63_photo_tools_xmp_packet(uint32_t *bytes, uint32_t *aspect);
void *fx_z63_photo_tools_alloc(uint32_t bytes, uint32_t align);
void fx_z63_photo_tools_release(void *ptr);

/* Firmware route targets */
uint32_t fx_z63_photo_tools_sdr_apply_ctx(void *ctx);
uint64_t fx_z63_photo_tools_routeb_jpeg(uint64_t channel, uint64_t request,
                                        uint64_t job, uint64_t primary, uint64_t file);
uint64_t fx_z63_photo_tools_routeb_heif(uint64_t request, uint64_t callback, uint64_t job);
uint32_t fx_z63_photo_tools_routeb_lv_route(uint64_t session, uint64_t out);
uint64_t fx_z63_photo_tools_routeb_af_route(uint64_t a0, uint64_t a1, uint64_t a2,
                                            uint64_t a3, uint64_t x4);

/* NEF writer helpers & entry hooks */
uint16_t fx_z63_nef_crc16(const uint8_t *bytes, size_t length);
FxResult fx_z63_nef_write_crop45(uint8_t *record, const FxZ63PhotoCropRect *rect);
FxResult fx_z63_nef_write_info0b(uint8_t *record, const FxZ63PhotoCropRect *rect);
void fx_z63_photo_nef45_hook(uint64_t a0, uint64_t a1, uint64_t a2);
void fx_z63_photo_nef0b_hook(uint64_t a0, uint64_t a1, uint64_t a2);
void fx_z63_photo_nefxmp_hook(uint64_t a0, uint64_t a1, uint64_t a2);

#endif
