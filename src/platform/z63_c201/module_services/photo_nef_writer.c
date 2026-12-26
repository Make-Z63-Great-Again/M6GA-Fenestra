/* NEF MakerNote 0x0045, NEFInfo 0x000B, and XMP writer hooks for
 * camera.photo.tools v2 on Z6III C2.01 (PIE-safe).
 * Ported from origin/dev-all-features-20261224 photo_nef_writer.c. */
#include "port_photo_tools.h"
#include "fenestra_memory.h"

#define NEF_CRC16_POLY UINT16_C(0x1021)
#define NEF_CRC16_SEED UINT16_C(0xffff)

extern void fx_z63_photo_nef45_original(uint64_t, uint64_t, uint64_t);
extern void fx_z63_photo_nef0b_original(uint64_t, uint64_t, uint64_t);
extern void fx_z63_photo_nefxmp_original(uint64_t, uint64_t, uint64_t);

static uint64_t load64(const uint8_t *p)
{
    uint64_t value = 0u;
    for (unsigned i = 0u; i < 8u; ++i)
        value |= (uint64_t)p[i] << (8u * i);
    return value;
}

static void put16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & UINT16_C(0xff));
    out[1] = (uint8_t)(value >> 8);
}

static uint16_t load16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}

uint16_t fx_z63_nef_crc16(const uint8_t *bytes, size_t length)
{
    if (!bytes && length)
        return 0u;
    uint16_t crc = NEF_CRC16_SEED;
    for (size_t i = 0u; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)bytes[i] << 8);
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            crc = (uint16_t)((crc & UINT16_C(0x8000))
                             ? (uint16_t)((uint16_t)(crc << 1) ^ NEF_CRC16_POLY)
                             : (uint16_t)(crc << 1));
        }
    }
    return crc;
}

FxResult fx_z63_nef_write_crop45(uint8_t *record, const FxZ63PhotoCropRect *rect)
{
    if (!record || !rect)
        return FX_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u)
        return FX_BOUNDS;
    put16(record + 0u, rect->x0);
    put16(record + 2u, rect->y0);
    put16(record + 4u, rect->width);
    put16(record + 6u, rect->height);
    return FX_OK;
}

FxResult fx_z63_nef_write_info0b(uint8_t *record, const FxZ63PhotoCropRect *rect)
{
    if (!record || !rect)
        return FX_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u)
        return FX_BOUNDS;
    put16(record + 4u, rect->x0);
    put16(record + 6u, rect->y0);
    put16(record + 8u, rect->width);
    put16(record + 10u, rect->height);
    put16(record + FX_Z63_NEF_INFO0B_CRC_AT,
          fx_z63_nef_crc16(record, FX_Z63_NEF_INFO0B_CRC_SPAN));
    return FX_OK;
}

static int nef_full_frame_active(void)
{
    const FxZ63PhotoToolsReport *r = fx_z63_photo_tools_report();
    return r && (r->flags & FX_Z63_PT_R_RAW_UNCROPPED) &&
           (r->image_area == FX_Z63_PHOTO_TOOLS_AREA_DX ||
            r->image_area == FX_Z63_PHOTO_TOOLS_AREA_16_9 ||
            r->image_area == FX_Z63_PHOTO_TOOLS_AREA_1_1);
}

static void patch_record(uint8_t *record, uint32_t bytes, int info0b)
{
    uint8_t staged[FX_Z63_NEF_INFO0B_BYTES];
    if (!record || bytes > sizeof(staged))
        return;
    const FxZ63PhotoCropRect full = {
        0u, 0u, (uint16_t)FX_Z63_PHOTO_ROI_FX_L_W, (uint16_t)FX_Z63_PHOTO_ROI_FX_L_H
    };
    memcpy(staged, record, bytes);
    const FxResult rc = info0b ? fx_z63_nef_write_info0b(staged, &full)
                               : fx_z63_nef_write_crop45(staged, &full);
    if (rc != FX_OK)
        return;
    memcpy(record, staged, bytes);
}

void fx_z63_photo_nef45_hook(uint64_t a0, uint64_t a1, uint64_t a2)
{
    const uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20u) : 0u;
    fx_z63_photo_nef45_original(a0, a1, a2);
    if (record && nef_full_frame_active())
        patch_record((uint8_t *)(uintptr_t)record, FX_Z63_NEF_CROP45_BYTES, 0);
}

void fx_z63_photo_nef0b_hook(uint64_t a0, uint64_t a1, uint64_t a2)
{
    const uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20u) : 0u;
    fx_z63_photo_nef0b_original(a0, a1, a2);
    if (record && nef_full_frame_active())
        patch_record((uint8_t *)(uintptr_t)record, FX_Z63_NEF_INFO0B_BYTES, 1);
}

static int nef_xmp_admitted(void)
{
    const FxZ63PhotoToolsReport *r = fx_z63_photo_tools_report();
    if (!r)
        return 0;
    if (!fx_z63_photo_tools_admitted() ||
        !fx_z63_photo_tools_menu_preimage_ok() ||
        !fx_z63_photo_tools_routeb_preimage_ok() ||
        fx_z63_photo_tools_release_mode() > 2u ||
        fx_z63_photo_tools_record_busy())
        return 0;
    if (!(r->flags & FX_Z63_PT_R_RAW_UNCROPPED))
        return 0;
    return r->selected_custom == FX_Z63_PHOTO_TOOLS_AREA_239 ||
           r->selected_custom == FX_Z63_PHOTO_TOOLS_AREA_6524;
}

void fx_z63_photo_nefxmp_hook(uint64_t a0, uint64_t a1, uint64_t a2)
{
    const uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20u) : 0u;
    const uint8_t *header = (const uint8_t *)(uintptr_t)a0;
    uint32_t packet_bytes = 0u;
    fx_z63_photo_nefxmp_original(a0, a1, a2);
    if (!record || !a0)
        return;
    if (!nef_xmp_admitted())
        return;
    const uint8_t *packet = fx_z63_photo_tools_xmp_packet(&packet_bytes, 0);
    if (!packet || packet_bytes == 0u)
        return;
    const uint32_t length = (uint32_t)load16(header + 4u) | ((uint32_t)load16(header + 6u) << 16);
    if (packet_bytes > length)
        return;
    uint8_t *staged = (uint8_t *)fx_z63_photo_tools_alloc(length, 0u);
    if (!staged)
        return;
    memcpy(staged, packet, packet_bytes);
    memset(staged + packet_bytes, (uint8_t)' ', length - packet_bytes);
    memcpy((uint8_t *)(uintptr_t)record, staged, length);
    fx_z63_photo_tools_release(staged);
}
