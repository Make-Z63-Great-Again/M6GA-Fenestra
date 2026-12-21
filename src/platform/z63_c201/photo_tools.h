#ifndef FENESTRA_Z63_PHOTO_TOOLS_H
#define FENESTRA_Z63_PHOTO_TOOLS_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"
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
};

/* Wide-crop checkpoints mirrored into DIAG.TXT. The ImageFrame setting stays
 * stock and the sensor descriptor bit stays clear until a writable, reversible
 * SNOR adapter is proven. */
enum {
    FX_Z63_WIDE_STAGE_IMAGEFRAME_SET = 1u << 0,
    FX_Z63_WIDE_STAGE_GEOMETRY_RECORD = 1u << 1,
    FX_Z63_WIDE_STAGE_SHOT_RECORD = 1u << 2,
    FX_Z63_WIDE_STAGE_ENCODER_CONFIG = 1u << 3,
    FX_Z63_WIDE_STAGE_LIVEVIEW = 1u << 4,
    FX_Z63_WIDE_STAGE_AF = 1u << 5,
    FX_Z63_WIDE_STAGE_SNOR_DESCRIPTOR = 1u << 6,
};

/* C2.01 DSID keys:
 *   0x07000501 ImageFrame  (0 FX, 1 DX, 4 16:9, 8 1:1; 2/3/6 are retired)
 *   0x07000593 ToneMode    (0 SDR, 1 HLG)
 * The stock release-mode reader in sdk.c already uses 0x2026. */
#define FX_Z63_PHOTO_KEY_IMAGE_AREA UINT32_C(0x07000501)
#define FX_Z63_PHOTO_KEY_TONE_MODE  UINT32_C(0x07000593)
#define FX_Z63_PHOTO_KEY_RELEASE    UINT32_C(0x00002026)

/* Still-capture combo/mode live at ctx+0x294 / ctx+0x2FC (0 = JPEG,
 * 1 = HEIF). */
#define FX_Z63_PHOTO_SDR_MODE_JPEG    UINT32_C(0)
#define FX_Z63_PHOTO_SDR_MODE_HEIF    UINT32_C(1)
#define FX_Z63_PHOTO_CTX_COMBO_OFFSET 0x294u
#define FX_Z63_PHOTO_CTX_MODE_OFFSET  0x2FCu

enum {
    FX_Z63_PHOTO_AREA_FX = 0u,
    FX_Z63_PHOTO_AREA_DX = 1u,
    FX_Z63_PHOTO_AREA_43 = 2u,    /* retired: never written */
    FX_Z63_PHOTO_AREA_239 = 3u,   /* private Route B selector */
    FX_Z63_PHOTO_AREA_169 = 4u,
    FX_Z63_PHOTO_AREA_6524 = 6u,  /* private Route B selector */
    FX_Z63_PHOTO_AREA_11 = 8u,
};

/* Z6III C2.01 FX L visible window and sensor-base origin. */
#define FX_Z63_PHOTO_ROI_FX_L_W UINT32_C(6048)
#define FX_Z63_PHOTO_ROI_FX_L_H UINT32_C(4032)
#define FX_Z63_PHOTO_ROI_FX_BASE_X UINT32_C(8)
#define FX_Z63_PHOTO_ROI_FX_BASE_Y UINT32_C(4)
#define FX_Z63_PHOTO_ROI_ALIGN UINT32_C(8)
#define FX_Z63_PHOTO_FULL_WIDTH 6048u
#define FX_Z63_PHOTO_FULL_HEIGHT 4032u

struct FxZ63PortState;

/* Embedded in FxZ63PortState.photo: field order and offsets are a fixed
 * contract. It now only carries the preimage/stock mirrors and DIAG counters;
 * every policy decision lives in the plugin's published REPORT. */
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

/* Lifecycle kept in the Port because the feature gate calls it. */
void fx_z63_photo_tools_init(FxZ63PhotoTools *);
void fx_z63_photo_tools_arm(struct FxZ63PortState *);
void fx_z63_photo_tools_reset(struct FxZ63PortState *);

