#include "z63_menu_internal.h"
#include "fenestra_memory.h"
#include "fenestra_native_font.h"
#include "fenestra_native_menu.h"
#include "../fenestra_gate.h"
#include "../port.h"
#include "../port_version.h"
#include "../log_interlock.h"
#include "../save_diag.h"
#include "../../../card_boot_native.h"
#include "z63_menu_declare.h"

extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void);
extern void fx_z63_text_original(int32_t, int32_t, const uint16_t **, uint32_t *);
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);

static uint32_t append_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const uint16_t *src) {
    while (src && *src && pos + 1u < cap)
        dst[pos++] = *src++;
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_ascii_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const char *src) {
    while (src && *src && pos + 1u < cap)
        dst[pos++] = (uint16_t)(uint8_t)*src++;
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_u32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    char digits[12];
    uint32_t dlen = 0u;
    if (val == 0u) {
        digits[dlen++] = '0';
    } else {
        while (val > 0u && dlen < sizeof(digits)) {
            digits[dlen++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }
    while (dlen > 0u && pos + 1u < cap)
        dst[pos++] = (uint16_t)(uint8_t)digits[--dlen];
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_hex32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    static const char hex[] = "0123456789ABCDEF";
    for (uint32_t shift = 28u; shift < 32u && pos + 1u < cap; shift -= 4u)
        dst[pos++] = (uint16_t)hex[(val >> shift) & 0xfu];
    dst[pos] = 0u;
    return pos;
}

/* Override the stock tone badge on 0x116/0x117 using the plugin-declared
 * option label from place NATIVE_VIDEO_TONE. Zero feature names live here. */
static const uint16_t *declared_tone_badge(FxZ63PortState *owner, int32_t id) {
    if (!owner || (id != 0x30fc && id != 0x30ff))
        return 0;
    FxZ63Menu2Slot *slot = z63_menu2_place_slot(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE);
    if (!slot || slot->option_count < 2u || slot->value == 0u ||
        slot->value >= slot->option_count)
        return 0;
    uint32_t key = id == 0x30fc ? FX_Z63_LOG_TONE_KEY_PRORES : FX_Z63_LOG_TONE_KEY_H265;
    uint32_t tone = 0u;
    if (fx_z63_video_native_get(key, &tone) != 1u || tone != 2u)
        return 0;
    return slot->options[slot->value];
}

FX_WEAK_DECL(uint32_t, fx_z63_hot_ui, (void)); /* hot_load.c */

/* Same version as FX_ABOUT_VERSION_STRING in fenestra_about.h. */
#define FX_ABOUT_VERSION_U16 u"1.0.0"
/* PolyForm Noncommercial License 1.0.0; see LICENSE, EXCEPTIONS.md and NOTICE. */
#define FX_Z63_ABOUT_LICENSE u"PolyForm NC 1.0.0"

void fx_z63_menu_text(int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes) {
    /* Port-owned system UI strings only. Every plugin row resolves via z63_menu2_text(). */
    static const uint16_t title[] = u"扩展功能";
    static const uint16_t switch_txt[2][2][13] = {
        {u"扩展功能 总开关: 关闭", u"扩展功能 总开关: 开启"},
        {u"擴展功能 總開關: 關閉", u"擴展功能 總開關: 開啟"},
    };
    static const uint16_t dev_txt[2][2][10] = {
        {u"开发者模式: 关闭", u"开发者模式: 开启"},
        {u"开发者模式: 關閉", u"开发者模式: 開啟"},
    };
    static const uint16_t dev_gated_txt[2][20] = {
        u"开发者模式: 关闭 (需先开总开关)",
        u"开发者模式: 關閉 (需先開總開關)",
    };
    static const uint16_t status_on_prefix[2][5] = {u"状态: ", u"狀態: "};
    static const uint16_t status_plugin_unit[2][5] = {u" 个插件", u" 個插件"};
    static const uint16_t status_fail_suffix[2][5] = {u" 失败)", u" 失敗)"};
    static const uint16_t status_store_error[2][9] = {u"状态: 保存失败", u"狀態: 儲存失敗"};
    static const uint16_t status_custom_font[2][9] = {u" / 自定义字体", u" / 自訂字體"};
    static const uint16_t status_stock_font[2][8] = {u" / 默认字体", u" / 預設字體"};
    static const uint16_t status_off[2][15] = {
        u"状态: 已关闭 (默认模式)",
        u"狀態: 已關閉 (預設模式)",
    };
    static const uint16_t status_off_fail_prefix[2][18] = {
        u"状态: 已关闭 (回滚失败 0x",
        u"狀態: 已關閉 (回滾失敗 0x",
    };
    static const uint16_t restore_txt[2][7] = {u"恢复默认设置", u"恢復預設設定"};
    static const uint16_t empty_txt[2][8] = {u"无已加载的插件", u"無已載入的插件"};
    static const uint16_t back[2][2] = {u"", u""};
    static const uint16_t category_entry[4][2][8] = {
        {u"照片功能 >", u"相片功能 >"},
        {u"视频功能 >", u"短片功能 >"},
        {u"对焦与模型 >", u"對焦與模型 >"},
        {u"系统与调试 >", u"系統與偵錯 >"},
    };
    static const uint16_t category_title[4][2][6] = {
        {u"照片功能", u"相片功能"},
        {u"视频功能", u"短片功能"},
        {u"对焦与模型", u"對焦與模型"},
        {u"系统与调试", u"系統與偵錯"},
    };

    FxZ63MenuTextState text_state;
    FxZ63MenuTextState *state = fx_z63_menu_ready_state(&text_state) ? &text_state : 0;

    /* z63.menu v2 rows and dynamic lists own the text bank tail. */
    if (z63_menu2_text(language, id, text, bytes))
        return;

    if (state && ((id >= (int32_t)FENESTRA_TEXT && id < (int32_t)VIDEO_HELP_END) ||
                  id == (int32_t)DEV_MODE_TEXT || id == (int32_t)HOT_LOAD_TEXT ||
                  (id >= (int32_t)ABOUT_TEXT && id < (int32_t)ABOUT_TEXT_END) ||
                  (id >= (int32_t)FEATURE_HELP_TEXT_BASE && id < (int32_t)MAIN_HELP_TEXT_END))) {
        uint32_t li = language == 9 ? 1u : 0u;
        if (id >= (int32_t)ABOUT_TEXT && id < (int32_t)ABOUT_TEXT_END) {
            /* Entry, then the rows of the About page: label and help. The last
             * row repeats the Required Notice of the upstream project. One text
             * serves both Chinese settings because the menu font lacks most
             * of the traditional glyphs. */
            static uint16_t about_port_row[64];
            static uint16_t about_loader_row[64];
            static const uint16_t *const about[2u + ABOUT_ROWS * 2u] = {
                u"关于 Fenestra", u"查看版本、许可证和版权说明",
                about_port_row, u"当前 Z6III C2.01 Port 版本",
                u"Boot版本号: Fenestra " FX_ABOUT_VERSION_U16, u"相机扩展平台，不是原厂功能",
                about_loader_row, u"NOR 启动引导器版本",
                u"机型: Z6III C2.01", u"只适用于这个机型和固件版本",
                u"许可证: " FX_Z63_ABOUT_LICENSE, u"全文在项目的 LICENSE 文件",
                u"版权: Fenestra contributors", u"与 Nikon、RED 无关，未获其认可",
            };
            uint32_t about_idx = (uint32_t)id - ABOUT_TEXT;
            if (about_idx == 2u) {
                uint32_t pos = append_u16(about_port_row, 64u, 0u, u"Port版本号: ");
                (void)append_ascii_u16(about_port_row, 64u, pos, FX_Z63_PORT_VERSION);
            } else if (about_idx == 6u) {
                char lver[32];
                uint32_t llen = fx_z63_current_loader_version_str(lver, (uint32_t)sizeof(lver), 1);
                uint32_t pos = append_u16(about_loader_row, 64u, 0u, u"Loader版本号: ");
                if (llen)
                    (void)append_ascii_u16(about_loader_row, 64u, pos, lver);
                else
                    (void)append_u16(about_loader_row, 64u, pos, u"未知");
            }
            *text = about[about_idx];
        } else if (id >= (int32_t)FEATURE_HELP_TEXT_BASE && id < (int32_t)MAIN_HELP_TEXT_END) {
            static const uint16_t main_help[10u][2u][20u] = {
                {u"关闭会隐藏扩展并恢复默认行为", u"關閉即停用擴展，回到預設"},
                {u"允许电脑调试与写卡，重启自动关闭", u"允許電腦偵錯與寫卡，重啟自動關閉"},
                {u"", u""},
                {u"已加载的照片类插件开关", u"已載入的相片類插件開關"},
                {u"已加载的视频类插件开关", u"已載入的短片類插件開關"},
                {u"已加载的对焦类插件开关", u"已載入的對焦類插件開關"},
                {u"已加载的系统类插件开关", u"已載入的系統類插件開關"},
                {u"显示已加载插件数与字体状态", u"顯示已載入插件數與字體狀態"},
                {u"", u""},
                {u"关闭全部扩展并恢复默认设置", u"關閉全部擴展，恢復預設設定"},
            };
            /* FX_Z63_HOT_UI_*: the last line that was asked for, or its result. */
            static const uint16_t hot_help[6u][2u][20u] = {
                {u"不用重启，按开关和卡上文件更新", u"不用重啟，按開關和卡上档案更新"},
                {u"请稍候，重新进入本页看结果", u"请稍候，重新进入本页看结果"},
                {u"插件已更新，再按可再次更新", u"插件已更新，再按可再次更新"},
                {u"部分插件没有更新成功", u"部分插件没有更新成功"},
                {u"请重启相机以完成更新", u"请重啟相机以完成更新"},
                {u"现在不能更新，请停止录制后再试", u"现在不能更新，请停止錄製后再试"},
            };
            const uint32_t hot = FX_WEAK_HOOK_PRESENT(fx_z63_hot_ui) ? fx_z63_hot_ui() : 0u;
            uint32_t hid = (uint32_t)id - (uint32_t)FEATURE_HELP_TEXT_BASE;
            *text = hid == FEATURE_HELP_TEXT_COUNT + 8u ? hot_help[hot < 6u ? hot : 0u][li] :
                (hid >= FEATURE_HELP_TEXT_COUNT && hid - FEATURE_HELP_TEXT_COUNT < 10u)
                ? main_help[hid - FEATURE_HELP_TEXT_COUNT][li] : back[li];
        } else {
            switch (id) {
            case FENESTRA_TEXT:
                *text = title;
                break;
            case HOT_LOAD_TEXT: {
                /* FX_Z63_HOT_UI_* */
                static const uint16_t hot_title[6u][2u][16u] = {
                    {u"立即更新插件", u"立即更新插件"},
                    {u"更新插件: 已开始", u"更新插件: 已开始"},
                    {u"更新插件: 完成", u"更新插件: 完成"},
                    {u"更新插件: 部分失败", u"更新插件: 部分失败"},
                    {u"更新插件: 需要重启", u"更新插件: 需要重啟"},
                    {u"更新插件: 现在不能更新", u"更新插件: 现在不能更新"},
                };
                const uint32_t hot = FX_WEAK_HOOK_PRESENT(fx_z63_hot_ui) ? fx_z63_hot_ui() : 0u;
                *text = hot_title[hot < 6u ? hot : 0u][li];
                break;
            }
            case MASTER_SWITCH_TEXT: {
                int on = atomic_load_explicit(&state->owner->fenestra_master_on,
                                              memory_order_acquire) != 0u;
                *text = switch_txt[li][on ? 1u : 0u];
                break;
            }
            case DEV_MODE_TEXT: {
                int master_on = atomic_load_explicit(&state->owner->fenestra_master_on,
                                                     memory_order_acquire) != 0u;
                if (!master_on) {
                    *text = dev_gated_txt[li];
                } else {
                    int on = fx_z63_menu_dev_mode_enabled(state->owner) != 0u;
                    *text = dev_txt[li][on ? 1u : 0u];
                }
                break;
            }
            case MASTER_STATUS_TEXT: {
                const z63_fenestra_adapter_t *ad = &state->owner->fenestra_adapter;
                if (!atomic_load_explicit(&state->owner->fenestra_booted, memory_order_acquire)) {
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u, u"booted=0 init=");
                    pos = append_hex32(state->status_buf, 64u, pos, (uint32_t)ad->init_result);
                    pos = append_u16(state->status_buf, 64u, pos, u" write=");
                    (void)append_hex32(state->status_buf, 64u, pos, save ? save->rc : 0u);
                    *text = state->status_buf;
                    break;
                }
                if (ad->gate.last_result == Z63_GATE_ERR_STORE) {
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u, status_store_error[li]);
                    pos = append_u16(state->status_buf, 64u, pos, u" s");
                    pos = append_u32(state->status_buf, 64u, pos, save->step);
                    pos = append_u16(state->status_buf, 64u, pos, u" r");
                    (void)append_hex32(state->status_buf, 64u, pos, save->rc);
                    *text = state->status_buf;
                    break;
                }
                if (!ad->gate.master_on) {
                    uint32_t bad_mask = (uint32_t)ad->gate.failed_rollback_mask;
                    if (!bad_mask) {
                        *text = status_off[li];
                    } else {
                        uint32_t pos = append_u16(state->status_buf, 64u, 0u, status_off_fail_prefix[li]);
                        pos = append_hex32(state->status_buf, 64u, pos, bad_mask);
                        (void)append_u16(state->status_buf, 64u, pos, u")");
                        *text = state->status_buf;
                    }
                } else {
                    uint32_t loaded = 0u, failed = 0u;
                    fx_z63_menu_plugin_counts(state->owner, &loaded, &failed);
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u, status_on_prefix[li]);
                    pos = append_u32(state->status_buf, 64u, pos, loaded);
                    pos = append_u16(state->status_buf, 64u, pos, status_plugin_unit[li]);
                    if (failed > 0u) {
                        pos = append_u16(state->status_buf, 64u, pos, u" (");
                        pos = append_u32(state->status_buf, 64u, pos, failed);
                        pos = append_u16(state->status_buf, 64u, pos, status_fail_suffix[li]);
                    }
                    (void)append_u16(state->status_buf, 64u, pos,
                                     ad->font_armed ? status_custom_font[li] : status_stock_font[li]);
                    *text = state->status_buf;
                }
                break;
            }
            case RESTORE_FACTORY_TEXT:
                *text = restore_txt[li];
                break;
            case CAT_EMPTY_TEXT:
                *text = empty_txt[li];
                break;
            case CAT_PHOTO_TEXT:
                *text = category_entry[0u][li];
                break;
            case CAT_VIDEO_TEXT:
                *text = category_entry[1u][li];
                break;
            case CAT_FOCUS_TEXT:
                *text = category_entry[2u][li];
                break;
            case CAT_SYSTEM_TEXT:
                *text = category_entry[3u][li];
                break;
            case CAT_PHOTO_TITLE_TEXT:
                *text = category_title[0u][li];
                break;
            case CAT_VIDEO_TITLE_TEXT:
                *text = category_title[1u][li];
                break;
            case CAT_FOCUS_TITLE_TEXT:
                *text = category_title[2u][li];
                break;
            case CAT_SYSTEM_TITLE_TEXT:
                *text = category_title[3u][li];
                break;
            case TOGGLE_OFF_TEXT: {
                static const uint16_t opt_off[2][3] = {u"关闭", u"關閉"};
                *text = opt_off[li];
                break;
            }
            case TOGGLE_ON_TEXT: {
                static const uint16_t opt_on[2][3] = {u"开启", u"開啟"};
                *text = opt_on[li];
                break;
            }
            case BACK_TEXT:
            default:
                *text = back[li];
                break;
            }
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }

    const uint16_t *badge = declared_tone_badge(state ? state->owner : 0, id);
    if (badge) {
        *text = badge;
        uint32_t length = 0u;
        while (badge[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }

    fx_z63_text_original(language, id, text, bytes);
}
