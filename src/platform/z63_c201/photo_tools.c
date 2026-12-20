#include "photo_tools.h"
#include "photo_roi.h"
#include "fenestra_gate.h"
#include "fenestra_memory.h"
#include "item51.h"
#include "port.h"

#define PHOTO_MENU_PREIMAGE_GET_WORD UINT32_C(0x14337cfb)
#define PHOTO_MENU_PREIMAGE_SET_WORD UINT32_C(0x14337dbf)
#define PHOTO_LEAF_GET_WORD UINT32_C(0xa9bf4ffe)
#define PHOTO_LEAF_SET_WORD UINT32_C(0xf81d0ffe)
#define PHOTO_UI_FIND_WORD UINT32_C(0xf940280a)
#define PHOTO_UI_SELECT_WORD UINT32_C(0xa9bd5ffe)
#define PHOTO_UI_STATE_WORD UINT32_C(0xd2996a08)
#define PHOTO_UI_ITEM_WORD UINT32_C(0xf81e0ffe)
#define PHOTO_UI_FOCUS_WORD UINT32_C(0xf81d0ffe)
#define PHOTO_UI_ENTER_WORD UINT32_C(0xf81e0ffe)

extern uint32_t fx_z63_photo_setting_get(uint32_t);
extern uint32_t fx_z63_photo_setting_set(uint32_t, uint32_t);

#if defined(__aarch64__)
static int photo_preimage_ok(void) {
    const volatile uint32_t *get = (const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd0);
    const volatile uint32_t *set = (const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd4);
    if (*get != PHOTO_MENU_PREIMAGE_GET_WORD ||
        *set != PHOTO_MENU_PREIMAGE_SET_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410df0bc) != PHOTO_LEAF_GET_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410df3d0) != PHOTO_LEAF_SET_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c07b8) != PHOTO_UI_FIND_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c2f78) != PHOTO_UI_SELECT_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403bf168) != PHOTO_UI_STATE_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c0f8c) != PHOTO_UI_ITEM_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c0ffc) != PHOTO_UI_FOCUS_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x406087a0) != PHOTO_UI_ENTER_WORD)
        return 0;
    return 1;
}
#else
extern int fx_test_z63_photo_preimage_ok;
#define photo_preimage_ok() (fx_test_z63_photo_preimage_ok != 0)
#endif

/* Source: unmodified Nikon Z6III C2.01 stock image.
 * Route sites (descriptor/admission/capacity/ctx-copy/DCF/naming/dispatch):
 *   0x41040380, 0x410403B4, 0x410403BC   descriptor reads combo / mode
 *   0x410518A8, 0x410518D4, 0x410518E4   admission predicates
 *   0x4103F628, 0x4103F6F4               capacity estimators
 *   0x41051CD4, 0x41051CD8               snapshot+0x3E0 -> ctx+0x2FC
 *   0x40E818F8, 0x40E818FC, 0x40E81900   DCF plan from mode / combo
 *   0x408BC518, 0x408BC558, 0x442763D0   naming; type 1 -> "HIF"
 *   0x40E91E44                           container dispatch
 * Encode chain call sites (statically verified, no stock patch installed):
 *   0x40E94108 / 0x40E9410C / 0x40E94110 ctx+0x2FC mode read, cmp #1, branch
 *   0x40E941DC -> 0x40E5FAE4             single encode-job caller
 *   0x40E941EC / 0x40E941F0             output state == 3 gate
 *   0x40E9421C -> 0x40E5FEF0             result stream copy wrapper
 *   0x40E5FB20 -> 0x40C9662C             serialized worker loop
 *   0x40C96764 / 0x40C96868 -> 0x40C96DAC  worker step calls (two sites)
 *   0x40C96DF8 -> 0x40C98378 / 0x40C96E04 -> 0x40C98564  config/desc prep
 *   0x40C96E44 / 0x40C96E4C / 0x40C96E5C param+0x18 flag -> desc byte 0
 *   0x40C96E64 -> 0x40C5B220             validate/write encoder descriptor
 *   0x40C96EB4 -> 0x40C5B238             submit register sequence
 *   0x40C41C58 / 0x40C41C5C / 0x40C41C60 / 0x40C41C78  dispatch -> 0x40C537D0
 *   0x40C53848 / 0x40C5385C / 0x40C538CC / 0x40C5391C  submit / wait
 *   0x40C539B0                           encoded length delta store
 *   0x40E5FF04 -> 0x40C964D4             stream copy
 *   0x406F77E0 -> 0x40CCF56C / 0x406F7804 -> 0x40CCF5D8  BMFF writer
 *   0x40CCF5C4 -> 0x40CD0CE0             BMFF box construction
 * This slice installs no stock route.  Any word mismatch closes the gate. */
#define PHOTO_SDR_WORD_DESCRIPTOR_COMBO    UINT32_C(0xb9429668)
#define PHOTO_SDR_WORD_DESCRIPTOR_MODE     UINT32_C(0xb942fe69)
#define PHOTO_SDR_WORD_DESCRIPTOR_CMP      UINT32_C(0x7100053f)
#define PHOTO_SDR_WORD_ADMISSION_MODE      UINT32_C(0xb9409008)
#define PHOTO_SDR_WORD_ADMISSION_TRUE      UINT32_C(0x52800020)
#define PHOTO_SDR_WORD_CAPACITY_A_MODE     UINT32_C(0xb942fe68)
#define PHOTO_SDR_WORD_CAPACITY_B_MODE     UINT32_C(0xb942fe89)
#define PHOTO_SDR_WORD_CTX_COPY_LOAD       UINT32_C(0xb943e288)
#define PHOTO_SDR_WORD_CTX_COPY_STORE      UINT32_C(0xb902fe68)
#define PHOTO_SDR_WORD_CTX_COPY_CALL       UINT32_C(0x940000f5)
#define PHOTO_SDR_WORD_PLAN_MODE           UINT32_C(0xb9409288)
#define PHOTO_SDR_WORD_PLAN_CMP            UINT32_C(0x7100051f)
#define PHOTO_SDR_WORD_PLAN_CSET           UINT32_C(0x1a9f17f9)
#define PHOTO_SDR_WORD_NAMING_RANGE        UINT32_C(0x7100301f)
#define PHOTO_SDR_WORD_NAMING_HIF          UINT32_C(0xd28c7a00)
#define PHOTO_SDR_WORD_CONTAINER_DISPATCH  UINT32_C(0xa9bb6ffe)
#define PHOTO_SDR_WORD_HIF_SUFFIX          UINT32_C(0x00464948)

#define PHOTO_SDR_WORD_JOB_MODE_READ       UINT32_C(0xb942fd08)
#define PHOTO_SDR_WORD_JOB_MODE_CMP        UINT32_C(0x7100051f)
#define PHOTO_SDR_WORD_JOB_MODE_BRANCH     UINT32_C(0x540000a0)
#define PHOTO_SDR_WORD_JOB_CALL_DISPATCH   UINT32_C(0x97ff2e42)
#define PHOTO_SDR_WORD_JOB_STATUS_LOAD     UINT32_C(0xb94006c8)
#define PHOTO_SDR_WORD_JOB_STATUS_CMP      UINT32_C(0x71000d1f)
#define PHOTO_SDR_WORD_JOB_STATUS_BRANCH   UINT32_C(0x54000081)
#define PHOTO_SDR_WORD_JOB_CALL_COPY       UINT32_C(0x97ff2f35)
#define PHOTO_SDR_WORD_WORKER_CALL_LOOP    UINT32_C(0x97f8dac3)
#define PHOTO_SDR_WORD_WORKER_CALL_A       UINT32_C(0x94000192)
#define PHOTO_SDR_WORD_WORKER_CALL_B       UINT32_C(0x94000151)
#define PHOTO_SDR_WORD_ENCODER_PREP        UINT32_C(0x94000560)
#define PHOTO_SDR_WORD_ENCODER_DESC        UINT32_C(0x940005d8)
#define PHOTO_SDR_WORD_ENCODER_MODE_CMP    UINT32_C(0x7100051f)
#define PHOTO_SDR_WORD_ENCODER_MODE_CSET   UINT32_C(0x1a9f17e8)
#define PHOTO_SDR_WORD_ENCODER_MODE_STORE  UINT32_C(0x390423e8)
#define PHOTO_SDR_WORD_ENCODER_CONFIG      UINT32_C(0x97ff10ef)
#define PHOTO_SDR_WORD_ENCODER_SUBMIT      UINT32_C(0x97ff10e1)
#define PHOTO_SDR_WORD_ENCODER_TAIL        UINT32_C(0x940005a5)
#define PHOTO_SDR_WORD_SUBMIT_TYPE_LOAD    UINT32_C(0xb9401408)
#define PHOTO_SDR_WORD_SUBMIT_TYPE_CMP     UINT32_C(0x7100091f)
#define PHOTO_SDR_WORD_SUBMIT_TYPE_BRANCH  UINT32_C(0x540000c3)
#define PHOTO_SDR_WORD_SUBMIT_TAIL         UINT32_C(0x140046d6)
#define PHOTO_SDR_WORD_SUBMIT_REG_A        UINT32_C(0x97ffabb8)
#define PHOTO_SDR_WORD_SUBMIT_REG_B        UINT32_C(0x97ffabb3)
#define PHOTO_SDR_WORD_SUBMIT_REG_C        UINT32_C(0x97ffab97)
#define PHOTO_SDR_WORD_SUBMIT_WAIT         UINT32_C(0x97ffaf79)
#define PHOTO_SDR_WORD_SUBMIT_LEN_STORE    UINT32_C(0xf9000689)
#define PHOTO_SDR_WORD_STREAM_COPY_CALL    UINT32_C(0x97f8d974)
#define PHOTO_SDR_WORD_BMFF_INIT_CALL      UINT32_C(0x94175f63)
#define PHOTO_SDR_WORD_BMFF_ADD_CALL       UINT32_C(0x94175f75)
#define PHOTO_SDR_WORD_BMFF_INIT_TAIL      UINT32_C(0x140005c7)

