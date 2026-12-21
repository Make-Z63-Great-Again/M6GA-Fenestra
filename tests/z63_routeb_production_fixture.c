/* Host fixture for the Route B production adapters.
 *
 * Built only with FX_Z63_ROUTE_B_PRODUCTION=1. It drives the real
 * fx_z63_photo_tools_routeb_jpeg() path against a synthetic stock FX
 * descriptor and shot-record context, and checks the cropped source that the
 * stock continuation receives, the fail-closed fallbacks, and that the shared
 * descriptor bytes are left untouched. */
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_tools.h"
#include "../src/platform/z63_c201/sdk_services/z63_photo_tools.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local stand-in for the rect the deleted photo_roi.h used to export. */
typedef struct { uint32_t x, y, w, h; } FxZ63PhotoRoiRect;
static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
int fx_test_z63_movie_state;
int fx_test_z63_photo_preimage_ok = 1;
int fx_test_z63_photo_tools_sdr_wired = 0;
int fx_test_z63_photo_tools_sdr_preimage_ok = 1;
int fx_test_z63_photo_routeb_preimages_ok = 1;

static uint32_t setting_area;
static int stock_jpeg_calls, stock_heif_calls, stock_lv_calls, stock_af_calls;
static uint64_t stock_jpeg_last_descriptor;
static uint64_t stock_jpeg_last_channel, stock_jpeg_last_request;
static uint64_t stock_jpeg_result = UINT64_C(0x1234);
static void *allocations[4];
static uint32_t allocation_count;
static uint32_t live_allocations;
static uint32_t alloc_calls;
static int af_preset;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

int fx_z63_worker_action_feature(uint32_t feature, uint32_t action) { (void)feature; (void)action; return 1; }
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port;
    return id && strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0;
}

uint32_t fx_z63_photo_setting_get(uint32_t key) {
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) return setting_area;
    return 0u;
}

uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value) {
    if (key != FX_Z63_PHOTO_KEY_IMAGE_AREA) return 0u;
    setting_area = value;
    return 1u;
}

static void *host_alloc(uint32_t bytes, uint32_t flags) {
    void *block;
    (void)flags;
    ++alloc_calls;
    if (bytes == 0u || allocation_count >= 4u) return NULL;
    block = malloc(bytes);
    if (block) {
        allocations[allocation_count++] = block;
        ++live_allocations;
    }
    return block;
}

static void host_release(void *block) {
    uint32_t i;
    if (!block) return;
    for (i = 0u; i < allocation_count; ++i) {
        if (allocations[i] == block) {
            allocations[i] = NULL;
            --live_allocations;
            free(block);
            return;
        }
    }
    assert(0 && "release of unknown block");
    abort();
}

static void free_remaining(void) {
    uint32_t i;
    for (i = 0u; i < allocation_count; ++i) free(allocations[i]);
    allocation_count = 0u;
    live_allocations = 0u;
}

uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t channel, uint64_t request) {
    ++stock_jpeg_calls;
    stock_jpeg_last_channel = channel;
    stock_jpeg_last_request = request;
    /* 0x40E600A8: ldr x1,[x19,#8] - the JPEG queue request carries the source
     * descriptor at +0x08. The adapter must hand us its cropped copy here.
     * The unarmed case passes a non-dereferenceable request on purpose. */
    stock_jpeg_last_descriptor = request > 0x1000u
        ? *(const uint64_t *)(uintptr_t)(request + 0x08u) : 0u;
    return stock_jpeg_result;
}

uint64_t fx_z63_photo_routeb_stock_heif(uint64_t request, uint64_t callback) {
    (void)request;
    (void)callback;
    ++stock_heif_calls;
    return 0u;
}

uint32_t fx_z63_photo_routeb_stock_lv(uint64_t session, uint64_t out) {
    (void)session;
    (void)out;
    ++stock_lv_calls;
    return 1u;
}

