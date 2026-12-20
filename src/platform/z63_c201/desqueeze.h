#ifndef FENESTRA_Z63_DESQUEEZE_H
#define FENESTRA_Z63_DESQUEEZE_H

#include <stdint.h>

typedef struct {
    uint16_t x0, y0, x1, y1;
} FxZ63DesqRect;

int fx_z63_desq_fit_height(uint16_t *y0, uint16_t *y1, uint32_t ratio);
uint16_t fx_z63_desq_map_y(uint16_t y, uint16_t shown_y0, uint16_t shown_y1,
                           uint16_t native_y0, uint16_t native_y1);
uint16_t fx_z63_desq_scale_height(uint16_t height, uint16_t shown_height,
                                  uint16_t native_height);

void *fx_z63_desq_window(uint64_t, uint64_t, uint64_t, uint64_t,
                         uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_af(uint64_t, uint64_t, uint64_t, uint64_t,
                     uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_touch(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                      uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_pb_fit(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
uint32_t fx_z63_desq_mask_bits(uint32_t current);
uint64_t fx_z63_desq_stop_event(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_stock_window(uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_stock_af(uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_stock_touch(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_stock_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_stock_pb_fit(uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_stock_memcmp(void *, const void *, uint64_t);
uint64_t fx_z63_desq_stock_mode(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
extern int fx_z63_record_h265_active(void);

#endif
