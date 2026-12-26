/* C2.01 developed still image. Type 1 has two full-height planes. */
#ifndef FX_Z63_PHOTO_DESCRIPTOR_H
#define FX_Z63_PHOTO_DESCRIPTOR_H
#include "firmware.h"
#include "ms_addrs.h"

typedef struct {
    uint32_t type, format;
    uint16_t y_stride, c_stride, w, h;
    uint16_t in_w, in_h, in_x, in_y;
    uint64_t y, c;
} FxPhotoDescriptor;
_Static_assert(sizeof(FxPhotoDescriptor) == 0x28u, "picture descriptor");

static inline int picture_memory(uint64_t at, uint64_t bytes)
{
    if (!at || !bytes || at > UINT64_MAX - bytes) return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!((at >= Z63_PHOTO_WIN0_BEGIN && at + bytes <= Z63_PHOTO_WIN0_END) ||
          (at >= Z63_PHOTO_WIN1_BEGIN && at + bytes <= Z63_PHOTO_WIN1_END))) return 0;
#endif
    return fw_view(at, 1u) && fw_view(at + bytes - 1u, 1u);
}
#endif
