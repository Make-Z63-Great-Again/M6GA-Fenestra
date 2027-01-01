/* Z6III C2.01 Chinese UI text resolver (Simplified & Traditional) + About + menu2.
 * Zero .data/.bss: all dynamic buffers live in FxZ63FeatureState. */
#include "z63_features.h"
#include "z63_menu_registry.h"
#include "native_menus/menu2_projection.h"
#pragma weak fx_z63_pixel_pending
#include "native_menus/photo_sdr_slot.h"
#include "native_menus/menu3_projection.h"
#include "fenestra_card_payload.h"
#include "fenestra_startup_ui.h"

int fx_z63_skip_font_fallback(FxPortState *s, const void *request) {
    (void)request;
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load_explicit(&fs->font.font_active, memory_order_acquire))
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    /* Skip DejaVu fallback when zh-CN (locale 8) renders directly through ZH_CN.HIF. */
    return *(const volatile uint32_t *)(uintptr_t)Z63_C201_LOCALE_ADDR == 8u;
#else
    return 1;
#endif
}

#ifndef FX_PORT_VERSION_STR
#define FX_PORT_VERSION_STR "v0.5.2-beta.16"
#endif

#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
extern uint32_t fx_core_loader_version(void);
#endif

__attribute__((weak)) extern int fx_z63_af_overlay_menu_text_project(
    int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes);
#pragma weak fx_z63_m3_proj_resolve_text
#pragma weak fx_z63_m3_proj_list_label

static uint32_t u16_len(const uint16_t *s) {
    uint32_t n = 0u;
    while (s && s[n]) ++n;
    return n;
}

