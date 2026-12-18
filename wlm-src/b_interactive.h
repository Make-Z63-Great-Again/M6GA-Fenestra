#ifndef B_INTERACTIVE_H
#define B_INTERACTIVE_H

#include "b_client_common.h"

#define B_UI_PAGE_ID 1u
#define B_UI_OPTION_ID 2u
#define B_UI_ACTION_ID 3u
#define B_UI_STATUS_ID 4u
#define B_CFG_BYTES 20u

enum {
    B_UI_QUERY = 1u,
    B_UI_PAGE,
    B_UI_OPTION,
    B_UI_ACTION,
    B_UI_STATUS,
    B_UI_READY
};

typedef struct {
    uint32_t stage;
    uint32_t capabilities;
    uint32_t option_kind;
    uint32_t option_count;
    uint32_t option_value;
    uint32_t option_revision;
    uint32_t action_revision;
    uint32_t status_revision;
    uint64_t event_serial;
    char title[FX_UI_TEXT];
    char option_label[FX_UI_TEXT];
    char action_label[FX_UI_TEXT];
    char status_text[FX_UI_TEXT];
    char options[FX_UI_OPTIONS][32];
} BInteractiveUi;

static inline void b_zero_bytes(void *out, uint32_t bytes) {
    uint8_t *p = out;
    for (uint32_t i = 0u; i < bytes; ++i) p[i] = 0u;
}

