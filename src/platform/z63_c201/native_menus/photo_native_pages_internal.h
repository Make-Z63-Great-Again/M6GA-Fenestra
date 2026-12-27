/* Internal declarations shared between photo_native_pages.c and
 * photo_native_pages_layout.c.
 * Zero raw firmware hex addresses live here (addresses stay in photo_native_pages_addrs.h). */
#ifndef FENESTRA_Z63_PHOTO_NATIVE_PAGES_INTERNAL_H
#define FENESTRA_Z63_PHOTO_NATIVE_PAGES_INTERNAL_H

#include "photo_native_pages.h"

#define FXI_PNP_HIDDEN __attribute__((visibility("hidden")))

/* Action callbacks referenced by layout builders (defined in photo_native_pages.c). */
FXI_PNP_HIDDEN uint32_t fxi_pnp_toggle_raw(void *context);
FXI_PNP_HIDDEN uint32_t fxi_pnp_select_239(void *context);
FXI_PNP_HIDDEN uint32_t fxi_pnp_select_6524(void *context);
FXI_PNP_HIDDEN uint32_t fxi_pnp_sdr_alt_right(void *context);

#endif /* FENESTRA_Z63_PHOTO_NATIVE_PAGES_INTERNAL_H */