#define PHOTO_SDR_READ_WORD(address) \
    (*(const volatile uint32_t *)(uintptr_t)UINT64_C(address))

#if defined(__aarch64__)
static int photo_sdr_route_ok(void) {
    uint32_t word = PHOTO_SDR_READ_WORD(0x41051cdc);
    return (word >> 26) == UINT32_C(0x25) &&
        word != PHOTO_SDR_WORD_CTX_COPY_CALL;
}

static int photo_sdr_preimage_ok(void) {
    return
        photo_sdr_route_ok() &&
        PHOTO_SDR_READ_WORD(0x41040380) == PHOTO_SDR_WORD_DESCRIPTOR_COMBO &&
        PHOTO_SDR_READ_WORD(0x410403b4) == PHOTO_SDR_WORD_DESCRIPTOR_MODE &&
        PHOTO_SDR_READ_WORD(0x410403bc) == PHOTO_SDR_WORD_DESCRIPTOR_CMP &&
        PHOTO_SDR_READ_WORD(0x410518a8) == PHOTO_SDR_WORD_ADMISSION_MODE &&
        PHOTO_SDR_READ_WORD(0x410518d4) == PHOTO_SDR_WORD_ADMISSION_MODE &&
        PHOTO_SDR_READ_WORD(0x410518e4) == PHOTO_SDR_WORD_ADMISSION_TRUE &&
        PHOTO_SDR_READ_WORD(0x4103f628) == PHOTO_SDR_WORD_CAPACITY_A_MODE &&
        PHOTO_SDR_READ_WORD(0x4103f6f4) == PHOTO_SDR_WORD_CAPACITY_B_MODE &&
        PHOTO_SDR_READ_WORD(0x41051cd4) == PHOTO_SDR_WORD_CTX_COPY_LOAD &&
        PHOTO_SDR_READ_WORD(0x41051cd8) == PHOTO_SDR_WORD_CTX_COPY_STORE &&
        PHOTO_SDR_READ_WORD(0x40e818f8) == PHOTO_SDR_WORD_PLAN_MODE &&
        PHOTO_SDR_READ_WORD(0x40e818fc) == PHOTO_SDR_WORD_PLAN_CMP &&
        PHOTO_SDR_READ_WORD(0x40e81900) == PHOTO_SDR_WORD_PLAN_CSET &&
        PHOTO_SDR_READ_WORD(0x408bc518) == PHOTO_SDR_WORD_NAMING_RANGE &&
        PHOTO_SDR_READ_WORD(0x408bc558) == PHOTO_SDR_WORD_NAMING_HIF &&
        PHOTO_SDR_READ_WORD(0x40e91e44) == PHOTO_SDR_WORD_CONTAINER_DISPATCH &&
        PHOTO_SDR_READ_WORD(0x442763d0) == PHOTO_SDR_WORD_HIF_SUFFIX &&
        PHOTO_SDR_READ_WORD(0x40e94108) == PHOTO_SDR_WORD_JOB_MODE_READ &&
        PHOTO_SDR_READ_WORD(0x40e9410c) == PHOTO_SDR_WORD_JOB_MODE_CMP &&
        PHOTO_SDR_READ_WORD(0x40e94110) == PHOTO_SDR_WORD_JOB_MODE_BRANCH &&
        PHOTO_SDR_READ_WORD(0x40e941dc) == PHOTO_SDR_WORD_JOB_CALL_DISPATCH &&
        PHOTO_SDR_READ_WORD(0x40e941e8) == PHOTO_SDR_WORD_JOB_STATUS_LOAD &&
        PHOTO_SDR_READ_WORD(0x40e941ec) == PHOTO_SDR_WORD_JOB_STATUS_CMP &&
        PHOTO_SDR_READ_WORD(0x40e941f0) == PHOTO_SDR_WORD_JOB_STATUS_BRANCH &&
        PHOTO_SDR_READ_WORD(0x40e9421c) == PHOTO_SDR_WORD_JOB_CALL_COPY &&
        PHOTO_SDR_READ_WORD(0x40e5fb20) == PHOTO_SDR_WORD_WORKER_CALL_LOOP &&
        PHOTO_SDR_READ_WORD(0x40c96764) == PHOTO_SDR_WORD_WORKER_CALL_A &&
        PHOTO_SDR_READ_WORD(0x40c96868) == PHOTO_SDR_WORD_WORKER_CALL_B &&
        PHOTO_SDR_READ_WORD(0x40c96df8) == PHOTO_SDR_WORD_ENCODER_PREP &&
        PHOTO_SDR_READ_WORD(0x40c96e04) == PHOTO_SDR_WORD_ENCODER_DESC &&
        PHOTO_SDR_READ_WORD(0x40c96e44) == PHOTO_SDR_WORD_ENCODER_MODE_CMP &&
        PHOTO_SDR_READ_WORD(0x40c96e4c) == PHOTO_SDR_WORD_ENCODER_MODE_CSET &&
        PHOTO_SDR_READ_WORD(0x40c96e5c) == PHOTO_SDR_WORD_ENCODER_MODE_STORE &&
        PHOTO_SDR_READ_WORD(0x40c96e64) == PHOTO_SDR_WORD_ENCODER_CONFIG &&
        PHOTO_SDR_READ_WORD(0x40c96eb4) == PHOTO_SDR_WORD_ENCODER_SUBMIT &&
        PHOTO_SDR_READ_WORD(0x40c96f58) == PHOTO_SDR_WORD_ENCODER_TAIL &&
        PHOTO_SDR_READ_WORD(0x40c41c58) == PHOTO_SDR_WORD_SUBMIT_TYPE_LOAD &&
        PHOTO_SDR_READ_WORD(0x40c41c5c) == PHOTO_SDR_WORD_SUBMIT_TYPE_CMP &&
        PHOTO_SDR_READ_WORD(0x40c41c60) == PHOTO_SDR_WORD_SUBMIT_TYPE_BRANCH &&
        PHOTO_SDR_READ_WORD(0x40c41c78) == PHOTO_SDR_WORD_SUBMIT_TAIL &&
        PHOTO_SDR_READ_WORD(0x40c53848) == PHOTO_SDR_WORD_SUBMIT_REG_A &&
        PHOTO_SDR_READ_WORD(0x40c5385c) == PHOTO_SDR_WORD_SUBMIT_REG_B &&
        PHOTO_SDR_READ_WORD(0x40c538cc) == PHOTO_SDR_WORD_SUBMIT_REG_C &&
        PHOTO_SDR_READ_WORD(0x40c5391c) == PHOTO_SDR_WORD_SUBMIT_WAIT &&
        PHOTO_SDR_READ_WORD(0x40c539b0) == PHOTO_SDR_WORD_SUBMIT_LEN_STORE &&
        PHOTO_SDR_READ_WORD(0x40e5ff04) == PHOTO_SDR_WORD_STREAM_COPY_CALL &&
        PHOTO_SDR_READ_WORD(0x406f77e0) == PHOTO_SDR_WORD_BMFF_INIT_CALL &&
        PHOTO_SDR_READ_WORD(0x406f7804) == PHOTO_SDR_WORD_BMFF_ADD_CALL &&
        PHOTO_SDR_READ_WORD(0x40ccf5c4) == PHOTO_SDR_WORD_BMFF_INIT_TAIL;
}
#elif defined(FENESTRA_PHOTO_TOOLS_TEST)
extern int fx_test_z63_photo_tools_sdr_preimage_ok;
#define photo_sdr_preimage_ok() (fx_test_z63_photo_tools_sdr_preimage_ok != 0)
#else
#define photo_sdr_preimage_ok() 0
#endif

int fx_z63_photo_tools_sdr_preimage_ok(void) {
    return photo_sdr_preimage_ok() != 0;
}

#if !FX_Z63_ROUTE_B_PRODUCTION
int fx_z63_photo_tools_routeb_preimage_ok(void) { return 0; }
#elif defined(__aarch64__)
static int routeb_preimage_word(uint64_t address, uint32_t expected) {
    return *(const volatile uint32_t *)(uintptr_t)address == expected;
}

