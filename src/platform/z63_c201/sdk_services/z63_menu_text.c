#include "z63_menu_internal.h"
#include "fenestra_memory.h"
#include "fenestra_native_font.h"
#include "fenestra_native_menu.h"
#include "../fenestra_gate.h"
#include "../port.h"
#include "../prores.h"
#include "../nlog_nr_runtime.h"
#include "../save_diag.h"
#include "../../../card_boot_native.h"
#include "z63_menu_declare.h"
#include "z63_video_color.h"

extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void);
extern void fx_z63_text_original(int32_t, int32_t, const uint16_t **, uint32_t *);
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);

static uint32_t append_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const uint16_t *src) {
    while (src && *src && pos + 1u < cap)
        dst[pos++] = *src++;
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

static int view_copy(FxZ63VideoColorView *view) {
    if (!view || !z63_svc_video_color_ui_view(view) || view->sequence == 0u) {
        if (view)
            fx_memset(view, 0, sizeof(*view));
        return 0;
    }
    return 1;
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
    uint32_t key = id == 0x30fc ? FX_Z63_PRO_RES_TONE_KEY : FX_Z63_NLOG_NR_TONE_H265;
    uint32_t tone = 0u;
    if (fx_z63_video_native_get(key, &tone) != 1u || tone != 2u)
        return 0;
    return slot->options[slot->value];
}

extern uint32_t fx_z63_menu_active_lut_log(void) __attribute__((weak));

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
    static const uint16_t status_on_prefix[2][9] = {u"状态: 已加载 ", u"狀態: 已加载 "};
    static const uint16_t status_store_error[2][9] = {u"状态: 保存失败", u"狀態: 儲存失敗"};
    static const uint16_t status_stock_font[2][8] = {u" / 默认字体", u" / 預設字體"};
    static const uint16_t status_off[2][2][15] = {
        {u"状态: 已关闭 (默认模式)", u"状态: 已关闭 (回滚失败)"},
        {u"狀態: 已關閉 (預設模式)", u"狀態: 已關閉 (回滾異常)"},
    };
    static const uint16_t restore_txt[2][7] = {u"恢复默认设置", u"恢復預設設定"};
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

    /* z63.menu v2 rows own the text bank tail; answer them first. */
    if (z63_menu2_text(language, id, text, bytes))
        return;

    /* Generic plugin-owned dynamic list & settings page; every string comes
     * from FxZ63VideoColorListMeta and FxZ63VideoColorLutList published by the
     * plugin. Zero feature names, labels, or formatting rules live in Port. */
    if (state && ((id >= (int32_t)LUT_ROW_TEXT && id < (int32_t)LUT_TEXT_END) ||
                  (id >= (int32_t)LUT_LIST_TEXT_BASE &&
                   id < (int32_t)(LUT_LIST_TEXT_BASE + LUT_LIST_MAX)))) {
        static FxZ63VideoColorListMeta meta;
        static uint16_t dyn_row[72];
        static uint16_t dyn_list[FX_Z63_LUT3D_LIST_MAX][64];
        static char dyn_names[FX_Z63_LUT3D_LIST_MAX][64];
        FxZ63VideoColorView view;
        int view_ok = view_copy(&view);
        uint32_t li = language == 9 ? 1u : 0u;
        int meta_ok = z63_svc_video_color_list_meta(li, &meta);
        if (!meta_ok) {
            *text = back[li];
            *bytes = 0u;
            return;
        }
        if (id == LUT_ROW_TEXT) {
            uint32_t pos = append_u16(dyn_row, 72u, 0u, meta.row_prefix);
            const char *active_name = view_ok ? view.file_name : "";
            if (active_name[0]) {
                for (uint32_t i = 0u; active_name[i] && pos < 71u; ++i)
                    dyn_row[pos++] = (uint16_t)(uint8_t)active_name[i];
                dyn_row[pos] = 0u;
            } else {
                (void)append_u16(dyn_row, 72u, pos, meta.off_label);
            }
            *text = dyn_row;
        } else if (id == LUT_TITLE_TEXT) {
            *text = meta.title;
        } else if (id == LUT_OFF_TEXT) {
            *text = meta.off_label;
        } else if (id == LUT_SETTINGS_TEXT) {
            *text = meta.settings_label;
        } else if (id == LUT_SETTINGS_TITLE_TEXT) {
            *text = meta.settings_title;
        } else if (id >= (int32_t)LUT_LIST_TEXT_BASE &&
                   id < (int32_t)(LUT_LIST_TEXT_BASE + LUT_LIST_MAX)) {
            uint32_t index = (uint32_t)id - LUT_LIST_TEXT_BASE;
            uint16_t *row = dyn_list[index];
            uint32_t cur_log = fx_z63_menu_active_lut_log
                ? fx_z63_menu_active_lut_log()
                : (view_ok && view.log_type < FX_Z63_LOG_COUNT
                   ? view.log_type : FX_Z63_LOG_NLOG);
            uint32_t count = 0u, list_seq = 0u, pos = 0u;
            int list_ok = z63_svc_video_color_lut_list(cur_log, &count, &list_seq,
                                                       dyn_names);
            const char *label = (list_ok && index < count) ? dyn_names[index] : "";
            while (label[pos] && pos < 63u) {
                row[pos] = (uint16_t)(uint8_t)label[pos];
                ++pos;
            }
            row[pos] = 0u;
            *text = row;
        } else if (id >= (int32_t)LUT_STRENGTH_OPT_TEXT &&
                   id < (int32_t)LUT_STRENGTH_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - LUT_STRENGTH_OPT_TEXT;
            *text = meta.strength_labels[index];
        } else if (id >= (int32_t)LUT_KIND_OPT_TEXT &&
                   id < (int32_t)LUT_KIND_OPT_TEXT + (int32_t)FX_Z63_LUT3D_KIND_COUNT) {
            uint32_t index = (uint32_t)id - LUT_KIND_OPT_TEXT;
            *text = meta.kind_labels[index];
        } else if (id == (int32_t)LUT_PHOTO_LOG_TEXT ||
                   id == (int32_t)LUT_PHOTO_LOG_TEXT + 1) {
            uint32_t index = (uint32_t)id - LUT_PHOTO_LOG_TEXT;
            *text = meta.photo_labels[index];
        } else {
            *text = back[li];
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }

    if (state && ((id >= (int32_t)FENESTRA_TEXT && id < (int32_t)VIDEO_HELP_END) ||
                  id == (int32_t)DEV_MODE_TEXT ||
                  (id >= (int32_t)FEATURE_HELP_TEXT_BASE && id < (int32_t)MAIN_HELP_TEXT_END))) {
        uint32_t li = language == 9 ? 1u : 0u;
        if (id >= (int32_t)FEATURE_HELP_TEXT_BASE && id < (int32_t)MAIN_HELP_TEXT_END) {
            static const uint16_t main_help[10u][2u][20u] = {
                {u"关闭会隐藏扩展并恢复默认行为", u"關閉即停用擴展，回到預設"},
                {u"允许电脑调试连接并读写卡上文件", u"允許電腦偵錯連線並讀寫檔案"},
                {u"", u""},
                {u"已加载的照片类插件开关", u"已載入的相片類插件開關"},
                {u"已加载的视频类插件开关", u"已載入的短片類插件開關"},
                {u"已加载的对焦类插件开关", u"已載入的對焦類插件開關"},
                {u"已加载的系统类插件开关", u"已載入的系統類插件開關"},
                {u"显示当前声明的行数与字体状态", u"顯示目前宣告的行數與字體狀態"},
                {u"", u""},
                {u"关闭全部扩展并恢复默认设置", u"關閉全部擴展，恢復預設設定"},
            };
            uint32_t hid = (uint32_t)id - (uint32_t)FEATURE_HELP_TEXT_BASE;
            *text = (hid >= FEATURE_HELP_TEXT_COUNT && hid - FEATURE_HELP_TEXT_COUNT < 10u)
                ? main_help[hid - FEATURE_HELP_TEXT_COUNT][li] : back[li];
        } else {
            switch (id) {
            case FENESTRA_TEXT:
                *text = title;
                break;
            case MASTER_SWITCH_TEXT: {
                int on = atomic_load_explicit(&state->owner->fenestra_master_on,
                                              memory_order_acquire) != 0u;
                *text = switch_txt[li][on ? 1u : 0u];
                break;
            }
            case DEV_MODE_TEXT: {
                int on = fx_z63_menu_dev_mode_enabled(state->owner) != 0u;
                *text = dev_txt[li][on ? 1u : 0u];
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
                    uint32_t bad = ad->gate.failed_rollback_mask != 0u ? 1u : 0u;
                    *text = status_off[li][bad];
                } else {
                    uint32_t decl_total = fx_z63_menu_declared_count(state->owner);
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u, status_on_prefix[li]);
                    pos = append_u32(state->status_buf, 64u, pos, decl_total);
                    (void)append_u16(state->status_buf, 64u, pos,
                                     ad->font_armed ? back[li] : status_stock_font[li]);
                    *text = state->status_buf;
                }
                break;
            }
            case RESTORE_FACTORY_TEXT:
                *text = restore_txt[li];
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
            case BL_TITLE_TEXT: {
                FxZ63Menu2Slot *mon = z63_menu2_place_slot(state->owner,
                    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW);
                if (mon) {
                    FxZ63Menu2Text mon_ids = {0};
                    z63_menu2_text_ids(mon, &mon_ids);
                    if (z63_menu2_text(language, (int32_t)mon_ids.title, text, bytes))
                        return;
                }
                *text = back[li];
                break;
            }
            case BL_OFF_TEXT: {
                static const uint16_t gen_off[2][2][5] = {
                    {u"✓ 关闭", u"关闭"}, {u"✓ 關閉", u"關閉"},
                };
                uint32_t on = fx_z63_item51_blacklevel_stills(state->owner) != 0u;
                *text = gen_off[li][on ? 1u : 0u];
                break;
            }
            case BL_ON_TEXT: {
                static const uint16_t gen_on[2][2][5] = {
                    {u"✓ 开启", u"开启"}, {u"✓ 開啟", u"開啟"},
                };
                uint32_t on = fx_z63_item51_blacklevel_stills(state->owner) != 0u;
                *text = gen_on[li][on ? 0u : 1u];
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