static uint32_t append_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const uint16_t *src) {
    while (src && *src && pos + 1u < cap) dst[pos++] = *src++;
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_ascii(uint16_t *dst, uint32_t cap, uint32_t pos, const char *src) {
    while (src && *src && pos + 1u < cap) dst[pos++] = (uint16_t)(uint8_t)*src++;
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_u32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    char d[12];
    uint32_t n = 0u;
    do { d[n++] = (char)('0' + (val % 10u)); val /= 10u; } while (val && n < sizeof(d));
    while (n && pos + 1u < cap) dst[pos++] = (uint16_t)(uint8_t)d[--n];
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_hex32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    static const char hex[] = "0123456789ABCDEF";
    for (int sh = 28; sh >= 0 && pos + 1u < cap; sh -= 4)
        dst[pos++] = (uint16_t)hex[(val >> sh) & 0xfu];
    dst[pos] = 0u;
    return pos;
}

static uint32_t set_out(const uint16_t *s, const uint16_t **text, uint32_t *bytes) {
    *text = s;
    *bytes = u16_len(s) * 2u;
    return 1u;
}

static void format_loader_ver(uint16_t *buf, uint32_t cap, uint32_t pos) {
#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
    uint32_t lv = fx_core_loader_version();
    if (!lv) { (void)append_u16(buf, cap, pos, u"未知"); return; }
    pos = append_ascii(buf, cap, pos, "v");
    pos = append_u32(buf, cap, pos, FX_LOADER_VERSION_MAJOR(lv));
    pos = append_ascii(buf, cap, pos, ".");
    pos = append_u32(buf, cap, pos, FX_LOADER_VERSION_MINOR(lv));
    pos = append_ascii(buf, cap, pos, ".");
    pos = append_u32(buf, cap, pos, FX_LOADER_VERSION_PATCH(lv));
    uint32_t pre = FX_LOADER_VERSION_PRE(lv);
    if (pre >= 1u && pre <= 63u) {
        pos = append_ascii(buf, cap, pos, "-alpha.");
        (void)append_u32(buf, cap, pos, pre);
    } else if (pre >= 64u && pre <= 127u) {
        pos = append_ascii(buf, cap, pos, "-beta.");
        (void)append_u32(buf, cap, pos, pre - 63u);
    } else if (pre >= 128u && pre <= 191u) {
        pos = append_ascii(buf, cap, pos, "-rc.");
        (void)append_u32(buf, cap, pos, pre - 127u);
    }
#else
    (void)append_u16(buf, cap, pos, u"未知");
#endif
}

static int resolve_base_label(FxPortState *s, uint32_t off, uint32_t li,
                              const uint16_t **text, uint32_t *bytes) {
    if (off == 10u) {
        FxStartupService *startup = fx_port_core_startup(s);
        uint32_t cmd = atomic_load(&startup->command);
        uint32_t act = atomic_load(&s->activation), mphase = atomic_load(&s->phase);
        FxEnableState st = fx_startup_enable_state(
            fx_startup_service_shutting_down(startup), atomic_load(&startup->phase),
            atomic_load(&startup->desired), atomic_load(&startup->abnormal_flag),
            cmd == FX_START_AUTO_ON || cmd == FX_START_AUTO_OFF || cmd == FX_START_RESET,
            atomic_load(&startup->config_error), act && mphase < 2u, act && mphase == 2u, act && mphase >= 3u);
        const uint16_t *p = 0;
        switch (st) {
        case FX_ENABLE_STOPPING:      p = li ? u"正在停止" : u"正在停止"; break;
        case FX_ENABLE_CHECKING_CARD: p = li ? u"準備中"   : u"准备中";   break;
        case FX_ENABLE_CARD_ERROR:    p = li ? u"卡錯誤"   : u"卡错误";   break;
        case FX_ENABLE_SAVING:        p = li ? u"儲存中"   : u"保存中";   break;
        case FX_ENABLE_SAVE_ERROR:    p = li ? u"錯誤"     : u"错误";     break;
        case FX_ENABLE_ERROR:         p = li ? u"錯誤"     : u"错误";     break;
        case FX_ENABLE_LOADING:       p = li ? u"載入中"   : u"加载中";   break;
        case FX_ENABLE_ON:            p = li ? u"執行中"   : u"运行中";   break;
        case FX_ENABLE_NEXT_OFF:      p = li ? u"已關閉"   : u"已关闭";   break;
        case FX_ENABLE_SAFE_MODE:     p = li ? u"安全模式" : u"安全模式"; break;
        case FX_ENABLE_NEXT_ON:       p = li ? u"已開啟"   : u"已开启";   break;
        default:                      p = li ? u"已關閉"   : u"已关闭";   break;
        }
        return (int)set_out(p, text, bytes);
    }
    static const uint16_t *const zh[26] = {
        u"扩展功能", u"扩展应用", u"虚拟设置", u"易失模式", u"返回", u"无已加载的插件",
        u"虚拟模式", u"清除虚拟设置", u"正在清除", u"已清除", 0, u"插件管理",
        u"启动自动加载", u"正常模式", u"开启", u"关闭", u"重置启动配置", 0, 0, 0,
        u"USB 调试", u"上一页", u"下一页", u"安全格式化", u"UI 资源不可用", u"重试"
    };
    static const uint16_t *const tw[26] = {
        u"擴展功能", u"擴展應用", u"虛擬設定", u"易失模式", u"返回", u"無已載入的插件",
        u"虛擬模式", u"清除虛擬設定", u"正在清除", u"已清除", 0, u"模組管理",
        u"啟動自動載入", u"正常模式", u"開啟", u"關閉", u"重設啟動設定", 0, 0, 0,
        u"USB 偵錯", u"上一頁", u"下一頁", u"安全格式化", u"UI 資源不可用", u"重試"
    };
    const uint16_t *const *tab = li ? tw : zh;
    if (off < 26u && tab[off]) return (int)set_out(tab[off], text, bytes);
    return 0;
}

static void format_status(FxPortState *s, FxZ63FeatureState *fs, uint32_t li, int summary) {
    uint16_t *buf = fs->status_buf;
    if (atomic_load_explicit(&fs->gate.save_error, memory_order_acquire)) {
        uint32_t pos = append_u16(buf, 64u, 0u, li ? u"狀態: 儲存失敗 r" : u"状态: 保存失败 r");
        (void)append_hex32(buf, 64u, pos, atomic_load_explicit(&fs->gate.last_save_rc, memory_order_acquire));
        return;
    }
    if (!atomic_load_explicit(&fs->gate.master_on, memory_order_acquire)) {
        uint32_t bad = (uint32_t)fs->gate.failed_rollback_mask;
        if (!bad) { (void)append_u16(buf, 64u, 0u, li ? u"狀態: 已關閉 (預設模式)" : u"状态: 已关闭 (默认模式)"); return; }
        uint32_t pos = append_u16(buf, 64u, 0u, li ? u"狀態: 已關閉 (回滾失敗 0x" : u"状态: 已关闭 (回滚失败 0x");
        pos = append_hex32(buf, 64u, pos, bad);
        (void)append_u16(buf, 64u, pos, u")");
        return;
    }
    uint32_t count = atomic_load_explicit(&s->modules, memory_order_acquire);
    uint32_t catalog = atomic_load(&fs->menu2.catalog_count);
    uint32_t pos = append_u16(buf, 64u, 0u, li ? u"狀態: " : u"状态: ");
    pos = append_u32(buf, 64u, pos, catalog ? catalog : count);
    pos = append_u16(buf, 64u, pos, li ? u" 個插件" : u" 个插件");
    if (!count && !catalog) {
        int font_on = atomic_load_explicit(&fs->font.font_active, memory_order_acquire) != 0u;
        (void)append_u16(buf, 64u, pos,
                         font_on ? (li ? u" / 自訂字體" : u" / 自定义字体")
                                 : (li ? u" / 預設字體" : u" / 默认字体"));
        return;
    }
    uint32_t ok_n = 0u, flt_n = 0u, first_err = 0u, fault_idx = UINT32_MAX, m2_n = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        FxPlatformOwner *o = s->owners ? s->owners[i] : 0;
        FxPortModuleWorker *w = s->workers ? s->workers[i] : 0;
        uint32_t ph = o ? atomic_load_explicit(&o->phase, memory_order_acquire) : 0u;
        uint32_t wph = w ? fx_port_worker_phase(w) : 0u;
        if (ph == FX_OWNER_FAULT || wph == FX_PORT_WORKER_FAULT) {
            ++flt_n;
            if (!first_err) {
                uint32_t werr = w ? fx_port_worker_error(w) : 0u;
                first_err = werr ? werr : (o ? atomic_load_explicit(&o->first_error, memory_order_acquire) : 0u);
                fault_idx = i;
            }
        } else if (ph == FX_OWNER_RUNNING || ph == FX_OWNER_FINISHED) {
            ++ok_n;
        }
    }
    if (summary) {
        pos = append_u16(buf, 64u, 0u, li ? u"已載入模組: " : u"已加载插件: ");
        pos = append_u32(buf, 64u, pos, ok_n);
        pos = append_u16(buf, 64u, pos, u"/");
        pos = append_u32(buf, 64u, pos, catalog ? catalog : count);
        static const uint16_t *const hint[][2] = {
            {u"", u""}, {u" 检查中", u" 檢查中"}, {u" 请退出菜单", u" 請退出選單"},
            {u" 待加载", u" 待載入"}, {u" 加载中", u" 載入中"}, {u" 已更新", u" 已更新"},
            {u" 无变化", u" 無變更"}, {u" 无更新包", u" 無更新包"}, {u" 请稍后重试", u" 請稍後重試"},
            {u" 需重启", u" 需重啟"}, {u" 更新包无效", u" 更新包無效"}, {u" 更新失败", u" 更新失敗"}
        };
        uint32_t status = atomic_load(&fs->update_status);
        if (status < sizeof(hint) / sizeof(hint[0])) (void)append_u16(buf, 64u, pos, hint[status][li]);
        return;
    }
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i)
        if (fs->menu2.slots[i].in_use) ++m2_n;
    pos = append_ascii(buf, 64u, pos, " (A");
    pos = append_u32(buf, 64u, pos, ok_n);
    if (flt_n) {
        pos = append_ascii(buf, 64u, pos, " F");
        pos = append_u32(buf, 64u, pos, flt_n);
        if (fault_idx != UINT32_MAX) {
            pos = append_ascii(buf, 64u, pos, "-");
            pos = append_u32(buf, 64u, pos, fault_idx);
        }
        pos = append_ascii(buf, 64u, pos, " E");
        pos = append_u32(buf, 64u, pos, first_err);
    }
    pos = append_ascii(buf, 64u, pos, " M");
    pos = append_u32(buf, 64u, pos, m2_n);
    (void)append_ascii(buf, 64u, pos, ")");
}

