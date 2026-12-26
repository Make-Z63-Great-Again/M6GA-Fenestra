/* Internal declarations shared between imenu_strip.c and imenu_strip_tables.c.
 * Zero raw firmware hex addresses live here (addresses stay in imenu_strip_addrs.h). */
#ifndef FENESTRA_Z63_IMENU_STRIP_INTERNAL_H
#define FENESTRA_Z63_IMENU_STRIP_INTERNAL_H

#include "imenu_strip.h"

#define FXI_IM_HIDDEN __attribute__((visibility("hidden")))

/* Static table and pure slot/twin mapping helpers defined in imenu_strip_tables.c. */
FXI_IM_HIDDEN uint32_t fxi_im_slot_id(uint32_t index);
FXI_IM_HIDDEN uint32_t fxi_im_twin_id(uint32_t index);
FXI_IM_HIDDEN uint32_t fxi_im_og_slot(uint32_t kind, uint32_t rate);
FXI_IM_HIDDEN int fxi_im_og_from_slot(uint32_t slot, uint32_t *kind, uint32_t *rate);
FXI_IM_HIDDEN uint32_t fxi_im_twin_index(uint32_t kind, uint32_t rate);
FXI_IM_HIDDEN const char *fxi_im_label_for_file_type(uint32_t ft, uint32_t index);

#endif /* FENESTRA_Z63_IMENU_STRIP_INTERNAL_H */
