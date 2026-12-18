/* Interactive ProRes grade choice with monitor/session readback and restore. */
#include "fenestra_sdk.h"
#include "b_interactive.h"

#define CONTROLS_BINDING "camera.video.controls"
#define PRORES_BINDING "camera.video.codec_prores"
#define SESSION_BINDING "camera.video.record_session"
#define PRORES_CONFIG "A:/DCIM/100NCZ63/b_pro.cfg"
#define PRORES_MAGIC 0x50525231u
#define PRORES_OPTIONS 4u

enum { PRORES_STATUS = 0u, PRORES_SET = 1u };
typedef struct {
    uint32_t expected_revision, grade, rate, flags;
} ProResSet;
_Static_assert(sizeof(ProResSet) == 16u, "camera.video.codec_prores SET ABI");

enum {
    PH_START, PH_OPEN_CTRL_WAIT, PH_OPEN_PRORES_WAIT, PH_OPEN_SESSION_WAIT,
    PH_STATUS_WAIT, PH_CFG_LOAD_WAIT, PH_SET_WAIT, PH_CFG_SAVE_WAIT,
    PH_UI, PH_POLL
};
enum { STATUS_BOOT, STATUS_CONFIG_VERIFY, STATUS_USER_VERIFY, STATUS_REFRESH };

static FxSdkClient client;
static BInteractiveUi ui;
static BCardConfig config;
static uint64_t controls_binding, prores_binding, session_binding;
static uint32_t phase, status_job, status_svc, retries;
static int ui_ready;
static volatile uint32_t controls_revision, monitor_level, monitor_writable;
static volatile uint32_t revision, writable, grade, rate, active, limits_mask;
static volatile uint32_t session_phase, slot_count, slot_bytes, target_grade;
static volatile uint32_t reload, changed, last_result;

static const char *const grade_labels[PRORES_OPTIONS] = {
    "等级 0", "等级 1", "等级 2", "等级 3"
};

static int submit_status(const FxServiceModule *api, uint32_t job) {
    status_job = job;
    status_svc = 0u;
    phase = PH_STATUS_WAIT;
    return b_status(&client, api, controls_binding) == FX_OK ? 0 : -1;
}

static int submit_grade(const FxServiceModule *api, uint32_t value,
                        uint32_t config_apply) {
    ProResSet set = {revision, value, rate, 0u};
    target_grade = value;
    reload = config_apply;
    retries = 0u;
    phase = PH_SET_WAIT;
    return b_call(&client, api, prores_binding, PRORES_SET,
                  &set, sizeof(set)) == FX_OK ? 0 : -1;
}

static int begin_ui(const FxServiceModule *api, int refresh) {
    if (b_ui_begin(&ui, &client, api, refresh) != 0) return -1;
    phase = PH_UI;
    return 0;
}

static void status_text(void) {
    b_ui_status_2u(&ui, "等级", grade, " 监", monitor_level);
    b_ui_append_u32(&ui, " 会话", session_phase);
}

static int begin_status_ui(const FxServiceModule *api) {
    ui.option_value = grade < PRORES_OPTIONS ? grade : 0u;
    status_text();
    return begin_ui(api, ui_ready);
}