/* Preimage primitives (Port trust boundary). */
int fx_z63_photo_tools_sdr_preimage_ok(void);
int fx_z63_photo_tools_routeb_preimage_ok(void);
int fx_z63_photo_tools_menu_preimage_ok(void);
int fx_z63_photo_tools_sdr_wired(void);

/* Menu projection helpers for menu.c; they read the plugin REPORT mirror. */
int fx_z63_photo_tools_menu_allowed(const struct FxZ63PortState *);
int fx_z63_photo_tools_sdr_menu_allowed(const struct FxZ63PortState *);
uint32_t fx_z63_photo_tools_display_area(const struct FxZ63PortState *);
/* REPORT mirrors used by the Port menu text projection. */
int fx_z63_photo_tools_sdr_heif(const struct FxZ63PortState *);
int fx_z63_photo_tools_raw_uncropped(const struct FxZ63PortState *);
uint32_t fx_z63_photo_tools_image_area(const struct FxZ63PortState *);
int fx_z63_photo_tools_menu_action(uint32_t action);

/* Firmware hook targets; the generated .S branches to these exact names. */
uint32_t fx_z63_photo_tools_sdr_apply_ctx(void *);
uint32_t fx_z63_photo_tools_crop_422(uint32_t area, const uint8_t *src,
                                     uint64_t pitch, uint64_t capacity,
                                     uint8_t *dst, uint64_t dst_capacity);
uint64_t fx_z63_photo_tools_routeb_jpeg(uint64_t channel, uint64_t request,
                                        uint64_t job, uint64_t primary,
                                        uint64_t file);
uint64_t fx_z63_photo_tools_routeb_heif(uint64_t request, uint64_t callback,
                                        uint64_t job);
uint32_t fx_z63_photo_tools_routeb_lv_route(uint64_t session, uint64_t out);
uint64_t fx_z63_photo_tools_routeb_af_route(uint64_t a0, uint64_t a1,
                                            uint64_t a2, uint64_t a3,
                                            uint64_t x4);

/* Plugin configuration consumed by the Port hooks. Set only through the
 * camera.photo.tools service, which validates before publishing. */
void fx_z63_photo_tools_publish_report(const FxZ63PhotoToolsReport *report);
void fx_z63_photo_tools_mirror_report(const FxZ63PhotoToolsReport *report);
void fx_z63_photo_tools_publish_routeb(const FxZ63PhotoToolsRouteB *config);
const FxZ63PhotoToolsReport *fx_z63_photo_tools_report(void);
const FxZ63PhotoToolsRouteB *fx_z63_photo_tools_routeb(void);

/* Stock write primitives: write, read back, restore the previous value when
 * the read-back differs. They refuse non-stock identities. */
FxResult fx_z63_photo_tools_write_area(uint32_t area);
FxResult fx_z63_photo_tools_write_tone(uint32_t mode);
uint32_t fx_z63_photo_tools_stock_area(void);
uint32_t fx_z63_photo_tools_release_mode(void);

/* Chunked XMP packet bridge. The NEF writer hook only ever sees a complete,
 * committed packet; any incomplete upload reads as "no packet". */
FxResult fx_z63_photo_tools_xmp_chunk(uint32_t offset, uint32_t total,
                                      const uint8_t *data, uint32_t bytes);
FxResult fx_z63_photo_tools_xmp_commit(uint32_t aspect, uint32_t width, uint32_t height);
const uint8_t *fx_z63_photo_tools_xmp_packet(uint32_t *bytes, uint32_t *aspect);
void fx_z63_photo_tools_xmp_clear(void);

/* Stock symbols, supplied by defsym stubs on target and host fixtures. */
uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t, uint64_t);
uint64_t fx_z63_photo_routeb_stock_heif(uint64_t, uint64_t);
uint32_t fx_z63_photo_routeb_stock_lv(uint64_t, uint64_t);
uint64_t fx_z63_photo_routeb_stock_af(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t);
void *fx_z63_photo_routeb_alloc(uint32_t, uint32_t);
void fx_z63_photo_routeb_release(void *);

#endif
