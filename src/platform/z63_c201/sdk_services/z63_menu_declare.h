#ifndef FENESTRA_Z63_SDK_MENU_DECLARE_H
#define FENESTRA_Z63_SDK_MENU_DECLARE_H

#include "../port.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_platform.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

/*
 * z63.menu v2: plugin self-declared menu rows. The Port owns every row:
 * the descriptor is copied by value out of the EL0 exchange, validated,
 * and stored in Port memory (port->menu2). Plugins never pass or receive
 * addresses. Text is resolved from the slot's own Port-owned copy, keyed by
 * slot index, so a recycled slot can never show another row's text.
 */

/* Text IDs handed to the native menu for one v2 row. */
typedef struct {
    uint32_t title, help, option[FX_Z63_MENU2_OPTIONS];
} FxZ63Menu2Text;

/* Returns nonzero when `place` is one of the fixed places this Port accepts. */
int z63_menu2_place_supported(uint32_t place);
uint32_t z63_menu2_place_mask(void);

/* Validate a descriptor. Returns FX_OK or the error the SDK reports. */
FxResult z63_menu2_validate(const FxZ63Menu2Row *row);

/* Registry. `owner`/`token` come from the binding lease and drive
 * auto-unregister when the plugin detaches or panics. `handle` is 1..Z63_MENU2_ROWS. */
FxResult z63_menu2_register(FxZ63PortState *port, const FxZ63Menu2Row *row,
                            FxPlatformOwner *owner, uint64_t token, uint32_t *handle);
FxResult z63_menu2_update(FxZ63PortState *port, uint32_t handle,
                          const FxZ63Menu2Update *change);
FxResult z63_menu2_unregister(FxZ63PortState *port, uint32_t handle);
FxResult z63_menu2_next_event(FxZ63PortState *port, uint32_t handle,
                              FxZ63Menu2Event *out);
void z63_menu2_release_owner(FxZ63PortState *port, const FxPlatformOwner *owner);

FxZ63Menu2Slot *z63_menu2_slot(FxZ63PortState *port, uint32_t handle);

/* Native select handler context: a Port-owned pointer to the slot. */
uint32_t z63_menu2_select(void *context);
uint32_t z63_menu2_update_seq(const FxZ63Menu2Slot *slot);
int z63_menu2_is_dynamic_choice(const FxZ63Menu2Slot *slot);

/* Projection helpers used by menu.c. */
void z63_menu2_sync(FxZ63PortState *port);
/* Rows for one category, sorted by order then registration; returns count. */
uint32_t z63_menu2_category(FxZ63PortState *port, uint32_t category,
                            FxZ63Menu2Slot **out, uint32_t cap);
/* Native Setup rows, sorted by order; returns count. */
uint32_t z63_menu2_native(FxZ63PortState *port, FxZ63Menu2Slot **out, uint32_t cap);
/* First visible slot claiming a fixed native menu place, or 0. */
FxZ63Menu2Slot *z63_menu2_place_slot(FxZ63PortState *port, uint32_t place);
uint32_t z63_menu2_place_owner(FxZ63PortState *port, uint32_t place);
/* Every visible slot a plugin declared for one fixed native menu place,
 * sorted by order then registration; returns count. This is the generic
 * "plugin declares the target page" projection: a native page lists the
 * rows it adds from this list instead of one Port enum per feature. */
uint32_t z63_menu2_place_rows(FxZ63PortState *port, uint32_t place,
                              FxZ63Menu2Slot **out, uint32_t cap);
/* Queue one event carrying an explicit value (the pressed option index)
 * instead of the rotating CHOICE press. Returns 1 when queued. */
uint32_t z63_menu2_select_value(void *context, uint32_t value);
/* Generic synchronous hooks for native-page slots whose owning service must
 * run immediately on the UI thread (e.g. before a stock submenu opens). Keyed
 * purely by (place, control); zero feature names live in the menu layer. */
typedef struct {
    int (*available)(const FxZ63PortState *port);
    FxResult (*apply)(FxZ63PortState *port, uint32_t value);
    void (*revert)(FxZ63PortState *port);
    uint32_t (*current)(const FxZ63PortState *port, uint32_t fallback);
} FxZ63Menu2PlaceHook;
void z63_menu2_bind_place_hook(uint32_t place, uint32_t control,
                               const FxZ63Menu2PlaceHook *hook);
int z63_menu2_place_available(const FxZ63PortState *port, uint32_t place,
                              uint32_t control);
FxResult z63_menu2_place_apply(FxZ63PortState *port, uint32_t place,
                               uint32_t control, uint32_t value);
void z63_menu2_place_revert(FxZ63PortState *port, uint32_t place,
                            uint32_t control);
