#include "photo_nef_writer.h"
#include "photo_raw.h"
#include "photo_tools.h"
#include "port.h"

#define NEF_CRC16_POLY UINT16_C(0x1021)
#define NEF_CRC16_SEED UINT16_C(0xffff)

extern void fx_z63_photo_nef45_original(uint64_t, uint64_t, uint64_t);
extern void fx_z63_photo_nef0b_original(uint64_t, uint64_t, uint64_t);
extern void fx_z63_photo_nefxmp_original(uint64_t, uint64_t, uint64_t);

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
    fx_z63_photo_nefxmp_original(a0, a1, a2);
}
