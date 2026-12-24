/* Which rows are scaled, and to what. No addresses. */
#ifndef H265_QUALITY_RULE_H
#define H265_QUALITY_RULE_H
#include <stdint.h>
#include "../h265_quality_record.h"

/* One row of the rate table, as copied for the caller. */
typedef struct {
    uint32_t valid;
    uint32_t width_bits;         /* width << 16 | bits per sample */
    uint32_t height;
    uint32_t fps_num, fps_den;
    uint32_t unknown14, unknown18;
    uint32_t bps;
    uint32_t unknown20;
} RwhqRow;
_Static_assert(sizeof(RwhqRow) == 36u, "rate table row");

/* RWHQ_FORMAT_BIT of a row the user can select on the Z6III, 0 for any other. */
uint32_t rwhq_row_format(const RwhqRow *row);

/* RWHQ_ROW_*. `target` is always set: the stock rate unless the result is SCALED. */
uint32_t rwhq_row_target(const RwhqRow *row, uint32_t percent, uint32_t formats, uint32_t *target);

/* 1 if lowering `stock` to `target` leaves the high side, which includes `limit`. */
int rwhq_rate_crosses(uint32_t stock, uint32_t target, uint32_t limit);
#endif