int fx_z63_photo_tools_routeb_preimage_ok(void) {
    return routeb_preimage_word(UINT64_C(0x40e8f100), UINT32_C(0xd10483ff)) &&
        routeb_preimage_word(UINT64_C(0x40e8f5e0), UINT32_C(0xf81c0ffd)) &&
        routeb_preimage_word(UINT64_C(0x40e7a554), UINT32_C(0xd10103ff)) &&
        routeb_preimage_word(UINT64_C(0x40fdd4a8), UINT32_C(0xd10143ff)) &&
        routeb_preimage_word(UINT64_C(0x40e60064), UINT32_C(0xa9bb6ffe)) &&
        routeb_preimage_word(UINT64_C(0x40e5fd64), UINT32_C(0xa9be57fe)) &&
        routeb_preimage_word(UINT64_C(0x41058664), UINT32_C(0xf81e0ffe)) &&
        routeb_preimage_word(UINT64_C(0x41050128), UINT32_C(0xd10103ff)) &&
        routeb_preimage_word(UINT64_C(0x410565b0), UINT32_C(0xd101c3ff)) &&
        routeb_preimage_word(UINT64_C(0x410568fc), UINT32_C(0xaa0003e8)) &&
        routeb_preimage_word(UINT64_C(0x4105fb64), UINT32_C(0xb9400009)) &&
        routeb_preimage_word(UINT64_C(0x4105f830), UINT32_C(0xb9400009)) &&
        /* ImageFrame geometry and shot-record consumers. */
        routeb_preimage_word(UINT64_C(0x4105ae48), UINT32_C(0xd100c3ff)) &&
        routeb_preimage_word(UINT64_C(0x4105afcc), UINT32_C(0xa9bd5ffe)) &&
        routeb_preimage_word(UINT64_C(0x4105b6c0), UINT32_C(0x94001129)) &&
        routeb_preimage_word(UINT64_C(0x4105b734), UINT32_C(0xf81a0ffe)) &&
        /* N-RAW selector and still-image encoder state machine. */
        routeb_preimage_word(UINT64_C(0x40d22220), UINT32_C(0xd10083ff)) &&
        routeb_preimage_word(UINT64_C(0x40d2226c), UINT32_C(0x29412808)) &&
        routeb_preimage_word(UINT64_C(0x402fd540), UINT32_C(0xd106c3ff)) &&
        routeb_preimage_word(UINT64_C(0x402fd878), UINT32_C(0x9424d5ef)) &&
        routeb_preimage_word(UINT64_C(0x40c33034), UINT32_C(0xd100c3ff)) &&
        routeb_preimage_word(UINT64_C(0x40c32c00), UINT32_C(0xd100c3ff)) &&
        routeb_preimage_word(UINT64_C(0x40c33568), UINT32_C(0xa9bd5ffe)) &&
        routeb_preimage_word(UINT64_C(0x40c33704), UINT32_C(0xf81e0ffe)) &&
        routeb_preimage_word(UINT64_C(0x40c3384c), UINT32_C(0xf81e0ffe)) &&
        routeb_preimage_word(UINT64_C(0x40c338c0), UINT32_C(0xf81e0ffe)) &&
        routeb_preimage_word(UINT64_C(0x411791a4), UINT32_C(0x528f704a));
}
#else
extern int fx_test_z63_photo_routeb_preimages_ok;
int fx_z63_photo_tools_routeb_preimage_ok(void) {
    return fx_test_z63_photo_routeb_preimages_ok != 0;
}
#endif

#if FX_Z63_ROUTE_B_PRODUCTION
uint32_t fx_z63_photo_tools_crop_422(uint32_t area, const uint8_t *src,
                                     uint64_t pitch, uint64_t capacity,
                                     uint8_t *dst, uint64_t dst_capacity) {
    const uint32_t w = FX_Z63_PHOTO_ROI_FX_L_W, h = FX_Z63_PHOTO_ROI_FX_L_H;
    FxZ63PhotoRoiPlane plane = {w, h, 1u, 1u, 2u, pitch, 0u, capacity};
    FxZ63PhotoRoiRect roi;
    FxZ63PhotoRoiArea ratio;
    if (area == FX_Z63_PHOTO_AREA_239) ratio = FX_Z63_PHOTO_ROI_AREA_239;
    else if (area == FX_Z63_PHOTO_AREA_6524) ratio = FX_Z63_PHOTO_ROI_AREA_6524;
    else return 0u;
    if (!fx_z63_photo_roi_area(ratio, w, h, &roi) ||
        !fx_z63_photo_roi_copy_plane(&roi, &plane, src, dst, w * 2u, dst_capacity))
        return 0u;
    return roi.h;
}
#endif

static int stock_area(uint32_t area) {
    return area == FX_Z63_PHOTO_AREA_FX || area == FX_Z63_PHOTO_AREA_DX ||
        area == FX_Z63_PHOTO_AREA_169 || area == FX_Z63_PHOTO_AREA_11;
}

static int retired_area(uint32_t area) {
    return area == FX_Z63_PHOTO_AREA_43 || area == FX_Z63_PHOTO_AREA_239 ||
        area == FX_Z63_PHOTO_AREA_6524;
}

static uint32_t stored_stock(FxZ63PhotoTools *photo) {
    uint32_t stock = atomic_load_explicit(&photo->stock_area, memory_order_acquire);
    return stock_area(stock) ? stock : FX_Z63_PHOTO_AREA_FX;
}

static int photo_take(FxZ63PhotoTools *photo) {
    if (!photo) return 0;
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&photo->lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void photo_give(FxZ63PhotoTools *photo) {
    atomic_store_explicit(&photo->lock, 0u, memory_order_release);
}

static void routeb_slot_drop(FxZ63PhotoTools *photo) {
    if (!photo) return;
#if FX_Z63_ROUTE_B_PRODUCTION
    uintptr_t old = atomic_exchange_explicit(&photo->routeb_buffer, 0u,
                                             memory_order_acq_rel);
    uintptr_t buffer = old & ~(uintptr_t)3u;
    if (buffer != 0u) fx_z63_photo_routeb_release((void *)buffer);
#else
    atomic_store_explicit(&photo->routeb_buffer, 0u, memory_order_release);
#endif
}

void fx_z63_photo_tools_init(FxZ63PhotoTools *photo) {
    if (!photo) return;
    atomic_init(&photo->lock, 0u);
    atomic_init(&photo->sdr_heif, 0u);
    atomic_init(&photo->image_area, FX_Z63_PHOTO_AREA_FX);
    atomic_init(&photo->raw_uncropped, 0u);
    atomic_init(&photo->stock_area, FX_Z63_PHOTO_AREA_FX);
    atomic_init(&photo->selected_custom, 0u);
    atomic_init(&photo->routeb_evidence, 0u);
    atomic_init(&photo->routeb_buffer, 0u);
    atomic_init(&photo->diag_area_callbacks, 0u);
    atomic_init(&photo->diag_last_area, 0u);
    atomic_init(&photo->diag_last_area_result, FX_OK);
    atomic_init(&photo->diag_sdr_callbacks, 0u);
    atomic_init(&photo->diag_last_sdr_result, FX_OK);
    atomic_init(&photo->diag_last_tone_set, 0u);
    atomic_init(&photo->diag_last_tone_readback, 0u);
    atomic_init(&photo->diag_last_route_ready, 0u);
    atomic_init(&photo->diag_ctx_callbacks, 0u);
    atomic_init(&photo->diag_last_ctx_combo, 0u);
    atomic_init(&photo->diag_last_ctx_mode, FX_Z63_PHOTO_SDR_MODE_JPEG);
    atomic_init(&photo->diag_last_ctx_effective, FX_Z63_PHOTO_SDR_MODE_JPEG);
    atomic_init(&photo->wide_stage, 0u);
    atomic_init(&photo->wide_failed_stage, 0u);
    atomic_init(&photo->wide_rollback, 1u);
    atomic_init(&photo->wide_imageframe_set, 0u);
    atomic_init(&photo->wide_imageframe_readback, FX_Z63_PHOTO_AREA_FX);
    atomic_init(&photo->wide_roi_x, 0u);
    atomic_init(&photo->wide_roi_y, 0u);
    atomic_init(&photo->wide_roi_w, 0u);
    atomic_init(&photo->wide_roi_h, 0u);
}

static int photo_admitted(const FxZ63PortState *port) {
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_PHOTO_TOOLS_FEATURE);
}

int fx_z63_photo_tools_menu_allowed(const FxZ63PortState *port) {
    return photo_admitted(port);
}

int fx_z63_photo_tools_sdr_heif_wired(void) {
#if defined(__aarch64__)
    return 1;
#elif defined(FENESTRA_PHOTO_TOOLS_TEST)
    extern int fx_test_z63_photo_tools_sdr_wired;
    return fx_test_z63_photo_tools_sdr_wired != 0;
#else
    return 0;
#endif
}

int fx_z63_photo_tools_sdr_menu_allowed(const FxZ63PortState *port) {
    return fx_z63_photo_tools_menu_allowed(port) &&
        fx_z63_photo_tools_sdr_heif_wired() &&
        fx_z63_photo_tools_sdr_preimage_ok();
}

int fx_z63_photo_tools_sdr_heif(const FxZ63PortState *port) {
    return port && fx_z63_photo_tools_sdr_menu_allowed(port) &&
        atomic_load_explicit(&port->photo.sdr_heif, memory_order_acquire) != 0u;
}

