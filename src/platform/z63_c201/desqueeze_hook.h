#ifndef FENESTRA_Z63_DESQUEEZE_HOOK_H
#define FENESTRA_Z63_DESQUEEZE_HOOK_H

#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

typedef struct {
    uint16_t x0, y0, x1, y1;
} FxZ63DesqRect;

/* Runtime for the two mandatory Port hooks. Policy values (the shown rows
 * selected by the plugin) arrive through camera.video.desqueeze. */
typedef struct {
    _Atomic uint32_t barrier_generation;
    _Atomic uint32_t mask_generation;
    _Atomic uint32_t mask_barrier;
    _Atomic uint32_t window_generation;
    _Atomic uint32_t policy_rows;
} FxZ63DesqHook;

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
void fx_z63_desq_hook_reset(struct FxZ63PortState *port);
/* Packed rows from the plugin; 0 shows the stock rows. */
int fx_z63_desq_rows_valid(uint32_t rows);
void fx_z63_desq_set_rows(uint32_t rows);

int16_t fx_z63_desq_stock_inset(uint32_t output);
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
