#ifndef FENESTRA_Z63_AI_MODELS_H
#define FENESTRA_Z63_AI_MODELS_H

#include <stdint.h>
#include <stdatomic.h>
#include "ipu_models.h"

struct FxZ63PortState;

/* Native AF subject-detection row order on the C2.01 pages. */
enum {
    FX_Z63_AI_AUTO = 0,
    FX_Z63_AI_PEOPLE,
    FX_Z63_AI_ANIMAL,
    FX_Z63_AI_BIRD,
    FX_Z63_AI_VEHICLE,
    FX_Z63_AI_AIRPLANE,
    FX_Z63_AI_OFF,
    FX_Z63_AI_SUBJECT_COUNT
};

typedef struct FxZ63AiModels {
    _Atomic uint32_t subject;
    _Atomic uint32_t variants[Z63_IPU_SLOT_COUNT];
    _Atomic uint32_t active_mask;
    _Atomic uint32_t last_result;
    uint32_t last_detail;
} FxZ63AiModels;

void fx_z63_ai_init(FxZ63AiModels *state);
void fx_z63_ai_reset(struct FxZ63PortState *port);

int fx_z63_ai_allowed(const struct FxZ63PortState *port);
uint32_t fx_z63_ai_subject(const struct FxZ63PortState *port);
int fx_z63_ai_subject_slot(uint32_t subject);
uint32_t fx_z63_ai_variant(const struct FxZ63PortState *port, uint32_t slot);

int fx_z63_ai_select_subject(struct FxZ63PortState *port, uint32_t subject);
int fx_z63_ai_select_variant(struct FxZ63PortState *port, uint32_t slot,
                             uint32_t variant);
int fx_z63_ai_restore_all(struct FxZ63PortState *port);

#endif