int fx_z63_photo_tools_raw_uncropped(const FxZ63PortState *port) {
    return port && photo_admitted(port) &&
        atomic_load_explicit(&port->photo.raw_uncropped, memory_order_acquire) != 0u;
}

uint32_t fx_z63_photo_tools_image_area(const FxZ63PortState *port) {
    if (!port || !photo_admitted(port)) return FX_Z63_PHOTO_AREA_FX;
    uint32_t area = atomic_load_explicit(&port->photo.image_area, memory_order_acquire);
    return stock_area(area) ? area : FX_Z63_PHOTO_AREA_FX;
}

static int ordinary_photo_mode(void) {
    return fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_RELEASE) <= 2u;
}

int fx_z63_photo_tools_ordinary_mode(const FxZ63PortState *port) {
    return photo_admitted(port) && ordinary_photo_mode();
}

int fx_z63_photo_tools_sdr_route_ready(const FxZ63PortState *port) {
    if (!port) return 0;
    int ready = 0;
    if (!fx_z63_photo_tools_sdr_menu_allowed(port) ||
        !fx_z63_photo_tools_sdr_heif(port) ||
        !photo_admitted(port) || !ordinary_photo_mode() ||
        fx_z63_item51_record_busy() || !photo_preimage_ok())
        goto done;
    if (fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_TONE_MODE) != 0u)
        goto done;
    uint32_t area = atomic_load_explicit(&port->photo.image_area,
                                         memory_order_acquire);
    if (!stock_area(area))
        goto done;
    if (atomic_load_explicit(&port->photo.raw_uncropped, memory_order_acquire) != 0u)
        goto done;
    ready = 1;
done:
    atomic_store_explicit((_Atomic uint32_t *)(void *)&port->photo.diag_last_route_ready,
                          (uint32_t)ready,
                          memory_order_relaxed);
    return ready;
}

uint32_t fx_z63_photo_tools_sdr_effective_mode(const FxZ63PortState *port,
                                               uint32_t stock_mode, uint32_t combo) {
    if (!fx_z63_photo_tools_sdr_route_ready(port))
        return stock_mode;
    if (combo != UINT32_C(0) && combo != UINT32_C(3))
        return stock_mode;
    if (stock_mode == FX_Z63_PHOTO_SDR_MODE_HEIF)
        return FX_Z63_PHOTO_SDR_MODE_HEIF;
    if (stock_mode != FX_Z63_PHOTO_SDR_MODE_JPEG)
        return stock_mode;
    return FX_Z63_PHOTO_SDR_MODE_HEIF;
}

uint32_t fx_z63_photo_tools_sdr_chain_mode(const FxZ63PortState *port,
                                           uint32_t stock_mode, uint32_t combo,
                                           uint32_t dcf_type,
                                           uint32_t container_job) {
    uint32_t mode = fx_z63_photo_tools_sdr_effective_mode(port, stock_mode, combo);
    if (mode == stock_mode)
        return stock_mode;
    if (dcf_type != FX_Z63_PHOTO_DCF_TYPE_HEIF ||
        container_job != FX_Z63_PHOTO_CONTAINER_HEIF)
        return stock_mode;
    return FX_Z63_PHOTO_SDR_MODE_HEIF;
}

uint32_t fx_z63_photo_tools_sdr_apply_ctx(void *ctx) {
    if (!ctx) return FX_Z63_PHOTO_SDR_MODE_JPEG;
    uint8_t *base = (uint8_t *)ctx;
    volatile uint32_t *combo = (volatile uint32_t *)(void *)(
        base + FX_Z63_PHOTO_CTX_COMBO_OFFSET);
    volatile uint32_t *mode = (volatile uint32_t *)(void *)(
        base + FX_Z63_PHOTO_CTX_MODE_OFFSET);
    uint32_t stock = *mode;
    uint32_t combo_value = *combo;
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t effective = fx_z63_photo_tools_sdr_effective_mode(port, stock,
                                                               combo_value);
    if (port) {
        atomic_fetch_add_explicit(&port->photo.diag_ctx_callbacks, 1u,
                                  memory_order_relaxed);
        atomic_store_explicit(&port->photo.diag_last_ctx_combo, combo_value,
                              memory_order_relaxed);
        atomic_store_explicit(&port->photo.diag_last_ctx_mode, stock,
                              memory_order_relaxed);
        atomic_store_explicit(&port->photo.diag_last_ctx_effective, effective,
                              memory_order_relaxed);
    }
    if (effective != stock) *mode = effective;
    return effective;
}

static int photo_common_selectable(FxZ63PortState *port) {
    return photo_admitted(port) && !fx_z63_item51_record_busy() && photo_preimage_ok();
}

static int photo_selectable(FxZ63PortState *port) {
    return photo_common_selectable(port) && ordinary_photo_mode();
}

static void sync_state(FxZ63PhotoTools *photo, uint32_t area) {
    if (!stock_area(area)) area = stored_stock(photo);
    atomic_store_explicit(&photo->image_area, area, memory_order_release);
    atomic_store_explicit(&photo->stock_area, area, memory_order_release);
}

static void wide_stage_clear(FxZ63PhotoTools *photo) {
    atomic_store_explicit(&photo->wide_stage, 0u, memory_order_release);
    atomic_store_explicit(&photo->wide_failed_stage, 0u, memory_order_release);
    atomic_store_explicit(&photo->wide_rollback, 1u, memory_order_release);
    atomic_store_explicit(&photo->wide_imageframe_set, 0u, memory_order_release);
    atomic_store_explicit(&photo->wide_imageframe_readback,
                          FX_Z63_PHOTO_AREA_FX, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_x, 0u, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_y, 0u, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_w, 0u, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_h, 0u, memory_order_release);
}

#if FX_Z63_ROUTE_B_PRODUCTION
static void wide_stage_mark(FxZ63PhotoTools *photo, uint32_t stage) {
    atomic_fetch_or_explicit(&photo->wide_stage, stage, memory_order_release);
    atomic_store_explicit(&photo->wide_rollback, 0u, memory_order_release);
}
#endif

static void wide_stage_fail(FxZ63PhotoTools *photo, uint32_t stage) {
    atomic_store_explicit(&photo->wide_failed_stage, stage, memory_order_release);
}

static FxResult write_stock_only(uint32_t stock) {
    if (!stock_area(stock)) stock = FX_Z63_PHOTO_AREA_FX;
    if ((fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_IMAGE_AREA, stock) & 1u) != 0u &&
        fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA) == stock)
        return FX_OK;
    return FX_INTEGRITY;
}

#if FX_Z63_ROUTE_B_PRODUCTION
static void wide_abort_locked(FxZ63PhotoTools *photo, uint32_t stock,
                              uint32_t failed_stage) {
    if (!stock_area(stock)) stock = FX_Z63_PHOTO_AREA_FX;
    (void)write_stock_only(stock);
    atomic_store_explicit(&photo->stock_area, stock, memory_order_release);
    atomic_store_explicit(&photo->image_area, stock, memory_order_release);
    atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
    wide_stage_fail(photo, failed_stage);
    atomic_store_explicit(&photo->wide_rollback, 1u, memory_order_release);
}

static FxResult wide_write_fx(FxZ63PhotoTools *photo, uint32_t stock) {
    uint32_t set_rc = fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_IMAGE_AREA,
                                                FX_Z63_PHOTO_AREA_FX);
    uint32_t readback = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    atomic_store_explicit(&photo->wide_imageframe_set, set_rc,
                          memory_order_release);
    atomic_store_explicit(&photo->wide_imageframe_readback, readback,
                          memory_order_release);
    if ((set_rc & 1u) != 0u && readback == FX_Z63_PHOTO_AREA_FX)
        return FX_OK;
    (void)write_stock_only(stock);
    return FX_INTEGRITY;
}

static void wide_runtime_fail(FxZ63PortState *port, uint32_t failed_stage) {
    if (!port) return;
    FxZ63PhotoTools *photo = &port->photo;
    if (photo_take(photo)) {
        wide_abort_locked(photo, stored_stock(photo), failed_stage);
        photo_give(photo);
    } else {
        atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
        wide_stage_fail(photo, failed_stage);
        atomic_store_explicit(&photo->wide_rollback, 1u, memory_order_release);
    }
}
#endif

void fx_z63_photo_tools_arm(FxZ63PortState *port) {
    if (!port) return;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return;
    uint32_t area = stored_stock(photo);
    if (photo_preimage_ok()) {
        uint32_t persisted = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
        if (stock_area(persisted))
            area = persisted;
        else
            (void)write_stock_only(area);
    }
    atomic_store_explicit(&photo->sdr_heif, 0u, memory_order_release);
    atomic_store_explicit(&photo->raw_uncropped, 0u, memory_order_release);
    sync_state(photo, area);
    atomic_store_explicit(&photo->routeb_evidence, 0u, memory_order_release);
    wide_stage_clear(photo);
    if (FX_Z63_ROUTE_B_PRODUCTION && !fx_z63_photo_tools_routeb_preimage_ok())
        wide_stage_fail(photo, FX_Z63_WIDE_STAGE_IMAGEFRAME_SET);
    routeb_slot_drop(photo);
    photo_give(photo);
}

