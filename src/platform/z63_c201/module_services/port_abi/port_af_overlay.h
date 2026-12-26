/* "camera.af.subject_overlay" version 1 wire ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/af_overlay/include/fenestra_z63_sdk.h
 * byte-for-byte. All messages are little-endian without pointers. */
#ifndef PORT_AF_OVERLAY_H
#define PORT_AF_OVERLAY_H

#include "fenestra_platform.h"
#include "fenestra_native_menu.h"
#include <stdint.h>

#define FX_Z63_AF_OVERLAY_BINDING "camera.af.subject_overlay"
#define FX_Z63_AF_OVERLAY_VERSION 1u
#define FX_Z63_TEXT_WORDS         340u

enum {
    FX_Z63_AF_OP_STATUS = 0u,
    FX_Z63_AF_OP_CONFIGURE = 1u,
    FX_Z63_AF_OP_NEXT_EVENT = 2u,
    FX_Z63_AF_OP_SELECT = 3u,
    FX_Z63_AF_OP_ROLLBACK = 4u,
    FX_Z63_AF_OP_TEXT = 5u,
    FX_Z63_AF_OP_OBSERVE = 6u
};

enum {
    FX_Z63_AF_EVENT_NONE = 0u,
    FX_Z63_AF_EVENT_SELECT = 1u,
    FX_Z63_AF_EVENT_RESET = 2u
};

enum {
    FX_Z63_AF_TEXT_ROW_OFF = 0u,
    FX_Z63_AF_TEXT_ROW_ON = 1u,
    FX_Z63_AF_TEXT_TITLE = 2u,
    FX_Z63_AF_TEXT_CHOICE_BASE = 3u,
    FX_Z63_AF_TEXT_BACK = 7u,
    FX_Z63_AF_TEXT_LABEL = 8u,
    FX_Z63_AF_TEXT_HELP = 9u,
    FX_Z63_AF_TEXT_COUNT = 10u
};

typedef struct {
    uint32_t first_slot, slot_count, language, units, reserved;
    uint16_t text[FX_Z63_TEXT_WORDS];
} FxZ63FeatureTextBatch;

typedef struct {
    uint32_t kind, value;
} FxZ63FeatureEvent;

typedef struct {
    uint32_t setting_af_area_key, setting_subject_key;
    uint32_t stock_page_id, option_page_id;
    uint32_t row_text_base, menu_row_id;
} FxZ63AfConfig;

typedef struct {
    uint32_t configured, allowed, selected, focus_mode;
    uint32_t af_area, subject, observation_generation, reserved;
} FxZ63AfStatus;

/* Optional, no request body. Only returned for idle single-shot photo with
 * the stock thermal monitor running and no warning. Cursors are not degrees. */
typedef struct {
    uint32_t observation_generation;
    uint8_t cursor[4];
} FxZ63AfObservation;
_Static_assert(sizeof(FxZ63AfObservation) == 8u, "Z63 AF observation ABI");

typedef struct {
    uint32_t on, reserved;
} FxZ63AfRequest;

_Static_assert(sizeof(FxZ63FeatureTextBatch) <= FX_SERVICE_BYTES, "Z63 text batch ABI");
_Static_assert(sizeof(FxZ63FeatureEvent) == 8u, "Z63 feature event ABI");
_Static_assert(sizeof(FxZ63AfConfig) == 24u, "Z63 AF config ABI");
_Static_assert(sizeof(FxZ63AfStatus) == 32u, "Z63 AF status ABI");
_Static_assert(sizeof(FxZ63AfRequest) == 8u, "Z63 AF request ABI");

typedef struct {
    uint32_t (*gate_context)(uint32_t, void *);
} FxZ63AfHookTable;

extern const FxZ63AfHookTable fx_z63_af_overlay_hooks;

void fx_z63_af_overlay_set_enabled(int enabled);
int fx_z63_af_overlay_allowed(void);
uint32_t fx_z63_af_overlay_selected(void);
int fx_z63_af_overlay_request(uint32_t on);
void fx_z63_af_overlay_reset(void);
const uint16_t *fx_z63_af_overlay_text(uint32_t slot, uint32_t lang, uint32_t *bytes);
uint32_t fx_z63_af_overlay_gate_context(uint32_t mode, void *out);
FxNativePage *fx_z63_af_overlay_menu_project(void *owner, uint32_t page_id);
int fx_z63_af_overlay_menu_text_project(int32_t language, int32_t id,
                                        const uint16_t **text, uint32_t *bytes);

#endif
