#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_nef_writer.h"
#include "../src/platform/z63_c201/photo_tools.h"
#include "../src/platform/z63_c201/sdk_services/z63_photo_tools.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
int fx_test_z63_photo_preimage_ok = 1;
int fx_test_z63_photo_tools_sdr_preimage_ok = 1;
int fx_test_z63_photo_routeb_preimages_ok = 1;
int fx_test_z63_photo_tools_sdr_wired = 0;
static uint32_t setting_area, setting_tone, setting_release;
static int feature_allowed;
static uint8_t routeb_heap[0x2000];
static uint8_t entry16[16];
static int routeb_alloc_fail;
static uint32_t routeb_alloc_calls, routeb_release_calls;

/* Crop geometry is plugin policy now; the Port trusts the published ROI. */
static void publish(uint32_t flags, uint32_t area, uint32_t custom) {
    FxZ63PhotoToolsReport report = {flags, area, custom, 0u, 0u, 0u};
    assert(z63_svc_photo_tools_report(&host_port, &report) == FX_OK);
}

void *fx_z63_photo_routeb_alloc(uint32_t bytes, uint32_t align) {
    (void)align;
    ++routeb_alloc_calls;
    if (routeb_alloc_fail || bytes > sizeof(routeb_heap)) return NULL;
    return routeb_heap;
}

void fx_z63_photo_routeb_release(void *buffer) { (void)buffer; ++routeb_release_calls; }
uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t channel, uint64_t request) {
    (void)channel; (void)request; return 0u;
}
uint64_t fx_z63_photo_routeb_stock_heif(uint64_t request, uint64_t callback) {
    (void)request; (void)callback; return 0u;
}
uint32_t fx_z63_photo_routeb_stock_lv(uint64_t session, uint64_t out) {
    (void)session; (void)out; return 0u;
}
uint64_t fx_z63_photo_routeb_stock_af(uint64_t a0, uint64_t a1, uint64_t a2,
                                      uint64_t a3, uint64_t a4) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; return 0u;
}
int fx_z63_worker_action_feature(uint32_t feature, uint32_t action) { (void)feature; (void)action; return 1; }

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    return port && id && strcmp(id, FX_Z63_PHOTO_TOOLS_FEATURE) == 0 &&
           feature_allowed;
}

uint32_t fx_z63_photo_setting_get(uint32_t key) {
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) return setting_area;
    if (key == FX_Z63_PHOTO_KEY_TONE_MODE) return setting_tone;
    if (key == FX_Z63_PHOTO_KEY_RELEASE) return setting_release;
    return 0u;
}

uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value) {
    if (key == FX_Z63_PHOTO_KEY_IMAGE_AREA) {
        setting_area = value;
        return 1u;
    }
    if (key == FX_Z63_PHOTO_KEY_TONE_MODE) {
        setting_tone = value;
        return 1u;
    }
    return 0u;
}

static void init_port(void) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_test_z63_photo_preimage_ok = 1;
    fx_z63_item51_init(&host_port.item51);
    fx_z63_photo_tools_init(&host_port.photo);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.fenestra_booted, 1u,
                          memory_order_release);
    feature_allowed = 1;
    setting_area = setting_tone = setting_release = 0u;
}

static const char stock_xmp[] =
    "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>"
    "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"/>"
    "<?xpacket end=\"w\"?>";
static uint8_t cr45[8];
static uint8_t info0b[16];
static uint8_t state[0x30];
static uint8_t stock45[8];
static uint8_t stock0b[16];

