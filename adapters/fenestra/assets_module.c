#include "fenestra_sdk.h"
#include "z63_assets.h"

enum {
    PAGE_ID = 1,
    LOG_STATUS_ID,
    LOG_APPLY_ID,
    LOG_RESTORE_ID,
    FONT_STATUS_ID,
    FONT_APPLY_ID,
    FONT_RESTORE_ID,
    MODEL_STATUS_ID,
    MODEL_APPLY_ID,
    MODEL_RESTORE_ID,
    MODEL_UNLOAD_ID,
    REFRESH_ID,
    INFO_ID
};

enum phase { OPEN, READ, PUBLISH, POLL, SET };

static FxSdkClient client;
static enum phase phase;
static uint64_t binding;
static uint32_t group;
static uint32_t row;
static uint32_t revision[INFO_ID + 1u];
static z63_assets_state_t state[Z63_ASSETS_GROUPS];
static uint32_t available;
static z63_assets_change_t change;
static FxResult status;
static char status_text[64];

static void copy_text(char *out, const char *text)
{
    while ((*out++ = *text++) != '\0') {}
}

static void set_status(const char *text)
{
    copy_text(status_text, text);
}

static uint32_t group_of_row(uint32_t control)
{
    if (control == LOG_STATUS_ID || control == LOG_APPLY_ID || control == LOG_RESTORE_ID)
        return Z63_ASSETS_LOG;
    if (control == FONT_STATUS_ID || control == FONT_APPLY_ID || control == FONT_RESTORE_ID)
        return Z63_ASSETS_FONT;
    return Z63_ASSETS_MODEL;
}

static const char *log_text(void)
{
    if (!(available & (1u << Z63_ASSETS_LOG)))
        return "Log 服务不可用";
    if (state[Z63_ASSETS_LOG].state == 0u)
    return "Log：默认，N-Log 表已校验";
    if (state[Z63_ASSETS_LOG].state == 1u)
        return "Log：已激活，Log3G10 已装入";
    return "Log：消费者异常或损坏";
}

static const char *font_text(void)
{
    if (!(available & (1u << Z63_ASSETS_FONT)))
        return "字体服务不可用";
    if (state[Z63_ASSETS_FONT].state)
        return "字体：ZH_CN 已激活 (fid 2)";
    return "字体：默认 fid 2 表";
}

static const char *model_text(void)
{
    if (!(available & (1u << Z63_ASSETS_MODEL)))
        return "模型服务不可用";
    if (state[Z63_ASSETS_MODEL].state == Z63_ASSETS_STATE_ERR)
        return "模型：模型池未就绪";
    return "模型：池就绪，可用槽位操作";
}

static const char *info_text(void)
{
    if (!binding)
        return "C2.01 资产服务不可用";
    if (status == FX_BUSY)
        return "相机忙，请刷新后重试";
    if (status == FX_CAPABILITY)
    return "固件消费者不支持此操作";
    if (status == FX_INTEGRITY)
    return "固件前像或回读不匹配";
    if (status != FX_OK)
        return "操作被拒绝，查看回读状态";
    return status_text;
}

static FxResult publish(const FxServiceModule *api)
{
    FxUiControl control = {.abi = FX_PLATFORM_ABI, .bytes = sizeof(control), .id = row,
                           .parent = PAGE_ID, .flags = FX_UI_VISIBLE | FX_UI_ENABLED};
    if (row == PAGE_ID) {
        control.kind = FX_UI_PAGE;
        control.parent = 0u;
        copy_text(control.label, "Z63 资产");
    } else if (row == REFRESH_ID) {
        control.kind = FX_UI_ACTION;
        copy_text(control.label, "刷新资产状态");
    } else if (row == INFO_ID) {
        control.kind = FX_UI_DIALOG;
        copy_text(control.label, "资产状态");
        copy_text(control.text, info_text());
    } else if (row == LOG_STATUS_ID) {
        control.kind = FX_UI_DIALOG;
        copy_text(control.label, "Log 预载");
        copy_text(control.text, log_text());
    } else if (row == FONT_STATUS_ID) {
        control.kind = FX_UI_DIALOG;
        copy_text(control.label, "中文字体");
        copy_text(control.text, font_text());
    } else if (row == MODEL_STATUS_ID) {
        control.kind = FX_UI_DIALOG;
        copy_text(control.label, "主体模型");
        copy_text(control.text, model_text());
    } else {
        control.kind = FX_UI_ACTION;
        if (row == LOG_APPLY_ID)
            copy_text(control.label, "应用 Log3G10 别名");
        else if (row == LOG_RESTORE_ID)
        copy_text(control.label, "恢复默认 Log");
        else if (row == FONT_APPLY_ID)
            copy_text(control.label, "启用 ZH_CN.HIF");
        else if (row == FONT_RESTORE_ID)
        copy_text(control.label, "恢复默认字体");
        else if (row == MODEL_APPLY_ID)
            copy_text(control.label, "应用测试模型 744");
        else if (row == MODEL_RESTORE_ID)
            copy_text(control.label, "恢复模型 744");
        else
            copy_text(control.label, "卸载全部模型");
    }
    return fx_sdk_ui(&client, api, &control);
}