uint64_t fx_z63_photo_routeb_stock_af(uint64_t a0, uint64_t a1, uint64_t a2,
                                      uint64_t a3, uint64_t x4) {
    (void)a0; (void)a1; (void)a3; (void)x4;
    ++stock_af_calls;
    /* Stock returns full-frame 8.8 corners of the 6048x4032 FX frame unless
     * the test pre-seeded another stock answer in the caller's buffer. */
    if (!af_preset) {
        int32_t corners[4] = {0, 0, 6048 << 8, 4032 << 8};
        memcpy((void *)(uintptr_t)a2, corners, sizeof(corners));
    }
    return 0u;
}

void *fx_z63_photo_routeb_alloc(uint32_t bytes, uint32_t flags) {
    return host_alloc(bytes, flags);
}

void fx_z63_photo_routeb_release(void *block) { host_release(block); }

/* Stock descriptor layout (0x28 B) used by routeb_desc_read(). */
static void write_desc(uint8_t *d, uint32_t format, uint16_t pitch, uint64_t base,
                       uint64_t end) {
    memset(d, 0, 0x28u);
    memcpy(d + 0x04u, &format, 4u);
    memcpy(d + 0x08u, &pitch, 2u);
    memcpy(d + 0x0au, &pitch, 2u);
    {
        uint16_t w = (uint16_t)FX_Z63_PHOTO_ROI_FX_L_W;
        uint16_t h = (uint16_t)FX_Z63_PHOTO_ROI_FX_L_H;
        uint16_t x = (uint16_t)FX_Z63_PHOTO_ROI_FX_BASE_X;
        uint16_t y = (uint16_t)FX_Z63_PHOTO_ROI_FX_BASE_Y;
        memcpy(d + 0x0cu, &w, 2u);
        memcpy(d + 0x0eu, &h, 2u);
        memcpy(d + 0x10u, &w, 2u);
        memcpy(d + 0x12u, &h, 2u);
        memcpy(d + 0x14u, &x, 2u);
        memcpy(d + 0x16u, &y, 2u);
    }
    memcpy(d + 0x18u, &base, 8u);
    memcpy(d + 0x20u, &end, 8u);
}

static uint16_t rd16(const uint8_t *p, size_t off) {
    uint16_t v;
    memcpy(&v, p + off, 2u);
    return v;
}

static uint64_t rd64(const uint8_t *p, size_t off) {
    uint64_t v;
    memcpy(&v, p + off, 8u);
    return v;
}

static void init_port(void) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    free_remaining();
    live_allocations = 0u;
    fx_test_z63_movie_state = 0u;
    fx_test_z63_photo_preimage_ok = 1;
    fx_test_z63_photo_routeb_preimages_ok = 1;
    setting_area = 0u;
    alloc_calls = 0u;
    stock_jpeg_calls = stock_heif_calls = stock_lv_calls = stock_af_calls = 0;
    stock_jpeg_last_descriptor = 0u;
    fx_z63_item51_init(&host_port.item51);
    fx_z63_photo_tools_init(&host_port.photo);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    atomic_store_explicit(&host_port.fenestra_booted, 1u, memory_order_release);
}

/* The plugin selects a wide crop by publishing REPORT(ROUTEB_ACTIVE) and a
 * ROUTEB_CONFIG; the Port validates and mirrors it. */
static FxResult select(uint32_t selector, uint32_t roi_y, uint32_t roi_h,
                       uint32_t lv_num, uint32_t lv_den) {
    FxZ63PhotoToolsReport report = {FX_Z63_PT_R_ROUTEB_ACTIVE, FX_Z63_PHOTO_AREA_FX,
                                    selector, 0u, 0u, 0u};
    FxZ63PhotoToolsRouteB config = {selector, 0u, roi_y, FX_Z63_PHOTO_ROI_FX_L_W, roi_h,
                                    lv_num, lv_den, 0u, roi_y,
                                    FX_Z63_PHOTO_ROI_FX_L_W, roi_h};
    FxResult result = z63_svc_photo_tools_routeb_config(&host_port, &config);
    if (result != FX_OK) return result;
    return z63_svc_photo_tools_report(&host_port, &report);
}

/* 2.39:1 and 65:24 of the 6048x4032 FX frame (same rectangles the plugin
 * publishes). */