static uint64_t get64(const uint8_t *p) {
    uint64_t v = 0u;
    for (unsigned i = 0u; i < 8u; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static void put64(uint8_t *p, uint64_t v) {
    for (unsigned i = 0u; i < 8u; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

void fx_z63_photo_nef45_original(uint64_t a0, uint64_t a1, uint64_t a2) {
    (void)a0;
    (void)a1;
    uint8_t *record = (uint8_t *)(uintptr_t)get64(
        (const uint8_t *)(uintptr_t)a2 + 0x20);
    if (!record) return; /* stock writer with a null slot writes nothing */
    const uint8_t dx[8] = {0xf0u, 0x03u, 0xa0u, 0x02u, 0xc0u, 0x0fu, 0x80u, 0x0au};
    memcpy(record, dx, 8u);
    memcpy(stock45, record, 8u);
    put64((uint8_t *)(uintptr_t)a2 + 0x20,
          get64((const uint8_t *)(uintptr_t)a2 + 0x20) + 8u);
}

void fx_z63_photo_nef0b_original(uint64_t a0, uint64_t a1, uint64_t a2) {
    (void)a0;
    (void)a1;
    uint8_t *record = (uint8_t *)(uintptr_t)get64(
        (const uint8_t *)(uintptr_t)a2 + 0x20);
    if (!record) return;
    memset(record, 0, 16u);
    record[0] = 1u;
    record[1] = 2u;
    record[2] = 3u;
    record[3] = 4u;
    record[4] = 0xf0u;
    record[5] = 0x03u;
    record[6] = 0xa0u;
    record[7] = 0x02u;
    record[8] = 0xc0u;
    record[9] = 0x0fu;
    record[10] = 0x80u;
    record[11] = 0x0au;
    uint16_t crc = fx_z63_nef_crc16(record, 12u);
    record[12] = (uint8_t)(crc & 0xffu);
    record[13] = (uint8_t)(crc >> 8);
    memcpy(stock0b, record, 16u);
    put64((uint8_t *)(uintptr_t)a2 + 0x20,
          get64((const uint8_t *)(uintptr_t)a2 + 0x20) + 16u);
}

void fx_z63_photo_nefxmp_original(uint64_t a0, uint64_t a1, uint64_t a2) {
    (void)a0;
    (void)a1;
    uint8_t *record = (uint8_t *)(uintptr_t)get64(
        (const uint8_t *)(uintptr_t)a2 + 0x20);
    if (!record) return;
    memset(record, ' ', 0x1000u);
    memcpy(record, stock_xmp, sizeof(stock_xmp));
    /* The stock writer leaves the record length field as the caller set it. */
    put64((uint8_t *)(uintptr_t)a2 + 0x20,
          get64((const uint8_t *)(uintptr_t)a2 + 0x20) + 0x1000u);
}

static void test_nef_records_and_hooks(void) {
    static const uint8_t check[] = "123456789";
    assert(fx_z63_nef_crc16(check, sizeof(check) - 1u) == 0x29b1u);

    FxZ63PhotoCropRect rect = {336u, 0u, 5376u, 4032u};
    memset(cr45, 0, sizeof(cr45));
    assert(fx_z63_nef_write_crop45(cr45, &rect) == FX_OK);
    assert(cr45[0] == 0x50u && cr45[1] == 0x01u &&
           cr45[4] == 0x00u && cr45[5] == 0x15u &&
           cr45[6] == 0xc0u && cr45[7] == 0x0fu);
    assert(fx_z63_nef_write_crop45(cr45, NULL) == FX_ARGUMENT);
    FxZ63PhotoCropRect empty = {0u, 0u, 0u, 0u};
    assert(fx_z63_nef_write_crop45(cr45, &empty) == FX_BOUNDS);

    uint8_t info[16] = {1u, 2u, 3u, 4u};
    assert(fx_z63_nef_write_info0b(info, &rect) == FX_OK);
    assert(info[0] == 1u && info[3] == 4u &&
           info[4] == 0x50u && info[5] == 0x01u &&
           info[8] == 0x00u && info[9] == 0x15u);
    uint16_t crc = fx_z63_nef_crc16(info, 12u);
    assert(info[12] == (uint8_t)(crc & 0xffu));
    assert(info[13] == (uint8_t)(crc >> 8));
}

/* NEF hooks: "RAW uncropped" is a plugin decision. The Port only projects it
 * onto the stock records, from a staged copy, after the stock writer ran. */
static void test_nef_hooks_follow_report(void) {
    init_port();
    publish(FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_AREA_DX, 0u);
    memset(cr45, 0, sizeof(cr45));
    put64(state + 0x20, (uint64_t)(uintptr_t)cr45);
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(cr45, stock45, 8u) != 0);
    assert(cr45[0] == 0u && cr45[1] == 0u && cr45[2] == 0u && cr45[3] == 0u &&
           cr45[4] == 0xa0u && cr45[5] == 0x17u && cr45[6] == 0xc0u && cr45[7] == 0x0fu);

    memset(info0b, 0, sizeof(info0b));
    put64(state + 0x20, (uint64_t)(uintptr_t)info0b);
    fx_z63_photo_nef0b_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    assert(memcmp(info0b, stock0b, 16u) != 0);
    assert(info0b[0] == 1u && info0b[3] == 4u);
    assert(info0b[4] == 0u && info0b[5] == 0u && info0b[6] == 0u && info0b[7] == 0u &&
           info0b[8] == 0xa0u && info0b[9] == 0x17u && info0b[10] == 0xc0u &&
           info0b[11] == 0x0fu);
    uint16_t crc = fx_z63_nef_crc16(info0b, 12u);
    assert(info0b[12] == (uint8_t)(crc & 0xffu));
    assert(info0b[13] == (uint8_t)(crc >> 8));

    /* Without RAW_UNCROPPED, on FX (already full frame) or on a private wide
     * selector the stock record stays byte-identical. */
    const uint32_t untouched[4][2] = {
        {0u, FX_Z63_PHOTO_AREA_DX}, {FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_AREA_FX},
        {FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_TOOLS_AREA_239},
        {FX_Z63_PT_R_RAW_UNCROPPED | FX_Z63_PT_R_ROUTEB_ACTIVE, FX_Z63_PHOTO_TOOLS_AREA_239},
    };
    for (uint32_t i = 0u; i < 4u; ++i) {
        init_port();
        publish(untouched[i][0], untouched[i][1], 0u);
        memset(cr45, 0, sizeof(cr45));
        put64(state + 0x20, (uint64_t)(uintptr_t)cr45);
        fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
        assert(memcmp(cr45, stock45, 8u) == 0);
    }
    /* A hook whose record pointer slot is null is a no-op (the stock writer
     * still runs, exactly as before the split). */
    init_port();
    publish(FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_AREA_DX, 0u);
    memset(state, 0, sizeof(state));
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    fx_z63_photo_nef0b_hook(0u, 0u, (uint64_t)(uintptr_t)state);
    fx_z63_photo_nefxmp_hook((uint64_t)(uintptr_t)entry16, 0u, (uint64_t)(uintptr_t)state);
}

static void upload(const char *packet, uint32_t total) {
    FxZ63PhotoToolsXmpChunk chunk;
    uint32_t offset = 0u;
    fx_z63_photo_tools_xmp_clear();
    memset(&chunk, 0, sizeof(chunk));
    chunk.total = total;
    chunk.width = 6048u;
    chunk.height = 2528u;
    while (offset < total) {
        uint32_t bytes = total - offset > 64u ? 64u : total - offset;
        chunk.offset = offset;
        memcpy(chunk.data, packet + offset, bytes);
        assert(z63_svc_photo_tools_xmp_chunk(&host_port, &chunk, bytes) == FX_OK);
        offset += bytes;
    }
    assert(z63_svc_photo_tools_xmp_commit(&host_port, &chunk) == FX_OK);
}

/* The stock writer advances the record slot after each call; every hook
 * invocation starts from the record base again. */
static void xmp_hook(uint8_t *record, const uint8_t *entry) {
    put64(state + 0x20, (uint64_t)(uintptr_t)record);
    fx_z63_photo_nefxmp_hook((uint64_t)(uintptr_t)entry, 0u,
                             (uint64_t)(uintptr_t)state);
}

static void test_xmp_bridge_and_hook(void) {
    static const char packet[] =
        "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>"
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><x:xmp)>Fenestra</x:xmp)></x:xmpmeta>"
        "<?xpacket end=\"w\"?>";
    const uint32_t total = (uint32_t)sizeof(packet); /* includes the NUL */
    static uint8_t record[0x1000];
    uint8_t entry[16];
    uint32_t bytes = 0u;
    init_port();
    publish(FX_Z63_PT_R_RAW_UNCROPPED, FX_Z63_PHOTO_AREA_FX,
            FX_Z63_PHOTO_TOOLS_AREA_239);
    memset(entry, 0, sizeof(entry));
    entry[4] = 0x00u; entry[5] = 0x10u; entry[6] = 0x00u; entry[7] = 0x00u;
    /* No packet committed: the stock XMP record stays untouched. */
    xmp_hook(record, entry);
    assert(memcmp(record, stock_xmp, sizeof(stock_xmp)) == 0); /* stock record kept */
    /* The NEF hook must never see a half-uploaded packet. */
    {
        FxZ63PhotoToolsXmpChunk chunk;
        memset(&chunk, 0, sizeof(chunk));
        chunk.total = total;
        memcpy(chunk.data, packet, 32u);
        assert(z63_svc_photo_tools_xmp_chunk(&host_port, &chunk, 32u) == FX_OK);
        xmp_hook(record, entry);
        assert(memcmp(record, stock_xmp, sizeof(stock_xmp)) == 0); /* stock record kept */
    }
    upload(packet, total);
    assert(fx_z63_photo_tools_xmp_packet(&bytes, NULL) && bytes == total);
    /* A failed staging allocation leaves the stock record intact. */
    routeb_alloc_fail = 1;
    xmp_hook(record, entry);
    assert(memcmp(record, stock_xmp, sizeof(stock_xmp)) == 0); /* stock record kept */
    routeb_alloc_fail = 0;
    routeb_alloc_calls = routeb_release_calls = 0u;
    xmp_hook(record, entry);
    assert(routeb_alloc_calls == 1u && routeb_release_calls == 1u);
    assert(memcmp(record, packet, total) == 0);
    assert(record[total] == ' ' && record[0xfff] == ' ');

    /* A packet longer than the stock record length is refused: the stock
     * record survives (never truncate a plugin packet). */
    entry[5] = 0x00u; entry[4] = 0x80u; /* length field 0x0080 = 128 bytes */
    fx_z63_photo_tools_xmp_clear();
    upload(packet, total);
    xmp_hook(record, entry);
    assert(total > 128u);
    assert(memcmp(record, stock_xmp, sizeof(stock_xmp)) == 0); /* never truncated */
}

int main(void) {
    test_nef_records_and_hooks();
    test_nef_hooks_follow_report();
    test_xmp_bridge_and_hook();
    puts("item51-photo-raw: PASS");
    return 0;
}