static inline void b_put_u32(uint8_t *out, uint32_t value) {
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static inline void b_ui_status_u32(BInteractiveUi *ui, const char *prefix,
                                   uint32_t value) {
    char digits[10];
    uint32_t count = 0u;
    b_ui_copy(ui->status_text, prefix);
    uint32_t at = 0u;
    while (ui->status_text[at]) ++at;
    if (value == 0u) digits[count++] = '0';
    while (value && count < sizeof(digits)) {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    while (count && at + 1u < FX_UI_TEXT) ui->status_text[at++] = digits[--count];
    ui->status_text[at] = 0;
}

static inline void b_ui_status_2u(BInteractiveUi *ui, const char *prefix,
                                  uint32_t first, const char *middle,
                                  uint32_t second) {
    b_ui_status_u32(ui, prefix, first);
    uint32_t at = 0u;
    while (ui->status_text[at]) ++at;
    while (middle && *middle && at + 1u < FX_UI_TEXT)
        ui->status_text[at++] = *middle++;
    char digits[10];
    uint32_t count = 0u;
    if (second == 0u) digits[count++] = '0';
    while (second && count < sizeof(digits)) {
        digits[count++] = (char)('0' + second % 10u);
        second /= 10u;
    }
    while (count && at + 1u < FX_UI_TEXT) ui->status_text[at++] = digits[--count];
    ui->status_text[at] = 0;
}

static inline void b_ui_append_u32(BInteractiveUi *ui, const char *middle,
                                   uint32_t value) {
    uint32_t at = 0u;
    while (ui->status_text[at]) ++at;
    while (middle && *middle && at + 1u < FX_UI_TEXT)
        ui->status_text[at++] = *middle++;
    char digits[10];
    uint32_t count = 0u;
    if (value == 0u) digits[count++] = '0';
    while (value && count < sizeof(digits)) {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    while (count && at + 1u < FX_UI_TEXT) ui->status_text[at++] = digits[--count];
    ui->status_text[at] = 0;
}

static inline void b_ui_init(BInteractiveUi *ui, const char *title,
                             uint32_t option_kind, const char *option_label,
                             const char *const *options, uint32_t option_count,
                             uint32_t option_value, const char *action_label) {
    b_zero_bytes(ui, (uint32_t)sizeof(*ui));
    b_ui_copy(ui->title, title);
    b_ui_copy(ui->option_label, option_label);
    b_ui_copy(ui->action_label, action_label);
    ui->option_kind = option_kind;
    ui->option_count = option_count > FX_UI_OPTIONS ? FX_UI_OPTIONS : option_count;
    ui->option_value = option_value < ui->option_count ? option_value : 0u;
    for (uint32_t i = 0u; i < ui->option_count; ++i)
        b_ui_copy(ui->options[i], options[i]);
}

static inline void b_ui_control(FxUiControl *control, uint32_t id,
                                uint32_t parent, uint32_t kind, uint32_t flags,
                                const char *label, const char *text) {
    b_zero_bytes(control, (uint32_t)sizeof(*control));
    control->abi = FX_PLATFORM_ABI;
    control->bytes = (uint32_t)sizeof(*control);
    control->id = id;
    control->parent = parent;
    control->kind = kind;
    control->flags = flags;
    b_ui_copy(control->label, label);
    b_ui_copy(control->text, text);
}

static inline FxResult b_ui_submit_page(BInteractiveUi *ui, FxSdkClient *client,
                                        const FxServiceModule *api) {
    FxUiControl control;
    uint32_t flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    if (ui->capabilities & FX_UI_CAP_ROOT) flags |= FX_UI_ROOT;
    b_ui_control(&control, B_UI_PAGE_ID, 0u, FX_UI_PAGE, flags, ui->title, "");
    return fx_sdk_ui(client, api, &control);
}

static inline FxResult b_ui_submit_option(BInteractiveUi *ui, FxSdkClient *client,
                                          const FxServiceModule *api) {
    FxUiControl control;
    b_ui_control(&control, B_UI_OPTION_ID, B_UI_PAGE_ID, ui->option_kind,
                 FX_UI_VISIBLE | FX_UI_ENABLED, ui->option_label, "");
    control.value = ui->option_value;
    control.option_count = ui->option_count;
    for (uint32_t i = 0u; i < ui->option_count; ++i)
        b_ui_copy(control.options[i], ui->options[i]);
    return fx_sdk_ui(client, api, &control);
}

static inline FxResult b_ui_submit_action(BInteractiveUi *ui, FxSdkClient *client,
                                          const FxServiceModule *api) {
    FxUiControl control;
    b_ui_control(&control, B_UI_ACTION_ID, B_UI_PAGE_ID, FX_UI_ACTION,
                 FX_UI_VISIBLE | FX_UI_ENABLED, ui->action_label, "");
    return fx_sdk_ui(client, api, &control);
}

static inline FxResult b_ui_submit_status(BInteractiveUi *ui, FxSdkClient *client,
                                          const FxServiceModule *api) {
    FxUiControl control;
    b_ui_control(&control, B_UI_STATUS_ID, B_UI_PAGE_ID, FX_UI_DIALOG,
                 FX_UI_VISIBLE, "状态", ui->status_text);
    return fx_sdk_ui(client, api, &control);
}

static inline FxResult b_ui_submit_stage(BInteractiveUi *ui, FxSdkClient *client,
                                         const FxServiceModule *api) {
    if (ui->stage == B_UI_QUERY) return fx_sdk_ui_query(client, api, 0u);
    if (ui->stage == B_UI_PAGE) return b_ui_submit_page(ui, client, api);
    if (ui->stage == B_UI_OPTION) return b_ui_submit_option(ui, client, api);
    if (ui->stage == B_UI_ACTION) return b_ui_submit_action(ui, client, api);
    return b_ui_submit_status(ui, client, api);
}

static inline int b_ui_begin(BInteractiveUi *ui, FxSdkClient *client,
                             const FxServiceModule *api, int refresh) {
    ui->stage = refresh ? B_UI_OPTION : B_UI_QUERY;
    return b_ui_submit_stage(ui, client, api) == FX_OK ? 0 : -1;
}

/* Returns 0 while another control request is pending, 1 when ready, -1 on error. */
static inline int b_ui_advance(BInteractiveUi *ui, FxSdkClient *client,
                               const FxServiceModule *api,
                               const FxServiceReply *reply) {
    if (reply->result == FX_BUSY)
        return b_ui_submit_stage(ui, client, api) == FX_OK ? 0 : -1;
    if (ui->stage == B_UI_QUERY) {
        if (reply->result != FX_OK || reply->bytes != sizeof(FxUiInfo))
            return -1;
        ui->capabilities = b_u32(reply->data + 8u);
        ui->stage = B_UI_PAGE;
    } else if (reply->result == FX_OK) {
        if (ui->stage == B_UI_PAGE) ui->option_revision = 0u;
        if (ui->stage == B_UI_OPTION)
            ui->option_revision = (uint32_t)reply->value[0];
        if (ui->stage == B_UI_ACTION)
            ui->action_revision = (uint32_t)reply->value[0];
        if (ui->stage == B_UI_STATUS) {
            ui->status_revision = (uint32_t)reply->value[0];
            ui->stage = B_UI_READY;
            return 1;
        }
        if (ui->stage == B_UI_PAGE) ui->stage = B_UI_OPTION;
        else if (ui->stage == B_UI_OPTION) ui->stage = B_UI_ACTION;
        else ui->stage = B_UI_STATUS;
    } else {
        return -1;
    }
    return b_ui_submit_stage(ui, client, api) == FX_OK ? 0 : -1;
}

/* Returns 1 for a fresh event, 0 for empty/stale, -1 for a malformed reply. */
static inline int b_ui_take_event(BInteractiveUi *ui,
                                  const FxServiceReply *reply,
                                  FxUiEvent *event) {
    if (reply->result == FX_EMPTY) return 0;
    if (reply->result != FX_OK || reply->bytes < sizeof(FxUiEvent)) return -1;
    uint8_t *out = (uint8_t *)event;
    for (uint32_t i = 0u; i < sizeof(FxUiEvent); ++i) out[i] = reply->data[i];
    if (event->serial && event->serial <= ui->event_serial) return 0;
    if (event->serial) ui->event_serial = event->serial;
    uint32_t revision = fx_sdk_event_revision(event);
    if ((ui->capabilities & FX_UI_CAP_EVENT_REVISION) && revision &&
        event->control == B_UI_OPTION_ID && ui->option_revision &&
        revision != ui->option_revision) return 0;
    if ((ui->capabilities & FX_UI_CAP_EVENT_REVISION) && revision &&
        event->control == B_UI_ACTION_ID && ui->action_revision &&
        revision != ui->action_revision) return 0;
    return 1;
}

enum {
    B_CFG_IDLE = 0u,
    B_CFG_LOAD_BIND,
    B_CFG_LOAD_OPEN,
    B_CFG_LOAD_READ,
    B_CFG_LOAD_CLOSE,
    B_CFG_SAVE_OPEN,
    B_CFG_SAVE_WRITE,
    B_CFG_SAVE_CLOSE
};

typedef struct {
    uint32_t phase;
    uint32_t magic;
    uint32_t value0;
    uint32_t value1;
    uint32_t read_ok;
    uint32_t write_ok;
    uint32_t last_result;
    uint32_t last_value;
    uint32_t write_result;
    uint32_t write_bytes;
    uint64_t card;
    uint64_t file;
    char name[64];
    uint8_t record[B_CFG_BYTES];
} BCardConfig;

static inline uint32_t b_cfg_checksum(uint32_t magic, uint32_t value0,
                                      uint32_t value1) {
    return magic ^ 0x00000001u ^ value0 ^ value1 ^ UINT32_C(0xa5c35a3c);
}

static inline void b_cfg_encode(BCardConfig *cfg, uint32_t value0,
                                uint32_t value1) {
    b_put_u32(cfg->record + 0u, cfg->magic);
    b_put_u32(cfg->record + 4u, 1u);
    b_put_u32(cfg->record + 8u, value0);
    b_put_u32(cfg->record + 12u, value1);
    b_put_u32(cfg->record + 16u, b_cfg_checksum(cfg->magic, value0, value1));
}

static inline int b_cfg_decode(const BCardConfig *cfg, uint32_t *value0,
                               uint32_t *value1) {
    uint32_t magic = b_u32(cfg->record + 0u);
    uint32_t version = b_u32(cfg->record + 4u);
    uint32_t a = b_u32(cfg->record + 8u);
    uint32_t b = b_u32(cfg->record + 12u);
    uint32_t checksum = b_u32(cfg->record + 16u);
    if (magic != cfg->magic || version != 1u ||
        checksum != b_cfg_checksum(magic, a, b)) return 0;
    *value0 = a;
    *value1 = b;
    return 1;
}

static inline FxResult b_cfg_open(BCardConfig *cfg, FxSdkClient *client,
                                  const FxServiceModule *api, uint32_t mode) {
    FxFileRequest request;
    b_zero_bytes(&request, (uint32_t)sizeof(request));
    request.mode = mode;
    b_ui_copy(request.name, cfg->name);
    return fx_sdk_platform(client, api, FX_BIND_CALL, cfg->card,
                           FX_FILE_OPEN, 0u, &request, sizeof(request));
}

static inline FxResult b_cfg_start_load(BCardConfig *cfg, FxSdkClient *client,
                                        const FxServiceModule *api,
                                        const char *name, uint32_t magic) {
    b_zero_bytes(cfg, (uint32_t)sizeof(*cfg));
    cfg->magic = magic;
    b_ui_copy(cfg->name, name);
    cfg->phase = B_CFG_LOAD_BIND;
    return fx_sdk_open(client, api, "card.files", 1u);
}

static inline FxResult b_cfg_start_save(BCardConfig *cfg, FxSdkClient *client,
                                        const FxServiceModule *api,
                                        uint32_t value0, uint32_t value1) {
    if (!cfg->card) return FX_CAPABILITY;
    cfg->value0 = value0;
    cfg->value1 = value1;
    cfg->write_ok = 0u;
    b_cfg_encode(cfg, value0, value1);
    cfg->phase = B_CFG_SAVE_OPEN;
    return b_cfg_open(cfg, client, api, FX_FILE_WRITE_TRUNCATE);
}

/* Returns 0 while another file request is pending, 1 when finished.
 * loaded reports whether a valid record was decoded or saved. */
static inline int b_cfg_step(BCardConfig *cfg, FxSdkClient *client,
                             const FxServiceModule *api,
                             const FxServiceReply *reply, int *loaded) {
    *loaded = 0;
    cfg->last_result = reply->result;
    cfg->last_value = (uint32_t)reply->value[0];
    if (cfg->phase == B_CFG_LOAD_BIND) {
        if (reply->result != FX_OK || !reply->value[0]) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        cfg->card = reply->value[0];
        cfg->phase = B_CFG_LOAD_OPEN;
        if (b_cfg_open(cfg, client, api, FX_FILE_READ_ONLY) != FX_OK) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        return 0;
    }
    if (cfg->phase == B_CFG_LOAD_OPEN) {
        if (reply->result != FX_OK || !reply->value[0]) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        cfg->file = reply->value[0];
        cfg->phase = B_CFG_LOAD_READ;
        FxFileRequest request;
        b_zero_bytes(&request, (uint32_t)sizeof(request));
        request.handle = cfg->file;
        request.bytes = B_CFG_BYTES;
        if (fx_sdk_platform(client, api, FX_BIND_CALL, cfg->card,
                            FX_FILE_READ, 0u, &request, sizeof(request)) != FX_OK) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        return 0;
    }
    if (cfg->phase == B_CFG_LOAD_READ) {
        cfg->read_ok = 0u;
        if (reply->result == FX_OK && reply->bytes == B_CFG_BYTES) {
            for (uint32_t i = 0u; i < B_CFG_BYTES; ++i)
                cfg->record[i] = reply->data[i];
            cfg->read_ok = 1u;
        }
        FxFileRequest request;
        b_zero_bytes(&request, (uint32_t)sizeof(request));
        request.handle = cfg->file;
        cfg->phase = B_CFG_LOAD_CLOSE;
        if (fx_sdk_platform(client, api, FX_BIND_CALL, cfg->card,
                            FX_FILE_CLOSE, 0u, &request, sizeof(request)) != FX_OK) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        return 0;
    }
    if (cfg->phase == B_CFG_LOAD_CLOSE) {
        int valid = cfg->read_ok && reply->result == FX_OK &&
                    b_cfg_decode(cfg, &cfg->value0, &cfg->value1);
        cfg->phase = B_CFG_IDLE;
        *loaded = valid;
        return 1;
    }
    if (cfg->phase == B_CFG_SAVE_OPEN) {
        if (reply->result != FX_OK || !reply->value[0]) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        cfg->file = reply->value[0];
        struct {
            FxFileRequest request;
            uint8_t data[B_CFG_BYTES];
        } packet;
        b_zero_bytes(&packet, (uint32_t)sizeof(packet));
        packet.request.handle = cfg->file;
        packet.request.bytes = B_CFG_BYTES;
        for (uint32_t i = 0u; i < B_CFG_BYTES; ++i)
            packet.data[i] = cfg->record[i];
        cfg->phase = B_CFG_SAVE_WRITE;
        if (fx_sdk_platform(client, api, FX_BIND_CALL, cfg->card,
                            FX_FILE_WRITE, 0u, &packet,
                            (uint32_t)sizeof(packet.request) + B_CFG_BYTES) != FX_OK) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        return 0;
    }
    if (cfg->phase == B_CFG_SAVE_WRITE) {
        cfg->write_result = reply->result;
        cfg->write_bytes = (uint32_t)reply->value[0];
        cfg->write_ok = reply->result == FX_OK && reply->value[0] == B_CFG_BYTES;
        FxFileRequest request;
        b_zero_bytes(&request, (uint32_t)sizeof(request));
        request.handle = cfg->file;
        cfg->phase = B_CFG_SAVE_CLOSE;
        if (fx_sdk_platform(client, api, FX_BIND_CALL, cfg->card,
                            FX_FILE_CLOSE, 0u, &request, sizeof(request)) != FX_OK) {
            cfg->phase = B_CFG_IDLE;
            return 1;
        }
        return 0;
    }
    if (cfg->phase == B_CFG_SAVE_CLOSE) {
        *loaded = cfg->write_ok && reply->result == FX_OK;
        cfg->phase = B_CFG_IDLE;
        return 1;
    }
    return 1;
}

#endif