static FxResult select_239(void) { return select(FX_Z63_PHOTO_AREA_239, 752u, 2528u, 239u, 100u); }
static FxResult select_6524(void) { return select(FX_Z63_PHOTO_AREA_6524, 900u, 2232u, 65u, 24u); }

/* Builds a JPEG job whose 6048x4032 source has a distinct byte per row so the
 * crop can be verified row by row. */
static uint8_t *build_fx_source(uint16_t *pitch_out, uint64_t *bytes_out) {
    const uint32_t w = FX_Z63_PHOTO_ROI_FX_L_W, h = FX_Z63_PHOTO_ROI_FX_L_H;
    const uint16_t pitch = (uint16_t)(((w + 31u) & ~31u));
    uint64_t bytes = (uint64_t)pitch * h;
    uint8_t *src = (uint8_t *)malloc((size_t)bytes);
    uint32_t y;
    assert(src && pitch == 6048u);
    for (y = 0u; y < h; ++y)
        memset(src + (uint64_t)y * pitch, (int)(y & 0xffu), pitch);
    *pitch_out = pitch;
    *bytes_out = bytes;
    return src;
}

static void test_jpeg_crop_239(void) {
    const uint32_t w = FX_Z63_PHOTO_ROI_FX_L_W;
    uint8_t *src;
    uint16_t pitch;
    uint64_t bytes;
    uint8_t job[0x800u] __attribute__((aligned(16)));
    uint8_t ctx[0x3000u] __attribute__((aligned(16)));
    uint8_t req[0x40u] __attribute__((aligned(16)));
    uint64_t primary = (uint64_t)(uintptr_t)job + 0x100u;
    uint64_t file = (uint64_t)(uintptr_t)job + 0x300u;
    /* Stock keeps the source descriptor at P+0x30 (0x40E8F278 reads it from
         * the stack request whose +8 is P+0x30). */
    uint8_t *desc = job + 0x100u + 0x30u;
    uint8_t desc_copy[0x28u];
    uint64_t original;
    FxZ63PhotoRoiRect roi;
    uint32_t y;
    uint64_t result;
    init_port();
    src = build_fx_source(&pitch, &bytes);
    memset(job, 0, sizeof(job));
    memset(ctx, 0, sizeof(ctx));
    memset(req, 0, sizeof(req));
    write_desc(desc, FX_Z63_ROUTE_B_JPEG, pitch, (uint64_t)(uintptr_t)src,
               (uint64_t)(uintptr_t)src + bytes);
    memcpy(desc_copy, desc, 0x28u);

    /* K+0x00 is the shot job id (0x40F5B2B0..C4 increments a counter and
     * stores it at K+0). K+0x600=P, K+0x620=F, K+0x710=C. */
    *(uint32_t *)(void *)(job + 0x00u) = 1u;
    *(uint64_t *)(void *)(job + 0x600u) = primary;
    *(uint64_t *)(void *)(job + 0x620u) = file;
    *(uint64_t *)(void *)(job + 0x710u) = (uint64_t)(uintptr_t)ctx;
    /* C+0x26C area FX(0), C+0x2FC JPEG(0), C+0x294 combo 0, C+0x71 0. */
    original = (uint64_t)(uintptr_t)desc;
    *(uint64_t *)(void *)(req + 0x08u) = original;
    *(uint64_t *)(void *)(req + 0x10u) = file + 0x38u;
    assert(original == primary + 0x30u);

    /* Selected: the stock continuation receives a self-contained cropped
     * descriptor; the shared P+0x30 bytes stay untouched. */
    assert(select_239() == FX_OK);
    assert(atomic_load_explicit(&host_port.photo.selected_custom, memory_order_acquire) ==
           FX_Z63_PHOTO_AREA_239);
    assert(atomic_load_explicit(&host_port.photo.wide_roi_h, memory_order_acquire) == 2528u);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    roi.x = 0u; roi.y = 752u; roi.w = w; roi.h = 2528u;
    result = fx_z63_photo_tools_routeb_jpeg(7u, (uint64_t)(uintptr_t)req,
                                            (uint64_t)(uintptr_t)job, primary, file);
    assert(result == stock_jpeg_result);
    assert(stock_jpeg_calls == 1);
    assert(alloc_calls == 1u);
    assert(stock_jpeg_last_channel == 7u);
    assert(stock_jpeg_last_request == (uint64_t)(uintptr_t)req);
    assert(stock_jpeg_last_descriptor != original);
    assert(*(const uint64_t *)(void *)(req + 0x08u) == original);
    assert(memcmp(desc, desc_copy, 0x28u) == 0);
    {
        const uint8_t *copy = (const uint8_t *)(uintptr_t)stock_jpeg_last_descriptor;
        const uint64_t cropped_base = rd64(copy, 0x18u);
        const uint64_t cropped_end = rd64(copy, 0x20u);
        assert(rd16(copy, 0x0cu) == (uint16_t)roi.w && rd16(copy, 0x0eu) == (uint16_t)roi.h);
        assert(rd16(copy, 0x10u) == (uint16_t)roi.w && rd16(copy, 0x12u) == (uint16_t)roi.h);
        assert(rd16(copy, 0x08u) == pitch && rd16(copy, 0x0au) == pitch);
        assert(rd16(copy, 0x14u) == 0u && rd16(copy, 0x16u) == 0u);
        assert(cropped_end - cropped_base == (uint64_t)roi.h * pitch);
        for (y = 0u; y < roi.h; ++y) {
            const uint8_t *row = (const uint8_t *)(uintptr_t)cropped_base + (uint64_t)y * pitch;
            assert(row[0] == (uint8_t)((roi.y + y) & 0xffu));
            assert(row[pitch - 1u] == (uint8_t)((roi.y + y) & 0xffu));
        }
    }
    assert((atomic_load_explicit(&host_port.photo.wide_stage, memory_order_acquire) &
            (FX_Z63_WIDE_STAGE_SHOT_RECORD | FX_Z63_WIDE_STAGE_ENCODER_CONFIG)) ==
           (FX_Z63_WIDE_STAGE_SHOT_RECORD | FX_Z63_WIDE_STAGE_ENCODER_CONFIG));
    assert(atomic_load_explicit(&host_port.photo.routeb_buffer, memory_order_acquire) != 0u);
    free(src);
    /* A second shot before release fails closed to stock, still returns stock. */
    assert(fx_z63_photo_tools_routeb_jpeg(7u, (uint64_t)(uintptr_t)req,
                                          (uint64_t)(uintptr_t)job, primary, file) ==
           stock_jpeg_result);
    assert(stock_jpeg_calls == 2);
    assert(alloc_calls == 1u);
    assert(*(const uint64_t *)(void *)(req + 0x08u) == original);
}

