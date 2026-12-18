/* Interactive N-RAW tier choice with sensor-window readback and card restore. */
#include "fenestra_sdk.h"
#include "b_interactive.h"

#define RAW_BINDING "camera.video.codec_nraw"
#define WINDOW_BINDING "camera.sensor.window"
#define RAW_CONFIG "A:/DCIM/100NCZ63/b_nraw.cfg"
#define RAW_MAGIC 0x4e523236u
#define RAW_OPTIONS 4u

enum { RAW_STATUS = 0u, RAW_SET = 1u };
enum { WINDOW_STATUS = 0u };
typedef struct {
    uint32_t expected_revision, tier, crop_w, crop_h, flags, reserved;
} RawSet;
_Static_assert(sizeof(RawSet) == 24u, "camera.video.codec_nraw SET ABI");

enum {
    PH_START, PH_OPEN_RAW_WAIT, PH_OPEN_WINDOW_WAIT, PH_RAW_STATUS_WAIT,
    PH_WINDOW_STATUS_WAIT, PH_CFG_LOAD_WAIT, PH_SET_WAIT, PH_CFG_SAVE_WAIT,
    PH_UI, PH_POLL
};
enum { STATUS_BOOT, STATUS_CONFIG_VERIFY, STATUS_USER_VERIFY, STATUS_REFRESH };

static FxSdkClient client;
static BInteractiveUi ui;
static BCardConfig config;
static uint64_t raw_binding, window_binding;
static uint32_t phase, status_job, retries;
static int ui_ready;
static volatile uint32_t revision, readable, writable, observed_tier;
static volatile uint32_t target_tier, reload, changed;
static volatile uint32_t window_revision, window_writable, window_x, window_y;
static volatile uint32_t window_w, window_h, window_applied, last_result;

static const char *const tier_labels[RAW_OPTIONS] = {
    "基础", "精细", "标准", "高画质"
};

static int submit_raw_status(const FxServiceModule *api, uint32_t job) {
    status_job = job;
    phase = PH_RAW_STATUS_WAIT;
    return b_status(&client, api, raw_binding) == FX_OK ? 0 : -1;
}

static int submit_window_status(const FxServiceModule *api) {
    phase = PH_WINDOW_STATUS_WAIT;
    return b_status(&client, api, window_binding) == FX_OK ? 0 : -1;
}

static int submit_tier(const FxServiceModule *api, uint32_t tier, uint32_t config_apply) {
    RawSet set = {revision, tier, 0u, 0u, 0u, 0u};
    target_tier = tier;
    reload = config_apply;
    retries = 0u;
    phase = PH_SET_WAIT;
    return b_call(&client, api, raw_binding, RAW_SET, &set, sizeof(set)) == FX_OK ? 0 : -1;
}

static int begin_ui(const FxServiceModule *api, int refresh) {
    if (b_ui_begin(&ui, &client, api, refresh) != 0) return -1;
    phase = PH_UI;
    return 0;
}

static void status_text(void) {
    b_ui_status_2u(&ui, "档位 ", observed_tier, " 窗口宽 ", window_w);
}

static int begin_status_ui(const FxServiceModule *api) {
    ui.option_value = observed_tier < RAW_OPTIONS ? observed_tier : 0u;
    status_text();
    return begin_ui(api, ui_ready);
}

static int process_ui_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control == B_UI_OPTION_ID &&
        (event->event == FX_INPUT_CHANGE || event->event == FX_INPUT_ACCEPT)) {
        if (event->value >= RAW_OPTIONS) return begin_status_ui(api);
        if (!writable) {
            b_ui_copy(ui.status_text, "录制中只读");
            return begin_ui(api, 1);
        }
        if (event->value == observed_tier) {
            ui.option_value = observed_tier;
            return begin_status_ui(api);
        }
        ui.option_value = event->value;
        return submit_tier(api, event->value, 0u);
    }
    if (event->control == B_UI_ACTION_ID && event->event == FX_INPUT_ACTIVATE)
        return submit_raw_status(api, STATUS_REFRESH);
    return begin_ui(api, 1);
}

