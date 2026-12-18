#ifndef FENESTRA_Z63_SOUND_LAYOUT_H
#define FENESTRA_Z63_SOUND_LAYOUT_H

#include "fenestra_native_menu.h"

#define FX_Z63_SOUND_PAGE 0x2efu
#define FX_Z63_SOUND_STOCK_ROWS 6u
#define FX_Z63_SOUND_ROWS 7u

typedef struct {
    uint32_t row_text;
    uint32_t row_id;
    uintptr_t action;
    uint64_t page;
} FxZ63SoundLayout;

FxResult fx_z63_sound_layout(FxNativeRow rows[FX_Z63_SOUND_ROWS],
                             uintptr_t events[FX_Z63_SOUND_ROWS],
                             FxNativeEvent extra[FX_NATIVE_EVENTS],
                             const FxNativeRow *stock_rows,
                             const uintptr_t *stock_events,
                             uint32_t stock_count,
                             const FxZ63SoundLayout *layout);

#endif