static int resolve_help_label(uint32_t off, uint32_t li,
                              const uint16_t **text, uint32_t *bytes) {
    static const uint16_t *const help_zh[10] = {
        u"管理 RAW 预拍摄和 SDR HEIF。",
        u"调整视频格式、码率、构图与录音相关扩展。",
        u"调整取景网格、手持提示、快门声等辅助。",
        u"调整主体识别、人脸登记与对焦模型扩展。",
        u"调整系统设置、USB 调试、插件管理与开发者选项。",
        u"调整其他归类或未分类的扩展功能开关。",
        u"查看当前版本、许可证与开源说明信息。",
        u"管理已加载的扩展功能、按需插件与系统设置（不写入闪存）。",
        u"显示当前虚拟 NVM 设置保护状态（仅保存在内存与存储卡）。",
        u"将扩展功能开关恢复为默认关闭状态。",
    };
    static const uint16_t *const help_tw[10] = {
        u"管理 RAW 預拍攝和 SDR HEIF。",
        u"調整短片格式、碼率、構圖與錄音相關擴展。",
        u"調整取景格線、手持提示、快門聲等輔助。",
        u"調整主體識別、人臉登記與對焦模型擴展。",
        u"調整系統設定、USB 偵錯、模組管理與開發者選項。",
        u"調整其他類別或未分類的擴展功能開關。",
        u"檢視目前版本、授權條款與開源說明資訊。",
        u"管理已載入的擴展功能、按需模組與系統設定（不寫入快閃記憶體）。",
        u"顯示目前虛擬 NVM 設定保護狀態（僅儲存在記憶體與記憶卡）。",
        u"將擴展功能開關恢復為預設關閉狀態。",
    };
    if (off >= 32u && off < 42u)
        return (int)set_out((li ? help_tw : help_zh)[off - 32u], text, bytes);
    static const uint16_t *const photo_native[8] = {
        u"RAW（未裁切）", u"4:3 (24×18)", u"2.39:1", u"65:24",
        u"SDR 模式", u"SDR 格式", u"JPEG", u"HEIF"
    };
    if (off >= 42u && off < 50u)
        return (int)set_out(photo_native[off - 42u], text, bytes);
    static const uint16_t *const builtin_zh[8] = {
        u"显示插件状态。在扩展功能末行按 OK 更新插件。",
        u"查看并启用或停用存储卡中的各个插件。",
        u"开机时是否自动加载存储卡上的扩展功能。",
        u"允许远程操控菜单、按键、开关与内存查看，平时保持关闭。",
        u"连接电脑读写扩展文件与查看日志（默认开启）。",
        u"格式化存储卡时保护扩展插件文件夹不被删除。",
        u"清除本次运行的虚拟修改，恢复默认状态。",
        u"重置启动配置，下次开机恢复正常启动。",
    };
    static const uint16_t *const builtin_tw[8] = {
        u"顯示模組狀態。在擴展功能末行按 OK 更新模組。",
        u"檢視並啟用或停用記憶卡中的各個模組。",
        u"開機時是否自動載入記憶卡上的擴展功能。",
        u"允許外部操控選單與開關、模擬按壓及檢視記憶體。平時請關閉。",
        u"連接電腦可存取擴展檔案及檢視系統記錄（預設開啟）。",
        u"格式化記憶卡時保護擴展資料夾不被刪除。",
        u"清除本次執行的虛擬修改，恢復預設狀態。",
        u"重設啟動設定，下次開機恢復正常啟動。",
    };
    if (off >= 50u && off < 58u)
        return (int)set_out((li ? builtin_tw : builtin_zh)[off - 50u], text, bytes);
    if (off >= 58u && off < Z63_TEXT_M2_OFFSET && fx_z63_af_overlay_menu_text_project &&
        fx_z63_af_overlay_menu_text_project(li ? 9 : 0, (int32_t)(Z63_TEXT_BASE + off), text, bytes))
        return 1;
    return 0;
}

