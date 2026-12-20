#ifndef FENESTRA_Z63_PHOTO_TOOLS_H
#define FENESTRA_Z63_PHOTO_TOOLS_H

#include "fenestra_platform.h"
#include "photo_roi.h"
#include <stdatomic.h>
#include <stdint.h>

#define FX_Z63_PHOTO_TOOLS_FEATURE "photo_tools"

/* Route B is opt-in at build time. Host fixtures keep the macro off unless
 * explicitly testing the route adapters. */
#ifndef FX_Z63_ROUTE_B_PRODUCTION
#define FX_Z63_ROUTE_B_PRODUCTION 0
#endif

enum {
    FX_Z63_ROUTE_B_JPEG = 0u,
    FX_Z63_ROUTE_B_HEIF = 1u,
    FX_Z63_ROUTE_B_EVIDENCE_QUEUE = 1u << 0,
    FX_Z63_ROUTE_B_EVIDENCE_LIVEVIEW = 1u << 1,
    FX_Z63_ROUTE_B_EVIDENCE_AF = 1u << 2,
    FX_Z63_ROUTE_B_EVIDENCE_ALL = FX_Z63_ROUTE_B_EVIDENCE_QUEUE |
                                  FX_Z63_ROUTE_B_EVIDENCE_LIVEVIEW |
                                  FX_Z63_ROUTE_B_EVIDENCE_AF,
};

/* Runtime-only wide-crop checkpoints. The ImageFrame setting remains stock
 * and the sensor descriptor bit stays clear until a writable, reversible
 * SNOR adapter is proven. */
enum {
    FX_Z63_WIDE_STAGE_IMAGEFRAME_SET = 1u << 0,
    FX_Z63_WIDE_STAGE_GEOMETRY_RECORD = 1u << 1,
    FX_Z63_WIDE_STAGE_SHOT_RECORD = 1u << 2,
    FX_Z63_WIDE_STAGE_ENCODER_CONFIG = 1u << 3,
    FX_Z63_WIDE_STAGE_LIVEVIEW = 1u << 4,
    FX_Z63_WIDE_STAGE_AF = 1u << 5,
    FX_Z63_WIDE_STAGE_SNOR_DESCRIPTOR = 1u << 6,
    FX_Z63_WIDE_STAGE_ALL = FX_Z63_WIDE_STAGE_IMAGEFRAME_SET |
                            FX_Z63_WIDE_STAGE_GEOMETRY_RECORD |
                            FX_Z63_WIDE_STAGE_SHOT_RECORD |
                            FX_Z63_WIDE_STAGE_ENCODER_CONFIG |
                            FX_Z63_WIDE_STAGE_LIVEVIEW |
                            FX_Z63_WIDE_STAGE_AF |
                            FX_Z63_WIDE_STAGE_SNOR_DESCRIPTOR,
};

/* C2.01 DSID keys, independently checked in the stock menu callbacks:
 *   0x07000501 ImageFrame  (0 FX, 1 DX, 4 16:9, 8 1:1; 2/3/6 fail-closed)
 *   0x07000593 ToneMode    (0 SDR, 1 HLG)
 * The Stock release-mode reader in sdk.c already uses 0x2026. */
#define FX_Z63_PHOTO_KEY_IMAGE_AREA UINT32_C(0x07000501)
#define FX_Z63_PHOTO_KEY_TONE_MODE  UINT32_C(0x07000593)
#define FX_Z63_PHOTO_KEY_RELEASE    UINT32_C(0x00002026)

/* Source: unmodified Nikon Z6III C2.01 stock image.
 * Still-capture combo/mode live at ctx+0x294 / ctx+0x2FC (0 = JPEG,
 * 1 = HEIF); HEIF uses DCF type 1 and container job 3. */
