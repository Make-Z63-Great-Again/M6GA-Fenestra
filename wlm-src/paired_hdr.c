/* Interactive paired-exposure switch with explicit ON/OFF retention/restore. */
#include "fenestra_sdk.h"
#include "b_interactive.h"
#include "b_menu2_toggle.h"

static BMenu2Toggle m2;
static const BMenu2Spec k_m2_spec = {
    .row_id = "pairedhd.gate",
    .gate_id = "paired_hdr",
    .place = FX_Z63_MENU_PLACE_CAT_PHOTO,
    .order = 15,
    .title_zh = u"双曝光 HDR",
    .title_en = u"Paired HDR",
    .help_zh = u"交替短长曝光合成视频",
    .help_en = u"Alternate short/long exposures",
};

#define PAIRED_BINDING "camera.video.paired_exposure"
#define PAIRED_CONFIG "A:/DCIM/100NCZ63/b_hdr.cfg"
#define PAIRED_MAGIC 0x48445231u

enum { PAIRED_STATUS = 0u, PAIRED_SET_ENABLED = 1u };
typedef struct {
    uint32_t expected_revision, enabled, reserved;
} PairedSet;
_Static_assert(sizeof(PairedSet) == 12u, "camera.video.paired_exposure SET ABI");

enum {
    PH_START, PH_OPEN_WAIT, PH_STATUS_WAIT, PH_CFG_LOAD_WAIT, PH_SET_WAIT,
    PH_CFG_SAVE_WAIT, PH_UI, PH_POLL
};
enum { STATUS_BOOT, STATUS_CONFIG_VERIFY, STATUS_USER_VERIFY, STATUS_REFRESH };

static FxSdkClient client;
static BInteractiveUi ui;
static BCardConfig config;
static uint64_t binding;
static uint32_t phase, status_job, retries;
static int ui_ready;
static volatile uint32_t revision, state, enabled, active, short_tv_us, long_tv_us;
static volatile uint32_t last_status, flags, target_enabled, reload, changed, last_result;

static int submit_status(const FxServiceModule *api, uint32_t job) {
    status_job = job;
    phase = PH_STATUS_WAIT;
    return b_status(&client, api, binding) == FX_OK ? 0 : -1;
}

static int submit_enabled(const FxServiceModule *api, uint32_t value,
                          uint32_t config_apply) {
    PairedSet set = {revision, value, 0u};
    target_enabled = value;
    reload = config_apply;
    retries = 0u;
    phase = PH_SET_WAIT;
    return b_call(&client, api, binding, PAIRED_SET_ENABLED,
                  &set, sizeof(set)) == FX_OK ? 0 : -1;
}

static int begin_ui(const FxServiceModule *api, int refresh) {
    if (b_ui_begin(&ui, &client, api, refresh) != 0) return -1;
    phase = PH_UI;
    return 0;
}

static int begin_status_ui(const FxServiceModule *api) {
    ui.option_value = enabled ? 1u : 0u;
    if (enabled)
        b_ui_status_2u(&ui, "开启；短 ", short_tv_us, " 长 ", long_tv_us);
    else
        b_ui_copy(ui.status_text, "关闭");
    return begin_ui(api, ui_ready);
}

static int process_ui_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control == B_UI_OPTION_ID && event->event == FX_INPUT_CHANGE) {
        if (event->value > 1u) return begin_status_ui(api);
        if (event->value == (enabled ? 1u : 0u)) {
            ui.option_value = enabled;
            return begin_status_ui(api);
        }
        if (active) {
            b_ui_copy(ui.status_text, "HDR 帧处理中，忙");
            return begin_ui(api, 1);
        }
        return submit_enabled(api, event->value, 0u);
    }
    if (event->control == B_UI_ACTION_ID && event->event == FX_INPUT_ACTIVATE)
        return submit_status(api, STATUS_REFRESH);
    return begin_ui(api, 1);
}