static void test_fail_closed_paths(void) {
    uint8_t *src;
    uint16_t pitch;
    uint64_t bytes;
    uint8_t job[0x800u] __attribute__((aligned(16)));
    uint8_t ctx[0x3000u] __attribute__((aligned(16)));
    uint8_t req[0x40u] __attribute__((aligned(16)));
    uint64_t primary = (uint64_t)(uintptr_t)job + 0x100u;
    uint64_t file = (uint64_t)(uintptr_t)job + 0x300u;
    uint8_t *desc = job + 0x100u + 0x30u;
    uint64_t original;

    /* No feature admission: stock is called with the shared descriptor. */
    init_port();
    atomic_store_explicit(&host_port.item51.master, 0u, memory_order_release);
    assert(select_239() == FX_CAPABILITY);
    /* A selector other than 239/6524 never reaches the bridge. */
    assert(select(7u, 752u, 2528u, 239u, 100u) == FX_ARGUMENT);
    /* Geometry outside the FX frame is refused before any stock call. */
    assert(select(FX_Z63_PHOTO_AREA_239, 752u, 7u, 239u, 100u) == FX_ARGUMENT);
    assert(select(FX_Z63_PHOTO_AREA_239, 753u, 2528u, 239u, 100u) == FX_ARGUMENT); /* odd y */
    assert(select(FX_Z63_PHOTO_AREA_239, 4000u, 2528u, 239u, 100u) == FX_ARGUMENT);
    assert(select(FX_Z63_PHOTO_AREA_239, 752u, 2528u, 0u, 100u) == FX_ARGUMENT);
    /* The published ratio must match the published ROI within one row. */
    assert(select(FX_Z63_PHOTO_AREA_239, 752u, 2528u, 65u, 24u) == FX_ARGUMENT);
    assert(fx_z63_photo_tools_routeb_jpeg(1u, 1u, 0u, 0u, 0u) == stock_jpeg_result);
    assert(stock_jpeg_calls == 1);
    assert(alloc_calls == 0u);

    /* Wrong shot-record context (area DX) fails closed to stock. */
    init_port();
    src = build_fx_source(&pitch, &bytes);
    memset(job, 0, sizeof(job));
    memset(ctx, 0, sizeof(ctx));
    memset(req, 0, sizeof(req));
    write_desc(desc, FX_Z63_ROUTE_B_JPEG, pitch, (uint64_t)(uintptr_t)src,
               (uint64_t)(uintptr_t)src + bytes);
    *(uint32_t *)(void *)(job + 0x00u) = 1u;
    *(uint64_t *)(void *)(job + 0x600u) = primary;
    *(uint64_t *)(void *)(job + 0x620u) = file;
    *(uint64_t *)(void *)(job + 0x710u) = (uint64_t)(uintptr_t)ctx;
    original = (uint64_t)(uintptr_t)desc;
    *(uint64_t *)(void *)(req + 0x08u) = original;
    *(uint64_t *)(void *)(req + 0x10u) = file + 0x38u;
    assert(select_6524() == FX_OK);
    memcpy(ctx + 0x26cu, &(uint32_t){FX_Z63_PHOTO_AREA_DX}, 4u);
    assert(fx_z63_photo_tools_routeb_jpeg(1u, (uint64_t)(uintptr_t)req,
                                          (uint64_t)(uintptr_t)job, primary, file) ==
           stock_jpeg_result);
    assert(stock_jpeg_last_descriptor == original);
    assert(atomic_load_explicit(&host_port.photo.wide_failed_stage,
                                memory_order_acquire) == FX_Z63_WIDE_STAGE_SHOT_RECORD);
    /* The failed stage rolls the private selection back to stock. */
    assert(fx_z63_photo_tools_display_area(&host_port) == FX_Z63_PHOTO_AREA_FX);
    assert(atomic_load_explicit(&host_port.photo.wide_rollback, memory_order_acquire) == 1u);
    assert(live_allocations == 0u);
    free(src);

    /* Preimage mismatch closes the gate before any stock call is rewritten. */
    init_port();
    fx_test_z63_photo_routeb_preimages_ok = 0;
    assert(fx_z63_photo_tools_routeb_preimage_ok() == 0);
    assert(select_239() == FX_CAPABILITY);
    /* A runtime failure also withdraws the selector: the next shot is stock. */
    fx_test_z63_photo_routeb_preimages_ok = 1;
    assert(select_239() == FX_OK);
    assert(fx_z63_photo_tools_routeb_jpeg(1u, (uint64_t)(uintptr_t)req, 0u, 0u, 0u) ==
           stock_jpeg_result);
    assert(fx_z63_photo_tools_routeb() == NULL);
    assert(fx_z63_photo_tools_display_area(&host_port) == FX_Z63_PHOTO_AREA_FX);
}

