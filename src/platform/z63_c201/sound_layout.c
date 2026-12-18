#include "sound_layout.h"
#include "fenestra_memory.h"

static const uint32_t select_events[4] = {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu};

FxResult fx_z63_sound_layout(FxNativeRow rows[FX_Z63_SOUND_ROWS],
                             uintptr_t events[FX_Z63_SOUND_ROWS],
                             FxNativeEvent extra[FX_NATIVE_EVENTS],
                             const FxNativeRow *stock_rows,
                             const uintptr_t *stock_events,
                             uint32_t stock_count,
                             const FxZ63SoundLayout *layout)
{
    if (!rows || !events || !extra || !stock_rows || !stock_events || !layout ||
        stock_count != FX_Z63_SOUND_STOCK_ROWS ||
        !layout->row_text || !layout->row_id || !layout->action || !layout->page ||
        stock_rows[2].word[6] != 0x3be1u || !stock_events[2])
        return FX_ARGUMENT;
    memcpy(rows, stock_rows, FX_Z63_SOUND_STOCK_ROWS * sizeof(*rows));
    memcpy(events, stock_events, FX_Z63_SOUND_STOCK_ROWS * sizeof(*events));
    rows[FX_Z63_SOUND_STOCK_ROWS] = rows[2];
    rows[FX_Z63_SOUND_STOCK_ROWS].word[0] = layout->row_text;
    rows[FX_Z63_SOUND_STOCK_ROWS].word[2] = 0xffffu;
    rows[FX_Z63_SOUND_STOCK_ROWS].word[4] =
        (rows[FX_Z63_SOUND_STOCK_ROWS].word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
    rows[FX_Z63_SOUND_STOCK_ROWS].word[5] = 0xffffu;
    rows[FX_Z63_SOUND_STOCK_ROWS].word[6] = layout->row_id;
    if (fx_native_menu_link(
            extra, (const FxNativeEvent *)(uintptr_t)stock_events[2],
            0x3f2u, select_events, layout->action, layout->page) != FX_OK)
        return FX_INTEGRITY;
    events[FX_Z63_SOUND_STOCK_ROWS] = (uintptr_t)extra;
    return FX_OK;
}
