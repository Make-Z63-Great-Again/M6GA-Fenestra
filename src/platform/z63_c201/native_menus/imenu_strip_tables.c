/* PIE-safe static label tables and Open Gate slot/twin mapping helpers for
 * imenu_strip on Nikon Z6III C2.01.
 * All string tables are 2D char arrays: zero relocations in .data.rel.ro. */
#include "imenu_strip_internal.h"
#include "port_opengate.h"

/* 2D char arrays avoid absolute pointers in .data.rel.ro under -fpie. */
static const char k_im_labels_nraw[Z63_IMENU_OG_EXTRA_COUNT][32] = {
    "[FX 3:2] 6048x4032 30p", "[FX 3:2] 6048x4032 25p",
    "[FX 3:2] 6048x4032 24p", "[FX 3:2] 4032x2688 30p",
    "[FX 3:2] 4032x2688 25p", "[FX 3:2] 4032x2688 24p",
    "[FX 3:2] 6048x4032 50p", "[FX 3:2] 4032x2688 50p",
};
static const char k_im_labels_prores422[Z63_IMENU_OG_EXTRA_COUNT][32] = {
    "[FX 3:2] 5376x3584 30p", "[FX 3:2] 5376x3584 25p",
    "[FX 3:2] 5376x3584 24p", "[FX 3:2] 3840x2560 30p",
    "[FX 3:2] 3840x2560 25p", "[FX 3:2] 3840x2560 24p",
    "[FX 3:2] 5376x3584 50p", "[FX 3:2] 3840x2560 50p",
};
static const char k_im_labels_prores_raw[Z63_IMENU_OG_EXTRA_COUNT][32] = {
    "[FX 3:2] 6060x4040 30p", "[FX 3:2] 6060x4040 25p",
    "[FX 3:2] 6060x4040 24p", "[FX 3:2] 4040x2692 30p",
    "[FX 3:2] 4040x2692 25p", "[FX 3:2] 4040x2692 24p",
    "[FX 3:2] 6060x4040 50p", "[FX 3:2] 4040x2692 50p",
};
static const uint32_t k_im_slots[Z63_IMENU_OG_EXTRA_COUNT] = {
    286u, 287u, 288u, 289u, 290u, 291u, 246u, 247u,
};
static const uint32_t k_im_twin[Z63_IMENU_OG_EXTRA_COUNT] = {
    2u, 3u, 4u, 7u, 8u, 9u, 1u, 6u,
};

FXI_IM_HIDDEN uint32_t fxi_im_slot_id(uint32_t index) {
    return (index < Z63_IMENU_OG_EXTRA_COUNT) ? k_im_slots[index] : k_im_slots[0];
}

FXI_IM_HIDDEN uint32_t fxi_im_twin_id(uint32_t index) {
    return (index < Z63_IMENU_OG_EXTRA_COUNT) ? k_im_twin[index] : k_im_twin[0];
}

FXI_IM_HIDDEN uint32_t fxi_im_og_slot(uint32_t kind, uint32_t rate) {
    if (kind == FX_Z63_OG_KIND_6K && rate >= FX_Z63_OG_RATE_30 && rate <= FX_Z63_OG_RATE_24)
        return rate - FX_Z63_OG_RATE_30;
    if (kind == FX_Z63_OG_KIND_4K && rate >= FX_Z63_OG_RATE_30 && rate <= FX_Z63_OG_RATE_24)
        return 3u + rate - FX_Z63_OG_RATE_30;
    if (kind == FX_Z63_OG_KIND_6K && rate == FX_Z63_OG_RATE_50)
        return 6u;
    if (kind == FX_Z63_OG_KIND_4K && rate == FX_Z63_OG_RATE_50)
        return 7u;
    return UINT32_MAX;
}

FXI_IM_HIDDEN int fxi_im_og_from_slot(uint32_t slot, uint32_t *kind, uint32_t *rate) {
    if (!kind || !rate)
        return 0;
    if (slot < 3u) {
        *kind = FX_Z63_OG_KIND_6K;
        *rate = FX_Z63_OG_RATE_30 + slot;
        return 1;
    }
    if (slot < 6u) {
        *kind = FX_Z63_OG_KIND_4K;
        *rate = FX_Z63_OG_RATE_30 + (slot - 3u);
        return 1;
    }
    if (slot == 6u) {
        *kind = FX_Z63_OG_KIND_6K;
        *rate = FX_Z63_OG_RATE_50;
        return 1;
    }
    if (slot == 7u) {
        *kind = FX_Z63_OG_KIND_4K;
        *rate = FX_Z63_OG_RATE_50;
        return 1;
    }
    return 0;
}

FXI_IM_HIDDEN uint32_t fxi_im_twin_index(uint32_t kind, uint32_t rate) {
    return (kind == FX_Z63_OG_KIND_6K ? 0u : 5u) + (rate - FX_Z63_OG_RATE_59_94);
}

FXI_IM_HIDDEN const char *fxi_im_label_for_file_type(uint32_t ft, uint32_t index) {
    if (index >= Z63_IMENU_OG_EXTRA_COUNT)
        index = 0u;
    if (ft == FX_Z63_OG_FILE_PRORES_422)
        return k_im_labels_prores422[index];
    if (ft == FX_Z63_OG_FILE_PRORES_RAW)
        return k_im_labels_prores_raw[index];
    return k_im_labels_nraw[index];
}
