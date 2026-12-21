/* Minimal normal-WLM probe for camera.video.codec_nraw: OPEN, SET Fine, STATUS, CLEAR. */
#include "fenestra_sdk.h"

static FxSdkClient client;
static const FxServiceModule *service_api;
static uint64_t binding;
static uint32_t stage, hold;
static uint32_t observed_tier, observed_index, observed_bytes, observed_capped;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static FxResult submit(uint32_t op, uint64_t value) {
    return fx_sdk_platform(&client, service_api, FX_BIND_CALL, binding, op, value, 0, 0u);
}

int fenestra_module_entry(const FxModuleServices *base) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI) return 2;
    service_api = api;

    if (client.pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(&client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return 3;
        if (stage == 1u) {
            if (reply.result != FX_OK || !reply.value[0]) return 4;
            binding = reply.value[0];
            if (submit(1u, 1u) != FX_OK) return 5; /* Z63_NRAW_SET, Fine */
            stage = 2u;
            return 0;
        }
        if (stage == 2u) {
            if (reply.result == FX_BUSY) {
                if (submit(1u, 1u) != FX_OK) return 6;
                return 0;
            }
            if (reply.result != FX_OK) return 6;
            if (submit(0u, 0u) != FX_OK) return 7; /* STATUS */
            stage = 3u;
            return 0;
        }
        if (stage == 3u) {
            if (reply.result == FX_BUSY) {
                if (submit(0u, 0u) != FX_OK) return 8;
                return 0;
            }
            if (reply.result != FX_OK || reply.bytes < 48u) return 8;
            observed_tier = rd32(reply.data + 4u);
            observed_index = rd32(reply.data + 28u);
            observed_bytes = rd32(reply.data + 32u);
            observed_capped = rd32(reply.data + 40u);
            (void)(observed_tier + observed_index + observed_bytes + observed_capped);
            hold = 600u;
            stage = 4u;
            return 0;
        }
        if (stage == 6u) {
            if (reply.result == FX_BUSY) {
                if (submit(2u, 0u) != FX_OK) return 9;
                return 0;
            }
            if (reply.result != FX_OK) return 9;
            stage = 7u;
            return 0;
        }
        return 0;
    }

    if (stage == 0u) {
        if (fx_sdk_open(&client, api, "camera.video.codec_nraw", 1u) != FX_OK) return 10;
        stage = 1u;
        return 0;
    }
    if (stage == 4u) {
        if (hold) {
            --hold;
            return 0;
        }
        if (submit(2u, 0u) != FX_OK) return 11; /* CLEAR */
        stage = 6u;
        return 0;
    }
    return 0;
}