static int resolve_sys_label(FxPortState *s, FxZ63FeatureState *fs, uint32_t off, uint32_t li,
                             const uint16_t **text, uint32_t *bytes) {
    if (off == 0u) {
        int on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
        return (int)set_out(on ? (li ? u"擴展功能 總開關: 開啟" : u"扩展功能 总开关: 开启")
                               : (li ? u"擴展功能 總開關: 關閉" : u"扩展功能 总开关: 关闭"), text, bytes);
    }
    if (off == 1u || off == Z63_TEXT_PLUGIN_COUNT - Z63_TEXT_BASE) {
        format_status(s, fs, li, off != 1u);
        return (int)set_out(fs->status_buf, text, bytes);
    }
    if (off == 10u) {
        int m_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
        return (int)set_out(m_on ? (li ? u"開發者模式" : u"开发者模式")
                                 : (li ? u"開發者模式 (需先開總開關)" : u"开发者模式 (需先开总开关)"), text, bytes);
    }
    static const uint16_t *const cat_tw[4] = {
        u"相片功能", u"短片功能", u"對焦與識別", u"系統設定"
    };
    if (li && off >= 2u && off <= 9u)
        return (int)set_out(cat_tw[(off - 2u) & 3u], text, bytes);
    if (li && off == 26u) return (int)set_out(u"本頁無可用項目", text, bytes);
    if (li && off == 29u) return (int)set_out(u"通用功能", text, bytes);
    if (li && off == 30u) return (int)set_out(u"偵錯功能", text, bytes);
    if (li && off == 31u) return (int)set_out(u"其他功能", text, bytes);
    static const uint16_t *const sys_zh[32] = {
        0, 0, u"照片功能", u"视频功能", u"对焦与识别", u"系统设置",
        u"照片功能", u"视频功能", u"对焦与识别", u"系统设置", 0, u"恢复默认设置",
        u"关于 Fenestra", u"查看版本、许可证和版权说明",
        0, u"当前 Z6III C2.01 Port 版本",
        u"Boot版本号: Fenestra 1.0.0", u"相机扩展平台，不是原厂功能",
        0, u"NOR 启动引导器版本",
        u"机型: Z6III C2.01", u"只适用于这个机型和固件版本",
        u"许可证: PolyForm NC 1.0.0", u"全文在项目的 LICENSE 文件",
        u"版权: Fenestra contributors", u"与 Nikon、RED 无关，未获其认可",
        u"本页暂无项目", u"上一页", u"下一页",
        u"通用功能", u"调试功能", u"其他功能"
    };
    if (off == 14u) {
        uint32_t pos = append_u16(fs->about_port_buf, 64u, 0u, u"Port版本号: ");
        (void)append_ascii(fs->about_port_buf, 64u, pos, FX_PORT_VERSION_STR);
        return (int)set_out(fs->about_port_buf, text, bytes);
    }
    if (off == 18u) {
        uint32_t pos = append_u16(fs->about_loader_buf, 64u, 0u, u"Loader版本号: ");
        format_loader_ver(fs->about_loader_buf, 64u, pos);
        return (int)set_out(fs->about_loader_buf, text, bytes);
    }
    if (off < 32u && sys_zh[off]) return (int)set_out(sys_zh[off], text, bytes);
    if (off == 53u && atomic_load(&fs->gate.dev_disk))
        return (int)set_out(li ? u"可由電腦操作及查看記憶體。此卡保存開關設定。"
                               : u"允许远程操作与读取内存。此卡会记住开关设置。", text, bytes);
    return resolve_help_label(off, li, text, bytes);
}

