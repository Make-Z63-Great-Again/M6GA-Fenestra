/* Gyro sidecar status page. The Port records <clip>.gcsv beside each video
 * while the gyro_gcsv feature is on; this page only reads its counters. */
#include "fenestra_sdk.h"
#include "b_interactive.h"

#define GYRO_BINDING "camera.motion.gyro"
#define GYRO_STATUS 0u

enum { PH_START, PH_OPEN_WAIT, PH_STATUS_WAIT, PH_UI, PH_POLL };

static FxSdkClient client;
static BInteractiveUi ui;
static uint64_t binding;
static uint32_t phase, auto_delay;
static int ui_ready;
static volatile uint32_t last_result;
static volatile uint32_t clips_done, rows, recording, last_error;

static int submit_status(const FxServiceModule *api) {
    phase = PH_STATUS_WAIT;
    return b_status(&client, api, binding) == FX_OK ? 0 : -1;
}

static int begin_ui(const FxServiceModule *api, int refresh) {
    if (b_ui_begin(&ui, &client, api, refresh) != 0) return -1;
    phase = PH_UI;
    return 0;
}

static int process_ui_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control == B_UI_ACTION_ID && event->event == FX_INPUT_ACTIVATE) {
        auto_delay = 0u;
        return submit_status(api);
    }
    return begin_ui(api, 1);
}

int fenestra_module_entry(const FxModuleServices *base) {
    const FxServiceModule *api = 0;
    int checked = b_client_check(base, &api);
    if (checked) return checked;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required) return FX_CAPABILITY;

    /* The feature switch can be off; retry the OPEN until it is armed. */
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
            if (reply.result != FX_OK || !reply.value[0])
                return reply.result == FX_OK ? 4 : (int)reply.result;
            binding = reply.value[0];
            return submit_status(api);
        }
        if (phase == PH_STATUS_WAIT) {
            if (reply.result != FX_OK || reply.bytes < 16u) {
                b_ui_copy(ui.status_text, "陀螺仪状态不可用");
                auto_delay = 64u;
                return begin_ui(api, ui_ready);
            }
            clips_done = b_u32(reply.data + 0u);
            rows = b_u32(reply.data + 4u);
            recording = b_u32(reply.data + 8u);
            last_error = b_u32(reply.data + 12u);
            if (last_error) {
                b_ui_status_u32(&ui, "写入错误 ", last_error);
            } else {
                b_ui_status_2u(&ui, recording ? "录制中 " : "已导出 ", clips_done,
                               " 段，本段 ", rows);
            }
            auto_delay = 64u;
            return begin_ui(api, ui_ready);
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
            if (auto_delay) {
                --auto_delay;
                return 0;
            }
            return submit_status(api);
        }
    }

    if (phase == PH_START) {
        static const char *const options[] = {"开"};
        b_ui_init(&ui, "陀螺仪导出", FX_UI_SWITCH, "自动导出",
                  options, 1u, 1u, "立即刷新");
        phase = PH_OPEN_WAIT;
        if (fx_sdk_open(&client, api, GYRO_BINDING, 1u) != FX_OK) return 10;
        return 0;
    }
    if (phase == PH_POLL && fx_sdk_events(&client, api) != FX_OK) return 11;
    return 0;
}
