#include "photo_nef_writer.h"
#include "photo_tools.h"
#include "item51.h"
#include "port.h"
#include "fenestra_memory.h"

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

static uint16_t load16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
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

/* The plugin publishes the NEF frame it decided on: RAW uncropped keeps the
 * full FX frame while the compressed image uses the selected crop. Any other
 * state leaves the stock record untouched. */
static int nef_full_frame_active(void) {
    const FxZ63PhotoToolsReport *r = fx_z63_photo_tools_report();
    return r && (r->flags & FX_Z63_PT_R_RAW_UNCROPPED) &&
        (r->image_area == FX_Z63_PHOTO_AREA_DX ||
         r->image_area == FX_Z63_PHOTO_AREA_169 ||
         r->image_area == FX_Z63_PHOTO_AREA_11);
}

/* Stage the patched record in a private copy, then commit with one memcpy.
 * A failed staging never touches the stock bytes. */
static void patch_record(uint8_t *record, uint32_t bytes, int info0b) {
    uint8_t staged[FX_Z63_NEF_INFO0B_BYTES];
    FxZ63PhotoCropRect full;
    if (!record || bytes > sizeof(staged)) return;
    full = (FxZ63PhotoCropRect){ 0u, 0u, FX_Z63_PHOTO_FULL_WIDTH,
                                 FX_Z63_PHOTO_FULL_HEIGHT };
    memcpy(staged, record, bytes);
    if ((info0b ? fx_z63_nef_write_info0b(staged, &full)
                : fx_z63_nef_write_crop45(staged, &full)) != FX_OK)
        return;
    memcpy(record, staged, bytes);
}

void fx_z63_photo_nef45_hook(uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20) : 0u;
    fx_z63_photo_nef45_original(a0, a1, a2);
    if (record && nef_full_frame_active())
        patch_record((uint8_t *)(uintptr_t)record, FX_Z63_NEF_CROP45_BYTES, 0);
}

void fx_z63_photo_nef0b_hook(uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20) : 0u;
    fx_z63_photo_nef0b_original(a0, a1, a2);
    if (record && nef_full_frame_active())
        patch_record((uint8_t *)(uintptr_t)record, FX_Z63_NEF_INFO0B_BYTES, 1);
}

/* XMP: the plugin pre-generated the packet and committed it through the
 * camera.photo.tools bridge. Only a complete packet that fits the stock
 * record is written, in one memcpy after the padded copy has been built. */
static int nef_xmp_admitted(void) {
    const FxZ63PortState *port = fx_z63_port_state();
    const FxZ63PhotoToolsReport *r = fx_z63_photo_tools_report();
    if (!port || !r) return 0;
    if (!fx_z63_photo_tools_menu_allowed(port) ||
        !fx_z63_photo_tools_menu_preimage_ok() ||
        !fx_z63_photo_tools_routeb_preimage_ok() ||
        fx_z63_photo_tools_release_mode() > 2u ||
        fx_z63_item51_record_busy())
        return 0;
    if (!(r->flags & FX_Z63_PT_R_RAW_UNCROPPED))
        return 0;
    return r->selected_custom == FX_Z63_PHOTO_TOOLS_AREA_239 ||
           r->selected_custom == FX_Z63_PHOTO_TOOLS_AREA_6524;
}

void fx_z63_photo_nefxmp_hook(uint64_t a0, uint64_t a1, uint64_t a2) {
    uint64_t record = a2 ? load64((const uint8_t *)(uintptr_t)a2 + 0x20) : 0u;
    const uint8_t *packet, *header = (const uint8_t *)(uintptr_t)a0;
    uint32_t packet_bytes = 0u, length;
    uint8_t *staged, *buffer;
    fx_z63_photo_nefxmp_original(a0, a1, a2);
    if (!record || !a0) return;
    if (!nef_xmp_admitted()) return;
    packet = fx_z63_photo_tools_xmp_packet(&packet_bytes, 0);
    if (!packet || packet_bytes == 0u) return;
    length = (uint32_t)load16(header + 4u) | ((uint32_t)load16(header + 6u) << 16);
    if (packet_bytes > length) return;
    /* Build packet + space padding in one private copy, then commit once. */
    staged = fx_z63_photo_routeb_alloc(length, 0u);
    if (!staged) return;
    buffer = (uint8_t *)(uintptr_t)record;
    memcpy(staged, packet, packet_bytes);
    memset(staged + packet_bytes, (uint8_t)' ', length - packet_bytes);
    memcpy(buffer, staged, length);
    fx_z63_photo_routeb_release(staged);
}
