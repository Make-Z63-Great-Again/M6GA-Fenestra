/* Interactive AI model page: truthful slot request plus real stock restore. */
#include "fenestra_sdk.h"
#include "b_interactive.h"

#define AI_BINDING "camera.ai.model"
#define AI_STATUS 0u
#define AI_SWAP 4u
#define AI_RESTORE_STOCK 5u
#define AI_OPTIONS 3u

typedef struct {
    uint32_t expected_revision, slot, flags;
} AiSwap;
_Static_assert(sizeof(AiSwap) == 12u, "camera.ai.model SWAP ABI");

enum { PH_START, PH_OPEN_WAIT, PH_STATUS_WAIT, PH_ACTION_WAIT, PH_UI, PH_POLL };
enum { STATUS_BOOT, STATUS_REFRESH };

static FxSdkClient client;
static BInteractiveUi ui;
static uint64_t binding;
static uint32_t phase, retries;
static int ui_ready;
static volatile uint32_t revision, pool_id, pool_bytes, used_bytes;
static volatile uint32_t active_slot, state, target_slot, action_note, last_result;

static const char *const slot_labels[AI_OPTIONS] = {
    "默认", "槽位1", "槽位2"
};

static int submit_status(const FxServiceModule *api) {
    phase = PH_STATUS_WAIT;
    return b_status(&client, api, binding) == FX_OK ? 0 : -1;
}

static int submit_action(const FxServiceModule *api, uint32_t slot) {
    target_slot = slot;
    retries = 0u;
    action_note = slot == 0u ? 1u : 2u;
    phase = PH_ACTION_WAIT;
    if (slot == 0u)
        return b_call(&client, api, binding, AI_RESTORE_STOCK, 0, 0u) == FX_OK ? 0 : -1;
    AiSwap swap = {revision, slot - 1u, 0u};
    return b_call(&client, api, binding, AI_SWAP, &swap, sizeof(swap)) == FX_OK ? 0 : -1;
}

static int begin_ui(const FxServiceModule *api, int refresh) {
    if (b_ui_begin(&ui, &client, api, refresh) != 0) return -1;
    phase = PH_UI;
    return 0;
}

static int begin_status_ui(const FxServiceModule *api) {
    ui.option_value = active_slot == 0xffffffffu ? 0u :
                      active_slot < 2u ? active_slot + 1u : 0u;
    b_ui_status_2u(&ui, "模型池 ", pool_bytes, " 字节；槽位 ", active_slot);
    return begin_ui(api, ui_ready);
}

static int process_ui_event(const FxServiceModule *api, const FxUiEvent *event) {
    if (event->control == B_UI_OPTION_ID &&
        (event->event == FX_INPUT_CHANGE || event->event == FX_INPUT_ACCEPT)) {
        if (event->value >= AI_OPTIONS) return begin_status_ui(api);
        ui.option_value = event->value;
        return submit_action(api, event->value);
    }
    if (event->control == B_UI_ACTION_ID && event->event == FX_INPUT_ACTIVATE) {
        ui.option_value = 0u;
        return submit_action(api, 0u);
    }
    return begin_ui(api, 1);
}

int fenestra_module_entry(const FxModuleServices *base) {
    const FxServiceModule *api = 0;
    int checked = b_client_check(base, &api);
    if (checked) return checked;
    const uint32_t required = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    if ((api->capabilities & required) != required) return FX_CAPABILITY;

    if (client.pending) {
        FxServiceReply reply;
        int taken = b_take(&client, api, &reply);
        if (!taken) return 0;
        if (taken < 0) return 3;
        last_result = reply.result;

        if (phase == PH_OPEN_WAIT) {
            if (reply.result != FX_OK || !reply.value[0]) return reply.result == FX_OK ? 4 : (int)reply.result;
            binding = reply.value[0];
            return submit_status(api);
        }
        if (phase == PH_STATUS_WAIT) {
            if (reply.result != FX_OK || reply.bytes < 32u) {
                b_ui_copy(ui.status_text, "AI 状态不可用");
                return begin_ui(api, ui_ready);
            }
            revision = b_u32(reply.data + 0u);
            pool_id = b_u32(reply.data + 4u);
            pool_bytes = b_u32(reply.data + 8u);
            used_bytes = b_u32(reply.data + 12u);
            active_slot = b_u32(reply.data + 16u);
            state = b_u32(reply.data + 20u);
            ui.option_value = active_slot == 0xffffffffu ? 0u :
                              active_slot < 2u ? active_slot + 1u : 0u;
            b_ui_status_2u(&ui, "模型池 ", pool_bytes, " 字节；槽位 ", active_slot);
            if (action_note == 2u)
        b_ui_copy(ui.status_text, "槽位不可用，保留默认");
            else if (action_note == 1u)
        b_ui_copy(ui.status_text, "已恢复默认模型");
            return begin_ui(api, ui_ready);
        }
        if (phase == PH_ACTION_WAIT) {
            if (reply.result == FX_BUSY && retries++ < 16u)
                return submit_action(api, target_slot);
            if (reply.result == FX_CAPABILITY) {
                b_ui_copy(ui.status_text, "槽位不可用，未加载模型");
                return submit_status(api);
            }
            if (reply.result != FX_OK) {
                b_ui_copy(ui.status_text, "AI 操作失败");
                return submit_status(api);
            }
            return submit_status(api);
        }
        if (phase == PH_UI) {
            int advanced = b_ui_advance(&ui, &client, api, &reply);
            if (advanced < 0) return 5;
            if (!advanced) return 0;
            ui_ready = 1;
            phase = PH_POLL;
        } else if (phase == PH_POLL) {
            FxUiEvent event;
            int fresh = b_ui_take_event(&ui, &reply, &event);
            if (fresh < 0) return 6;
            if (fresh > 0) return process_ui_event(api, &event);
        }
    }

    if (phase == PH_START) {
        b_ui_init(&ui, "AI 模型", FX_UI_CHOICE, "目标槽位",
    slot_labels, AI_OPTIONS, 0u, "恢复默认");
        phase = PH_OPEN_WAIT;
        if (fx_sdk_open(&client, api, AI_BINDING, 1u) != FX_OK) return 7;
        return 0;
    }
    if (phase == PH_POLL && fx_sdk_events(&client, api) != FX_OK) return 8;
    return 0;
}
