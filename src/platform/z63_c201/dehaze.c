#include "dehaze.h"
#include "fenestra_gate.h"

extern FxResult fx_z63_dehaze_preimage_check(void) __attribute__((weak));

/* 0=unknown, 1=pass, -1=fail; provider stays absent until a verified Haze ABI exists. */
static int s_preimage_checked;
static int s_preimage_ok;
static int s_last_error = FX_CAPABILITY;

FxResult fx_z63_dehaze_arm(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    if (!fx_z63_dehaze_preimage_check) {
        s_preimage_checked = 1;
        s_preimage_ok = 0;
        s_last_error = FX_CAPABILITY;
        return FX_CAPABILITY;
    }
    FxResult preimages = fx_z63_dehaze_preimage_check();
    s_preimage_checked = 1;
    s_preimage_ok = preimages == FX_OK;
    if (preimages != FX_OK) {
        s_last_error = (int)preimages;
        return preimages;
    }
    /* C2.01 stock task-36 chain is verified, but its Haze provider is absent. */
    s_last_error = FX_CAPABILITY;
    return FX_CAPABILITY;
}

int fx_z63_dehaze_allowed(const struct FxZ63PortState *port)
{
    return port &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_DEHAZE_FEATURE);
}

void fx_z63_dehaze_diag(int *preimage, int *provider, int *error)
{
    if (preimage)
        *preimage = s_preimage_checked ? (s_preimage_ok ? 1 : -1) : 0;
    if (provider)
        *provider = 0; /* No verified C2.01 Haze provider is linked. */
    if (error)
        *error = s_last_error;
}

void fx_z63_dehaze_reset(void)
{
    s_preimage_checked = 0;
    s_preimage_ok = 0;
    s_last_error = FX_CAPABILITY;
}