/* Some reduced builds link only the text resolver. */
#pragma weak fx_z63_photo_tools_sdr_shown

/* Never imply that a queued or paused preference is ready to encode. */
static const uint16_t *choice_label(const FxZ63Menu2Slot *sl, uint32_t li) {
    if (!fx_z63_menu2_sdr_choice(sl)) return sl->options[sl->value];
    const int shown = fx_z63_photo_tools_sdr_shown ? fx_z63_photo_tools_sdr_shown() : 0;
    if (sl->value == 2u) {
        if (shown == 1) return li ? u"HEIF 超高畫質" : u"HEIF 超精细";
        if (shown == FX_Z63_PT_SDR_PAUSED) return li ? u"HEIF 超高畫質 (已停)" : u"HEIF 超精细 (暂停)";
        return li ? u"HEIF 超高畫質 (套用中)" : u"HEIF 超精细 (应用中)";
    }
    if (shown == 1) return u"HEIF";
    if (shown == FX_Z63_PT_SDR_PAUSED)
        return sl->options[1][4] ? sl->options[1] : (li ? u"HEIF (已停)" : u"HEIF (暂停)");
    if (sl->value == 1u) return li ? u"HEIF (套用中)" : u"HEIF (应用中)";
    return sl->options[0];
}

static int m2_uses_slider(const FxZ63Menu2Slot *sl) {
    uint32_t p = sl->place;
    return (p >= FX_Z63_MENU_PLACE_CAT_PHOTO && p <= FX_Z63_MENU_PLACE_OWN_PAGE) ||
           (p >= FX_Z63_MENU_PLACE_CAT_ASSIST && p <= FX_Z63_MENU_PLACE_CAT_OTHER);
}

