/* Read-only config/status menu on the public Fenestra SDK.
 * Relative card.files names resolve below A:/FENESTRA/. Reads z63p.cfg and
 * z63live.cfg there and shows decoded fields plus a synthetic GCSV row. It
 * never writes card files, settings, NVM or NOR. */
#include "fenestra_sdk.h"
#include "fenestra_file_sdk.h"
#include "config_codec.h"
#include "gcsv_codec.h"

enum Phase { PAGE, MAIN_CFG, LIVE_CFG, SAMPLE, REFRESH, POLL,
             BIND, OPEN, READ, CLOSE };
enum { REFRESH_ID = REFRESH + 1u };

static FxSdkClient client;
static enum Phase phase;
static uint64_t card;
static uint64_t file;
static uint32_t config_index;
static uint32_t used;
static uint8_t raw[Z63P_LIVE_CFG_BYTES + 1u];
static FxResult read_result;
static char values[2][FX_UI_TEXT] = {"选择读取配置", "选择读取配置"};
static const char *const paths[] = {
    "z63p.cfg", "z63live.cfg"
};
static const uint32_t sizes[] = {Z63P_CFG_BYTES, Z63P_LIVE_CFG_BYTES};

static char *end_of(char *out, size_t cap)
{
    return out + (cap ? cap - 1u : 0u);
}

static char *append(char *out, char *end, const char *text)
{
    while (*text && out < end)
        *out++ = *text++;
    *out = '\0';
    return out;
}

static char *append_hex(char *out, char *end, uint32_t value, unsigned digits)
{
    static const char hex[] = "0123456789abcdef";
    while (digits && out < end)
        *out++ = hex[(value >> (--digits * 4u)) & 15u];
    *out = '\0';
    return out;
}

static void finish_config(FxResult status)
{
    char *out = values[config_index];
    char *end = end_of(out, FX_UI_TEXT);
    if (status == FX_EMPTY)
        append(out, end, "FENESTRA 下缺少文件");
    else if (status == FX_CAPABILITY)
        append(out, end, "卡文件服务不可用");
    else if (status == FX_INTEGRITY || (status == FX_OK && used != sizes[config_index]))
        append(out, end, "配置无效");
    else if (status != FX_OK)
        append_hex(append(out, end, "卡错误 0x"), end, (uint32_t)status, 8u);
    else if (config_index == 0u) {
        z63p_cfg_t cfg;
        if (z63p_cfg_decode(raw, &cfg) != 0)
            append(out, end, "配置无效");
        else {
            out = append_hex(append(out, end, "功能组 0x"), end, cfg.feature_mask, 4u);
            out = append(out, end, cfg.autoload ? " 自启开 标志 " : " 自启关 标志 ");
            append_hex(out, end, cfg.flags, 2u);
        }
    } else {
        z63p_live_cfg_t live;
        if (z63p_live_cfg_decode(raw, &live) != 0)
            append(out, end, "配置无效");
        else {
            const uint8_t fields[] = {
                live.r3d_ne, live.log3g10, live.nraw_tier, live.nraw_crop,
                live.osd_frame, live.osd_fc, live.osd_crosshair, live.peaking,
                live.quality, live.gyro_auto, live.quality_manual_off,
                live.movie_orientation, live.osd_battery
            };
            out = append(out, end, "RLTCFIXPQGMOB ");
            for (size_t i = 0; i < sizeof(fields); ++i)
                out = append_hex(out, end, fields[i], 1u);
        }
    }
    file = 0u;
    used = 0u;
    read_result = FX_OK;
    phase = ++config_index < 2u ? OPEN : MAIN_CFG;
}

static FxResult request_file(const FxServiceModule *api, uint64_t operation)
{
    FxFileRequest request = {.handle = file};
    if (operation == FX_FILE_OPEN) {
        request.mode = FX_FILE_READ_ONLY;
        append(request.name, end_of(request.name, sizeof(request.name)), paths[config_index]);
    } else if (operation == FX_FILE_READ) {
        request.bytes = sizes[config_index] + 1u - used;
    }
    return fx_sdk_platform(&client, api, FX_BIND_CALL, card, operation, 0u,
                           &request, sizeof(request));
}

