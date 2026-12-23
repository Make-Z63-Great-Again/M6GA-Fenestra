/* Interactive color/LUT surface with real Log3G10 write and refresh. */
#include "fenestra_sdk.h"
#include "b_interactive.h"

#define SERVICES 4u
#define COLOR_OPTIONS 2u
#define COLOR_CONFIG "A:/DCIM/100NCZ63/b_col.cfg"
#define COLOR_MAGIC 0x434f4c31u

enum { COLOR_STATUS = 0u, COLOR_SET = 1u, COLOR_RESTORE = 2u };
typedef struct {
    uint32_t expected_revision, curve_id, colorspace, transfer, matrix, flags;
} VideoColorSet;
_Static_assert(sizeof(VideoColorSet) == 24u, "camera.video.color SET ABI");

static const char *const service_names[SERVICES] = {
    "camera.video.color",
    "camera.video.monitor_lut",
    "camera.video.noise",
    "camera.sensor.black_level"
};
static const uint8_t min_status_bytes[SERVICES] = {40u, 24u, 24u, 20u};
/* camera.video.color moved to the v2 transaction shell; the other
 * placeholder color services stay v1. */
static const uint32_t service_versions[SERVICES] = {2u, 1u, 1u, 1u};

enum {
    PH_START, PH_OPEN_WAIT, PH_STATUS_WAIT, PH_CFG_LOAD_WAIT, PH_SET_WAIT,
    PH_CFG_SAVE_WAIT, PH_UI, PH_POLL
};
enum { STATUS_BOOT, STATUS_CONFIG_VERIFY, STATUS_USER_VERIFY, STATUS_REFRESH };

static FxSdkClient client;
static BInteractiveUi ui;
static BCardConfig config;
static uint64_t bindings[SERVICES];
static uint32_t phase, status_job, status_svc, opening_svc, retries;
static int ui_ready;
static volatile uint32_t available_mask, observed[SERVICES][10];
static volatile uint32_t color_revision, color_writable, color_active, target_log;
static volatile uint32_t reload, changed, last_result;

static const char *const option_labels[COLOR_OPTIONS] = {
    "标准", "Log3G10"
};

static int submit_status(const FxServiceModule *api, uint32_t job) {
    status_job = job;
    status_svc = 0u;
    phase = PH_STATUS_WAIT;
    return b_status(&client, api, bindings[0]) == FX_OK ? 0 : -1;
}

static int submit_log(const FxServiceModule *api, uint32_t enabled,
                      uint32_t config_apply) {
    VideoColorSet set = {color_revision,
                         enabled ? 1u : 0u,
                         enabled ? 2u : 0u,
                         enabled ? 2u : 0u,
                         enabled ? 2u : 0u,
                         0u};
    target_log = enabled;
    reload = config_apply;
    retries = 0u;
    phase = PH_SET_WAIT;
    return b_call(&client, api, bindings[0], COLOR_SET,
                  &set, sizeof(set)) == FX_OK ? 0 : -1;
}

static int begin_ui(const FxServiceModule *api, int refresh) {
    if (b_ui_begin(&ui, &client, api, refresh) != 0) return -1;
    phase = PH_UI;
    return 0;
}

static int begin_status_ui(const FxServiceModule *api) {
    ui.option_value = color_active ? 1u : 0u;
    b_ui_status_2u(&ui, "绑定掩码 ", available_mask, " 日志 ", color_active);
    return begin_ui(api, ui_ready);
}

