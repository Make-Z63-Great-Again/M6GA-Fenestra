#include "photo_nef_writer.h"
#include "photo_raw.h"
#include "photo_tools.h"
#include "port.h"
#include "xmp_meta_core.h"

#define NEF_CRC16_POLY UINT16_C(0x1021)
#define NEF_CRC16_SEED UINT16_C(0xffff)

static const char xpacket_begin[] =
    "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>";
static const char xpacket_end[] = "<?xpacket end=\"w\"?>";

extern void fx_z63_photo_nef45_original(uint64_t, uint64_t, uint64_t);
extern void fx_z63_photo_nef0b_original(uint64_t, uint64_t, uint64_t);
extern void fx_z63_photo_nefxmp_original(uint64_t, uint64_t, uint64_t);

static uint16_t load16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8);
}

static uint64_t load64(const uint8_t *p) {
    uint64_t value = 0u;
    for (unsigned i = 0u; i < 8u; ++i)
        value |= (uint64_t)p[i] << (8u * i);
    return value;
}

static void put16(uint8_t *out, uint16_t value) {
    out[0] = (uint8_t)(value & UINT16_C(0xff));
    out[1] = (uint8_t)(value >> 8);
}

uint16_t fx_z63_nef_crc16(const uint8_t *bytes, size_t length) {
    if (!bytes && length) return 0u;
    uint16_t crc = NEF_CRC16_SEED;
    for (size_t i = 0u; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)bytes[i] << 8);
        for (unsigned bit = 0u; bit < 8u; ++bit)
            crc = (uint16_t)((crc & UINT16_C(0x8000))
                             ? (uint16_t)((crc << 1) ^ NEF_CRC16_POLY)
                             : (uint16_t)(crc << 1));
    }
    return crc;
}

FxResult fx_z63_nef_write_crop45(uint8_t *record,
                                 const FxZ63PhotoCropRect *rect) {
    if (!record || !rect) return FX_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u) return FX_BOUNDS;
    put16(record + 0u, rect->x0);
    put16(record + 2u, rect->y0);
    put16(record + 4u, rect->width);
    put16(record + 6u, rect->height);
    return FX_OK;
}

FxResult fx_z63_nef_write_info0b(uint8_t *record,
                                 const FxZ63PhotoCropRect *rect) {
    if (!record || !rect) return FX_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u) return FX_BOUNDS;
    put16(record + 4u, rect->x0);
    put16(record + 6u, rect->y0);
    put16(record + 8u, rect->width);
    put16(record + 10u, rect->height);
    put16(record + FX_Z63_NEF_INFO0B_CRC_AT,
          fx_z63_nef_crc16(record, FX_Z63_NEF_INFO0B_CRC_SPAN));
    return FX_OK;
}

static int nef_patch_rect(struct FxZ63PortState *port, FxZ63PhotoCropRect *rect) {
    FxZ63PhotoCropRect nef, compressed;
    if (!fx_z63_photo_raw_frames(port, &nef, &compressed)) return 0;
    if (!fx_z63_photo_raw_admitted(port)) return 0;
    if (nef.width == FX_Z63_PHOTO_FULL_WIDTH &&
        nef.height == FX_Z63_PHOTO_FULL_HEIGHT &&
        nef.x0 == 0u && nef.y0 == 0u) {
        *rect = nef;
        return 1;
    }
    return 0;
}

int fx_z63_nef_patch_crop45(struct FxZ63PortState *port, uint8_t *record) {
    FxZ63PhotoCropRect rect;
    if (!record || !nef_patch_rect(port, &rect)) return 0;
    return fx_z63_nef_write_crop45(record, &rect) == FX_OK;
}

int fx_z63_nef_patch_info0b(struct FxZ63PortState *port, uint8_t *record) {
    FxZ63PhotoCropRect rect;
    if (!record || !nef_patch_rect(port, &rect)) return 0;
    return fx_z63_nef_write_info0b(record, &rect) == FX_OK;
}