#define FX_Z63_PHOTO_SDR_MODE_JPEG    UINT32_C(0)
#define FX_Z63_PHOTO_SDR_MODE_HEIF    UINT32_C(1)
#define FX_Z63_PHOTO_DCF_TYPE_HEIF    UINT32_C(1)
#define FX_Z63_PHOTO_CONTAINER_HEIF   UINT32_C(3)
#define FX_Z63_PHOTO_CTX_COMBO_OFFSET 0x294u
#define FX_Z63_PHOTO_CTX_MODE_OFFSET  0x2FCu

enum {
    FX_Z63_PHOTO_AREA_FX = 0u,
    FX_Z63_PHOTO_AREA_DX = 1u,
    FX_Z63_PHOTO_AREA_43 = 2u,    /* retired: never written */
    FX_Z63_PHOTO_AREA_239 = 3u,   /* retired: never written */
    FX_Z63_PHOTO_AREA_169 = 4u,
    FX_Z63_PHOTO_AREA_6524 = 6u,  /* retired: never written */
    FX_Z63_PHOTO_AREA_11 = 8u,
};

/* FX L packed 8-bit 4:2:2 only. Returns tight output height or zero for stock.
 * The selector is private and must never be written to ImageFrame. */
uint32_t fx_z63_photo_tools_crop_422(uint32_t area, const uint8_t *src,
                                     uint64_t pitch, uint64_t capacity,
                                     uint8_t *dst, uint64_t dst_capacity);

struct FxZ63PortState;

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t sdr_heif;
    _Atomic uint32_t image_area;
    _Atomic uint32_t raw_uncropped;
    _Atomic uint32_t stock_area;
    _Atomic uint32_t selected_custom;
    _Atomic uint32_t routeb_evidence;
    _Atomic uintptr_t routeb_buffer; /* low 2 bits: 0 idle, 1 reserved, 2 held */
    _Atomic uint32_t diag_area_callbacks;
    _Atomic uint32_t diag_last_area;
    _Atomic uint32_t diag_last_area_result;
    _Atomic uint32_t diag_sdr_callbacks;
    _Atomic uint32_t diag_last_sdr_result;
    _Atomic uint32_t diag_last_tone_set;
    _Atomic uint32_t diag_last_tone_readback;
    _Atomic uint32_t diag_last_route_ready;
    _Atomic uint32_t diag_ctx_callbacks;
    _Atomic uint32_t diag_last_ctx_combo;
    _Atomic uint32_t diag_last_ctx_mode;
    _Atomic uint32_t diag_last_ctx_effective;
    _Atomic uint32_t wide_stage;
    _Atomic uint32_t wide_failed_stage;
    _Atomic uint32_t wide_rollback;
    _Atomic uint32_t wide_imageframe_set;
    _Atomic uint32_t wide_imageframe_readback;
    _Atomic uint32_t wide_roi_x;
    _Atomic uint32_t wide_roi_y;
    _Atomic uint32_t wide_roi_w;
    _Atomic uint32_t wide_roi_h;
} FxZ63PhotoTools;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t stride;
} FxZ63RouteBView;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
} FxZ63RouteBAfBox;

void fx_z63_photo_tools_init(FxZ63PhotoTools *);
void fx_z63_photo_tools_arm(struct FxZ63PortState *);
FxResult fx_z63_photo_tools_rollback(struct FxZ63PortState *);
void fx_z63_photo_tools_reset(struct FxZ63PortState *);

int fx_z63_photo_tools_menu_allowed(const struct FxZ63PortState *);
int fx_z63_photo_tools_sdr_heif_wired(void);
int fx_z63_photo_tools_sdr_menu_allowed(const struct FxZ63PortState *);
int fx_z63_photo_tools_sdr_heif(const struct FxZ63PortState *);
int fx_z63_photo_tools_sdr_preimage_ok(void);
int fx_z63_photo_tools_sdr_route_ready(const struct FxZ63PortState *);
uint32_t fx_z63_photo_tools_sdr_effective_mode(const struct FxZ63PortState *,
                                               uint32_t stock_mode, uint32_t combo);