int fenestra_module_entry(const FxModuleServices *base) {
    const FxServiceModule *api = 0;
    int checked = b_client_check(base, &api);
    if (checked) return checked;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU |
                              FX_SDK_BINDING | FX_SDK_FILES;
    if ((api->capabilities & required) != required) return FX_CAPABILITY;

    if (client.pending) {
        FxServiceReply reply;
        int taken = b_take(&client, api, &reply);
        if (!taken) return 0;
        if (taken < 0) return 3;
        last_result = reply.result;

        if (phase == PH_OPEN_RAW_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) return reply.result == FX_OK ? 4 : (int)reply.result;
            raw_binding = reply.value[0];
            phase = PH_OPEN_WINDOW_WAIT;
            if (fx_sdk_open(&client, api, WINDOW_BINDING, 1u) != FX_OK) return 5;
            return 0;
        }
        if (phase == PH_OPEN_WINDOW_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) {
                b_ui_copy(ui.status_text, "传感器窗口不可用");
                return begin_ui(api, 0);
            }
            window_binding = reply.value[0];
            return submit_raw_status(api, STATUS_BOOT);
        }
        if (phase == PH_RAW_STATUS_WAIT) {
            if (reply.result != FX_OK || reply.bytes < 72u) {
                b_ui_copy(ui.status_text, "N-RAW 状态不可用");
                return begin_ui(api, ui_ready);
            }
            revision = b_u32(reply.data + 0u);
            readable = b_u32(reply.data + 4u);
            writable = b_u32(reply.data + 8u);
            observed_tier = b_u32(reply.data + 12u);
            if (status_job == STATUS_BOOT || status_job == STATUS_REFRESH)
                return submit_window_status(api);
            if (status_job == STATUS_CONFIG_VERIFY) {
                b_ui_copy(ui.status_text, "已恢复保存的 N-RAW 档位");
                changed = observed_tier == target_tier ? 1u : 0u;
                return begin_status_ui(api);
            }
            changed = observed_tier == target_tier ? 1u : 0u;
            if (!changed) {
                b_ui_copy(ui.status_text, "N-RAW 设置被拒绝");
                return begin_status_ui(api);
            }
            b_ui_copy(ui.status_text, "档位已应用，保存中");
            phase = PH_CFG_SAVE_WAIT;
            if (b_cfg_start_save(&config, &client, api, observed_tier, 0u) != FX_OK) {
                b_ui_copy(ui.status_text, "已应用，无法保存");
                return begin_status_ui(api);
            }
            return 0;
        }
        if (phase == PH_WINDOW_STATUS_WAIT) {
            if (reply.result == FX_OK && reply.bytes >= 28u) {
                window_revision = b_u32(reply.data + 0u);
                window_writable = b_u32(reply.data + 4u);
                window_x = b_u32(reply.data + 8u);
                window_y = b_u32(reply.data + 12u);
                window_w = b_u32(reply.data + 16u);
                window_h = b_u32(reply.data + 20u);
                window_applied = b_u32(reply.data + 24u);
            }
            if (status_job == STATUS_BOOT) {
                ui.option_value = observed_tier < RAW_OPTIONS ? observed_tier : 0u;
                status_text();
                phase = PH_CFG_LOAD_WAIT;
                if (b_cfg_start_load(&config, &client, api, RAW_CONFIG,
                                     RAW_MAGIC) != FX_OK) return 7;
                return 0;
            }
            return begin_status_ui(api);
        }
        if (phase == PH_CFG_LOAD_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            if (loaded && config.value0 < RAW_OPTIONS &&
                config.value0 != observed_tier && writable) {
                b_ui_copy(ui.status_text, "正在恢复 N-RAW 档位");
                return submit_tier(api, config.value0, 1u);
            }
            return begin_status_ui(api);
        }
        if (phase == PH_SET_WAIT) {
            if (reply.result == FX_BUSY && retries++ < 16u)
                return submit_tier(api, target_tier, reload);
            if (reply.result != FX_OK) {
                b_ui_copy(ui.status_text, "N-RAW 设置失败");
                return submit_raw_status(api, STATUS_REFRESH);
            }
            return submit_raw_status(api, reload ? STATUS_CONFIG_VERIFY :
                                               STATUS_USER_VERIFY);
        }
        if (phase == PH_CFG_SAVE_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            b_ui_copy(ui.status_text, loaded ? "档位已应用并保存" :
                                              "已应用，保存失败");
            return begin_status_ui(api);
        }
        if (phase == PH_UI) {
            int advanced = b_ui_advance(&ui, &client, api, &reply);
            if (advanced < 0) return 8;
            if (!advanced) return 0;
            ui_ready = 1;
            phase = PH_POLL;
        } else if (phase == PH_POLL) {
            FxUiEvent event;
            int fresh = b_ui_take_event(&ui, &reply, &event);
            if (fresh < 0) return 9;
            if (fresh > 0) return process_ui_event(api, &event);
        }
    }

    if (phase == PH_START) {
        b_ui_init(&ui, "N-RAW", FX_UI_CHOICE, "档位", tier_labels,
                  RAW_OPTIONS, 0u, "刷新状态");
        phase = PH_OPEN_RAW_WAIT;
        if (fx_sdk_open(&client, api, RAW_BINDING, 1u) != FX_OK) return 10;
        return 0;
    }
    if (phase == PH_POLL && fx_sdk_events(&client, api) != FX_OK) return 11;
    return 0;
}