void fx_z63_photo_tools_reset(FxZ63PortState *port) {
    if (!port) return;
    FxZ63PhotoTools *photo = &port->photo;
    atomic_store_explicit(&photo->sdr_heif, 0u, memory_order_release);
    atomic_store_explicit(&photo->image_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);
    atomic_store_explicit(&photo->raw_uncropped, 0u, memory_order_release);
    atomic_store_explicit(&photo->stock_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);
    atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
    atomic_store_explicit(&photo->routeb_evidence, 0u, memory_order_release);
    wide_stage_clear(photo);
    routeb_slot_drop(photo);
}

static FxResult write_verify_area(uint32_t expected, uint32_t value) {
    uint32_t readback = expected;
    if ((fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_IMAGE_AREA, value) & 1u) != 0u) {
        readback = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
        if (readback == value) return FX_OK;
    }
    (void)fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_IMAGE_AREA, expected);
    return FX_INTEGRITY;
}

FxResult fx_z63_photo_tools_rollback(FxZ63PortState *port) {
    if (!port) return FX_ARGUMENT;
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire)) {
        fx_z63_photo_tools_reset(port);
        return FX_OK;
    }
    if (!photo_preimage_ok()) {
        fx_z63_photo_tools_reset(port);
        return FX_INTEGRITY;
    }
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return FX_BUSY;
    if (atomic_load_explicit(&photo->routeb_buffer, memory_order_acquire) != 0u) {
        photo_give(photo);
        return FX_BUSY;
    }
    uint32_t current = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    uint32_t stock = stored_stock(photo);
    FxResult result = FX_OK;
    if (!stock_area(current)) {
        result = write_stock_only(stock);
    } else {
        stock = current;
    }
    atomic_store_explicit(&photo->sdr_heif, 0u, memory_order_release);
    atomic_store_explicit(&photo->raw_uncropped, 0u, memory_order_release);
    atomic_store_explicit(&photo->stock_area, stock, memory_order_release);
    atomic_store_explicit(&photo->image_area, stock, memory_order_release);
    atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
    atomic_store_explicit(&photo->routeb_evidence, 0u, memory_order_release);
    wide_stage_clear(photo);
    routeb_slot_drop(photo);
    photo_give(photo);
    return result;
}

FxResult fx_z63_photo_tools_select_sdr(FxZ63PortState *port, int heif) {
    if (!port) return FX_ARGUMENT;
    FxZ63PhotoTools *photo = &port->photo;
    atomic_fetch_add_explicit(&photo->diag_sdr_callbacks, 1u, memory_order_relaxed);
    if (!fx_z63_photo_tools_sdr_menu_allowed(port) ||
        !photo_common_selectable(port) || (heif && !ordinary_photo_mode())) {
        atomic_store_explicit(&photo->diag_last_sdr_result, FX_CAPABILITY,
                              memory_order_relaxed);
        return FX_CAPABILITY;
    }
    if (!photo_take(photo)) {
        atomic_store_explicit(&photo->diag_last_sdr_result, FX_BUSY,
                              memory_order_relaxed);
        return FX_BUSY;
    }
    uint32_t tone = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_TONE_MODE);
    atomic_store_explicit(&photo->diag_last_tone_readback, tone, memory_order_relaxed);
    FxResult result = FX_OK;
    if (tone != 0u) {
        uint32_t readback = tone;
        uint32_t set_rc = fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_TONE_MODE, 0u);
        atomic_store_explicit(&photo->diag_last_tone_set, set_rc, memory_order_relaxed);
        if (set_rc != 1u ||
            (readback = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_TONE_MODE)) != 0u) {
            (void)fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_TONE_MODE, tone);
            result = FX_INTEGRITY;
        }
        atomic_store_explicit(&photo->diag_last_tone_readback, readback,
                              memory_order_relaxed);
    }
    if (result == FX_OK)
        atomic_store_explicit(&photo->sdr_heif, heif ? 1u : 0u, memory_order_release);
    photo_give(photo);
    atomic_store_explicit(&photo->diag_last_sdr_result, (uint32_t)result,
                          memory_order_relaxed);
    return result;
}

FxResult fx_z63_photo_tools_select_area(FxZ63PortState *port, uint32_t area) {
    if (!port) return FX_ARGUMENT;
    if (retired_area(area)) return FX_CAPABILITY;
    if (!stock_area(area)) return FX_ARGUMENT;
    if (!photo_common_selectable(port)) return FX_CAPABILITY;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return FX_BUSY;
    if (atomic_load_explicit(&photo->routeb_buffer, memory_order_acquire) != 0u) {
        photo_give(photo);
        return FX_BUSY;
    }
    uint32_t current = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    uint32_t expected = stock_area(current) ? current : FX_Z63_PHOTO_AREA_FX;
    FxResult result = FX_OK;
    if (current != area) result = write_verify_area(expected, area);
    if (result == FX_OK) {
        atomic_store_explicit(&photo->stock_area, area, memory_order_release);
        atomic_store_explicit(&photo->image_area, area, memory_order_release);
        atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
        wide_stage_clear(photo);
    }
    photo_give(photo);
    return result;
}

FxResult fx_z63_photo_tools_toggle_raw(FxZ63PortState *port) {
    if (!port) return FX_ARGUMENT;
    if (!photo_selectable(port)) return FX_CAPABILITY;
    FxZ63PhotoTools *photo = &port->photo;
    if (atomic_load_explicit(&photo->selected_custom, memory_order_acquire) ==
            FX_Z63_PHOTO_AREA_239 ||
        atomic_load_explicit(&photo->selected_custom, memory_order_acquire) ==
            FX_Z63_PHOTO_AREA_6524)
        return FX_CAPABILITY;
    if (!photo_take(photo)) return FX_BUSY;
    uint32_t value = atomic_load_explicit(&photo->raw_uncropped, memory_order_acquire);
    atomic_store_explicit(&photo->raw_uncropped, value ? 0u : 1u, memory_order_release);
    photo_give(photo);
    return FX_OK;
}

int fx_z63_photo_tools_sync_area(FxZ63PortState *port, uint32_t *area) {
    if (!port || !area || !photo_preimage_ok()) return 0;
    uint32_t value = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return 0;
    FxResult result = FX_OK;
    if (!stock_area(value)) {
        value = stored_stock(photo);
        result = write_stock_only(value);
    }
    sync_state(photo, value);
    photo_give(photo);
    *area = value;
    return result == FX_OK ? 1 : 0;
}

#if FX_Z63_ROUTE_B_PRODUCTION
static int routeb_ready(const FxZ63PortState *port) {
#if FX_Z63_ROUTE_B_PRODUCTION
    if (!port || !photo_admitted(port) || !photo_preimage_ok() ||
        !fx_z63_photo_tools_routeb_preimage_ok())
        return 0;
    /* The evidence bitmap is a diagnostic observation populated by the
     * read-only bridge.  It is intentionally reset on arm/reset and there is
     * no camera-side writer in the production path.  Making selection depend
     * on it leaves the menu callback permanently unreachable, so the pinned
     * preimages are the admission gate and evidence remains optional telemetry. */
    return 1;
#else
    (void)port;
    return 0;
#endif
}

static int routeb_selectable(FxZ63PortState *port) {
    return routeb_ready(port) && ordinary_photo_mode() &&
           !fx_z63_item51_record_busy();
}

static int routeb_selected_area(const FxZ63PortState *port, uint32_t *area) {
    if (!routeb_ready(port)) return 0;
    uint32_t selected = atomic_load_explicit(&port->photo.selected_custom,
                                             memory_order_acquire);
    if (selected != FX_Z63_PHOTO_AREA_239 && selected != FX_Z63_PHOTO_AREA_6524)
        return 0;
    if (area) *area = selected;
    return 1;
}

uint32_t fx_z63_photo_tools_display_area(const FxZ63PortState *port) {
    if (routeb_ready(port)) {
        uint32_t selected = atomic_load_explicit(&port->photo.selected_custom,
                                                 memory_order_acquire);
        if (selected == FX_Z63_PHOTO_AREA_239 ||
            selected == FX_Z63_PHOTO_AREA_6524)
            return selected;
    }
    return fx_z63_photo_tools_image_area(port);
}

int fx_z63_photo_tools_routeb_active(const FxZ63PortState *port) {
    uint32_t area = 0u;
    return routeb_selected_area(port, &area);
}

int fx_z63_photo_tools_routeb_observe(FxZ63PortState *port, uint32_t evidence) {
    if (!port || (evidence & ~(uint32_t)FX_Z63_ROUTE_B_EVIDENCE_ALL)) return 0;
#if !FX_Z63_ROUTE_B_PRODUCTION
    (void)port;
    (void)evidence;
    return 0;
#else
    if (evidence != 0u &&
        (!photo_admitted(port) || !photo_preimage_ok() ||
         !fx_z63_photo_tools_routeb_preimage_ok()))
        return 0;
    /* This is a volatile observation only. It never writes camera state. */
    atomic_store_explicit(&port->photo.routeb_evidence, evidence,
                          memory_order_release);
    return 1;
#endif
}

