/* Fn3 = Fn1 + Fn2 pressed together, assignable in the f2/g2/f3 CSM pages.
 * Switched by A:\FENESTRA\FN3.CFG; every firmware word is gated on its stock
 * preimage and nothing is written when any gate fails. */
#ifndef FENESTRA_Z63_FN3_H
#define FENESTRA_Z63_FN3_H

#include "port.h"
#include "save_diag.h"

enum {
    FX_Z63_FN3_OFF = 0,
    FX_Z63_FN3_ON,
    FX_Z63_FN3_ERR_PREIMAGE = -1,
    FX_Z63_FN3_ERR_CAVE = -2,
    FX_Z63_FN3_ERR_WRITE = -3,
    FX_Z63_FN3_ERR_PAGE = -4,
};

void fx_z63_fn3_boot(FxZ63PortState *port);
void fx_z63_fn3_restore(FxZ63PortState *port);
void fx_z63_fn3_setting_observe(uint32_t key, uint32_t value);
const FxZ63SaveDiag *fx_z63_fn3_save_diag(void);

/* Host fixture seam: a sparse word map keyed by firmware address. */
#if defined(FX_Z63_FN3_HOST)
#include <stdint.h>
extern int fx_test_fn3_cfg;
uint32_t fx_test_fn3_cfg_read(uint8_t *out, uint32_t capacity);
int fx_test_fn3_cfg_write(const uint8_t *data, uint32_t bytes);
FxZ63PortState *fx_test_fn3_port_state(void);
uint32_t fx_test_fn3_photo_setting_set(uint32_t key, uint32_t value);
const uint8_t *fx_test_fn3_report(void);
uint32_t fx_test_fn3_report_size(void);
uint32_t fx_test_fn3_rd32(uint64_t va);
int fx_test_fn3_wr32(uint64_t va, uint32_t word);
int fx_test_fn3_writable(uint64_t va, uint32_t bytes);
int fx_test_fn3_code_write(uint64_t va, const void *bytes, uint32_t size);
#endif

#endif