static void refresh(void)
{
    available = 0u;
    group = 0u;
    phase = binding ? READ : OPEN;
}

static void take_event(const FxServiceReply *reply)
{
    if (reply->bytes != sizeof(FxUiEvent))
        return;
    FxUiEvent event;
    for (size_t i = 0; i < sizeof(event); ++i)
        ((uint8_t *)&event)[i] = reply->data[i];
    if (event.control == REFRESH_ID && event.event == FX_INPUT_ACTIVATE &&
        event.reserved == revision[REFRESH_ID]) {
        status = FX_OK;
        set_status("相机状态已回读");
        refresh();
    } else if (event.event == FX_INPUT_ACTIVATE && event.control >= LOG_APPLY_ID &&
               event.control <= MODEL_UNLOAD_ID && event.reserved == revision[event.control]) {
        change.slot = Z63_ASSETS_SLOT_ANY;
        if (event.control == LOG_APPLY_ID)
            change.action = Z63_ASSETS_APPLY;
        else if (event.control == LOG_RESTORE_ID)
            change.action = Z63_ASSETS_RESTORE;
        else if (event.control == FONT_APPLY_ID)
            change.action = Z63_ASSETS_APPLY;
        else if (event.control == FONT_RESTORE_ID)
            change.action = Z63_ASSETS_RESTORE;
        else if (event.control == MODEL_APPLY_ID) {
            change.action = Z63_ASSETS_APPLY;
            change.slot = 2u;
        } else if (event.control == MODEL_RESTORE_ID) {
            change.action = Z63_ASSETS_RESTORE;
            change.slot = 2u;
        } else {
            change.action = Z63_ASSETS_UNLOAD;
        }
        group = group_of_row(event.control);
        phase = SET;
    }
}

static FxResult take_reply(const FxServiceReply *reply)
{
    const FxResult result = (FxResult)reply->result;
    switch (phase) {
    case OPEN:
        if (result == FX_OK && reply->value[0] && reply->value[1] == FX_BIND_DEVICE &&
            reply->value[2] == FX_CALL_DEVICE) {
            binding = reply->value[0];
        set_status("资产服务已绑定");
            refresh();
        } else {
            status = FX_CAPABILITY;
        set_status("资产服务不可用");
            row = PAGE_ID;
            phase = PUBLISH;
        }
        break;
    case READ:
        if (result == FX_OK && reply->bytes == sizeof(z63_assets_state_t)) {
            for (size_t i = 0; i < sizeof(z63_assets_state_t); ++i)
                ((uint8_t *)&state[group])[i] = reply->data[i];
            available |= 1u << group;
        } else {
            for (size_t i = 0; i < sizeof(state[group]); ++i)
                ((uint8_t *)&state[group])[i] = 0u;
            if (result == FX_OK)
                status = FX_INTEGRITY;
        }
        if (++group == Z63_ASSETS_GROUPS) {
            row = PAGE_ID;
            phase = PUBLISH;
        }
        break;
    case PUBLISH:
        if (result == FX_BUSY)
            break;
        if (result != FX_OK)
            return result;
        revision[row] = (uint32_t)reply->value[0];
        if (row++ == INFO_ID)
            phase = POLL;
        break;
    case POLL:
        if (result == FX_OK)
            take_event(reply);
        else if (result != FX_BUSY && result != FX_EMPTY)
            return result;
        break;
    case SET:
        status = result;
        if (status == FX_OK && reply->bytes == sizeof(z63_assets_state_t)) {
            for (size_t i = 0; i < sizeof(z63_assets_state_t); ++i)
                ((uint8_t *)&state[group])[i] = reply->data[i];
            available |= 1u << group;
            if (group == Z63_ASSETS_LOG)
        set_status(state[group].state ? "Log 别名已安装" : "默认 Log 已恢复");
            else if (group == Z63_ASSETS_FONT)
        set_status(state[group].state ? "中文字体已激活" : "默认字体已恢复");
            else
        set_status("模型状态已回读");
        } else if (status == FX_OK) {
            status = FX_INTEGRITY;
        }
        group = 0u;
        phase = READ;
        break;
    }
    return FX_OK;
}

int fenestra_module_entry(const FxModuleServices *base)
{
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if (!base || base->bytes != sizeof(FxServiceModule))
        return FX_ARGUMENT;
    const FxServiceModule *api = (const FxServiceModule *)base;
    if (api->service_abi != FX_SERVICE_ABI || !api->exchange ||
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
    if (phase == OPEN)
        return (int)fx_sdk_open(&client, api, FX_Z63_ASSETS_BINDING, FX_Z63_ASSETS_VERSION);
    if (phase == PUBLISH)
        return (int)publish(api);
    if (phase == POLL)
        return (int)fx_sdk_events(&client, api);

    if (phase == SET)
        return (int)fx_sdk_platform(&client, api, FX_BIND_CALL, binding, Z63_ASSETS_SET,
                                    group, &change, sizeof(change));
    return (int)fx_sdk_platform(&client, api, FX_BIND_CALL, binding, Z63_ASSETS_GET,
                                group, 0, 0u);
}