static FxResult request_ui(const FxServiceModule *api)
{
    static const char *const labels[] = {
        "Make Z6III Great Again", "Z63P.CFG", "Z63LIVE.CFG", "GCSV 示例（合成）", "读取配置"
    };
    FxUiControl control = {.abi = FX_PLATFORM_ABI, .bytes = sizeof(control),
                           .id = phase + 1u, .parent = phase == PAGE ? 0u : 1u,
                           .kind = phase == PAGE ? FX_UI_PAGE :
                                   phase == REFRESH ? FX_UI_ACTION : FX_UI_DIALOG,
                           .flags = FX_UI_VISIBLE | FX_UI_ENABLED};
    char *label_end = end_of(control.label, sizeof(control.label));
    char *text_end = end_of(control.text, sizeof(control.text));
    append(control.label, label_end, labels[phase]);
    if (phase == MAIN_CFG || phase == LIVE_CFG)
        append(control.text, text_end, values[phase - MAIN_CFG]);
    else if (phase == SAMPLE) {
        const z63_evr_sample_t sample = {.ts_ticks = 1000u, .v = {1, -2, 3}};
        if (z63_gcsv_format_sample(control.text, sizeof(control.text), &sample) < 0)
            return FX_INTEGRITY;
        /* The UI text ABI excludes control characters. */
        for (char *p = control.text; *p; ++p) {
            if (*p == '\r' || *p == '\n') {
                *p = '\0';
                break;
            }
        }
    }
    return fx_sdk_ui(&client, api, &control);
}

static FxResult take_reply(const FxServiceReply *reply)
{
    FxResult r = (FxResult)reply->result;
    if (r == FX_BUSY)
        return FX_OK;
    switch (phase) {
    case PAGE:
    case MAIN_CFG:
    case LIVE_CFG:
    case SAMPLE:
    case REFRESH:
        if (r != FX_OK)
            return r;
        if (phase == LIVE_CFG && config_index != 0u)
            phase = POLL;
        else
            ++phase;
        break;
    case POLL:
        if (r != FX_OK && r != FX_EMPTY)
            return r;
        if (r == FX_OK && reply->bytes == sizeof(FxUiEvent)) {
            FxUiEvent event;
            uint8_t *bytes = (uint8_t *)&event;
            for (size_t i = 0; i < sizeof(event); ++i)
                bytes[i] = reply->data[i];
            if (event.event == FX_INPUT_ACTIVATE && event.control == REFRESH_ID && !file) {
                config_index = 0u;
                phase = card ? OPEN : BIND;
            }
        }
        break;
    case BIND:
        if (r != FX_OK || !reply->value[0])
            finish_config(r == FX_OK ? FX_INTEGRITY : r);
        else {
            card = reply->value[0];
            phase = OPEN;
        }
        break;
    case OPEN:
        if (r != FX_OK || !reply->value[0])
            finish_config(r == FX_OK ? FX_INTEGRITY : r);
        else {
            file = reply->value[0];
            phase = READ;
        }
        break;
    case READ:
        if (r != FX_OK || reply->bytes > sizes[config_index] + 1u - used) {
            read_result = r == FX_OK ? FX_INTEGRITY : r;
            phase = CLOSE;
        } else {
            for (uint32_t i = 0; i < reply->bytes; ++i)
                raw[used++] = reply->data[i];
            if (!reply->bytes || used > sizes[config_index])
                phase = CLOSE;
        }
        break;
    case CLOSE:
        if (r != FX_OK) {
            /* The owner must retain a handle whose close result is uncertain. */
            append(values[config_index], end_of(values[config_index], FX_UI_TEXT),
                   "文件关闭失败");
            phase = MAIN_CFG;
            break;
        }
        finish_config(read_result);
        break;
    }
    return FX_OK;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    if (!base || base->bytes != sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_FILES;
    if (api->service_abi != FX_SERVICE_ABI ||
        (api->capabilities & required) != required)
        return FX_CAPABILITY;
    if (client.pending) {
        FxServiceReply reply;
        FxResult result = fx_sdk_take(&client, api, &reply);
        if (result == FX_BUSY)
            return FX_OK;
        if (result == FX_OK)
            result = take_reply(&reply);
        if (result != FX_OK)
            return (int)result;
    }

    switch (phase) {
    case POLL:
        return (int)fx_sdk_events(&client, api);
    case BIND:
        return (int)fx_sdk_open(&client, api, "card.files", 1u);
    case OPEN:
        if (file) {
            /* An uncertain close requires terminating the module owner. */
            return FX_CLOSE;
        }
        return (int)request_file(api, FX_FILE_OPEN);
    case READ:
        return (int)request_file(api, FX_FILE_READ);
    case CLOSE:
        return (int)request_file(api, FX_FILE_CLOSE);
    default:
        return (int)request_ui(api);
    }
}