static void append_m2_toggle(FxZ63FeatureState *fs, FxZ63Menu2Slot *sl,
                             uint32_t idx, uint32_t li, uint32_t pos) {
    if (!m2_uses_slider(sl)) {
        pos = append_u16(sl->text_buf, 64u, pos, u": ");
        pos = append_u16(sl->text_buf, 64u, pos, sl->value ? (li ? u"開啟" : u"开启") : (li ? u"關閉" : u"关闭"));
    }
    uint32_t index = fx_z63_switch_index(&fs->menu2, idx);
    if (index == UINT32_MAX) return;
    uint64_t mask = UINT64_C(1) << fs->menu2.boot_bits[index];
    uint64_t slots = UINT64_C(1) << index;
    uint32_t peer = rate_peer(&fs->menu2, index);
    if (peer != UINT32_MAX) {
        slots |= UINT64_C(1) << peer;
        mask = Z63_RATE_BITS;
    }
    uint64_t next = atomic_load(&fs->gate.next_mask);
    if (atomic_load(&fs->gate.save_error))
        (void)append_u16(sl->text_buf, 64u, pos, li ? u" (未儲存)" : u" (未保存)");
    else if (fs->switch_failed & slots)
        (void)append_u16(sl->text_buf, 64u, pos, li ? u" (請重啟)" : u" (请重启)");
    else if (fs->switch_pending & slots)
        (void)append_u16(sl->text_buf, 64u, pos, (next & mask) ? (li ? u" (載入中)" : u" (加载中)")
                                                              : (li ? u" (關閉中)" : u" (关闭中)"));
    else if ((fs->menu2.boot_mask ^ next) & mask & fs->gate.catalog_mask) {
        if (atomic_load(&fs->gate.dirty) || atomic_load(&fs->gate.saving))
            (void)append_u16(sl->text_buf, 64u, pos, li ? u" (儲存中)" : u" (保存中)");
        else (void)append_u16(sl->text_buf, 64u, pos, li ? u" (重啟生效)" : u" (重启生效)");
    } else if (idx != index && !sl->value && (next & mask))
        (void)append_u16(sl->text_buf, 64u, pos, li ? u" (已載入，待開啟)" : u" (已加载，待开启)");
}

