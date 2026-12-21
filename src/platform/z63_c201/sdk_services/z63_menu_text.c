#include "z63_menu_internal.h"
#include "fenestra_memory.h"
#include "fenestra_native_font.h"
#include "fenestra_native_menu.h"
#include "../fenestra_gate.h"
#include "../port.h"
#include "../menu_layout.h"
#include "../photo_menu.h"
#include "../photo_tools.h"
#include "../photo_enhance_menu.h"
#include "../nraw.h"
#include "../h265_quality.h"
#include "../wav_shutter.h"
#include "../sound_layout.h"
#include "../item51_runtime.h"
#include "../log_interlock.h"
#include "../nlog_nr_runtime.h"
#include "../view_assist_runtime.h"
#include "../pixel_shift.h"
#include "../pixel_shift_menu.h"
#include "../prores.h"
#include "../imenu.h"
#include "z63_feature_catalog.h"
#include "zh_font_loader.h"
#include "../af_overlay.h"
#include "../af_overlay_menu.h"
#include "../dehaze.h"
#include "../save_diag.h"
#include "../../../card_boot_native.h"

extern uint32_t fx_z63_menu_file_type(void);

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

static uint32_t popcount64(uint64_t mask) {
    uint32_t n = 0u;
    while (mask) {
        n += mask & 1u;
        mask >>= 1;
    }
    return n;
}

/* Catalog-visible placeholders and dedicated submenu features do not get
 * duplicate switches on the Fenestra category pages. */
int fx_z63_menu_feature_has_category_row(uint32_t id_code)
{
    switch (id_code) {
    case Z63_FEATURE_PAIRED_HDR:
    case Z63_FEATURE_PHOTO_PRESETS:
    case Z63_FEATURE_RAW_QUALITY:
    case Z63_FEATURE_VIDEO_COLOR_LUT:
    case Z63_FEATURE_PIXEL_SHIFT:
    case Z63_FEATURE_WAV_SHUTTER:
    case Z63_FEATURE_BLACKLEVEL:
    case Z63_FEATURE_PHOTO_ENHANCE:
        return 0;
    default:
        return 1;
    }
}

static uint64_t visible_feature_mask(const z63_fenestra_adapter_t *adapter)
{
    uint64_t mask = 0u;
    if (!adapter) return 0u;
    for (uint32_t i = 0u; i < adapter->gate.count && i < Z63_GATE_MAX_FEATURES; ++i) {
        const z63_extension_entry_t *entry = &adapter->gate.entries[i];
        if (entry->registered &&
            (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) == 0u &&
            fx_z63_menu_feature_has_category_row(entry->desc.id_code))
            mask |= UINT64_C(1) << i;
    }
    return mask;
}

static uint32_t h265_current(const FxZ63MenuTextState *state) {
    uint32_t tier = 0u;
    if (fx_z63_item51_h265_tier(state->owner, &tier)) return tier;
#ifdef FX_Z63_H265_QUALITY
    uint32_t packed = atomic_load_explicit(&state->owner->h265.state, memory_order_acquire);
    if (fx_z63_h265_state_active(packed)) return fx_z63_h265_state_tier(packed);
#endif
    return Z63_H265_TIER_100;
}

static uint32_t nraw_current(const FxZ63MenuTextState *state) {
    uint32_t tier = 0u;
    if (fx_z63_item51_nraw_tier(state->owner, &tier)) return tier;
    if (atomic_load_explicit(&state->owner->nraw.bound, memory_order_acquire)) {
        tier = atomic_load_explicit(&state->owner->nraw.tier, memory_order_acquire);
        if (tier <= FX_Z63_NRAW_HIGH) return tier;
    }
    return FX_Z63_NRAW_HIGH;
}

static uint32_t nlog_nr_current(const FxZ63MenuTextState *state) {
    uint32_t level = FX_Z63_NLOG_NR_OFF;
    (void)fx_z63_item51_nlog_nr(state->owner, &level);
    return level < FX_Z63_NLOG_NR_COUNT ? level : FX_Z63_NLOG_NR_OFF;
}

static uint32_t log_current(const FxZ63MenuTextState *state) {
    uint32_t type = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(state->owner, &type);
    return type < FX_Z63_LOG_COUNT ? type : FX_Z63_LOG_NLOG;
}

/* Stock 0x30fc/0x30ff are the ProRes/H.265 N-Log value labels. */
static uint32_t log_label_type(const FxZ63PortState *owner, int32_t id)
{
    if (!owner || (id != 0x30fc && id != 0x30ff))
        return FX_Z63_LOG_COUNT;
    uint32_t type = 0u, tone = 0u;
    uint32_t key = id == 0x30fc ? FX_Z63_PRO_RES_TONE_KEY
                                : FX_Z63_NLOG_NR_TONE_H265;
    if (!fx_z63_item51_log_type(owner, &type) ||
        type == FX_Z63_LOG_NLOG || type >= FX_Z63_LOG_COUNT)
        return FX_Z63_LOG_COUNT;
    uint32_t file_type = id == 0x30fc ? FX_Z63_LOG_FILE_PRORES :
                                       FX_Z63_LOG_FILE_H265_10;
    return fx_z63_video_native_get(key, &tone) == 1u &&
           tone == fx_z63_log_expected_tone(file_type, type) ? type :
                                                               FX_Z63_LOG_COUNT;
}

static uint32_t va_current(const FxZ63MenuTextState *state) {
    uint32_t enabled = FX_Z63_VIEW_ASSIST_OFF;
    (void)fx_z63_item51_view_assist(state->owner, &enabled);
    return enabled < FX_Z63_VIEW_ASSIST_COUNT ? enabled : FX_Z63_VIEW_ASSIST_OFF;
}

static uint32_t lut_current(const FxZ63MenuTextState *state) {
    uint32_t slot = FX_Z63_LUT3D_OFF;
    (void)fx_z63_item51_lut3d_slot(state->owner, &slot);
    return slot <= FX_Z63_LUT3D_OFF ? slot : FX_Z63_LUT3D_OFF;
}

static uint32_t lut_strength_current(const FxZ63MenuTextState *state) {
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_DEFAULT;
    (void)fx_z63_item51_lut3d_strength(state->owner, &strength);
    return strength;
}

static uint32_t lut_route_current(const FxZ63MenuTextState *state) {
    uint32_t route = FX_Z63_LUT3D_ROUTE_DEFAULT;
    (void)fx_z63_item51_lut3d_route(state->owner, &route);
    return route < FX_Z63_LUT3D_ROUTE_COUNT ? route : FX_Z63_LUT3D_ROUTE_DEFAULT;
}

static uint32_t lut_kind_current(const FxZ63MenuTextState *state) {
    uint32_t kind = FX_Z63_LUT3D_KIND_CREATIVE;
    (void)fx_z63_item51_lut3d_kind(state->owner, &kind);
    return kind < FX_Z63_LUT3D_KIND_COUNT ? kind : FX_Z63_LUT3D_KIND_CREATIVE;
}

static uint32_t lut_photo_log_current(const FxZ63MenuTextState *state) {
    uint32_t enabled = 0u;
    (void)fx_z63_item51_lut3d_photo_log(state->owner, &enabled);
    return enabled <= 1u ? enabled : 0u;
}

static uint32_t prores_current(const FxZ63MenuTextState *state) {
    uint32_t grade = 0u, readable = 0u, writable = 0u;
    if (state && fx_z63_prores_read(state->owner, &grade, &readable, &writable, 0u, 1) &&
        readable)
        return grade & 3u;
    return FX_Z63_PRO_RES_HQ;
}