uint32_t fx_z63_photo_tools_sdr_chain_mode(const struct FxZ63PortState *,
                                           uint32_t stock_mode, uint32_t combo,
                                           uint32_t dcf_type,
                                           uint32_t container_job);
uint32_t fx_z63_photo_tools_sdr_apply_ctx(void *);
int fx_z63_photo_tools_raw_uncropped(const struct FxZ63PortState *);
uint32_t fx_z63_photo_tools_image_area(const struct FxZ63PortState *);
int fx_z63_photo_tools_ordinary_mode(const struct FxZ63PortState *);

FxResult fx_z63_photo_tools_select_sdr(struct FxZ63PortState *, int heif);
FxResult fx_z63_photo_tools_select_area(struct FxZ63PortState *, uint32_t area);
FxResult fx_z63_photo_tools_toggle_raw(struct FxZ63PortState *);
int fx_z63_photo_tools_sync_area(struct FxZ63PortState *, uint32_t *area);

/* Called only at the private, format-specific queue boundary. A zero return
 * means the caller must submit the original stock buffer unchanged. */
int fx_z63_photo_tools_routeb_crop(const struct FxZ63PortState *, uint32_t format,
                                   const uint8_t *src,
                                   const FxZ63PhotoRoiPlane *plane,
                                   uint8_t *dst, uint64_t dst_pitch,
                                   uint64_t dst_capacity,
                                   FxZ63PhotoRoiRect *out_roi);
int fx_z63_photo_tools_routeb_af_map(const struct FxZ63PortState *,
                                     const int32_t in_corners[4],
                                     int32_t out_corners[4]);
int fx_z63_photo_tools_routeb_liveview(const struct FxZ63PortState *,
                                       uint32_t view_w, uint32_t view_h,
                                       FxZ63RouteBView *out);
int fx_z63_photo_tools_routeb_af(const struct FxZ63PortState *,
                                 const FxZ63PhotoRoiRect *stock_af,
                                 uint32_t cx, uint32_t cy, uint32_t radius,
                                 FxZ63RouteBAfBox *out);
int fx_z63_photo_tools_routeb_observe(struct FxZ63PortState *, uint32_t evidence);
int fx_z63_photo_tools_routeb_active(const struct FxZ63PortState *);
int fx_z63_photo_tools_routeb_preimage_ok(void);
FxResult fx_z63_photo_tools_routeb_select(struct FxZ63PortState *, uint32_t area);
uint32_t fx_z63_photo_tools_display_area(const struct FxZ63PortState *);

/* Production queue/view/AF route adapters. Every adapter calls the stock
 * continuation unchanged when the compile gate, evidence gate, private ROI
 * selection or runtime preimage check is not satisfied. */
uint64_t fx_z63_photo_tools_routeb_jpeg(uint64_t channel, uint64_t request,
                                        uint64_t job, uint64_t primary,
                                        uint64_t file);
uint64_t fx_z63_photo_tools_routeb_heif(uint64_t request, uint64_t callback,
                                        uint64_t job);
uint32_t fx_z63_photo_tools_routeb_lv_route(uint64_t session, uint64_t out);
uint64_t fx_z63_photo_tools_routeb_af_route(uint64_t a0, uint64_t a1,
                                            uint64_t a2, uint64_t a3,
                                            uint64_t x4);

/* Stock symbols, supplied by defsym stubs on target and host fixtures. */
uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t, uint64_t);
uint64_t fx_z63_photo_routeb_stock_heif(uint64_t, uint64_t);
uint32_t fx_z63_photo_routeb_stock_lv(uint64_t, uint64_t);
uint64_t fx_z63_photo_routeb_stock_af(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t);
void *fx_z63_photo_routeb_alloc(uint32_t, uint32_t);
void fx_z63_photo_routeb_release(void *);

#endif
