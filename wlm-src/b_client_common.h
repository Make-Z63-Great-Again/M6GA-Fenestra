#ifndef B_CLIENT_COMMON_H
#define B_CLIENT_COMMON_H
#include "fenestra_sdk.h"

static inline uint32_t b_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint16_t b_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline int16_t b_i16(const uint8_t *p) {
    return (int16_t)b_u16(p);
}

static inline uint64_t b_u64(const uint8_t *p) {
    return (uint64_t)b_u32(p) | ((uint64_t)b_u32(p + 4u) << 32);
}

static inline uint32_t b_min_u32(uint32_t a, uint32_t b) {
    return a < b ? a : b;
}

typedef struct {
    uint32_t published;
} BUi;

static inline void b_ui_copy(char out[FX_UI_TEXT], const char *text) {
    uint32_t i = 0u;
    while (i + 1u < FX_UI_TEXT && text && text[i]) {
        out[i] = text[i];
        ++i;
    }
    out[i] = 0;
}

/* Publish one page and one truthful status row before the protocol probe. */
static inline int b_ui_step(BUi *ui, FxSdkClient *client,
                            const FxServiceModule *api,
                            const char *title, const char *row,
                            const char *status) {
    if (!ui || !client || !api) return -1;
    if (ui->published >= 2u) return 1;
    if (!(api->capabilities & FX_SDK_MENU)) return -1;

    if (client->pending) {
        FxServiceReply reply;
        FxResult taken = fx_sdk_take(client, api, &reply);
        if (taken == FX_BUSY) return 0;
        if (taken != FX_OK) return -1;
        if (reply.result == FX_BUSY) {
            /* Retry the same control on the next entry. */
        } else if (reply.result == FX_OK) {
            ++ui->published;
            if (ui->published >= 2u) return 1;
        } else {
            return -1;
        }
    }

    FxUiControl control = {
        .abi = 1u,
        .bytes = sizeof(control),
        .id = ui->published + 1u,
        .parent = ui->published ? 1u : 0u,
        .kind = ui->published ? FX_UI_ACTION : FX_UI_PAGE,
        .flags = ui->published
            ? FX_UI_VISIBLE
            : (FX_UI_VISIBLE | FX_UI_ENABLED),
    };
    b_ui_copy(control.label, ui->published ? row : title);
    if (ui->published) b_ui_copy(control.text, status);
    FxResult submitted = fx_sdk_ui(client, api, &control);
    return submitted == FX_OK || submitted == FX_BUSY ? 0 : -1;
}

static inline int b_client_check(const FxModuleServices *base,
                                 const FxServiceModule **out) {
    if (!base || base->bytes != sizeof(FxServiceModule)) return 1;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange) return 2;
    *out = api;
    return 0;
}

static inline FxResult b_status(FxSdkClient *client,
                                const FxServiceModule *api, uint64_t binding) {
    return fx_sdk_platform(client, api, FX_BIND_CALL, binding, 0u, 0u, 0, 0u);
}

static inline FxResult b_call(FxSdkClient *client, const FxServiceModule *api,
                              uint64_t binding, uint32_t op,
                              const void *data, uint32_t bytes) {
    return fx_sdk_platform(client, api, FX_BIND_CALL, binding, op, 0u, data, bytes);
}

static inline FxResult b_close(FxSdkClient *client, const FxServiceModule *api,
                               uint64_t binding) {
    return fx_sdk_platform(client, api, FX_BIND_CLOSE, binding, 0u, 0u, 0, 0u);
}

static inline int b_take(FxSdkClient *client, const FxServiceModule *api,
                         FxServiceReply *reply) {
    if (!client->pending) return 0;
    FxResult taken = fx_sdk_take(client, api, reply);
    if (taken == FX_BUSY) return 0;
    return taken == FX_OK ? 1 : -1;
}

#endif