static const uint16_t *ext_feature_label(uint32_t id_code, uint32_t li) {
    static const uint16_t labels[FEATURE_HELP_TEXT_COUNT][2][16] = {
        [Z63_FEATURE_BATTERY_GUARD]   = {u"电池保护",     u"電池保護"},
        [Z63_FEATURE_CFGMENU]         = {u"Z63 配置菜单", u"Z63 配置選單"},
        [Z63_FEATURE_COMPOSE]         = {u"构图向导",     u"構圖嚮導"},
        [Z63_FEATURE_FALSE_COLOR]     = {u"伪色显示",     u"偽色顯示"},
        [Z63_FEATURE_GYRO_GCSV]       = {u"陀螺仪导出",   u"陀螺儀匯出"},
        [Z63_FEATURE_H265_QUALITY]    = {u"H.265 码率",   u"H.265 碼率"},
        [Z63_FEATURE_AI_MODEL_SWITCH] = {u"AI 对焦模型",  u"AI 對焦模型"},
        [Z63_FEATURE_NRAW_TIER]       = {u"N-RAW 画质",   u"N-RAW 畫質"},
        [Z63_FEATURE_PAIRED_HDR]      = {u"HDR 配对曝光", u"HDR 配對曝光"},
        [Z63_FEATURE_PHOTO_PRESETS]   = {u"照片工具",     u"相片工具"},
        [Z63_FEATURE_PRO_RES_CTRL]    = {u"ProRes 422 档位", u"ProRes 422 檔位"},
        [Z63_FEATURE_R3D_NE]          = {u"R3D NE 录制",  u"R3D NE 錄製"},
        [Z63_FEATURE_RAW_QUALITY]     = {u"RAW 画质",     u"RAW 畫質"},
        [Z63_FEATURE_VIDEO_COLOR_LUT] = {u"Log/View Assist", u"Log/View Assist"},
        [Z63_FEATURE_ZH_FONT]         = {u"MiSans 中文字体", u"MiSans 中文字体"},
        [Z63_FEATURE_RAW_PRECAPTURE]  = {u"高速连拍 RAW",   u"高速預拍 RAW"},
        [Z63_FEATURE_WAV_SHUTTER]     = {u"自定义快门声",   u"自定快門聲"},
        [Z63_FEATURE_NLOG_NR]         = {u"N-Log 高 ISO 降噪", u"N-Log 高 ISO 降噪"},
        [Z63_FEATURE_LOG_TYPE]        = {u"Log 格式",      u"Log 格式"},
        [Z63_FEATURE_VIEW_ASSIST]     = {u"Log 监看辅助",  u"Log 顯示"},
        [Z63_FEATURE_AF_SUBJECT_OVERLAY] = {u"单点 AF 主体叠加", u"單點 AF 主體疊加"},
        [Z63_FEATURE_DESQUEEZE]       = {u"变形反挤压监看", u"變形反擠壓顯示"},
        [Z63_FEATURE_DEBUG_BRIDGE]    = {u"只读调试桥",     u"安全偵錯橋"},
        [Z63_FEATURE_CARD_WRITE]      = {u"卡写入 Card write", u"卡寫入 Card write"},
        [Z63_FEATURE_PIXEL_SHIFT]     = {u"像素位移合成",   u"像素位移合成"},
        [Z63_FEATURE_PHOTO_TOOLS]     = {u"照片画幅与格式", u"相片畫幅與格式"},
        [Z63_FEATURE_3D_LUT]          = {u"自定义 3D LUT",  u"卡上 3D LUT"},
        [Z63_FEATURE_BLACKLEVEL]      = {u"黑电平闪烁修复", u"黑電平閃爍修復"},
        [Z63_FEATURE_THERMAL_STOP]    = {u"热保护停止", u"熱保護停止"},
        [Z63_FEATURE_PHOTO_ENHANCE]   = {u"照片增强", u"相片增強"},
        [Z63_FEATURE_SAFE_FORMAT]     = {u"格卡保护", u"格卡保護"},
        [Z63_FEATURE_DEHAZE]          = {u"去雾", u"去霧"},
        [Z63_FEATURE_NRAW_OPENGATE]   = {u"N-RAW Open Gate", u"N-RAW Open Gate"},
    };
    if (id_code >= 1u && id_code < FEATURE_HELP_TEXT_COUNT && labels[id_code][li][0])
        return labels[id_code][li];
    return u"扩展功能";
}

static const uint16_t *ext_feature_help(uint32_t id_code, uint32_t li) {
    static const uint16_t help[FEATURE_HELP_TEXT_COUNT][2][32u] = {
        [Z63_FEATURE_BATTERY_GUARD]   = {u"低电量保护，防止异常关机丢数据",
                                         u"低電量保護，防止異常關機"},
        [Z63_FEATURE_CFGMENU]         = {u"查看与管理卡内扩展配置参数",
                                         u"查看與管理卡內擴展設定"},
        [Z63_FEATURE_COMPOSE]         = {u"取景屏幕叠加构图参考线",
                                         u"取景螢幕疊加構圖參考線"},
        [Z63_FEATURE_FALSE_COLOR]     = {u"用伪色直观检查画面曝光分布",
                                         u"以偽色直觀檢查曝光分布"},
        [Z63_FEATURE_GYRO_GCSV]       = {u"录像时导出陀螺仪数据供防抖后期",
                                         u"錄影時匯出陀螺儀數據供後製"},
        [Z63_FEATURE_H265_QUALITY]    = {u"码率越低文件越小，按需选档",
                                         u"碼率越低檔案越小，按需選檔"},
        [Z63_FEATURE_AI_MODEL_SWITCH] = {u"对焦时可切原厂或鸟类AI模型",
                                         u"對焦可切原廠或鳥類模型"},
        [Z63_FEATURE_NRAW_TIER]       = {u"N-RAW录制档位越高码流越大",
                                         u"N-RAW錄製檔位越高碼流越大"},
        [Z63_FEATURE_PRO_RES_CTRL]    = {u"ProRes 422录制可选HQ/422/LT/Proxy",
                                         u"ProRes 422錄製可選HQ/422/LT/Proxy"},
        [Z63_FEATURE_ZH_FONT]         = {u"菜单用MiSans显示，关闭恢复原厂",
                                         u"選單用MiSans顯示，關閉恢復原廠"},
        [Z63_FEATURE_RAW_PRECAPTURE]  = {u"C15-C120可选RAW/RAW+JPEG",
                                         u"C15-C120可選RAW/RAW+JPEG"},
        [Z63_FEATURE_WAV_SHUTTER]     = {u"卡内WAV1-4做快门声，音量可选",
                                         u"卡上WAV1-4做快門聲，音量可選"},
        [Z63_FEATURE_NLOG_NR]         = {u"高感光度拍摄时选择降噪档位",
                                         u"高感光度可選降噪檔位"},
        [Z63_FEATURE_LOG_TYPE]        = {u"录制视频可选N-Log/S-Log3/Log3G10",
                                         u"錄製短片可選N-Log/S-Log3/Log3G10"},
        [Z63_FEATURE_VIEW_ASSIST]     = {u"Log拍摄时屏幕按正常色彩监看",
                                         u"用Log可在屏幕正常顯示"},
        [Z63_FEATURE_PHOTO_TOOLS]     = {u"当前仍用原厂画幅和格式，不新增",
                                         u"仍用原廠畫幅和格式，不新增"},
        [Z63_FEATURE_AF_SUBJECT_OVERLAY] = {u"单点AF时在屏幕叠加主体识别框",
                                            u"單點AF時疊加主體識別框"},
        [Z63_FEATURE_DESQUEEZE]       = {u"变形镜头时按倍率还原屏幕监看",
                                         u"變形按倍率改變屏幕顯示"},
        [Z63_FEATURE_DEBUG_BRIDGE]    = {u"USB/PTP调试桥；卡写入单独开关",
                                         u"USB/PTP偵錯橋；卡寫入單獨開關"},
        [Z63_FEATURE_CARD_WRITE]      = {u"仅允许写入卡上FENESTRA目录",
                                         u"僅允許寫入卡上FENESTRA目錄"},
        [Z63_FEATURE_NRAW_OPENGATE]   = {u"启用N-RAW 3:2片门全开录制选项",
                                         u"啟用N-RAW 3:2片門全開選項"},
        [Z63_FEATURE_3D_LUT]          = {u"用卡上LUT给视频监看或录制套色",
                                         u"卡上LUT供短片顯示或錄製套色"},
        [Z63_FEATURE_SAFE_FORMAT]     = {u"格式化A卡时保留FENESTRA目录",
                                         u"格式化A卡時保留FENESTRA目錄"},
        [Z63_FEATURE_DEHAZE]          = {u"去雾：减少远景雾气，保留层次。",
                                         u"去霧：減少遠景霧氣，保留層次。"},
    };
    if (id_code < FEATURE_HELP_TEXT_COUNT && help[id_code][li][0])
        return help[id_code][li];
    return u"";
}