static int process_ui_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control == B_UI_OPTION_ID &&
        (event->event == FX_INPUT_CHANGE || event->event == FX_INPUT_ACCEPT)) {
        if (event->value >= PRORES_OPTIONS) return begin_status_ui(api);
        if (!writable || active) {
            b_ui_copy(ui.status_text, "ProRes 启用时只读");
            return begin_ui(api, 1);
        }
        if (event->value == grade) {
            ui.option_value = grade;
            return begin_status_ui(api);
        }
        ui.option_value = event->value;
        return submit_grade(api, event->value, 0u);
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

        if (phase == PH_OPEN_CTRL_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) return reply.result == FX_OK ? 4 : (int)reply.result;
            controls_binding = reply.value[0];
            phase = PH_OPEN_PRORES_WAIT;
            if (fx_sdk_open(&client, api, PRORES_BINDING, 1u) != FX_OK) return 5;
            return 0;
        }
        if (phase == PH_OPEN_PRORES_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) return 6;
            prores_binding = reply.value[0];
            phase = PH_OPEN_SESSION_WAIT;
            if (fx_sdk_open(&client, api, SESSION_BINDING, 1u) != FX_OK) return 7;
            return 0;
        }
        if (phase == PH_OPEN_SESSION_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) {
                b_ui_copy(ui.status_text, "录制会话不可用");
                return begin_ui(api, 0);
            }
            session_binding = reply.value[0];
            return submit_status(api, STATUS_BOOT);
        }
        if (phase == PH_STATUS_WAIT) {
            uint64_t next_binding = 0u;
            if (status_svc == 0u) {
                if (reply.result == FX_OK && reply.bytes >= 20u) {
                    controls_revision = b_u32(reply.data + 0u);
                    monitor_level = reply.data[12];
                    monitor_writable = b_u32(reply.data + 8u);
                }
                ++status_svc;
                next_binding = prores_binding;
            } else if (status_svc == 1u) {
                if (reply.result == FX_OK && reply.bytes >= 36u) {
                    revision = b_u32(reply.data + 0u);
                    writable = b_u32(reply.data + 4u);
                    grade = b_u32(reply.data + 12u);
                    rate = b_u32(reply.data + 16u);
                    limits_mask = b_u32(reply.data + 24u);
                    active = b_u32(reply.data + 28u);
                }
                ++status_svc;
                next_binding = session_binding;
            } else {
                if (reply.result == FX_OK && reply.bytes >= 32u) {
                    session_phase = b_u32(reply.data + 0u);
                    slot_count = b_u32(reply.data + 8u);
                    slot_bytes = b_u32(reply.data + 12u);
                }
                if (status_job == STATUS_BOOT) {
                    ui.option_value = grade < PRORES_OPTIONS ? grade : 0u;
                    status_text();
                    phase = PH_CFG_LOAD_WAIT;
                    if (b_cfg_start_load(&config, &client, api, PRORES_CONFIG,
                                         PRORES_MAGIC) != FX_OK) return 8;
                    return 0;
                }
                if (status_job == STATUS_REFRESH) {
                    b_ui_copy(ui.status_text, "状态已刷新");
                    return begin_status_ui(api);
                }
                if (status_job == STATUS_CONFIG_VERIFY) {
                    changed = grade == target_grade ? 1u : 0u;
                    b_ui_copy(ui.status_text, changed ? "已恢复保存的 ProRes 等级" :
                                                      "保存的等级未生效");
                    return begin_status_ui(api);
                }
                changed = grade == target_grade ? 1u : 0u;
                if (!changed) {
                    b_ui_copy(ui.status_text, "ProRes 等级未生效");
                    return begin_status_ui(api);
                }
                b_ui_copy(ui.status_text, "等级已应用，保存中");
                phase = PH_CFG_SAVE_WAIT;
                if (b_cfg_start_save(&config, &client, api, grade, 0u) != FX_OK) {
                    b_ui_copy(ui.status_text, "已应用，无法保存");
                    return begin_status_ui(api);
                }
                return 0;
            }
            if (b_status(&client, api, next_binding) != FX_OK) return 9;
            return 0;
        }
        if (phase == PH_CFG_LOAD_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            if (loaded && config.value0 < PRORES_OPTIONS &&
                config.value0 != grade && writable && !active) {
                b_ui_copy(ui.status_text, "正在恢复 ProRes 等级");
                return submit_grade(api, config.value0, 1u);
            }
            return begin_status_ui(api);
        }
        if (phase == PH_SET_WAIT) {
            if (reply.result == FX_BUSY && retries++ < 16u)
                return submit_grade(api, target_grade, reload);
            if (reply.result != FX_OK) {
                b_ui_copy(ui.status_text, "ProRes 等级被拒绝");
                return submit_status(api, STATUS_REFRESH);
            }
            return submit_status(api, reload ? STATUS_CONFIG_VERIFY :
                                             STATUS_USER_VERIFY);
        }
        if (phase == PH_CFG_SAVE_WAIT) {
            int loaded = 0;
            if (!b_cfg_step(&config, &client, api, &reply, &loaded)) return 0;
            b_ui_copy(ui.status_text, loaded ? "等级已应用并保存" :
                                              "已应用，保存失败");
            return begin_status_ui(api);
        }
        if (phase == PH_UI) {
            int advanced = b_ui_advance(&ui, &client, api, &reply);
            if (advanced < 0) return 10;
            if (!advanced) return 0;
            ui_ready = 1;
            phase = PH_POLL;
        } else if (phase == PH_POLL) {
            FxUiEvent event;
            int fresh = b_ui_take_event(&ui, &reply, &event);
            if (fresh < 0) return 11;
            if (fresh > 0) return process_ui_event(api, &event);
        }
    }

    if (phase == PH_START) {
        b_ui_init(&ui, "ProRes", FX_UI_CHOICE, "ProRes 等级",
                  grade_labels, PRORES_OPTIONS, 0u, "刷新状态");
        phase = PH_OPEN_CTRL_WAIT;
        if (fx_sdk_open(&client, api, CONTROLS_BINDING, 1u) != FX_OK) return 12;
        return 0;
    }
    if (phase == PH_POLL && fx_sdk_events(&client, api) != FX_OK) return 13;
    return 0;
}