static const uint16_t *pixel_title(FxZ63FeatureState *fs, uint32_t li) {
    int state = fx_z63_pixel_pending ? fx_z63_pixel_pending() : 0;
    if (state == 2) {
        int ready = 0;
        if (!atomic_exchange(&fs->menu2.lock, 1u)) {
            ready = z63_pixel_list(fs) < Z63_MENU2_SLOTS;
            atomic_store(&fs->menu2.lock, 0u);
        } else atomic_store(&fs->menu2.dirty, 1u);
        if (!ready) return li ? u"像素位移合成 (準備中)" : u"像素位移合成 (准备中)";
    }
    if (state == 4) return li ? u"像素位移合成 (請重啟)" : u"像素位移合成 (请重启)";
    if (state == 3) return li ? u"像素位移合成 (載入失敗)" : u"像素位移合成 (加载失败)";
    return u"像素位移合成";
}

static int resolve_m2_label(FxZ63FeatureState *fs, uint32_t off, uint32_t li,
                            const uint16_t **text, uint32_t *bytes) {
    uint32_t idx = (off - Z63_TEXT_M2_OFFSET) / Z63_TEXT_M2_STRIDE;
    uint32_t sub = (off - Z63_TEXT_M2_OFFSET) % Z63_TEXT_M2_STRIDE;
    if (idx >= Z63_MENU2_SLOTS) return 0;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
    if (!sl->in_use) return (int)set_out(u"", text, bytes);
    if (sl->place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265) {
        if (sub == 0u) return (int)set_out(sl->title[li][0] ? sl->title[li] : sl->title[0], text, bytes);
        if (sub == Z63_H265_VALUE)
            return (int)set_out(sl->list_labels && sl->list_selected < sl->list_total
                ? sl->list_labels[sl->list_selected] : u"", text, bytes);
    }
    if (idx + 1u == fs->pixel_slot) {
        if (sub == Z63_PIXEL_HELP)
            return (int)set_out(li ? u"開啟後選取掃描照片。" : u"打开后选择扫描照片。", text, bytes);
        if (sub == Z63_PIXEL_TITLE) {
            return (int)set_out(pixel_title(fs, li), text, bytes);
        }
    }
    /* The catalog switch is replaced by the WLM toggle after startup. Show the
     * same name and the Nikon path in both states, including RAW-only mode. */
    int photo_tools = fx_z63_photo_switch(sl) ||
        (idx < atomic_load(&fs->menu2.catalog_count) && fs->menu2.boot_bits[idx] == 24u);
    if (sub == 1u && photo_tools)
        return (int)set_out(li ? u"影像品質選 JPEG 或 RAW+JPEG，在色調模式的 SDR 上按 ▶。"
                                : u"图像品质选 JPEG 或 RAW+JPEG，在色调模式的 SDR 上按 ▶。", text, bytes);
    if (sub == 0u) {
        const uint16_t *t = sl->title[li][0] ? sl->title[li] : sl->title[0];
        if (photo_tools) t = u"SDR HEIF";
        uint32_t pos = append_u16(sl->text_buf, 64u, 0u, t);
        if (sl->control == FX_Z63_MENU2_CONTROL_TOGGLE) {
            append_m2_toggle(fs, sl, idx, li, pos);
        } else if ((sl->control == FX_Z63_MENU2_CONTROL_CHOICE ||
                    sl->control == FX_Z63_MENU2_CONTROL_RADIO ||
                    sl->control == FX_Z63_MENU2_CONTROL_STATUS) &&
                   sl->value < sl->option_count && sl->options[sl->value][0]) {
            pos = append_u16(sl->text_buf, 64u, pos, u": ");
            (void)append_u16(sl->text_buf, 64u, pos, choice_label(sl, li));
        } else if (sl->control == FX_Z63_MENU2_CONTROL_LIST &&
                   sl->list_labels && sl->list_selected < sl->list_total &&
                   sl->list_labels[sl->list_selected][0]) {
            const uint16_t *lbl = sl->list_labels[sl->list_selected];
            if (lbl[0] == (uint16_t)'*' && lbl[1]) ++lbl;
            pos = append_u16(sl->text_buf, 64u, pos, u": ");
            (void)append_u16(sl->text_buf, 64u, pos, lbl);
        }
        return (int)set_out(sl->text_buf, text, bytes);
    }
    if (sub == 1u) return (int)set_out(sl->help[li][0] ? sl->help[li] : sl->help[0], text, bytes);
    if (sub >= 2u && sub < 6u) return (int)set_out(sl->options[sub - 2u], text, bytes);
    return (int)set_out(u"", text, bytes);
}

