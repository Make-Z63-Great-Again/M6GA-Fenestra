/* Generic thread-safe native stock-page override registry for Z6III C2.01.
 * Allows PIE-linked module services (e.g. af_overlay, opengate) to override
 * group-2 native pages without modifying shared menu tables. */
#ifndef FENESTRA_Z63_NATIVE_PAGE_OVERRIDE_H
#define FENESTRA_Z63_NATIVE_PAGE_OVERRIDE_H

#include <stdint.h>
#include "fenestra_native_menu.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FX_Z63_PAGE_OVERRIDE_SLOTS 24u

typedef FxNativePage *(*FxZ63PageOverrideFn)(void *owner, uint32_t page_id);

int fx_z63_menu_register_page_override(uint32_t page_id, FxZ63PageOverrideFn fn);
FxNativePage *fx_z63_menu_lookup_page_override(void *owner, uint32_t group, uint32_t page_id);
void fx_z63_menu_clear_page_overrides(void);
FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);

#ifdef __cplusplus
}
#endif

#endif
