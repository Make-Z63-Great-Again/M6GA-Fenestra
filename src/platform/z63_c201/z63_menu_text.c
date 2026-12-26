/* Z6III C2.01 Chinese UI text resolver (Simplified & Traditional) + About + menu2.
 * Zero .data/.bss: all dynamic buffers live in FxZ63FeatureState. */
#include "z63_features.h"
#include "fenestra_card_payload.h"
#include "fenestra_startup_ui.h"

#ifndef FX_PORT_VERSION_STR
#define FX_PORT_VERSION_STR "v0.4.0-alpha.4"
#endif

#ifdef FX_CORE_PORT_DYNAMIC_DRIVE
extern uint32_t fx_core_loader_version(void);
#endif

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

static void format_status(FxPortState *s, FxZ63FeatureState *fs, uint32_t li) {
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
    uint32_t pos = append_u16(buf, 64u, 0u, li ? u"狀態: " : u"状态: ");
    pos = append_u32(buf, 64u, pos, count);
    pos = append_u16(buf, 64u, pos, li ? u" 個插件" : u" 个插件");
    if (!count) {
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

static int resolve_sys_label(FxPortState *s, FxZ63FeatureState *fs, uint32_t off, uint32_t li,
                             const uint16_t **text, uint32_t *bytes) {
    if (off == 0u) {
        int on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
        return (int)set_out(on ? (li ? u"擴展功能 總開關: 開啟" : u"扩展功能 总开关: 开启")
                               : (li ? u"擴展功能 總開關: 關閉" : u"扩展功能 总开关: 关闭"), text, bytes);
    }
    if (off == 1u) { format_status(s, fs, li); return (int)set_out(fs->status_buf, text, bytes); }
    if (off == 10u) {
        int m_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
        int d_on = atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire) != 0u;
        if (!m_on) return (int)set_out(li ? u"開發者模式: 關閉 (需先開總開關)" : u"开发者模式: 关闭 (需先开总开关)", text, bytes);
        return (int)set_out(d_on ? (li ? u"開發者模式: 開啟" : u"开发者模式: 开启")
                                 : (li ? u"開發者模式: 關閉" : u"开发者模式: 关闭"), text, bytes);
    }
    static const uint16_t *const cat_tw[4] = {
        u"相片功能", u"短片功能", u"對焦與識別", u"系統設定"
    };
    if (li && off >= 2u && off <= 9u)
        return (int)set_out(cat_tw[(off - 2u) & 3u], text, bytes);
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
        u"无已加载的插件", u"上一页", u"下一页",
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
    return 0;
}

static int resolve_m2_label(FxZ63FeatureState *fs, uint32_t off, uint32_t li,
                            const uint16_t **text, uint32_t *bytes) {
    uint32_t idx = (off - 64u) / Z63_TEXT_M2_STRIDE;
    uint32_t sub = (off - 64u) % Z63_TEXT_M2_STRIDE;
    if (idx >= Z63_MENU2_SLOTS) return 0;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
    if (!sl->in_use) return (int)set_out(u"", text, bytes);
    if (sub == 0u) {
        const uint16_t *t = sl->title[li][0] ? sl->title[li] : sl->title[0];
        uint32_t pos = append_u16(sl->text_buf, 64u, 0u, t);
        if (sl->control == FX_Z63_MENU2_CONTROL_TOGGLE) {
            pos = append_u16(sl->text_buf, 64u, pos, u": ");
            (void)append_u16(sl->text_buf, 64u, pos, sl->value ? (li ? u"開啟" : u"开启") : (li ? u"關閉" : u"关闭"));
        } else if ((sl->control == FX_Z63_MENU2_CONTROL_CHOICE ||
                    sl->control == FX_Z63_MENU2_CONTROL_STATUS) &&
                   sl->option_count > 0u && sl->value < sl->option_count) {
            pos = append_u16(sl->text_buf, 64u, pos, u": ");
            (void)append_u16(sl->text_buf, 64u, pos, sl->options[sl->value]);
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
    if (id < (int32_t)Z63_TEXT_BASE || id >= (int32_t)(Z63_TEXT_BASE + Z63_FEATURE_TEXT_SLOTS))
        return 0;
    uint32_t off = (uint32_t)id - Z63_TEXT_BASE;
    if (off < 64u) return resolve_sys_label(s, fs, off, li, text, bytes);
    if (off < 448u) return resolve_m2_label(fs, off, li, text, bytes);
    uint32_t item = off - 448u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    if (sl->in_use && sl->list_labels && item < sl->list_total)
        return (int)set_out(sl->list_labels[item], text, bytes);
    return (int)set_out(u"", text, bytes);
}
