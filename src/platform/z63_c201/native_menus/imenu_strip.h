/* PIE-safe i-menu strip projection for Open Gate / N-RAW / ProRes / R3D NE
 * on Nikon Z6III C2.01. Zero dependency on legacy item51 structs. */
#ifndef FENESTRA_Z63_IMENU_STRIP_H
#define FENESTRA_Z63_IMENU_STRIP_H

#include "imenu_strip_addrs.h"
#include <stdint.h>

typedef struct FxZ63ImenuStripCallbacks {
    int (*is_master_on)(void);
    int (*is_record_busy)(void);
    uint32_t (*menu_file_type)(void);
    int (*opengate_available)(uint32_t file_type);
    int (*opengate_current)(uint32_t file_type, uint32_t *kind, uint32_t *rate);
    int (*opengate_select)(uint32_t file_type, uint32_t kind, uint32_t rate);
    void (*opengate_clear)(void);
    int (*opengate_50p_qualified)(void);
    int (*nraw_tier_available)(void);
    int (*r3d_ne_available)(void);
} FxZ63ImenuStripCallbacks;

/* Configure or clear (NULL) runtime callbacks. */
void fx_z63_imenu_set_callbacks(const FxZ63ImenuStripCallbacks *cbs);

/* Build strip copy from stock RAM tables and push label strings. */
void fx_z63_imenu_prepare(void);

/* Detach any owned strip/label pointers from stock RAM records (safe on stop/sleep). */
void fx_z63_imenu_detach(void);

/* Lifecycle aliases matching native_menus convention. */
int fx_z63_imenu_init(void);
void fx_z63_imenu_stop(void);

/* Refresh item count when 50p qualification changes. */
void fx_z63_imenu_refresh_count(void);

/* Route entry points matching targets/z63-c201-module-services.json symbols. */
uint64_t fx_z63_imenu_strip(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_labels(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_dial_cur(uint64_t a0, uint64_t file_type);
uint64_t fx_z63_imenu_prev(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_next(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_apply(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_match(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_bind0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_imenu_bind1(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);

#endif /* FENESTRA_Z63_IMENU_STRIP_H */
