/* EL0 probe for the bounded G2 N-RAW tier row of camera.video.controls:
 * OPEN -> STATUS -> SET(other) -> STATUS -> hold -> STATUS -> SET(back)
 *      -> STATUS -> CLOSE.
 * The hold keeps the changed tier visible long enough for an outside reader
 * to sample it; the restore uses the revision of a fresh STATUS. */
#include "fenestra_sdk.h"

typedef struct {
    uint32_t revision, readable, writable;
    uint8_t value[7];
    uint8_t reserved;
} VideoStatus;

typedef struct { uint32_t expected_revision, control, value; } VideoSet;

enum { VIDEO_STATUS, VIDEO_SET };
enum { TIER_CONTROL = 3u }; /* Z63_VIDEO_NRAW_BITRATE */
enum {
    S_OPEN, S_OPEN_REPLY, S_FIRST_STATUS, S_FIRST_SET, S_AFTER_SET_STATUS,
    S_HOLD, S_HOLD_STATUS, S_RESTORE_SET, S_FINAL_STATUS, S_DONE
};

static FxSdkClient client;
static const FxServiceModule *service_api;
static uint64_t binding;
static uint32_t stage, attempts, hold, original, target;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static FxResult status(void) {
    return fx_sdk_platform(&client, service_api, FX_BIND_CALL, binding, VIDEO_STATUS, 0, 0u, 0u);
}

static FxResult set_tier(uint32_t expected, uint32_t value) {
    VideoSet request = {expected, TIER_CONTROL, value};
    return fx_sdk_platform(&client, service_api, FX_BIND_CALL, binding, VIDEO_SET, 0,
                           &request, sizeof(request));
}

static int status_ok(const FxServiceReply *reply) {
    return reply->result == FX_OK && reply->bytes >= 12u;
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
        if (stage == S_OPEN_REPLY) {
            if (reply.result != FX_OK || !reply.value[0]) return 4;
            binding = reply.value[0];
            if (status() != FX_OK) return 5;
            stage = S_FIRST_STATUS;
            return 0;
        }
        if (stage == S_FIRST_STATUS || stage == S_AFTER_SET_STATUS) {
            if (!status_ok(&reply)) {
                if (++attempts > 40u) return 6;
                if (status() != FX_OK) return 6;
                return 0;
            }
            uint32_t revision = rd32(reply.data);
            uint32_t value = reply.data[12u + TIER_CONTROL];
            if (stage == S_FIRST_STATUS) {
                original = value;
                target = value ? 0u : 1u;
                if (set_tier(revision, target) != FX_OK) return 7;
                stage = S_FIRST_SET;
                return 0;
            }
            if (value != target) return 13; /* the change did not stick */
            hold = 180u; /* keep the changed tier visible while still completing promptly */
            stage = S_HOLD;
            return 0;
        }
        if (stage == S_FIRST_SET) {
            if (reply.result != FX_OK) {
                if (++attempts > 40u) return 8;
                if (status() != FX_OK) return 8;
                stage = S_AFTER_SET_STATUS;
                return 0;
            }
            if (status() != FX_OK) return 9;
            stage = S_AFTER_SET_STATUS;
            return 0;
        }
        if (stage == S_HOLD_STATUS) {
            if (!status_ok(&reply)) {
                if (++attempts > 40u) return 10;
                if (status() != FX_OK) return 10;
                return 0;
            }
            if (set_tier(rd32(reply.data), original) != FX_OK) return 11;
            stage = S_RESTORE_SET;
            return 0;
        }
        if (stage == S_RESTORE_SET) {
            if (reply.result != FX_OK) {
                if (++attempts > 40u) return 12;
                if (status() != FX_OK) return 12;
                stage = S_HOLD_STATUS;
                return 0;
            }
            if (status() != FX_OK) return 14;
            stage = S_FINAL_STATUS;
            return 0;
        }
        if (stage == S_FINAL_STATUS) {
            if (!status_ok(&reply)) return 15;
            if (reply.data[12u + TIER_CONTROL] != original) return 16; /* restore did not stick */
            if (fx_sdk_platform(&client, service_api, FX_BIND_CLOSE, binding, 0, 0, 0u, 0u) != FX_OK)
                return 17;
            stage = S_DONE;
            return 0;
        }
        return 0;
    }

    if (stage == S_OPEN) {
        FxResult opened = fx_sdk_open(&client, api, "camera.video.controls", 2u);
        if (opened != FX_OK) return 32 + (int)opened;
        stage = S_OPEN_REPLY;
        return 0;
    }
    if (stage == S_HOLD) {
        if (hold) {
            --hold;
            return 0;
        }
        if (status() != FX_OK) return 19;
        stage = S_HOLD_STATUS;
        return 0;
    }
    return 0;
}