FxResult fx_z63_photo_tools_routeb_select(FxZ63PortState *port, uint32_t area) {
    if (!port) return FX_ARGUMENT;
    atomic_fetch_add_explicit(&port->photo.diag_area_callbacks, 1u, memory_order_relaxed);
    atomic_store_explicit(&port->photo.diag_last_area, area, memory_order_relaxed);
    if (!routeb_selectable(port)) {
        atomic_store_explicit(&port->photo.diag_last_area_result, FX_CAPABILITY, memory_order_relaxed);
        return FX_CAPABILITY;
    }
    if (area != 0u && area != FX_Z63_PHOTO_AREA_FX &&
        area != FX_Z63_PHOTO_AREA_239 && area != FX_Z63_PHOTO_AREA_6524) {
        atomic_store_explicit(&port->photo.diag_last_area_result, FX_CAPABILITY, memory_order_relaxed);
        return FX_CAPABILITY;
    }
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) {
        atomic_store_explicit(&photo->diag_last_area_result, FX_BUSY, memory_order_relaxed);
        return FX_BUSY;
    }
    if (atomic_load_explicit(&photo->routeb_buffer, memory_order_acquire) != 0u) {
        photo_give(photo);
        atomic_store_explicit(&photo->diag_last_area_result, FX_BUSY, memory_order_relaxed);
        return FX_BUSY;
    }
    wide_stage_clear(photo);
    uint32_t current = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    uint32_t stock = stock_area(current) ? current : stored_stock(photo);
    if (area == 0u || area == FX_Z63_PHOTO_AREA_FX) {
        FxResult result = write_stock_only(stock);
        if (result == FX_OK) {
            atomic_store_explicit(&photo->stock_area, stock, memory_order_release);
            atomic_store_explicit(&photo->image_area, stock, memory_order_release);
            atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
        } else {
            wide_stage_fail(photo, FX_Z63_WIDE_STAGE_IMAGEFRAME_SET);
            atomic_store_explicit(&photo->wide_rollback, 1u, memory_order_release);
        }
        photo_give(photo);
        atomic_store_explicit(&photo->diag_last_area_result, result, memory_order_relaxed);
        return result;
    }
    if (current != FX_Z63_PHOTO_AREA_FX) {
        FxResult result = wide_write_fx(photo, stock);
        if (result != FX_OK) {
            wide_abort_locked(photo, stock, FX_Z63_WIDE_STAGE_IMAGEFRAME_SET);
            photo_give(photo);
            atomic_store_explicit(&photo->diag_last_area_result, result, memory_order_relaxed);
            return result;
        }
    } else {
        atomic_store_explicit(&photo->wide_imageframe_set, 1u, memory_order_release);
        atomic_store_explicit(&photo->wide_imageframe_readback,
                              FX_Z63_PHOTO_AREA_FX, memory_order_release);
    }
    FxZ63PhotoRoiArea ratio = area == FX_Z63_PHOTO_AREA_239
        ? FX_Z63_PHOTO_ROI_AREA_239 : FX_Z63_PHOTO_ROI_AREA_6524;
    FxZ63PhotoRoiRect roi;
    if (!fx_z63_photo_roi_area(ratio, FX_Z63_PHOTO_ROI_FX_L_W,
                               FX_Z63_PHOTO_ROI_FX_L_H, &roi)) {
        wide_abort_locked(photo, stock, FX_Z63_WIDE_STAGE_GEOMETRY_RECORD);
        photo_give(photo);
        atomic_store_explicit(&photo->diag_last_area_result, FX_INTEGRITY, memory_order_relaxed);
        return FX_INTEGRITY;
    }
    atomic_store_explicit(&photo->stock_area, stock, memory_order_release);
    atomic_store_explicit(&photo->image_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);
    atomic_store_explicit(&photo->selected_custom, area, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_x, roi.x, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_y, roi.y, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_w, roi.w, memory_order_release);
    atomic_store_explicit(&photo->wide_roi_h, roi.h, memory_order_release);
    wide_stage_mark(photo, FX_Z63_WIDE_STAGE_IMAGEFRAME_SET |
                           FX_Z63_WIDE_STAGE_GEOMETRY_RECORD);
    /* The stock FX sensor descriptor is deliberately retained. A custom SNOR
     * descriptor is not proven, so that stage remains fail-closed. */
    wide_stage_fail(photo, FX_Z63_WIDE_STAGE_SNOR_DESCRIPTOR);
    atomic_store_explicit(&photo->wide_rollback, 0u, memory_order_release);
    photo_give(photo);
    atomic_store_explicit(&photo->diag_last_area_result, FX_OK, memory_order_relaxed);
    return FX_OK;
}

int fx_z63_photo_tools_routeb_crop(const FxZ63PortState *port, uint32_t format,
                                   const uint8_t *src,
                                   const FxZ63PhotoRoiPlane *plane,
                                   uint8_t *dst, uint64_t dst_pitch,
                                   uint64_t dst_capacity, FxZ63PhotoRoiRect *out_roi) {
    FxZ63PhotoRoiRect roi;
    FxZ63PhotoRoiArea ratio;
    uint32_t area;
    if (!routeb_selected_area(port, &area) ||
        (format != FX_Z63_ROUTE_B_JPEG && format != FX_Z63_ROUTE_B_HEIF) ||
        !src || !plane || !dst || !out_roi)
        return 0;
    if (area == FX_Z63_PHOTO_AREA_239) ratio = FX_Z63_PHOTO_ROI_AREA_239;
    else if (area == FX_Z63_PHOTO_AREA_6524) ratio = FX_Z63_PHOTO_ROI_AREA_6524;
    else return 0;
    if (!fx_z63_photo_roi_area(ratio, plane->full_w, plane->full_h, &roi) ||
        !fx_z63_photo_roi_copy_plane(&roi, plane, src, dst, dst_pitch,
                                     dst_capacity))
        return 0;
    *out_roi = roi;
    return 1;
}

int fx_z63_photo_tools_routeb_liveview(const FxZ63PortState *port,
                                       uint32_t view_w, uint32_t view_h,
                                       FxZ63RouteBView *out) {
    FxZ63PhotoRoiRect roi;
    uint32_t area;
    uint64_t fit_w;
    uint64_t fit_h;
    uint32_t num;
    uint32_t den;
    if (!out || !routeb_selected_area(port, &area) ||
        view_w < 2u || view_h < 2u)
        return 0;
    if (area == FX_Z63_PHOTO_AREA_239) {
        area = FX_Z63_PHOTO_ROI_AREA_239;
        num = FX_Z63_PHOTO_ROI_RATIO_239_NUM;
        den = FX_Z63_PHOTO_ROI_RATIO_239_DEN;
    } else if (area == FX_Z63_PHOTO_AREA_6524) {
        area = FX_Z63_PHOTO_ROI_AREA_6524;
        num = FX_Z63_PHOTO_ROI_RATIO_6524_NUM;
        den = FX_Z63_PHOTO_ROI_RATIO_6524_DEN;
    } else {
        return 0;
    }
    if (!fx_z63_photo_roi_area((FxZ63PhotoRoiArea)area,
                               FX_Z63_PHOTO_ROI_FX_L_W,
                               FX_Z63_PHOTO_ROI_FX_L_H, &roi)) return 0;
    fit_w = (uint64_t)(view_w & ~UINT32_C(1));
    fit_h = ((fit_w * den) / num) & ~(uint64_t)1u;
    if (fit_h > (uint64_t)(view_h & ~UINT32_C(1))) {
        fit_h = (uint64_t)(view_h & ~UINT32_C(1));
        fit_w = ((fit_h * num) / den) & ~(uint64_t)1u;
    }
    if (fit_w == 0u || fit_h == 0u || fit_w > view_w || fit_h > view_h)
        return 0;
    out->width = (uint32_t)fit_w;
    out->height = (uint32_t)fit_h;
    out->stride = view_w;
    return 1;
}

int fx_z63_photo_tools_routeb_af_map(const FxZ63PortState *port,
                                     const int32_t in_corners[4],
                                     int32_t out_corners[4]) {
    FxZ63PhotoRoiRect roi;
    FxZ63PhotoRoiArea ratio;
    uint32_t area;
    int64_t values[4];
    int64_t origin[4];
    int64_t limit[4];
    if (!in_corners || !out_corners || !routeb_selected_area(port, &area))
        return 0;
    if (area == FX_Z63_PHOTO_AREA_239) ratio = FX_Z63_PHOTO_ROI_AREA_239;
    else if (area == FX_Z63_PHOTO_AREA_6524) ratio = FX_Z63_PHOTO_ROI_AREA_6524;
    else return 0;
    if (!fx_z63_photo_roi_area(ratio, FX_Z63_PHOTO_ROI_FX_L_W,
                               FX_Z63_PHOTO_ROI_FX_L_H, &roi))
        return 0;
    for (uint32_t i = 0u; i < 4u; ++i) values[i] = in_corners[i];
    /* 0x41050128 returns full-frame 8.8 fixed corners. Reject any other
     * domain instead of blindly translating unverified coordinates. */
    if (values[0] < 0 || values[2] < 0 || values[1] < 0 || values[3] < 0 ||
        (uint64_t)values[0] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_W << 8) ||
        (uint64_t)values[2] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_W << 8) ||
        (uint64_t)values[1] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_H << 8) ||
        (uint64_t)values[3] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_H << 8))
        return 0;
    origin[0] = origin[2] = (int64_t)roi.x << 8;
    origin[1] = origin[3] = (int64_t)roi.y << 8;
    limit[0] = limit[2] = (int64_t)roi.w << 8;
    limit[1] = limit[3] = (int64_t)roi.h << 8;
    for (uint32_t i = 0u; i < 4u; ++i) {
        int64_t shifted = values[i] - origin[i];
        if (shifted < 0) shifted = 0;
        if (shifted > limit[i]) shifted = limit[i];
        if (shifted > INT32_MAX) return 0;
        out_corners[i] = (int32_t)shifted;
    }
    return 1;
}

