/* The fixed part of a MOV video sample description (extensions follow it), as in Apple's "QuickTime
 * File Format": sample description atom, then video sample description. All
 * multi-byte fields are big endian, hence byte arrays: no padding, and every
 * offset below comes from the field list. */
#ifndef RWPR_DESCRIPTION_H
#define RWPR_DESCRIPTION_H
#include "../record.h"

typedef struct {
    uint8_t size[4], data_format[4], reserved[6], data_reference_index[2];
    uint8_t version[2], revision[2];
    uint8_t vendor[4], temporal_quality[4], spatial_quality[4];
    uint8_t width[2], height[2];
    uint8_t horizontal_resolution[4], vertical_resolution[4];
    uint8_t data_size[4];
    uint8_t frame_count[2];
    uint8_t compressor_name[RWPR_NAME_FIELD];
    uint8_t depth[2], color_table_id[2];
} RwprVideoDescription;
_Static_assert(sizeof(RwprVideoDescription) == 86u, "description without extensions");

typedef enum { RWPR_RELABEL_DONE, RWPR_RELABEL_UNEXPECTED } RwprRelabel;

uint32_t rwpr_playback_fourcc(const uint8_t *format);

/* Turns the stock HQ description at `d` into the one of another grade. Changes
 * the data format and the compressor name only; changes nothing at all if the
 * bytes are not a stock HQ description. */
RwprRelabel rwpr_relabel(RwprVideoDescription *d, const uint8_t format[4], const uint8_t compressor[RWPR_NAME_FIELD]);
#endif