int fx_z63_lookup_text_lang(FxPortState *s, int32_t language, int32_t id,
                            const uint16_t **text, uint32_t *bytes) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0;
    uint32_t li = (language == 9) ? 1u : 0u;
    if (id >= (int32_t)FX_PORT_TEXT_BASE && id < (int32_t)(FX_PORT_TEXT_BASE + 26u))
        return resolve_base_label(s, (uint32_t)id - FX_PORT_TEXT_BASE, li, text, bytes);
    if (id < (int32_t)Z63_TEXT_BASE || id >= (int32_t)(Z63_TEXT_BASE + Z63_MENU_TEXT_SLOTS)) {
        if (fx_z63_af_overlay_menu_text_project &&
            fx_z63_af_overlay_menu_text_project(language, id, text, bytes))
            return 1;
        return 0;
    }
    uint32_t off = (uint32_t)id - Z63_TEXT_BASE;
    if (id == (int32_t)Z63_TEXT_SDR_ULTRA)
        return (int)set_out(li ? u"HEIF 超高畫質" : u"HEIF 超精细", text, bytes);
    if (off >= Z63_TEXT_OG_OFFSET) {
        static const uint16_t labels[][24] = {
            u"[FX 3:2] 6048x4032 30p", u"[FX 3:2] 6048x4032 25p", u"[FX 3:2] 6048x4032 24p",
            u"[FX 3:2] 4032x2688 30p", u"[FX 3:2] 4032x2688 25p", u"[FX 3:2] 4032x2688 24p",
        };
        return (int)set_out(labels[off - Z63_TEXT_OG_OFFSET], text, bytes);
    }
    if (id == (int32_t)(Z63_TEXT_PHOTO_NATIVE_BASE + 4u)) {
        for (uint32_t i = 0; i < Z63_MENU2_SLOTS; ++i) {
            const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
            if (sl->in_use && sl->visible && sl->enabled && fx_z63_menu2_sdr_choice(sl))
                return resolve_m2_label(fs, Z63_TEXT_M2_OFFSET + i * Z63_TEXT_M2_STRIDE, li, text, bytes);
        }
        return (int)set_out(u"SDR", text, bytes);
    }
    if (off < Z63_TEXT_M2_OFFSET) return resolve_sys_label(s, fs, off, li, text, bytes);
    if (off < Z63_TEXT_LIST_OFFSET) return resolve_m2_label(fs, off, li, text, bytes);
    if (off >= Z63_TEXT_VN_OFFSET && off < Z63_TEXT_VN_OFFSET + 3u) {
        static const uint16_t *const k_vn_zh[3] = {
            u"S-Log3",
            u"Log3G10",
            u"选择 Log 曲线；右键设置 LUT",
        };
        static const uint16_t *const k_vn_en[3] = {
            u"S-Log3",
            u"Log3G10",
            u"Pick Log curve; Right for LUT",
        };
        return (int)set_out((li ? k_vn_en : k_vn_zh)[off - Z63_TEXT_VN_OFFSET], text, bytes);
    }
    if (off >= Z63_TEXT_M3_OFFSET &&
        off < Z63_TEXT_M3_OFFSET + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE &&
        fx_z63_m3_proj_resolve_text &&
        fx_z63_m3_proj_resolve_text(off, li, text, bytes))
        return 1;
    uint32_t item = off - Z63_TEXT_LIST_OFFSET;
    if (fs->menu2.list_m3_handle && fx_z63_m3_proj_list_label &&
        fx_z63_m3_proj_list_label(fs->menu2.list_m3_handle, item, text, bytes))
        return 1;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    if (sl->in_use && sl->list_labels && item < sl->list_total)
        return (int)set_out(sl->list_labels[item], text, bytes);
    return (int)set_out(u"", text, bytes);
}