int fx_z63_photo_tools_routeb_af(const FxZ63PortState *port,
                                 const FxZ63PhotoRoiRect *stock_af,
                                 uint32_t cx, uint32_t cy, uint32_t radius,
                                 FxZ63RouteBAfBox *out) {
    FxZ63PhotoRoiRect roi, box;
    uint32_t area;
    if (!out || !stock_af || !routeb_selected_area(port, &area)) return 0;
    if (area == FX_Z63_PHOTO_AREA_239)
        area = FX_Z63_PHOTO_ROI_AREA_239;
    else if (area == FX_Z63_PHOTO_AREA_6524)
        area = FX_Z63_PHOTO_ROI_AREA_6524;
    else return 0;
    if (!fx_z63_photo_roi_area((FxZ63PhotoRoiArea)area,
                               FX_Z63_PHOTO_ROI_FX_L_W,
                               FX_Z63_PHOTO_ROI_FX_L_H, &roi) ||
        !fx_z63_photo_roi_af_box(&roi, stock_af, cx, cy, radius, &box)) return 0;
    out->x = box.x; out->y = box.y; out->w = box.w; out->h = box.h;
    return 1;
}

static uint16_t routeb_rd16(const void *base, size_t offset) {
    uint16_t value = 0u;
    memcpy(&value, (const uint8_t *)base + offset, sizeof(value));
    return value;
}

static uint32_t routeb_rd32(const void *base, size_t offset) {
    uint32_t value = 0u;
    memcpy(&value, (const uint8_t *)base + offset, sizeof(value));
    return value;
}

static uint64_t routeb_rd64(const void *base, size_t offset) {
    uint64_t value = 0u;
    memcpy(&value, (const uint8_t *)base + offset, sizeof(value));
    return value;
}

static void routeb_wr16(void *base, size_t offset, uint16_t value) {
    memcpy((uint8_t *)base + offset, &value, sizeof(value));
}

static void routeb_wr64(void *base, size_t offset, uint64_t value) {
    memcpy((uint8_t *)base + offset, &value, sizeof(value));
}

typedef struct {
    uint32_t pitch;
    uint32_t row_bytes;
    uint64_t base;
    uint64_t capacity;
} FxZ63RouteBDesc;

static int routeb_desc_read(const uint8_t *descriptor, uint32_t format,
                            FxZ63RouteBDesc *out) {
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint64_t row;
    uint64_t aligned;
    if (!descriptor || !out || (format != FX_Z63_ROUTE_B_JPEG &&
                                format != FX_Z63_ROUTE_B_HEIF))
        return 0;
    if (routeb_rd32(descriptor, 0x04u) !=
        (format == FX_Z63_ROUTE_B_HEIF ? 3u : 0u))
        return 0;
    width = routeb_rd16(descriptor, 0x0cu);
    height = routeb_rd16(descriptor, 0x0eu);
    if (width != FX_Z63_PHOTO_ROI_FX_L_W ||
        height != FX_Z63_PHOTO_ROI_FX_L_H ||
        routeb_rd16(descriptor, 0x10u) != width ||
        routeb_rd16(descriptor, 0x12u) != height ||
        routeb_rd16(descriptor, 0x14u) != FX_Z63_PHOTO_ROI_FX_BASE_X ||
        routeb_rd16(descriptor, 0x16u) != FX_Z63_PHOTO_ROI_FX_BASE_Y)
        return 0;
    if (routeb_rd16(descriptor, 0x08u) != routeb_rd16(descriptor, 0x0au))
        return 0;
    pitch = routeb_rd16(descriptor, 0x08u);
    row = format == FX_Z63_ROUTE_B_HEIF
        ? ((uint64_t)width * 3u) / 2u : (uint64_t)width;
    if (row > UINT16_MAX) return 0;
    aligned = (row + 31u) & ~(uint64_t)31u;
    if (aligned > UINT16_MAX || (uint64_t)pitch != aligned) return 0;
    uint64_t base = routeb_rd64(descriptor, 0x18u);
    uint64_t end = routeb_rd64(descriptor, 0x20u);
    if (base == 0u || end <= base) return 0;
    uint64_t capacity = end - base;
    if (capacity < (uint64_t)pitch * height) return 0;
    out->pitch = pitch;
    out->row_bytes = (uint32_t)row;
    out->base = base;
    out->capacity = capacity;
    return 1;
}

static int routeb_copy_crop(const FxZ63RouteBDesc *desc,
                            const FxZ63PhotoRoiRect *roi, uint8_t *dst,
                            uint64_t dst_bytes) {
    uint64_t first;
    uintptr_t src_addr;
    uintptr_t dst_addr = (uintptr_t)dst;
    if (!desc || !roi || !dst || roi->x != 0u ||
        roi->w != FX_Z63_PHOTO_ROI_FX_L_W)
        return 0;
    first = (uint64_t)roi->y * desc->pitch;
    if (first > desc->capacity ||
        (uint64_t)roi->h * desc->pitch > desc->capacity - first ||
        dst_bytes < (uint64_t)roi->h * desc->pitch)
        return 0;
    if (desc->base > UINTPTR_MAX || dst_bytes > UINTPTR_MAX - dst_addr)
        return 0;
    src_addr = (uintptr_t)desc->base;
    if (desc->capacity > UINTPTR_MAX - src_addr ||
        (dst_addr < src_addr + desc->capacity &&
         src_addr < dst_addr + dst_bytes))
        return 0;
    for (uint32_t y = 0u; y < roi->h; ++y) {
        memcpy(dst + (uint64_t)y * desc->pitch,
               (const uint8_t *)(src_addr + first + (uint64_t)y * desc->pitch),
               desc->pitch);
    }
    return 1;
}

static int routeb_slot_reserve(FxZ63PhotoTools *photo) {
    uintptr_t expected = 0u;
    if (!photo) return 0;
    return atomic_compare_exchange_strong_explicit(
        &photo->routeb_buffer, &expected, (uintptr_t)1u,
        memory_order_acq_rel, memory_order_acquire) != 0;
}

static void routeb_slot_cancel(FxZ63PhotoTools *photo) {
    uintptr_t expected = (uintptr_t)1u;
    (void)atomic_compare_exchange_strong_explicit(
        &photo->routeb_buffer, &expected, 0u,
        memory_order_acq_rel, memory_order_acquire);
}

static int routeb_slot_publish(FxZ63PhotoTools *photo, void *buffer) {
    uintptr_t expected = (uintptr_t)1u;
    uintptr_t value = (uintptr_t)buffer | (uintptr_t)2u;
    return atomic_compare_exchange_strong_explicit(
        &photo->routeb_buffer, &expected, value,
        memory_order_acq_rel, memory_order_acquire) != 0;
}

