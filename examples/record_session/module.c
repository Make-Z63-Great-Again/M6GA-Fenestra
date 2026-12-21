/* Minimal normal-WLM probe for camera.video.record_session: OPEN, BEGIN, STOP. */
#include "fenestra_sdk.h"

static FxSdkClient client;
static uint64_t binding;
static uint32_t stage, attempts, hold, pause;

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI) return 2;

    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return 3;
        if (reply.result == FX_BUSY) return 0;
        if (stage == 1u) {
            if (reply.result == FX_BUSY) return 0;
            if (reply.result != FX_OK || !reply.value[0]) return 4;
            binding = reply.value[0];
            stage = 2u;
            return 0;
        }
        if (stage == 2u) {
            if (reply.result == FX_OK) { stage = 3u; hold = 300u; return 0; }
            if (reply.result == FX_CAPABILITY || reply.result == FX_STATE) {
                ++attempts;
                pause = 100u;
                if (attempts < 5000u) return 0;
                return 5;
            }
            return 6;
        }
        if (stage == 4u) {
            if (reply.result == FX_OK) { stage = 5u; return 0; }
            if (reply.result == FX_BUSY) return 0;
            return 7;
        }
        return 0;
    }

    if (stage == 0u) {
        if (fx_sdk_open(&client, api, "camera.video.record_session", 1u) != FX_OK) return 8;
        stage = 1u;
        return 0;
    }
    if (stage == 1u) {
        if (fx_sdk_open(&client, api, "camera.video.record_session", 1u) != FX_OK) return 8;
        return 0;
    }
    if (stage == 2u) {
        if (pause) { --pause; return 0; }
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, 1u, 0u, 0, 0u) != FX_OK) return 9;
        pause = 100u;
        return 0;
    }
    if (stage == 3u) {
        if (hold) { --hold; return 0; }
        if (fx_sdk_platform(&client, api, FX_BIND_CALL, binding, 2u, 0u, 0, 0u) != FX_OK) return 10;
        stage = 4u;
        return 0;
    }
    return 0;
}
