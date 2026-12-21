#include "sdk_services/z63_dehaze.h"
#include "preimage.h"

extern const FxZ63Preimage fx_z63_dehaze_preimages[];

FxResult fx_z63_dehaze_preimage_check(void)
{
    return fx_z63_preimage_check_table(fx_z63_dehaze_preimages, 1);
}
