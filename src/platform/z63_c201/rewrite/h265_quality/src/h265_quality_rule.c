#include "h265_quality_rule.h"

typedef struct { uint16_t width, height, fastest; } Size;

/* Indexed by RWHQ_SIZE_*. `fastest` = highest frame rate offered at that size. */
static const Size sizes[RWHQ_SIZES] = {
    [RWHQ_SIZE_5376] = { 5376u, 3024u, 60u },
    [RWHQ_SIZE_3840] = { 3840u, 2160u, 120u },
    [RWHQ_SIZE_1920] = { 1920u, 1080u, 240u },
};
static const uint8_t frame_rates[] = { 240u, 200u, 120u, 100u, 60u, 50u, 30u, 25u, 24u };

/* 30000/1001 and 30/1 are both "30", so the notation in the table does not matter. */
static uint32_t whole_frame_rate(const RwhqRow *row) {
    if (!row->fps_den) return 0u;
    return (uint32_t)(((uint64_t)row->fps_num + row->fps_den / 2u) / row->fps_den);
}

static int rate_offered(uint32_t rate, uint32_t fastest) {
    for (uint32_t i = 0u; i < sizeof(frame_rates); ++i)
        if (frame_rates[i] == rate) return rate <= fastest;
    return 0;
}

uint32_t rwhq_row_format(const RwhqRow *row) {
    const uint32_t width = row->width_bits >> 16, bits = row->width_bits & 0xFFFFu;
    if (row->valid != 1u || (bits != 8u && bits != 10u)) return 0u;
    for (uint32_t i = 0u; i < RWHQ_SIZES; ++i)
        if (sizes[i].width == width && sizes[i].height == row->height)
            return rate_offered(whole_frame_rate(row), sizes[i].fastest) ? RWHQ_FORMAT_BIT(i, bits == 10u) : 0u;
    return 0u;
}

uint32_t rwhq_row_target(const RwhqRow *row, uint32_t percent, uint32_t formats, uint32_t *target) {
    const uint32_t format = rwhq_row_format(row);
    *target = row->bps;
    if (!format) return RWHQ_ROW_UNKNOWN_FORMAT;
    if (!(format & formats)) return RWHQ_ROW_NOT_SELECTED;
    if (percent >= RWHQ_PERCENT_STOCK) return RWHQ_ROW_FULL_RATE;
    const uint32_t scaled = (uint32_t)((uint64_t)row->bps * percent / 100u);
    if (!scaled) return RWHQ_ROW_TOO_LOW;
    *target = scaled;
    return RWHQ_ROW_SCALED;
}

int rwhq_rate_crosses(uint32_t stock, uint32_t target, uint32_t limit) {
    return stock >= limit && target < limit;
}