static int process_ui_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control == B_UI_OPTION_ID &&
        (event->event == FX_INPUT_CHANGE || event->event == FX_INPUT_ACCEPT)) {
        if (event->value >= COLOR_OPTIONS) return begin_status_ui(api);
        if (!color_writable) {
            b_ui_copy(ui.status_text, "录制中色彩只读");
            return begin_ui(api, 1);
        }
        if (event->value == (color_active ? 1u : 0u)) {
            ui.option_value = color_active;
            return begin_status_ui(api);
        }
        ui.option_value = event->value;
        return submit_log(api, event->value, 0u);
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

    if (client.pending) {
        FxServiceReply reply;
        int taken = b_take(&client, api, &reply);
        if (!taken) return 0;
        if (taken < 0) return 3;
        last_result = reply.result;

        if (phase == PH_OPEN_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) {
                ++opening_svc;
                if (opening_svc >= SERVICES) {
                    b_ui_copy(ui.status_text, "色彩服务不可用");
                    return begin_ui(api, 0);
                }
                phase = PH_OPEN_WAIT;
                if (fx_sdk_open(&client, api, service_names[opening_svc],
                                service_versions[opening_svc]) != FX_OK) return 4;
                return 0;
            }
            bindings[opening_svc] = reply.value[0];
            ++opening_svc;
            if (opening_svc < SERVICES) {
                phase = PH_OPEN_WAIT;
                if (fx_sdk_open(&client, api, service_names[opening_svc],
                                service_versions[opening_svc]) != FX_OK) return 5;
                return 0;
            }
            return submit_status(api, STATUS_BOOT);
        }
        if (phase == PH_STATUS_WAIT) {
            if (reply.result == FX_OK && reply.bytes >= min_status_bytes[status_svc]) {
                available_mask |= 1u << status_svc;
                uint32_t words = b_min_u32(reply.bytes / 4u, 10u);
                for (uint32_t i = 0u; i < words; ++i)
                    observed[status_svc][i] = b_u32(reply.data + i * 4u);
                if (status_svc == 0u) {
                    color_revision = observed[0][0];
                    color_writable = observed[0][2];
                    color_active = observed[0][3];
                }
            }
            ++status_svc;
            if (status_svc < SERVICES) {
                phase = PH_STATUS_WAIT;
                if (b_status(&client, api, bindings[status_svc]) != FX_OK) return 6;
                return 0;
            }
            if (status_job == STATUS_BOOT) {
                ui.option_value = color_active ? 1u : 0u;
                b_ui_status_2u(&ui, "绑定掩码 ", available_mask,
                               " 日志 ", color_active);
                phase = PH_CFG_LOAD_WAIT;
                if (b_cfg_start_load(&config, &client, api, COLOR_CONFIG,
                                     COLOR_MAGIC) != FX_OK) return 7;
                return 0;
            }
            if (status_job == STATUS_REFRESH) {
                b_ui_copy(ui.status_text, "色彩状态已刷新");
                return begin_status_ui(api);
            }
            if (status_job == STATUS_CONFIG_VERIFY) {
                changed = (color_active ? 1u : 0u) == target_log ? 1u : 0u;
                b_ui_copy(ui.status_text, changed ? "已恢复保存的日志色彩" :
                                                  "保存的日志色彩未生效");
                return begin_status_ui(api);
            }
            changed = (color_active ? 1u : 0u) == target_log ? 1u : 0u;
            if (!changed) {
                b_ui_copy(ui.status_text, "日志色彩未生效");
                return begin_status_ui(api);
            }
            b_ui_copy(ui.status_text, "日志色彩已应用，保存中");
            phase = PH_CFG_SAVE_WAIT;
            if (b_cfg_start_save(&config, &client, api, target_log, 0u) != FX_OK) {
                b_ui_copy(ui.status_text, "已应用，无法保存");
                return begin_status_ui(api);
            }
            return 0;
        }
        if (phase == PH_CFG_LOAD_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            if (loaded && config.value0 <= 1u &&
                config.value0 != (color_active ? 1u : 0u) && color_writable) {
                b_ui_copy(ui.status_text, "正在恢复日志色彩");
                return submit_log(api, config.value0, 1u);
            }
            return begin_status_ui(api);
        }
        if (phase == PH_SET_WAIT) {
            if (reply.result == FX_BUSY && retries++ < 16u)
                return submit_log(api, target_log, reload);
            if (reply.result != FX_OK) {
                b_ui_copy(ui.status_text, "日志色彩操作失败");
                return submit_status(api, STATUS_REFRESH);
            }
            return submit_status(api, reload ? STATUS_CONFIG_VERIFY :
                                             STATUS_USER_VERIFY);
        }
        if (phase == PH_CFG_SAVE_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            b_ui_copy(ui.status_text, loaded ? "日志色彩已应用并保存" :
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
        b_ui_init(&ui, "视频色彩/LUT", FX_UI_CHOICE, "色彩变换",
                  option_labels, COLOR_OPTIONS, 0u, "全部刷新");
        opening_svc = 0u;
        phase = PH_OPEN_WAIT;
        if (fx_sdk_open(&client, api, service_names[0], service_versions[0]) != FX_OK) return 10;
        return 0;
    }
    if (phase == PH_POLL && fx_sdk_events(&client, api) != FX_OK) return 11;
    return 0;
}