uint32_t z63_menu2_place_current(const FxZ63PortState *port, uint32_t place,
                                 uint32_t control, uint32_t fallback);
/* Rows a plugin declared for its own page, sorted by order. */
uint32_t z63_menu2_own_page(FxZ63PortState *port, uint32_t owner, FxZ63Menu2Slot **out, uint32_t cap);
/* True when an ext row is a v2 self-declared row. */
int z63_menu2_is_declared(const FxZ63NativeExtRow *row);
/* The v2 slot behind a v2 ext row, or 0. */
FxZ63Menu2Slot *z63_menu2_declared(FxZ63PortState *port, const FxZ63NativeExtRow *row);
/* Text resolver for IDs in the v2 bank; returns 0 when `id` is not ours. */
int z63_menu2_text(int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes);
/* First/one-past-last text ID of the v2 bank. */
uint32_t z63_menu2_text_base(void);
uint32_t z63_menu2_text_end(void);
void z63_menu2_text_ids(const FxZ63Menu2Slot *slot, FxZ63Menu2Text *out);
void z63_menu2_reg_stats(uint32_t *ok, uint32_t *fail, uint32_t *last_rc,
                         uint32_t *last_fail_rc, uint32_t *in_use);
const char *z63_menu2_validate_reason(const FxZ63Menu2Row *row);
typedef struct {
    char id[FX_Z63_MENU2_ID_BYTES];
    char reason[12];
    uint32_t place;
    int32_t rc;
} FxZ63Menu2Rej;
uint32_t z63_menu2_rej_copy(FxZ63Menu2Rej *out, uint32_t cap);

/* Gate by string id: resolve `id` to the numeric code a v2 row answers to. */
int z63_menu2_gate_lookup(FxZ63PortState *port, const char *id, uint32_t *id_code);
/* Generic dynamic list backing for FX_Z63_MENU2_CONTROL_LIST rows. */
FxResult z63_menu2_list_set(FxZ63PortState *port, uint32_t handle,
                            const FxZ63Menu2ListChunk *chunk);
FxResult z63_menu2_list_clear(FxZ63PortState *port, uint32_t handle);
int z63_menu2_list_info(FxZ63PortState *port, FxZ63Menu2Slot *slot,
                        uint32_t *total, uint32_t *selected);
void z63_menu2_list_activate(FxZ63PortState *port, FxZ63Menu2Slot *slot,
                             uint32_t page, uint32_t page_count);
uint32_t z63_menu2_list_select(FxZ63PortState *port, FxZ63Menu2Slot *slot,
                               uint32_t index);
uint32_t z63_menu2_list_text_base(void);
uint32_t z63_menu2_list_prev_text_id(void);
uint32_t z63_menu2_list_next_text_id(void);
#define Z63_MENU2_GATE_BASE (Z63_FEATURE_CATALOG_COUNT + 1u)
#define Z63_MENU2_GATE_MAX 97u

/* Generic offline menu cache (populated from verified FXMC01 in BOOTPKG.BIN).
 * Unloaded plugins show a CONTROL_TOGGLE row backed by z63.gate; when the
 * plugin loads and calls z63_menu2_register with the same row id, the live
 * slot evicts the cached placeholder so two rows never appear. Zero feature
 * names, text or places live in the Port. */
int z63_menu2_is_cached(const FxZ63Menu2Slot *slot);
/* The next plugin whose cached row was switched on and that is not loaded yet.
 * 0 when there is none. */
int z63_menu2_next_load(FxZ63PortState *port, char id[FX_BPKG_MENU_MOD_BYTES]);
/* How that ended. The row says so when the plugin has to wait for a restart. */
void z63_menu2_load_result(FxZ63PortState *port, const char *id, int loaded);
FxResult z63_menu2_load_cache(FxZ63PortState *port, const uint8_t *raw, uint32_t bytes,
                              const char (*present_ids)[FX_BPKG_MENU_MOD_BYTES],
                              uint32_t present_count);
void z63_menu2_cache_clear(FxZ63PortState *port);
void z63_menu2_prune_missing(FxZ63PortState *port,
                             const char (*present_ids)[FX_BPKG_MENU_MOD_BYTES],
                             uint32_t present_count);
void z63_menu2_refresh_cached(FxZ63PortState *port);

/* Generic stock-page override registry. Port hook modules that own a cloned
 * stock page (outside Setup/Category/Option) register by page id so menu.c
 * never references any feature module by name. Passing fn == 0 unregisters. */
typedef FxNativePage *(*FxZ63PageOverrideFn)(FxZ63PortState *port, uint32_t page_id);
int fx_z63_menu_register_page_override(uint32_t page_id, FxZ63PageOverrideFn fn);

#endif