void fx_z63_menu_text(int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes) {
    static const uint16_t title[] = u"扩展功能";
    static const uint16_t switch_txt[2][2][22] = {
        {u"扩展功能 总开关: 关闭", u"扩展功能 总开关: 开启"},
        {u"擴展功能 總開關: 關閉", u"擴展功能 總開關: 開啟"},
    };
    static const uint16_t status_on_prefix[2][12] = {u"状态: 已启用 ", u"狀態: 已啟用 "};
    static const uint16_t status_warn_prefix[2][14] = {u"状态: 部分失败 ", u"狀態: 部分異常 "};
    static const uint16_t status_store_error[2][12] = {u"状态: 保存失败", u"狀態: 儲存失敗"};
    static const uint16_t status_slash[] = u"/";
    static const uint16_t status_misans[] = u"";
    static const uint16_t status_stock_font[2][10] = {u" / 默认字体", u" / 預設字體"};
    static const uint16_t status_off[2][2][24] = {
        {u"状态: 已关闭 (默认模式)", u"状态: 已关闭 (回滚失败)"},
        {u"狀態: 已關閉 (預設模式)", u"狀態: 已關閉 (回滾異常)"},
    };
    static const uint16_t restore_txt[2][12] = {u"恢复默认设置", u"恢復預設設定"};
    static const uint16_t thermal_switch_txt[2][3][24] = {
        {u"高码率温控: 原厂默认", u"高码率温控: 仅预警", u"高码率温控: 安全停录"},
        {u"高码率温控: 原厂默认", u"高码率温控: 只预警", u"高码率温控: 安全停录"},
    };
    static const uint16_t back[2][8] = {u"", u""};
    static const uint16_t category_entry[4][2][16] = {
        {u"照片功能 >", u"相片功能 >"},
        {u"视频功能 >", u"短片功能 >"},
        {u"对焦与模型 >", u"對焦與模型 >"},
        {u"系统与调试 >", u"系統與偵錯 >"},
    };
    static const uint16_t category_title[4][2][12] = {
        {u"照片功能", u"相片功能"},
        {u"视频功能", u"短片功能"},
        {u"对焦与模型", u"對焦與模型"},
        {u"系统与调试", u"系統與偵錯"},
    };
    static const uint16_t feature_onoff[2][2][8] = {
        {u": 关闭", u": 开启"},
        {u": 關閉", u": 開啟"},
    };
    static const uint16_t h265_title[] = u"H.265 码率";
    static const uint16_t nraw_title[] = u"N-RAW 画质";
    static const uint16_t desq_title[] = u"变形反挤压";
    static const uint16_t log_title[] = u"Log 格式";
    static const uint16_t nlonr_title[] = u"高 ISO 降噪";
    static const uint16_t va_title[] = u"Log 监看辅助";
    static const uint16_t prores_title[] = u"ProRes 422 视频质量";
    static const uint16_t h265_row[5][24] = {
        u"H.265 码率: 100%", u"H.265 码率: 60%", u"H.265 码率: 45%",
        u"H.265 码率: 30%", u"H.265 码率: 20%",
    };
    static const uint16_t nraw_row[4][24] = {
        [FX_Z63_NRAW_BASIC] = u"N-RAW 画质: 基础",
        [FX_Z63_NRAW_FINE] = u"N-RAW 画质: 精细",
        [FX_Z63_NRAW_NORMAL] = u"N-RAW 画质: 标准",
        [FX_Z63_NRAW_HIGH] = u"N-RAW 画质: 高画质",
    };
    static const uint16_t desq_row[8][24] = {
        u"变形反挤压: 关闭", u"变形反挤压: 1.25倍", u"变形反挤压: 1.30倍", u"变形反挤压: 1.33倍",
        u"变形反挤压: 1.50倍", u"变形反挤压: 1.60倍", u"变形反挤压: 1.80倍", u"变形反挤压: 2.00倍",
    };
    static const uint16_t log_row[3][24] = {
        u"Log 格式: N-Log", u"Log 格式: S-Log3", u"Log 格式: Log3G10",
    };
    static const uint16_t prores_row[4][28] = {
        u"ProRes 质量: HQ", u"ProRes 质量: Standard",
        u"ProRes 质量: LT", u"ProRes 质量: Proxy",
    };
    static const uint16_t opengate_row[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
        u"[FX 3:2] 6048x4032 30p", u"[FX 3:2] 6048x4032 25p",
        u"[FX 3:2] 6048x4032 24p", u"[FX 3:2] 4032x2688 30p",
        u"[FX 3:2] 4032x2688 25p", u"[FX 3:2] 4032x2688 24p",
        u"[FX 3:2] 6048x4032 50p", u"[FX 3:2] 4032x2688 50p",
    };
    static const uint16_t opengate_row_prores422[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
        u"[FX 3:2] 5376x3584 30p", u"[FX 3:2] 5376x3584 25p",
        u"[FX 3:2] 5376x3584 24p", u"[FX 3:2] 3840x2560 30p",
        u"[FX 3:2] 3840x2560 25p", u"[FX 3:2] 3840x2560 24p",
        u"[FX 3:2] 5376x3584 50p", u"[FX 3:2] 3840x2560 50p",
    };
    static const uint16_t opengate_row_prores_raw[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
        u"[FX 3:2] 6060x4040 30p", u"[FX 3:2] 6060x4040 25p",
        u"[FX 3:2] 6060x4040 24p", u"[FX 3:2] 4040x2692 30p",
        u"[FX 3:2] 4040x2692 25p", u"[FX 3:2] 4040x2692 24p",
        u"[FX 3:2] 6060x4040 50p", u"[FX 3:2] 4040x2692 50p",
    };
    static const uint16_t h265_opengate_row[6][32] = {
        u"[FX 3:2] 3840x2560 30p", u"[FX 3:2] 3840x2560 25p",
        u"[FX 3:2] 3840x2560 24p",
        u"[FX 3:2] 3840x2560 30p 10b", u"[FX 3:2] 3840x2560 25p 10b",
        u"[FX 3:2] 3840x2560 24p 10b",
    };
    static const uint16_t h265_choice[5][2][16] = {
        {u"✓ 100%", u"100%"}, {u"✓ 60%", u"60%"}, {u"✓ 45%", u"45%"},
        {u"✓ 30%", u"30%"}, {u"✓ 20%", u"20%"},
    };
    static const uint16_t nraw_choice[4][2][16] = {
        {u"✓ 高画质", u"高画质"}, {u"✓ 精细", u"精细"},
        {u"✓ 标准", u"标准"}, {u"✓ 基础", u"基础"},
    };
    static const uint16_t desq_choice[8][2][16] = {
        {u"✓ 关闭", u"关闭"}, {u"✓ 1.25倍", u"1.25倍"}, {u"✓ 1.30倍", u"1.30倍"},
        {u"✓ 1.33倍", u"1.33倍"}, {u"✓ 1.50倍", u"1.50倍"}, {u"✓ 1.60倍", u"1.60倍"},
        {u"✓ 1.80倍", u"1.80倍"}, {u"✓ 2.00倍", u"2.00倍"},
    };
    static const uint16_t wav_title[] = u"卡内 WAV 快门声";
    static const uint16_t wav_row[5][24] = {
        u"卡内 WAV: 关闭", u"卡内 WAV: 1", u"卡内 WAV: 2",
        u"卡内 WAV: 3", u"卡内 WAV: 4",
    };
    static const uint16_t wav_choice[5][2][16] = {
        {u"✓ 关闭", u"关闭"}, {u"✓ WAV 1", u"WAV 1"},
        {u"✓ WAV 2", u"WAV 2"}, {u"✓ WAV 3", u"WAV 3"},
        {u"✓ WAV 4", u"WAV 4"},
    };
    static const uint16_t log_choice[3][2][16] = {
        {u"✓ N-Log", u"N-Log"}, {u"✓ S-Log3", u"S-Log3"},
        {u"✓ Log3G10", u"Log3G10"},
    };
    static const uint16_t nlonr_choice[4][2][16] = {
        {u"✓ 高", u"高"}, {u"✓ 标准", u"标准"},
        {u"✓ 低", u"低"}, {u"✓ 关闭", u"关闭"},
    };
    static const uint16_t va_choice[2][2][16] = {
        {u"✓ 关闭", u"关闭"}, {u"✓ 开启", u"开启"},
    };
    static const uint16_t bl_title[2][16] = {u"静态照片黑电平", u"靜態相片黑電平"};
    static const uint16_t bl_row[2][2][24] = {
        {u"静态照片黑电平: 关闭", u"静态照片黑电平: 开启"},
        {u"靜態相片黑電平: 關閉", u"靜態相片黑電平: 開啟"},
    };
    static const uint16_t bl_choice[2][2][2][12] = {
        {
            {u"✓ 关闭", u"关闭"},
            {u"✓ 开启", u"开启"},
        },
        {
            {u"✓ 關閉", u"關閉"},
            {u"✓ 開啟", u"開啟"},
        },
    };
    static const uint16_t prores_choice[4][32] = {
        u"ProRes 422 HQ 10位 (MOV)", u"ProRes 422 10位 (MOV)",
        u"ProRes 422 LT 10位 (MOV)", u"ProRes 422 Proxy 10位 (MOV)",
    };
    static const uint32_t nraw_option_tier[4] = {
        FX_Z63_NRAW_HIGH, FX_Z63_NRAW_FINE, FX_Z63_NRAW_NORMAL, FX_Z63_NRAW_BASIC,
    };
    static const uint32_t nlonr_option_level[4] = {
        FX_Z63_NLOG_NR_HIGH, FX_Z63_NLOG_NR_NORMAL,
        FX_Z63_NLOG_NR_LOW, FX_Z63_NLOG_NR_OFF,
    };
#if 0
    static const uint16_t ai_row[2][16] = {
        u"AI 模型版本", u"AI 模型版本",
    };
    static const uint16_t ai_title[2][16] = {u"AF 主体模型", u"AF 主體模型"};
    static const uint16_t ai_stock[2][2][16] = {
        {u"✓ 原厂模型", u"原厂模型"}, {u"✓ 原廠模型", u"原廠模型"},
    };
    static const uint16_t ai_opt[2][2][16] = {
        {u"✓ 优化模型", u"优化模型"}, {u"✓ 最佳化模型", u"最佳化模型"},
    };
    static const uint16_t ai_v2[2][2][16] = {
        {u"✓ 鸟类 V2", u"鸟类 V2"}, {u"✓ 鳥類 V2", u"鳥類 V2"},
    };
    static const uint16_t ai_v3[2][2][16] = {
        {u"✓ 鸟类 V3", u"鸟类 V3"}, {u"✓ 鳥類 V3", u"鳥類 V3"},
    };
    static const uint16_t ai_v3_cal[2][2][16] = {
        {u"✓ 鸟类 V3_CAL", u"鸟类 V3_CAL"},
        {u"✓ 鳥類 V3_CAL", u"鳥類 V3_CAL"},
    };
    static const uint16_t ai_v4[2][2][16] = {
        {u"✓ 鸟类 V4", u"鸟类 V4"}, {u"✓ 鳥類 V4", u"鳥類 V4"},
    };
#endif
    static const uint16_t sdr_mode[2][8] = {u"SDR-H", u"SDR-J"};
    static const uint16_t sdr_title[2][16] = {u"SDR文件格式", u"SDR檔案格式"};
    static const uint16_t sdr_choice[2][2][16] = {
        {u"✓ JPEG", u"JPEG"}, {u"✓ HEIF", u"HEIF"},
    };
    static const uint16_t area_43_choice[2][16] = {u"✓ 4:3", u"4:3"};
    static const uint16_t area_239_choice[2][16] = {u"✓ 2.39:1", u"2.39:1"};
    static const uint16_t area_xpan_choice[2][20] = {u"✓ 65:24 (XPan)", u"65:24 (XPan)"};
    static const uint16_t raw_uncropped_row[2][2][24] = {
        {u"RAW 不裁切: 关闭", u"RAW 不裁切: 开启"},
        {u"RAW 不裁切: 關閉", u"RAW 不裁切: 開啟"},
    };

    FxZ63MenuTextState text_state;
    FxZ63MenuTextState *state = fx_z63_menu_ready_state(&text_state) ? &text_state : 0;
    if (state && ((id >= (int32_t)LUT_ROW_TEXT && id < (int32_t)LUT_TEXT_END) ||
                  id == (int32_t)LUT_PREV_TEXT || id == (int32_t)LUT_NEXT_TEXT)) {
        static uint16_t lut_dyn[3u + FX_Z63_LUT3D_SLOTS][72];
        static const uint16_t lut_title[] = u"Log 还原 LUT";
        static const uint16_t lut_off_txt[2][8] = {
            {u"关闭"}, {u"關閉"},
        };
        static const uint16_t lut_off_sel[2][8] = {
            {u"✓ 关闭"}, {u"✓ 關閉"},
        };
        static const uint16_t lut_row_prefix[] = u"3D LUT: ";
        static const uint16_t lut_settings_txt[2][16] = {
            {u"3D LUT 设置"}, {u"3D LUT 設定"},
        };
        static const uint16_t lut_settings_title[2][24] = {
            {u"LUT 强度 / 类型"}, {u"LUT 強度 / 類型"},
        };
        static const uint16_t lut_back[2][8] = {
            {u""}, {u""},
        };
        static const uint16_t lut_strength_choice[4][2][12] = {
            {u"✓ 100%", u"100%"}, {u"✓ 75%", u"75%"},
            {u"✓ 50%", u"50%"}, {u"✓ 25%", u"25%"},
        };
        static const uint16_t lut_kind_choice[2][2][24] = {
            {u"✓ 创意 LUT (解码后)", u"创意 LUT (解码后)"},
            {u"✓ Log 直通 LUT", u"Log 直通 LUT"},
        };
        static const uint16_t lut_mode_choice[4][2][16] = {
            {u"✓ 关闭", u"关闭"},
            {u"✓ 仅监看", u"仅监看"},
            {u"✓ 仅烧录", u"仅烧录"},
            {u"✓ 监看+烧录", u"监看+烧录"},
        };
        /* A failed load keeps its row selected and names the cause here so a
         * real-camera test shows where the chain broke instead of "Off". */
        static const uint16_t lut_err_io[2][16] = {
            {u"! 读不到文件: "}, {u"! 讀不到檔案: "},
        };
        static const uint16_t lut_err_format[2][16] = {
            {u"! 格式错: "}, {u"! 格式錯: "},
        };
        static const uint16_t lut_err_install[2][16] = {
            {u"! 安装失败: "}, {u"! 安裝失敗: "},
        };
        static const uint16_t lut_err_save[2][16] = {
            {u"! 保存失败: "}, {u"! 儲存失敗: "},
        };
        static const uint16_t lut_err_range[2][16] = {
            {u"! 数值越界: "}, {u"! 數值越界: "},
        };
        static const uint16_t lut_err_limit[2][24] = {
            {u"! 文件过大: "}, {u"! 檔案過大: "},
        };
        static const uint16_t lut_err_input[2][48] = {
            {u"! 本模式 LUT 文件夹为空 (NLOG/SLOG3/LOG3G10): "},
            {u"! 本模式 LUT 資料夾為空 (NLOG/SLOG3/LOG3G10): "},
        };
        static const uint16_t lut_photo_log_off[2][2][24] = {
            {u"✓ 照片 N-Log 关", u"照片 N-Log 关"},
            {u"✓ 照片 N-Log 關", u"照片 N-Log 關"},
        };
        static const uint16_t lut_photo_log_on[2][2][24] = {
            {u"✓ 照片 N-Log 开", u"照片 N-Log 开"},
            {u"✓ 照片 N-Log 開", u"照片 N-Log 開"},
        };
        static const uint32_t lut_strength_values[4] = {
            FX_Z63_LUT3D_STRENGTH_100, FX_Z63_LUT3D_STRENGTH_75,
            FX_Z63_LUT3D_STRENGTH_50, FX_Z63_LUT3D_STRENGTH_25,
        };
        uint32_t li = language == 9 ? 1u : 0u;
        if (id == LUT_ROW_TEXT) {
            uint16_t *row = lut_dyn[0];
            uint32_t pos = 0u;
            int lerr = fx_z63_lut3d_error();
            const uint16_t *err_prefix = NULL;
            if (lerr == FX_Z63_LUT3D_ERR_IO)
                err_prefix = lut_err_io[li];
            else if (lerr == FX_Z63_LUT3D_ERR_FORMAT)
                err_prefix = lut_err_format[li];
            else if (lerr == FX_Z63_LUT3D_ERR_INSTALL)
                err_prefix = lut_err_install[li];
            else if (lerr == FX_Z63_LUT3D_ERR_SAVE)
                err_prefix = lut_err_save[li];
            else if (lerr == FX_Z63_LUT3D_ERR_RANGE)
                err_prefix = lut_err_range[li];
            else if (lerr == FX_Z63_LUT3D_ERR_LIMIT)
                err_prefix = lut_err_limit[li];
            else if (lerr == FX_Z63_LUT3D_ERR_INPUT)
                err_prefix = lut_err_input[li];
            if (err_prefix) {
                for (uint32_t i = 0u; err_prefix[i] && pos < 70u; i++)
                    row[pos++] = err_prefix[i];
            } else {
                for (uint32_t i = 0u; i < 8u && pos < 70u; i++)
                    row[pos++] = lut_row_prefix[i];
            }
            uint32_t fcount = fx_z63_lut3d_file_count(state->owner);
            uint32_t fidx = fx_z63_lut3d_file_selected(state->owner);
            uint32_t slot = lut_current(state);
            const char *active_name = "";
            if (fcount > 0u && fidx < fcount) {
                active_name = fx_z63_lut3d_file_name(state->owner, fidx);
            } else if (slot < FX_Z63_LUT3D_SLOTS) {
                active_name = fx_z63_lut3d_slot_name(state->owner, slot);
            }
            if (active_name[0]) {
                for (uint32_t i = 0u; active_name[i] && pos < 71u; i++)
                    row[pos++] = (uint16_t)(uint8_t)active_name[i];
            } else {
                for (uint32_t i = 0u; lut_off_txt[li][i] && pos < 71u; i++)
                    row[pos++] = lut_off_txt[li][i];
            }
            row[pos] = 0u;
            *text = row;
        } else if (id == LUT_TITLE_TEXT) {
            *text = lut_title;
        } else if (id == LUT_OFF_TEXT) {
            uint32_t fcount = fx_z63_lut3d_file_count(state->owner);
            int file_active = fcount > 0u &&
                              fx_z63_lut3d_file_selected(state->owner) < fcount;
            int slot_active = lut_current(state) != FX_Z63_LUT3D_OFF;
            *text = (!file_active && !slot_active)
                        ? lut_off_sel[li] : lut_off_txt[li];
        } else if (id == LUT_SETTINGS_TEXT) {
            *text = lut_settings_txt[li];
        } else if (id == LUT_SETTINGS_TITLE_TEXT) {
            *text = lut_settings_title[li];
        } else if (id >= (int32_t)LUT_OPT_TEXT &&
                   id < (int32_t)LUT_OPT_TEXT + (int32_t)FX_Z63_LUT3D_SLOTS) {
            uint32_t index = (uint32_t)id - LUT_OPT_TEXT;
            uint16_t *row = lut_dyn[1u + index];
            uint32_t pos = 0u;
            uint32_t fcount = fx_z63_lut3d_file_count(state->owner);
            const char *name = "";
            int selected = 0;
            if (fcount > 0u) {
                uint32_t fidx = fx_z63_lut3d_page(state->owner) * FX_Z63_LUT3D_PAGE_SLOTS + index;
                if (fidx < fcount) {
                    name = fx_z63_lut3d_file_name(state->owner, fidx);
                    selected = fx_z63_lut3d_file_selected(state->owner) == fidx;
                }
            } else {
                name = fx_z63_lut3d_slot_name(state->owner, index);
                selected = lut_current(state) == index;
            }
            if (selected) {
                row[pos++] = 0x2713u;
                row[pos++] = 0x20u;
            }
            if (name[0]) {
                for (uint32_t i = 0u; name[i] && pos < 71u; i++)
                    row[pos++] = (uint16_t)(uint8_t)name[i];
            } else if (fcount == 0u) {
                row[pos++] = (uint16_t)('L');
                row[pos++] = (uint16_t)('U');
                row[pos++] = (uint16_t)('T');
                row[pos++] = (uint16_t)(' ');
                row[pos++] = (uint16_t)('1' + index);
            } else {
                row[pos++] = (uint16_t)'-';
            }
            row[pos] = 0u;
            *text = row;
        } else if (id == (int32_t)LUT_PREV_TEXT || id == (int32_t)LUT_NEXT_TEXT) {
            static const uint16_t prev_prefix[2][8] = {{u"上一页 ("}, {u"上一頁 ("}};
            static const uint16_t next_prefix[2][8] = {{u"下一页 ("}, {u"下一頁 ("}};
            uint32_t buf_idx = id == (int32_t)LUT_PREV_TEXT
                ? (1u + FX_Z63_LUT3D_SLOTS) : (2u + FX_Z63_LUT3D_SLOTS);
            uint16_t *row = lut_dyn[buf_idx];
            uint32_t pos = append_u16(row, 72u, 0u,
                                      id == (int32_t)LUT_PREV_TEXT
                                          ? prev_prefix[li] : next_prefix[li]);
            uint32_t p = fx_z63_lut3d_page(state->owner) + 1u;
            uint32_t total = fx_z63_lut3d_page_count(state->owner);
            pos = append_u32(row, 72u, pos, p);
            if (pos + 1u < 72u) row[pos++] = (uint16_t)'/';
            pos = append_u32(row, 72u, pos, total);
            if (pos + 1u < 72u) row[pos++] = (uint16_t)')';
            row[pos] = 0u;
            *text = row;
        } else if (id >= (int32_t)LUT_STRENGTH_OPT_TEXT &&
                   id < (int32_t)LUT_STRENGTH_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - LUT_STRENGTH_OPT_TEXT;
            *text = lut_strength_choice[index][
                lut_strength_current(state) == lut_strength_values[index] ? 0u : 1u];
        } else if (id >= (int32_t)LUT_KIND_OPT_TEXT &&
                   id < (int32_t)LUT_KIND_OPT_TEXT + (int32_t)FX_Z63_LUT3D_KIND_COUNT) {
            uint32_t index = (uint32_t)id - LUT_KIND_OPT_TEXT;
            *text = lut_kind_choice[index][
                lut_kind_current(state) == index ? 0u : 1u];
        } else if (id >= (int32_t)LUT_MODE_OPT_TEXT &&
                   id < (int32_t)LUT_MODE_OPT_TEXT + (int32_t)FX_Z63_VA_MODE_COUNT) {
            uint32_t index = (uint32_t)id - LUT_MODE_OPT_TEXT;
            *text = lut_mode_choice[index][
                lut_route_current(state) == index ? 0u : 1u];
        } else if (id == (int32_t)LUT_PHOTO_LOG_TEXT ||
                   id == (int32_t)LUT_PHOTO_LOG_TEXT + 1) {
            uint32_t index = (uint32_t)id - LUT_PHOTO_LOG_TEXT;
            uint32_t enabled = lut_photo_log_current(state);
            *text = (index == 0u ? lut_photo_log_off[li]
                                 : lut_photo_log_on[li])[enabled == index ? 0u : 1u];
        } else {
            *text = lut_back[li];
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    if (state && fx_z63_pixel_shift_text(state->owner, language, id, text, bytes))
        return;
#if 0
    if (state && id >= (int32_t)FX_Z63_AI_TEXT_ROW &&
        id < (int32_t)FX_Z63_AI_TEXT_END) {
        uint32_t li = language == 9 ? 1u : 0u;
        int slot = fx_z63_ai_subject_slot(fx_z63_ai_subject(state->owner));
        uint32_t active = slot >= 0
            ? fx_z63_ai_variant(state->owner, (uint32_t)slot)
            : (uint32_t)Z63_IPU_VARIANT_STOCK;
        uint32_t index = 0u;
        if (id == FX_Z63_AI_TEXT_ROW) {
            *text = ai_row[li];
        } else if (id == FX_Z63_AI_TEXT_TITLE) {
            *text = ai_title[li];
        } else if (id == FX_Z63_AI_TEXT_BACK) {
            *text = back[li];
        } else {
            const uint16_t (*choice)[2][16] = 0;
            uint32_t variant = 0u;
            uint32_t want_slot = (uint32_t)Z63_IPU_SLOT_BIRD;
            if (id == FX_Z63_AI_TEXT_STOCK) {
                choice = ai_stock;
            } else if (id == FX_Z63_AI_TEXT_OPT) {
                choice = ai_opt;
                variant = (uint32_t)Z63_IPU_VARIANT_OPT;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V2) {
                choice = ai_v2;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V2;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V3) {
                choice = ai_v3;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V3;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V3_CAL) {
                choice = ai_v3_cal;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V3_CAL;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V4) {
                choice = ai_v4;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V4;
            }
            if (choice) {
                if (id == FX_Z63_AI_TEXT_STOCK) {
                    index = (slot < 0 || active == (uint32_t)Z63_IPU_VARIANT_STOCK)
                                ? 0u : 1u;
                } else if (id == FX_Z63_AI_TEXT_OPT) {
                    index = (slot >= 0 && (uint32_t)slot != want_slot &&
                             active == variant) ? 0u : 1u;
                } else {
                    index = ((uint32_t)slot == want_slot && active == variant)
                                ? 0u : 1u;
                }
                *text = choice[li][index];
            } else {
                *text = back[li];
            }
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
#endif
    if (state && ((id >= (int32_t)FENESTRA_TEXT && id < (int32_t)VIDEO_HELP_END) ||
                  id == (int32_t)CAT_ROW_TEXT_EXTRA ||
                  id == (int32_t)THERMAL_SWITCH_TEXT ||
                  id == (int32_t)R3D_FILE_TEXT ||
                  (id >= (int32_t)FEATURE_HELP_TEXT_BASE && id < (int32_t)MAIN_HELP_TEXT_END))) {
        uint32_t li = language == 9 ? 1u : 0u;
        if (id == (int32_t)R3D_FILE_TEXT) {
            *text = u"R3D NE";
        } else if (id == (int32_t)THERMAL_SWITCH_TEXT) {
            uint32_t policy = FX_Z63_THERMAL_POLICY_STOCK;
            if (fx_z63_fenestra_gate_feature_enabled(state->owner, Z63_FEATURE_THERMAL_STOP))
                policy = fx_z63_item51_thermal_policy(state->owner);
            if (policy >= FX_Z63_THERMAL_POLICY_COUNT) policy = FX_Z63_THERMAL_POLICY_STOCK;
            *text = thermal_switch_txt[li][policy];
        } else if (id >= (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE &&
            id < (int32_t)(FX_Z63_AF_OVERLAY_TEXT_BASE + FX_Z63_AF_OVERLAY_TEXT_COUNT)) {
            (void)fx_z63_af_overlay_menu_text(language, id, text, bytes);
            return;
        } else if (id >= (int32_t)EXT_TEXT_BASE && id < (int32_t)EXT_TEXT_END) {
            uint32_t slot_idx = (uint32_t)id - EXT_TEXT_BASE;
            if (slot_idx < Z63_GATE_MAX_FEATURES &&
                state->owner->ext_rows[slot_idx].in_use &&
                state->owner->ext_rows[slot_idx].visible) {
                *text = ext_feature_label(state->owner->ext_rows[slot_idx].desc.id_code, li);
            } else {
                *text = u"";
            }
        } else if (id >= (int32_t)VIDEO_HELP && id < (int32_t)(VIDEO_HELP + 5u)) {
            static const uint16_t *const help[] = {
                u"画质与文件大小均衡。", u"码率较低，文件较小。", u"低码率，适合代理剪辑。",
                u"后期调色时选用 S-Log3。", u"后期调色时选用 Log3G10。",
            };
            *text = help[(uint32_t)id - VIDEO_HELP];
        } else if (id >= (int32_t)FEATURE_HELP_TEXT_BASE &&
                   id < (int32_t)MAIN_HELP_TEXT_END) {
            /* Row order of the Fenestra page, index 0 = master switch. */
            static const uint16_t main_help[10u][2u][32u] = {
                {u"关闭会隐藏扩展并恢复原厂行为", u"關閉即停用擴展，回到原廠"},
                {u"高码率温控：原厂、预警或停录", u"高碼率溫控：原廠、預警或停錄"},
                {u"一键开启全部可用的扩展功能", u"一鍵開啟全部可用的擴展功能"},
                {u"管理RAW预存、照片画幅和曝光增强", u"管理RAW預存、相片畫幅和曝光增強"},
                {u"管理视频编码、Log、LUT与反挤压", u"管理短片畫質、Log、LUT與反擠壓"},
                {u"管理AF主体识别与AI模型切换", u"管理AF主體及AI模型"},
                {u"管理快门声、调试桥与中文字体", u"管理快門聲、偵錯橋及字體"},
                {u"显示启用数量、失败项和字体状态", u"顯示啟用數、失敗及字體"},
                {u"查看项目鸣谢", u"查看項目鳴謝"},
                {u"关闭全部扩展并恢复默认设置", u"關閉全部擴展，恢復預設設定"},
            };
            uint32_t hid = (uint32_t)id - (uint32_t)FEATURE_HELP_TEXT_BASE;
            *text = hid < FEATURE_HELP_TEXT_COUNT ? ext_feature_help(hid, li)
                : hid - FEATURE_HELP_TEXT_COUNT < 10u ? main_help[hid - FEATURE_HELP_TEXT_COUNT][li] : u"";
        } else if ((id >= (int32_t)CAT_ROW_TEXT_BASE &&
                    id < (int32_t)CAT_ROW_TEXT_END) ||
                   id == (int32_t)CAT_ROW_TEXT_EXTRA) {
            uint32_t slot_idx = id == (int32_t)CAT_ROW_TEXT_EXTRA
                                    ? CAT_ROW_TEXT_SLOTS
                                    : (uint32_t)id - CAT_ROW_TEXT_BASE;
            const z63_fenestra_adapter_t *ad = &state->owner->fenestra_adapter;
            if (slot_idx < ad->gate.count && ad->gate.entries[slot_idx].registered) {
                uint16_t *buf = state->category_buf[slot_idx];
                uint32_t pos = append_u16(buf, CATEGORY_BUF_CHARS, 0u,
                                          ext_feature_label(
                                              ad->gate.entries[slot_idx].desc.id_code, li));
                int on = z63_fenestra_adapter_feature_enabled(
                    ad, ad->gate.entries[slot_idx].desc.id_code);
                if (ad->gate.entries[slot_idx].desc.id_code == Z63_FEATURE_DEHAZE) {
                    static const uint16_t level[2][4][8] = {
                        {{u": 关闭"}, {u": 低"}, {u": 中"}, {u": 高"}},
                        {{u": 關閉"}, {u": 低"}, {u": 中"}, {u": 高"}},
                    };
                    uint32_t strength = on ? fx_z63_dehaze_strength()
                                           : FX_Z63_DEHAZE_STRENGTH_OFF;
                    if (strength >= FX_Z63_DEHAZE_STRENGTH_COUNT)
                        strength = FX_Z63_DEHAZE_STRENGTH_OFF;
                    (void)append_u16(buf, CATEGORY_BUF_CHARS, pos, level[li][strength]);
                } else {
                    (void)append_u16(buf, CATEGORY_BUF_CHARS, pos,
                                     feature_onoff[li][on ? 1u : 0u]);
                }
                *text = buf;
            } else {
                *text = u"";
            }
        } else if (id == H265_TITLE_TEXT) {
            *text = h265_title;
        } else if (id == NRAW_TITLE_TEXT) {
            *text = nraw_title;
        } else if (id == DESQ_TITLE_TEXT) {
            *text = desq_title;
        } else if (id == WAV_TITLE_TEXT) {
            *text = wav_title;
        } else if (id == LOG_TITLE_TEXT) {
            *text = log_title;
        } else if (id == NLONR_TITLE_TEXT) {
            *text = nlonr_title;
        } else if (id == VA_TITLE_TEXT) {
            *text = va_title;
        } else if (id == PRORES_TITLE_TEXT) {
            *text = prores_title;
        } else if (id == H265_ROW_TEXT) {
            uint32_t tier = h265_current(state);
            *text = h265_row[tier < 5u ? tier : 0u];
        } else if (id == NRAW_ROW_TEXT) {
            uint32_t tier = nraw_current(state);
            *text = nraw_row[tier <= FX_Z63_NRAW_HIGH ? tier : FX_Z63_NRAW_HIGH];
        } else if (id == DESQ_ROW_TEXT) {
            uint32_t ratio = fx_z63_item51_desq_ratio(state->owner);
            *text = desq_row[ratio < FX_Z63_DESQ_COUNT ? ratio : 0u];
        } else if (id == WAV_ROW_TEXT) {
            uint32_t selected = fx_z63_wav_shutter_selected(state->owner);
            *text = wav_row[selected <= FX_Z63_WAV_SHUTTER_PRESETS ? selected : 0u];
        } else if (id == LOG_ROW_TEXT) {
            uint32_t type = log_current(state);
            *text = log_row[type < FX_Z63_LOG_COUNT ? type : FX_Z63_LOG_NLOG];
        } else if (id == BL_TITLE_TEXT) {
            *text = bl_title[li];
        } else if (id == BL_ROW_TEXT) {
            uint32_t on = fx_z63_item51_blacklevel_stills(state->owner);
            *text = bl_row[li][on ? 1u : 0u];
        } else if (id == BL_OFF_TEXT) {
            uint32_t on = fx_z63_item51_blacklevel_stills(state->owner);
            *text = bl_choice[li][0u][on ? 1u : 0u];
        } else if (id == BL_ON_TEXT) {
            uint32_t on = fx_z63_item51_blacklevel_stills(state->owner);
            *text = bl_choice[li][1u][on ? 0u : 1u];
        } else if (id == PRORES_ROW_TEXT) {
            uint32_t grade = prores_current(state);
            *text = prores_row[grade < 4u ? grade : 0u];
        } else if (id >= (int32_t)H265_OPT_TEXT && id < (int32_t)H265_OPT_TEXT + 5) {
            uint32_t index = (uint32_t)id - H265_OPT_TEXT;
            *text = h265_choice[index][h265_current(state) == index ? 0u : 1u];
        } else if (id >= (int32_t)PRORES_OPT_TEXT && id < (int32_t)PRORES_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - PRORES_OPT_TEXT;
            *text = prores_choice[index];
        } else if (id >= (int32_t)NRAW_OPT_TEXT && id < (int32_t)NRAW_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - NRAW_OPT_TEXT;
            *text = nraw_choice[index][nraw_current(state) == nraw_option_tier[index] ? 0u : 1u];
        } else if (id >= (int32_t)DESQ_OPT_TEXT && id < (int32_t)DESQ_OPT_TEXT + 8) {
            uint32_t index = (uint32_t)id - DESQ_OPT_TEXT;
            *text = desq_choice[index][
                fx_z63_item51_desq_ratio(state->owner) == index ? 0u : 1u];
        } else if (id >= (int32_t)WAV_OPT_TEXT && id < (int32_t)WAV_OPT_TEXT + 5) {
            uint32_t index = (uint32_t)id - WAV_OPT_TEXT;
            *text = wav_choice[index][
                fx_z63_wav_shutter_selected(state->owner) == index ? 0u : 1u];
        } else if (id >= (int32_t)LOG_OPT_TEXT && id < (int32_t)LOG_OPT_TEXT + (int32_t)FX_Z63_LOG_COUNT) {
            uint32_t index = (uint32_t)id - LOG_OPT_TEXT;
            *text = log_choice[index][1];
        } else if (id >= (int32_t)NLONR_OPT_TEXT &&
                   id < (int32_t)NLONR_OPT_TEXT + (int32_t)FX_Z63_NLOG_NR_COUNT) {
            uint32_t index = (uint32_t)id - NLONR_OPT_TEXT;
            *text = nlonr_choice[index][
                nlog_nr_current(state) == nlonr_option_level[index] ? 0u : 1u];
        } else if (id >= (int32_t)VA_OPT_TEXT &&
                   id < (int32_t)VA_OPT_TEXT + (int32_t)FX_Z63_VIEW_ASSIST_COUNT) {
            uint32_t index = (uint32_t)id - VA_OPT_TEXT;
            *text = va_choice[index][va_current(state) == index ? 0u : 1u];
        } else if (id == SDR_MODE_TEXT) {
            *text = sdr_mode[fx_z63_photo_tools_sdr_heif(state->owner) ? 0u : 1u];
        } else if (id == SDR_TITLE_TEXT) {
            *text = sdr_title[li];
        } else if (id >= (int32_t)SDR_OPT_TEXT && id < (int32_t)SDR_OPT_TEXT + 2) {
            uint32_t index = (uint32_t)id - SDR_OPT_TEXT;
            uint32_t heif = fx_z63_photo_tools_sdr_heif(state->owner) ? 1u : 0u;
            *text = sdr_choice[index][(index == heif) ? 0u : 1u];
        } else if (id == AREA_43_TEXT) {
            *text = area_43_choice[
                fx_z63_photo_tools_image_area(state->owner) == FX_Z63_PHOTO_AREA_43 ? 0u : 1u];
        } else if (id == AREA_239_TEXT) {
            *text = area_239_choice[
                fx_z63_photo_tools_display_area(state->owner) == FX_Z63_PHOTO_AREA_239 ? 0u : 1u];
        } else if (id == AREA_XPAN_TEXT) {
            *text = area_xpan_choice[
                fx_z63_photo_tools_display_area(state->owner) == FX_Z63_PHOTO_AREA_6524 ? 0u : 1u];
        } else if (id == RAW_UNCROP_ROW_TEXT) {
            *text = raw_uncropped_row[li][
                fx_z63_photo_tools_raw_uncropped(state->owner) ? 1u : 0u];
        } else if (id >= (int32_t)OG_OPT_TEXT &&
                   id < (int32_t)OG_OPT_TEXT + (int32_t)FX_Z63_ITEM51_OG_TEXT_COUNT) {
            uint32_t index = (uint32_t)id - OG_OPT_TEXT;
            uint32_t file_type = fx_z63_menu_file_type();
            *text = file_type == FX_Z63_OPENGATE_FILE_PRORES_422 ? opengate_row_prores422[index]
                   : file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW ? opengate_row_prores_raw[index]
                   : (file_type == FX_Z63_OPENGATE_FILE_H265_8BIT ||
                      file_type == FX_Z63_OPENGATE_FILE_H265_10BIT) && index < 6u
                    ? h265_opengate_row[index]
                    : opengate_row[index];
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
            case MASTER_STATUS_TEXT: {
                const z63_fenestra_adapter_t *ad = &state->owner->fenestra_adapter;
                if (!atomic_load_explicit(&state->owner->fenestra_booted, memory_order_acquire)) {
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u, u"booted=");
                    pos = append_u32(state->status_buf, 64u, pos, 0u);
                    pos = append_u16(state->status_buf, 64u, pos, u" init=");
                    pos = append_hex32(state->status_buf, 64u, pos, (uint32_t)ad->init_result);
                    pos = append_u16(state->status_buf, 64u, pos, u" write=");
                    (void)append_hex32(state->status_buf, 64u, pos, save ? save->rc : 0u);
                    *text = state->status_buf;
                    break;
                }
                if (ad->gate.last_result == Z63_GATE_ERR_STORE) {
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u,
                                              status_store_error[li]);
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
                    uint64_t visible = visible_feature_mask(ad);
                    uint32_t armed = popcount64(ad->gate.armed_mask & visible);
                    uint32_t total = popcount64(visible);
                    uint32_t warn = ((ad->gate.failed_arm_mask | ad->gate.failed_row_mask) &
                                     visible) != 0u;
                    uint32_t pos = 0u;
                    pos = append_u16(state->status_buf, 64u, pos,
                                     warn ? status_warn_prefix[li] : status_on_prefix[li]);
                    pos = append_u32(state->status_buf, 64u, pos, armed);
                    pos = append_u16(state->status_buf, 64u, pos, status_slash);
                    pos = append_u32(state->status_buf, 64u, pos, total);
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint64_t now = fx_card_boot_clock_ms(0);
                    if (save->age_ms && now >= save->age_ms) {
                        pos = append_u16(state->status_buf, 64u, pos, u" \u5df2\u5b58");
                        pos = append_u32(state->status_buf, 64u, pos,
                                         (uint32_t)((now - save->age_ms) / 60000u));
                        pos = append_u16(state->status_buf, 64u, pos, u"m");
                    }
                    (void)append_u16(state->status_buf, 64u, pos,
                                     ad->font_armed ? status_misans : status_stock_font[li]);
                    *text = state->status_buf;
                }
                break;
            }
            case ONE_CLICK_TEXT:
                *text = language == 9 ? u"一鍵全開" : u"一键全开";
                break;
            case THANKS_TEXT:
                *text = language == 9 ? u"鳴謝" : u"鸣谢";
                break;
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
    uint32_t log = log_label_type(state ? state->owner : 0, id);
    if (log < FX_Z63_LOG_COUNT) {
        *text = log_choice[log][1];
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    if (state && id == (int32_t)THERMAL_SWITCH_TEXT) {
        uint32_t li = language == 9 ? 1u : 0u;
        uint32_t policy = FX_Z63_THERMAL_POLICY_STOCK;
        if (fx_z63_fenestra_gate_feature_enabled(state->owner, Z63_FEATURE_THERMAL_STOP))
            policy = fx_z63_item51_thermal_policy(state->owner);
        if (policy >= FX_Z63_THERMAL_POLICY_COUNT) policy = FX_Z63_THERMAL_POLICY_STOCK;
        *text = thermal_switch_txt[li][policy];
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    fx_z63_text_original(language, id, text, bytes);
}