int fenestra_module_entry(const FxModuleServices *base) {
    const FxServiceModule *api = 0;
    int checked = b_client_check(base, &api);
    if (checked) return checked;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU |
                              FX_SDK_BINDING | FX_SDK_FILES;
    if ((api->capabilities & required) != required) return FX_CAPABILITY;

    if (!client.pending && bm2_step(&m2, api, &k_m2_spec)) return 0;

    static uint64_t retry_at;
    if (api->time_ms < retry_at) return 0;

    if (client.pending) {
        FxServiceReply reply;
        int taken = b_take(&client, api, &reply);
        if (!taken) return 0;
        if (taken < 0) return 3;
        last_result = reply.result;

        if (phase == PH_OPEN_WAIT) {
            if (reply.result == FX_CAPABILITY && !reply.value[0]) {
                retry_at = api->time_ms + 5000u;
                phase = PH_START;
                return 0;
            }
            if (reply.result != FX_OK || !reply.value[0]) return reply.result == FX_OK ? 4 : (int)reply.result;
            binding = reply.value[0];
            return submit_status(api, STATUS_BOOT);
        }
        if (phase == PH_STATUS_WAIT) {
            if (reply.result != FX_OK || reply.bytes < 32u) {
                b_ui_copy(ui.status_text, "包围曝光状态不可用");
                return begin_ui(api, ui_ready);
            }
            revision = b_u32(reply.data + 0u);
            state = b_u32(reply.data + 4u);
            enabled = b_u32(reply.data + 8u);
            active = b_u32(reply.data + 12u);
            short_tv_us = b_u32(reply.data + 16u);
            long_tv_us = b_u32(reply.data + 20u);
            last_status = b_u32(reply.data + 24u);
            flags = b_u32(reply.data + 28u);
            if (status_job == STATUS_BOOT) {
                ui.option_value = enabled ? 1u : 0u;
                if (enabled)
                    b_ui_status_2u(&ui, "开启；短 ", short_tv_us, " 长 ", long_tv_us);
                else b_ui_copy(ui.status_text, "关闭");
                phase = PH_CFG_LOAD_WAIT;
                if (b_cfg_start_load(&config, &client, api, PAIRED_CONFIG,
                                     PAIRED_MAGIC) != FX_OK) return 5;
                return 0;
            }
            if (status_job == STATUS_REFRESH) {
                b_ui_copy(ui.status_text, "状态已刷新");
                return begin_status_ui(api);
            }
            if (status_job == STATUS_CONFIG_VERIFY) {
                changed = (enabled ? 1u : 0u) == target_enabled ? 1u : 0u;
                b_ui_copy(ui.status_text, changed ? "已恢复保存的包围曝光" :
                                                  "保存的包围曝光未生效");
                return begin_status_ui(api);
            }
            changed = (enabled ? 1u : 0u) == target_enabled ? 1u : 0u;
            if (!changed) {
                b_ui_copy(ui.status_text, "包围曝光未生效");
                return begin_status_ui(api);
            }
            b_ui_copy(ui.status_text, "包围曝光已应用，保存中");
            phase = PH_CFG_SAVE_WAIT;
            if (b_cfg_start_save(&config, &client, api, target_enabled, 0u) != FX_OK) {
                b_ui_copy(ui.status_text, "已应用，无法保存");
                return begin_status_ui(api);
            }
            return 0;
        }
        if (phase == PH_CFG_LOAD_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            if (loaded && config.value0 <= 1u &&
                config.value0 != (enabled ? 1u : 0u) && !active) {
                b_ui_copy(ui.status_text, "正在恢复包围曝光");
                return submit_enabled(api, config.value0, 1u);
            }
            return begin_status_ui(api);
        }
        if (phase == PH_SET_WAIT) {
            if (reply.result == FX_BUSY && retries++ < 16u)
                return submit_enabled(api, target_enabled, reload);
            if (reply.result != FX_OK) {
                b_ui_copy(ui.status_text, "包围曝光操作失败");
                return submit_status(api, STATUS_REFRESH);
            }
            return submit_status(api, reload ? STATUS_CONFIG_VERIFY :
                                             STATUS_USER_VERIFY);
        }
        if (phase == PH_CFG_SAVE_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            b_ui_copy(ui.status_text, loaded ? "包围曝光已应用并保存" :
                                              "已应用，保存失败");
            return begin_status_ui(api);
        }
        if (phase == PH_UI) {
            int advanced = b_ui_advance(&ui, &client, api, &reply);
            if (advanced < 0) return 6;
            if (!advanced) return 0;
            ui_ready = 1;
            phase = PH_POLL;
        } else if (phase == PH_POLL) {
            FxUiEvent event;
            int fresh = b_ui_take_event(&ui, &reply, &event);
            if (fresh < 0) return 7;
            if (fresh > 0) return process_ui_event(api, &event);
        }
    }

    if (phase == PH_START) {
        b_ui_init(&ui, "包围曝光", FX_UI_SWITCH, "HDR 包围",
                  0, 0u, 0u, "刷新状态");
        phase = PH_OPEN_WAIT;
        if (fx_sdk_open(&client, api, PAIRED_BINDING, 1u) != FX_OK) return 8;
        return 0;
    }
    if (phase == PH_POLL && fx_sdk_events(&client, api) != FX_OK) return 9;
    return 0;
}