static int routeb_prepare(FxZ63PortState *port, uint32_t format,
                          const uint8_t *descriptor, uint8_t **out_buffer,
                          uint8_t **out_descriptor) {
    FxZ63RouteBDesc desc;
    FxZ63PhotoRoiRect roi;
    FxZ63PhotoRoiArea ratio;
    uint32_t area;
    uint32_t selected;
    uint64_t bytes;
    uint64_t total;
    uint8_t *buffer;
    uint8_t *copy;
    if (!routeb_selected_area(port, &area) || !out_buffer || !out_descriptor)
        return 0;
    selected = atomic_load_explicit(&port->photo.selected_custom,
                                    memory_order_acquire);
    if (selected == FX_Z63_PHOTO_AREA_239) ratio = FX_Z63_PHOTO_ROI_AREA_239;
    else if (selected == FX_Z63_PHOTO_AREA_6524)
        ratio = FX_Z63_PHOTO_ROI_AREA_6524;
    else return 0;
    if (!routeb_desc_read(descriptor, format, &desc) ||
        !fx_z63_photo_roi_area(ratio, FX_Z63_PHOTO_ROI_FX_L_W,
                               FX_Z63_PHOTO_ROI_FX_L_H, &roi) ||
        roi.x != 0u || roi.w != FX_Z63_PHOTO_ROI_FX_L_W ||
        !fx_z63_photo_roi_aligned(&roi, FX_Z63_PHOTO_ROI_ALIGN))
        return 0;
    bytes = (uint64_t)roi.h * desc.pitch;
    total = bytes + 0x28u;
    if (total > UINT32_MAX || !routeb_slot_reserve(&port->photo)) return 0;
    buffer = (uint8_t *)fx_z63_photo_routeb_alloc((uint32_t)total, 0u);
    if (!buffer) {
        routeb_slot_cancel(&port->photo);
        return 0;
    }
    if (((uintptr_t)buffer & 3u) != 0u ||
        !routeb_copy_crop(&desc, &roi, buffer, bytes)) {
        fx_z63_photo_routeb_release(buffer);
        routeb_slot_cancel(&port->photo);
        return 0;
    }
    copy = buffer + bytes;
    memcpy(copy, descriptor, 0x28u);
    routeb_wr16(copy, 0x0cu, (uint16_t)roi.w);
    routeb_wr16(copy, 0x0eu, (uint16_t)roi.h);
    routeb_wr16(copy, 0x10u, (uint16_t)roi.w);
    routeb_wr16(copy, 0x12u, (uint16_t)roi.h);
    /* Candidate independent-buffer origin. The read-only camera trace must
     * confirm the encoder's source-window fields before this gate is enabled. */
    routeb_wr16(copy, 0x14u, 0u);
    routeb_wr16(copy, 0x16u, 0u);
    routeb_wr64(copy, 0x18u, (uint64_t)(uintptr_t)buffer);
    routeb_wr64(copy, 0x20u, (uint64_t)(uintptr_t)buffer + bytes);
    if (!routeb_slot_publish(&port->photo, buffer)) {
        fx_z63_photo_routeb_release(buffer);
        return 0;
    }
    /* The stock continuation receives a self-contained cropped source
     * descriptor. This is the only encoder configuration we can prove at the
     * Route B boundary without rewriting the shared 0x220 block. */
    wide_stage_mark(&port->photo, FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
    *out_buffer = buffer;
    *out_descriptor = copy;
    return 1;
}

static int routeb_job_context(FxZ63PortState *port, uint64_t job,
                              uint64_t primary, uint64_t file,
                              uint32_t format, uint64_t descriptor) {
    const uint8_t *k = (const uint8_t *)(uintptr_t)job;
    if (!port || !job || !primary || !file || descriptor != primary + 0x30u) return 0;
    if (routeb_rd64(k, 0x600u) != primary ||
        routeb_rd64(k, 0x620u) != file ||
        routeb_rd64(k, 0x710u) == 0u)
        return 0;
    const uint8_t *c = (const uint8_t *)(uintptr_t)routeb_rd64(k, 0x710u);
    if (routeb_rd32(c, 0x26cu) != FX_Z63_PHOTO_AREA_FX ||
        routeb_rd32(c, 0x2fcu) != format ||
        (routeb_rd32(c, 0x294u) != 0u && routeb_rd32(c, 0x294u) != 3u) ||
        routeb_rd32(c, 0x71u) != 0u ||
        routeb_rd32(c, 0x2578u) == 0x11u)
        return 0;
    /* K/P/F/C are the stock shot-record transaction. The private ROI stays
     * outside the shared descriptor and is applied only at the Route B edge. */
    wide_stage_mark(&port->photo, FX_Z63_WIDE_STAGE_SHOT_RECORD);
    return 1;
}

uint64_t fx_z63_photo_tools_routeb_jpeg(uint64_t channel, uint64_t request,
                                        uint64_t job, uint64_t primary,
                                        uint64_t file) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !request)
        return fx_z63_photo_routeb_stock_jpeg(channel, request);
    uint8_t *req = (uint8_t *)(uintptr_t)request;
    uint8_t *buffer = 0;
    uint8_t *copy = 0;
    /* Admission first: an unarmed route must not touch request or job. */
    if (!routeb_selected_area(port, 0))
        return fx_z63_photo_routeb_stock_jpeg(channel, request);
    uint64_t original = routeb_rd64(req, 0x08u);
    if (original == 0u || !job || !primary || !file ||
        routeb_rd64((const void *)(uintptr_t)job, 0u) == 0u ||
        routeb_rd64(req, 0x10u) != file + 0x38u ||
        !routeb_job_context(port, job, primary, file, FX_Z63_ROUTE_B_JPEG, original)) {
        wide_runtime_fail(port, FX_Z63_WIDE_STAGE_SHOT_RECORD);
        return fx_z63_photo_routeb_stock_jpeg(channel, request);
    }
    if (!routeb_prepare(port, FX_Z63_ROUTE_B_JPEG,
                        (const uint8_t *)(uintptr_t)original, &buffer, &copy)) {
        wide_runtime_fail(port, FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
        return fx_z63_photo_routeb_stock_jpeg(channel, request);
    }
    routeb_wr64(req, 0x08u, (uint64_t)(uintptr_t)copy);
    uint64_t result = fx_z63_photo_routeb_stock_jpeg(channel, request);
    routeb_wr64(req, 0x08u, original);
    return result;
}

uint64_t fx_z63_photo_tools_routeb_heif(uint64_t request, uint64_t callback,
                                        uint64_t job) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !request)
        return fx_z63_photo_routeb_stock_heif(request, callback);
    uint8_t *req = (uint8_t *)(uintptr_t)request;
    uint8_t *buffer = 0;
    uint8_t *copy = 0;
    /* Admission first: an unarmed route must not touch request or job. */
    if (!routeb_selected_area(port, 0))
        return fx_z63_photo_routeb_stock_heif(request, callback);
    uint64_t original = routeb_rd64(req, 0u);
    uint64_t primary = job ? routeb_rd64((const void *)(uintptr_t)job, 0x600u) : 0u;
    uint64_t file = job ? routeb_rd64((const void *)(uintptr_t)job, 0x620u) : 0u;
    if (original == 0u || !job || !primary || !file ||
        routeb_rd64((const void *)(uintptr_t)job, 0u) == 0u ||
        !routeb_job_context(port, job, primary, file, FX_Z63_ROUTE_B_HEIF, original)) {
        wide_runtime_fail(port, FX_Z63_WIDE_STAGE_SHOT_RECORD);
        return fx_z63_photo_routeb_stock_heif(request, callback);
    }
    if (!routeb_prepare(port, FX_Z63_ROUTE_B_HEIF,
                        (const uint8_t *)(uintptr_t)original, &buffer, &copy)) {
        wide_runtime_fail(port, FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
        return fx_z63_photo_routeb_stock_heif(request, callback);
    }
    routeb_wr64(req, 0u, (uint64_t)(uintptr_t)copy);
    uint64_t result = fx_z63_photo_routeb_stock_heif(request, callback);
    routeb_wr64(req, 0u, original);
    return result;
}

uint32_t fx_z63_photo_tools_routeb_lv_route(uint64_t session, uint64_t out) {
    uint32_t result = fx_z63_photo_routeb_stock_lv(session, out);
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RouteBView view;
    uint32_t area = 0u;
    if (!result || !port || !session || !out ||
        !routeb_selected_area(port, &area))
        return result;
    (void)area;
    const uint8_t *s = (const uint8_t *)(uintptr_t)session;
    if (routeb_rd32(s, 0x390u) != FX_Z63_PHOTO_AREA_FX ||
        routeb_rd32(s, 0x380u) == 0u || routeb_rd32(s, 0x388u) == 0u)
        return result;
    uint32_t width = routeb_rd16((const void *)(uintptr_t)out, 0x10u);
    uint32_t height = routeb_rd16((const void *)(uintptr_t)out, 0x12u);
    if (!fx_z63_photo_tools_routeb_liveview(port, width, height, &view))
    {
        wide_runtime_fail(port, FX_Z63_WIDE_STAGE_LIVEVIEW);
        return result;
    }
    routeb_wr16((void *)(uintptr_t)out, 0x10u, (uint16_t)view.width);
    routeb_wr16((void *)(uintptr_t)out, 0x12u, (uint16_t)view.height);
    wide_stage_mark(&port->photo, FX_Z63_WIDE_STAGE_LIVEVIEW);
    return result;
}

uint64_t fx_z63_photo_tools_routeb_af_route(uint64_t a0, uint64_t a1,
                                            uint64_t a2, uint64_t a3,
                                            uint64_t x4) {
    uint64_t result = fx_z63_photo_routeb_stock_af(a0, a1, a2, a3, x4);
    FxZ63PortState *port = fx_z63_port_state();
    int32_t in_corners[4];
    int32_t out_corners[4];
    uint32_t area = 0u;
    if (!port || !a2 || !routeb_selected_area(port, &area)) return result;
    (void)area;
    memcpy(in_corners, (const void *)(uintptr_t)a2, sizeof(in_corners));
    if (!fx_z63_photo_tools_routeb_af_map(port, in_corners, out_corners)) {
        wide_runtime_fail(port, FX_Z63_WIDE_STAGE_AF);
        return result;
    }
    memcpy((void *)(uintptr_t)a2, out_corners, sizeof(out_corners));
    wide_stage_mark(&port->photo, FX_Z63_WIDE_STAGE_AF);
    return result;
}
#endif

#if !FX_Z63_ROUTE_B_PRODUCTION
uint32_t fx_z63_photo_tools_display_area(const FxZ63PortState *port) {
    return fx_z63_photo_tools_image_area(port);
}
#endif
