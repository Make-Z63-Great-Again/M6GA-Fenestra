/* Battery Guard: one visible page and one action button on the public SDK. */
#include "fenestra_sdk.h"

static FxSdkClient client;
static uint32_t stage;

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI) return 2;
    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return 3;
        if (reply.result == FX_BUSY) {
            /* The service asked for the same stage again. */
        } else if (reply.result == FX_OK && stage < 2u) {
            ++stage;
        } else if (reply.result != FX_EMPTY) {
            return 4;
        }
    }
    FxResult result;
    if (stage < 2u) {
        FxUiControl control = {.abi = 1u, .bytes = sizeof(control), .id = stage + 1u,
            .parent = stage ? 1u : 0u, .kind = stage ? FX_UI_ACTION : FX_UI_PAGE,
            .flags = FX_UI_VISIBLE | FX_UI_ENABLED};
        const char *label = stage ? "防护开启" : "电池防护";
        for (uint32_t i = 0; label[i] && i < sizeof(control.label) - 1u; ++i)
            control.label[i] = label[i];
        result = fx_sdk_ui(&client, api, &control);
    } else {
        result = fx_sdk_events(&client, api);
    }
    return result == FX_OK ? 0 : 5;
}