static void test_liveview_and_af(void) {
    uint8_t session[0x400u] __attribute__((aligned(16)));
    uint8_t out[0x20u] __attribute__((aligned(16)));
    int32_t corners[4];
    FxZ63RouteBView view;
    init_port();
    assert(select_239() == FX_OK);
    memset(session, 0, sizeof(session));
    memset(out, 0, sizeof(out));
    /* S+0x390 FX(0), S+0x380/0x388 non-zero. */
    *(uint32_t *)(void *)(session + 0x380u) = 1u;
    *(uint32_t *)(void *)(session + 0x388u) = 1u;
    *(uint16_t *)(void *)(out + 0x10u) = 1600u;
    *(uint16_t *)(void *)(out + 0x12u) = 1066u;
    (void)view;
    /* 239:100 fits 1600x668 (1600*100/239 = 669 -> 668 even). */
    assert(fx_z63_photo_tools_routeb_lv_route((uint64_t)(uintptr_t)session,
                                              (uint64_t)(uintptr_t)out) == 1u);
    assert(stock_lv_calls == 1);
    assert(*(const uint16_t *)(void *)(out + 0x10u) == 1600u);
    assert(*(const uint16_t *)(void *)(out + 0x12u) == 668u);

    /* 65:24 fits 1600x590. */
    assert(select_6524() == FX_OK);
    *(uint16_t *)(void *)(out + 0x10u) = 1600u;
    *(uint16_t *)(void *)(out + 0x12u) = 1066u;
    assert(fx_z63_photo_tools_routeb_lv_route((uint64_t)(uintptr_t)session,
                                              (uint64_t)(uintptr_t)out) == 1u);
    assert(*(const uint16_t *)(void *)(out + 0x10u) == 1600u);
    assert(*(const uint16_t *)(void *)(out + 0x12u) == 590u);

    /* AF: full-frame 8.8 corners shift into the ROI and clamp inside it. */
    assert(select_239() == FX_OK);
    corners[0] = 0; corners[1] = 0; corners[2] = (6048 << 8); corners[3] = (4032 << 8);
    assert(fx_z63_photo_tools_routeb_af_route(0u, 0u, (uint64_t)(uintptr_t)corners,
                                              0u, 0u) == 0u);
    assert(stock_af_calls == 1);
    assert(corners[0] == 0 && corners[1] == 0);
    assert(corners[2] == (int32_t)(6048 << 8));
    assert(corners[3] == (int32_t)(2528 << 8));
    /* A box straddling the top edge keeps only its in-ROI part:
     * y=700..1000 -> 0..248 (relative to y=752). */
    {
        int32_t box[4] = {0, 700 << 8, 6048 << 8, 1000 << 8};
        af_preset = 1;
        assert(fx_z63_photo_tools_routeb_af_route(0u, 0u, (uint64_t)(uintptr_t)box,
                                                 0u, 0u) == 0u);
        assert(box[1] == 0 && box[3] == (int32_t)(248 << 8));
        af_preset = 0;
    }
    /* A stock corner outside the full-frame 8.8 domain is rejected and the
     * selection rolls back; re-select to continue. */
    {
        int32_t bad[4] = {0, 0, (6048 << 8) + 1, 4032 << 8};
        af_preset = 1;
        assert(fx_z63_photo_tools_routeb_af_route(0u, 0u, (uint64_t)(uintptr_t)bad,
                                                 0u, 0u) == 0u);
        assert(atomic_load_explicit(&host_port.photo.wide_failed_stage,
                                    memory_order_acquire) == FX_Z63_WIDE_STAGE_AF);
        assert(fx_z63_photo_tools_routeb() == NULL);
        af_preset = 0;
        assert(select_239() == FX_OK);
    }
    /* A routed failure rolls the private selection back to the stock FX area:
     * a 1-pixel-high stock window cannot host the crop. */
    assert(fx_z63_photo_tools_display_area(&host_port) == FX_Z63_PHOTO_AREA_239);
    *(uint16_t *)(void *)(out + 0x10u) = 1600u;
    *(uint16_t *)(void *)(out + 0x12u) = 1u;
    assert(fx_z63_photo_tools_routeb_lv_route((uint64_t)(uintptr_t)session,
                                              (uint64_t)(uintptr_t)out) == 1u);
    assert(atomic_load_explicit(&host_port.photo.wide_failed_stage,
                                memory_order_acquire) == FX_Z63_WIDE_STAGE_LIVEVIEW);
    assert(fx_z63_photo_tools_display_area(&host_port) == FX_Z63_PHOTO_AREA_FX);
    assert(setting_area == FX_Z63_PHOTO_AREA_FX);
    assert(stock_lv_calls == 3);
}

int main(void) {
    test_jpeg_crop_239();
    test_fail_closed_paths();
    test_liveview_and_af();
    free_remaining();
    printf("PASS routeb production: jpeg crop/fail-closed/liveview/af\n");
    return 0;
}