static xmp_meta_status nef_xmp_request(struct FxZ63PortState *port,
                                       xmp_meta_crop_request *request) {
    if (!port || !request || !fx_z63_photo_raw_admitted(port))
        return XMP_META_INVALID;
    xmp_meta_aspect aspect;
    if (!fx_z63_photo_crop_xmp_aspect(fx_z63_photo_tools_display_area(port),
                                      &aspect))
        return XMP_META_INVALID;
    *request = (xmp_meta_crop_request){
        FX_Z63_PHOTO_FULL_WIDTH, FX_Z63_PHOTO_FULL_HEIGHT, aspect, 0u,
    };
    return XMP_META_OK;
}

size_t fx_z63_nef_xmp_measure(struct FxZ63PortState *port,
                              const char *raw_name, size_t raw_name_len,
                              FxResult *result) {
    xmp_meta_crop_request request;
    xmp_meta_status status = nef_xmp_request(port, &request);
    size_t core_required = 0u;
    if (status == XMP_META_OK)
        status = xmp_meta_measure(&request, raw_name, raw_name_len,
                                  &core_required);
    size_t required = 0u;
    if (status == XMP_META_OK && core_required > 1u)
        required = sizeof(xpacket_begin) - 1u + (core_required - 1u) +
                   sizeof(xpacket_end) - 1u;
    if (result)
        *result = status == XMP_META_OK ? FX_OK
                 : status == XMP_META_CAPACITY ? FX_BOUNDS : FX_CAPABILITY;
    return required;
}

FxResult fx_z63_nef_xmp_write(struct FxZ63PortState *port,
                              const char *raw_name, size_t raw_name_len,
                              uint8_t *dst, size_t capacity) {
    if (!dst || capacity == 0u) return FX_ARGUMENT;
    xmp_meta_crop_request request;
    if (nef_xmp_request(port, &request) != XMP_META_OK)
        return FX_CAPABILITY;
    size_t core_required = 0u;
    if (xmp_meta_measure(&request, raw_name, raw_name_len, &core_required) !=
            XMP_META_OK || core_required <= 1u)
        return FX_CAPABILITY;
    size_t prefix = sizeof(xpacket_begin) - 1u;
    size_t core = core_required - 1u;
    size_t suffix = sizeof(xpacket_end) - 1u;
    if (capacity < prefix + core + suffix) return FX_BOUNDS;
    for (size_t i = 0u; i < prefix; ++i) dst[i] = (uint8_t)xpacket_begin[i];
    xmp_meta_status status = xmp_meta_write(&request, raw_name, raw_name_len,
                                            (char *)dst + prefix, core_required);
    if (status != XMP_META_OK) return status == XMP_META_CAPACITY ? FX_BOUNDS
                                                                  : FX_CAPABILITY;
    for (size_t i = 0u; i < suffix; ++i)
        dst[prefix + core + i] = (uint8_t)xpacket_end[i];
    return FX_OK;
}

void fx_z63_photo_nef45_hook(uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20) : 0u;
    fx_z63_photo_nef45_original(a0, a1, a2);
    if (record)
        (void)fx_z63_nef_patch_crop45(fx_z63_port_state(),
                                      (uint8_t *)(uintptr_t)record);
}

void fx_z63_photo_nef0b_hook(uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20) : 0u;
    fx_z63_photo_nef0b_original(a0, a1, a2);
    if (record)
        (void)fx_z63_nef_patch_info0b(fx_z63_port_state(),
                                      (uint8_t *)(uintptr_t)record);
}

void fx_z63_photo_nefxmp_hook(uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20) : 0u;
    fx_z63_photo_nefxmp_original(a0, a1, a2);
    if (!record || !a0) return;
    uint32_t length = (uint32_t)load16((const uint8_t *)(uintptr_t)a0 + 4u) |
                      ((uint32_t)load16((const uint8_t *)(uintptr_t)a0 + 6u)
                       << 16);
    FxResult result = FX_STATE;
    FxZ63PortState *port = fx_z63_port_state();
    size_t needed = fx_z63_nef_xmp_measure(port, NULL, 0u, &result);
    if (result != FX_OK || needed == 0u || needed > length) return;
    uint8_t *buffer = (uint8_t *)(uintptr_t)record;
    if (fx_z63_nef_xmp_write(port, NULL, 0u, buffer, length) != FX_OK) return;
    for (size_t i = needed; i < length; ++i) buffer[i] = (uint8_t)' ';
}
