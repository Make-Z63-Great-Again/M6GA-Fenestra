# `menu.c` / `fenestra_gate.c` 瘦身迁移计划（基线 `9085628`）

> 2026-12-23：下列功能已从本仓拿掉，本文提到它们的地方只作历史记录：3:2（Open Gate）录制、ProRes 422/LT/Proxy 档位、H.265 码率档、变形还原、黑电平修正、RAW 预拍、N-Log 高 ISO 降噪、S-Log3/Log3G10 监看还原表、自定义 Log 图标。见 [z63-removed-features.md](../z63-removed-features.md)。

本计划只针对已知可工作的旧 Port 基线 `9085628`，不包含 PR #29/#31/#32/#26 的代码。本轮只落文档，不改运行时行为，不推送。

设计依据：`M6GA-SPLIT-DESIGN-20261221.md` §1.2、§2。本文把该设计落成逐函数、逐 byte 的归属表和可独立构建的迁移顺序。

## 1. 结论与验收目标

- `src/platform/z63_c201/menu.c` 最终只留 Port 钩子转发、服务绑定和安装入口，源码大小硬门限 **< 10 KB**；业务行、文案、页面表和功能判断全部移出。
- 通用菜单注册、布局、文字分派和原生页面发布移到 Fenestra 的 `z63.menu` 服务；通用开关合同、状态镜像和诊断移到 `z63.gate` 服务。
- 具体功能菜单、文案和门控策略移到 M6GA-Plugins，每个插件使用本文列出的精确 `dev-<功能名>` 分支。
- `fenestra_gate.c` 只保留启动/适配器接线与薄 ABI 入口；配置格式、持久化语义、主开关页面和逐功能 arm/rollback/reset 策略迁出。
- 每个迁移 PR 都必须保持页面 ID、行 ID、文字 ID、文字字节、事件顺序、默认关闭行为、配置格式和失败回滚语义不变。
- 所有 PR 跑 `tools/check_public_export.py`，必须 0 违规；不写卡、不写 Flash/NOR/NAND/NVM、不刷机；不新增 `APP_READY` 前卡 I/O。

## 2. 字节口径

下表按“源码行段的 UTF-8 + CRLF 字节数”计量，覆盖每个文件的全部行，数字相加等于文件实际大小。它表示迁移预算，不等同于最终 ELF `.text` 大小。

| 文件 | 实际大小 | 说明 |
|---|---:|---|
| `src/platform/z63_c201/menu.c` | 157,228 B | 本次主目标 |
| `src/platform/z63_c201/fenestra_gate.c` | 37,528 B | 本次主目标 |
| `src/platform/z63_c201/menu_layout.c` | 10,535 B | 只作为依赖边界阅读，不计入上面两个文件 |

归属代码：

- **(A) Port hub**：只保留导出钩子、薄转发、安装/启动顺序。`menu.c` 最终 < 10 KB。
- **(B) SDK service**：Fenestra 内 `z63.menu` / `z63.gate` 的通用机制。
- **(C) M6GA-Plugins**：具体功能插件，精确到 `dev-*` 分支。

### 2.1 `menu.c` 总量对账

| 去向 | 源码字节 | 占比 |
|---|---:|---:|
| (B) `z63.menu` SDK service | 52,289 B | 33.3% |
| (C) `menu.c` 内各功能插件合计 | 104,783 B | 66.6% |
| (A) 现有可保留钩子片段 | 156 B | 0.1% |
| **合计** | **157,228 B** | **100%** |

(A) 的 156 B 不是最终 hub 大小；最终 hub 的转发壳是重写出来的一小块。预算为 3.5–5.5 KB，合并门限固定为 `< 9,216 B`。

### 2.2 `fenestra_gate.c` 总量对账

| 去向 | 源码字节 | 占比 |
|---|---:|---:|
| (A) Port 启动/恢复骨架 | 2,806 B | 7.5% |
| (B) `z63.gate` SDK service | 7,306 B | 19.5% |
| (C) 功能插件合计 | 27,414 B | 73.0% |
| 行尾/分隔尾差 | 2 B | 0.0% |
| **合计** | **37,528 B** | **100%** |

## 3. 服务边界

### 3.1 `z63.menu`

服务只暴露具名操作，不把 Port 裸地址交给 EL0：

- `REGISTER(row_desc)` / `UNREGISTER(handle)`：插件注册页面行、可见性回调、文本键和事件回调。
- `SHOW(handle, visible)` / `DISPATCH(handle, event, value)`：只做注册表与事件路由。
- `LAYOUT(video|monitor|page, rows, events)`：通用行复制、事件改写、菜单构建和原子发布留在 Port 原生上下文。
- 文本服务只按插件已注册描述提供 ID → 本地化文字；不再在中心文件里按功能写大段 `if/else`。
- 文件复制、字体表发布和 `FxNativeDescriptor` 切换仍由 Port 服务完成，插件不接触裸指针。

### 3.2 `z63.gate`

- `SET` / `GET` / `PERSIST` / `RESTORE_FACTORY` / `DISPATCH` 是唯一插件入口。
- `z63.gate` 保留主开关/录制忙检查、`sync_port_mirrors`、保存诊断和失败关闭语义。
- `cfgmenu` 插件拥有 `FXGT1`/`FXGT2`/`FXGT3` 记录、CRC、`MODULES.CFG` 兼容读取、主开关页面和版本迁移策略。
- 每个功能插件注册自己的 arm/rollback/reset 回调。插件尚未注册回调时只能保持“未启用/待应用”，不得放行。
- `boot` 顺序和 `fx_z63_fenestra_adapter_init/boot` 仍在 Port。`PERSIST` 在 `APP_READY` 前必须拒绝；若审计发现旧 load 路径存在更早卡 I/O，先单独修门禁，不在迁移 PR 中夹带。
- `r3d` 在 `APP_READY` 前保持现有 pending 机制；插件注册晚于 boot 时也走 pending，不在回调缺失时标记已启用。

### 3.3 `menu_layout.c`

- `copy_handler`、`place_row`、`fx_z63_video_layout_filtered`、`fx_z63_video_layout`、`fx_z63_monitor_layout` 是通用引擎，归入 `z63.menu`。
- `fx_z63_frame_layout_prepare` 的 Open Gate 行表由 `opengate` 提供，`z63.menu` 只做描述校验和应用。
- 这些字节不重复计入 `menu.c` / `fenestra_gate.c` 的 157,228 B / 37,528 B。

## 4. Port hub 保留项（A）

最终 `menu.c` 只保留下列导出名的薄入口和服务绑定：

`fx_z63_menu_install`、`fx_z63_menu_page`、`fx_z63_menu_text`、`fx_z63_menu_font`、`fx_z63_menu_navigate`、`fx_z63_menu_snapshot`、`fx_z63_menu_sync_projection`、`fx_z63_menu_sync_setup`、`fx_z63_menu_file_type`、`fx_z63_menu_frame_row_allowed`、`fx_z63_menu_frame_map_id`、`fx_z63_bl_menu_row_show`、`fx_z63_bl_menu_row_value`、`fx_z63_bl_menu_offset`、`fx_z63_bl_menu_addable`、`fx_z63_menu_ext_register`、`fx_z63_menu_ext_show`、`fx_z63_menu_ext_unregister`、`fx_z63_menu_ext_event`。

硬约束：hub 内不得出现功能开关分支、功能文案表、页面绝对地址表或 `menu_layout.c` 的算法复制品。原始 `fx_z63_menu_font` 钩子（476 B）先留作 ABI 入口，字体选择策略归 `zh_font`。

最终 `fenestra_gate.c` 只保留 `fx_z63_fenestra_gate_boot` 的 Port 启动顺序、适配器初始化和薄导出转发；目标 3.5–5 KB。原 725–785 行约 2.8 KB 是保留基座。

## 5. `menu.c` 逐函数/功能组映射

大函数先列总目标，内部按 §6 的拆分清单逐块归属。标记 `(B)+(C)` 的行表示外壳归服务、功能叶块归插件，不存在共享业务实现。

| 行段 | 函数/块 | 字节 | 归属 | 说明 |
|---|---|---:|---|---|
| 1–33 | 头文件、外部声明 | 957 | (B) `z63.menu` | hub 只留服务绑定必需的 include |
| 34–163 | 页面/文字 ID 枚举、`_Static_assert` | 4,748 | (B) `z63.menu` | 保留 ID 数值契约，改由服务头导出 |
| 164–187 | 原生页面/描述符地址常量 | 1,098 | (B) `z63.menu` 原生适配器 | 不进插件；最终不留在 <10 KB hub |
| 188–254 | `FxZ63Menu` 状态结构 | 2,890 | (B) `z63.menu` | 服务保留通用注册表/不透明句柄；功能页结构随插件迁出 |
| 255–327 | `setup`、`descriptor`、`menu_state` 及夹具分支 | 3,685 | (B) `z63.menu` 原生适配器 | A 只留导出转发 |
| 328–331 | AArch64 视频钩子前置声明 | 198 | (B) `z63.menu` | 原生视频适配器头；不进入最终 hub |
| 332–343 | `video_get`、`video_parent` | 509 | (B) `z63.menu` | 原生视频菜单只读辅助 |
| 345–354 | `video_grades` | 256 | (C) `dev-prores-ctrl` | ProRes 档位能力判断 |
| 355–358 | `video_logs` | 124 | (C) `dev-video-color-lut` | Log 能力判断 |
| 359–363 | `video_r3d` | 208 | (C) `dev-r3d-ne` | R3D 能力判断 |
| 364–401 | `video_mark`、`video_help`、`video_move` | 1,997 | (B) `z63.menu` | 原生视频页面通用改写/帮助刷新 |
| 402–422 | `video_file_entry` | 747 | (C) `dev-prores-ctrl` | R3D 行可见性转调 `r3d_ne` 回调 |
| 423–461 | `video_tone_entry` | 1,886 | (C) `dev-video-color-lut` | R3D 分支转调 `r3d_ne`，通用壳归 (B) |
| 462–468 | `video_pair` | 364 | (B) `z63.menu` | 原生 tone/file 成对写入原语适配 |
| 469–486 | `video_pick` 的 R3D 分支 | 893 | (C) `dev-r3d-ne` | R3D 行选择和失败回滚 |
| 487–490 | `video_pick` 原厂回退 | 134 | (B) `z63.menu` | 原厂事件转发 |
| 491–528 | `video_pick` 档位/Log/回滚分支 | 1,874 | (C) `dev-prores-ctrl` + `dev-video-color-lut` | 通过注册的 grade/log 回调组合 |
| 529–562 | `video_file_refresh` | 1,582 | (C) `dev-prores-ctrl` | badge 的 Log 文字由 `video_color_lut` 回调提供 |
| 563–578 | `frame_owned`、`fx_z63_menu_file_type` | 447 | (B) `z63.menu` | 通用页面所有权和文件类型只读 |
| 579–605 | `fx_z63_menu_frame_row_allowed`、`fx_z63_menu_frame_map_id` | 1,094 | (C) `dev-opengate` | Open Gate 行过滤与速率 ID 映射 |
| 606–610 | `handled` | 83 | (B) `z63.menu` | 通用吞事件回调 |
| 611–762 | 各 `*_CHOICE` 宏及实例 | 6,244 | (C) 各功能插件 | 拆分见 §6.1 |
| 763–802 | `toggle_master`、`one_click_all`、`restore_factory` | 1,898 | (C) `dev-cfgmenu` | 主开关和批量开关策略；一键全开继续排除写卡/格式化/Open Gate |
| 803–818 | `cycle_thermal_policy` | 772 | (C) `dev-thermal-guard` | 三档温控切换 |
| 819–865 | `toggle_feature_code`、`FEATURE_TOGGLE` 宏及实例 | 2,454 | (C) `dev-cfgmenu` | 统一开关 UI 适配到 `z63.gate` |
| 866–880 | `toggle_dehaze` | 681 | (C) `dev-dehaze` | 去雾档位循环 |
| 881–919 | `feature_toggle_action` | 2,495 | (C) `dev-cfgmenu` | 功能 ID → 动作注册表 |
| 920–934 | `ext_row_select` | 595 | (B) `z63.menu` | 扩展行事件转发 |
| 935–975 | `append_u16/u32/hex32`、`popcount64` | 1,181 | (B) `z63.menu` | 通用文字格式化 |
| 976–1008 | `feature_has_category_row`、`visible_feature_mask` | 1,088 | (C) `dev-cfgmenu` | 主页面可见行策略 |
| 1009–1055 | `sync_setup_rows` | 2,069 | (B) `z63.menu` | 通用 Setup 行排序和菜单链接 |
| 1056–1127 | `sync_projection`、`sync_setup`、扩展注册/显示/事件 API | 2,630 | (B) `z63.menu` | 即 `REGISTER/UNREGISTER/SHOW/DISPATCH` 实现 |
| 1128–1137 | `h265_current` | 397 | (C) `dev-h265-quality` | 当前档位读取 |
| 1138–1147 | `nraw_current` | 411 | (C) `dev-nraw-tier` | 当前档位读取 |
| 1148–1189 | `build_category_menu` | 2,020 | (B) `z63.menu` | 按插件注册描述构建分类页 |
| 1190–1219 | `nlog_nr_current`、`log_current`、`log_label_type` | 1,326 | (C) `dev-video-color-lut` | N-Log 降噪/Log 标签 |
| 1220–1255 | `va_current`、LUT 当前值读取 | 1,403 | (C) `dev-video-color-lut` | VA/LUT 状态读取 |
| 1256–1281 | `build_va_option_menu` | 1,325 | (C) `dev-video-color-lut` | VA 模式子菜单 |
| 1282–1374 | `sync_layouts` | 4,666 | (B) `z63.menu` | 通用布局同步；功能谓词改由插件注册，`imenu` 准备也走插件事件 |
| 1375–1419 | `install_blacklevel_menu` | 2,136 | (C) `dev-blacklevel` | 黑电平行和子菜单构建调用 |
| 1420–1456 | `monitor_page_active`、`bl_menu_*` 钩子 | 1,461 | (C) `dev-blacklevel` | 导出符号仍可留 ABI 薄壳，策略在插件 |
| 1457–1464 | `prores_current` | 288 | (C) `dev-prores-ctrl` | 当前 ProRes 档位 |
| 1465–1515 | `install_lut_menus` | 3,286 | (C) `dev-video-color-lut` | LUT 与设置页 |
| 1516–2027 | `fx_z63_menu_install` | 28,454 | (B)+(C) | 拆分见 §6.2 |
| 2028–2037 | `custom_option_page` | 423 | (B) `z63.menu` | 删除硬编码表，改查注册页表 |
| 2038–2221 | `fx_z63_menu_page` | 9,897 | (B)+(C) | 拆分见 §6.3 |
| 2222–2262 | `ext_feature_label` | 3,100 | (C) `dev-cfgmenu` | 主开关页功能名称；专用子菜单名称由各插件提供 |
| 2263–2318 | `ext_feature_help` | 4,328 | (C) `dev-cfgmenu` | 主开关页帮助；专用帮助随插件 |
| 2319–3068 | `fx_z63_menu_text` | 39,179 | (B)+(C) | 拆分见 §6.4 |
| 3069–3078 | `fx_z63_menu_font` | 478 | (A) 钩子 + (C) `dev-zh-font` | 导出壳留 hub，字体策略归插件 |
| 3079–3153 | `fx_z63_menu_navigate` | 4,154 | (B)+(C)+(A) | 路由见 §6.5；末行原厂 fallback 留 Port |
| 3154–3169 | `fx_z63_menu_snapshot` | 615 | (B) `z63.menu` | 调试快照 |

## 6. `menu.c` 大函数拆分清单

### 6.1 `*_CHOICE`（611–762）

- (C) `dev-h265-quality`：`H265_CHOICE` 宏及 5 个档位实例。
- (C) `dev-nraw-tier`：`NRAW_CHOICE` 宏及 4 个档位实例。
- (C) `dev-desqueeze`：`DESQ_CHOICE` 宏及 8 个倍率实例。
- (C) `dev-wav-shutter`：`WAV_CHOICE` 宏及 5 个音效实例。
- (C) `dev-video-color-lut`：`NLONR_CHOICE`、`VA_CHOICE`、`VA_MODE_CHOICE`、LUT 选择/翻页/强度/类型/照片 Log 全部实例；未使用的 `VA_CHOICE` 直接删除，不移植。
- (C) `dev-blacklevel`：`BL_CHOICE` 宏及开关实例。

这些实例都只通过已注册的 `z63.menu` 回调调用对应服务；不得在 hub 保留 ID 分支。

### 6.2 `fx_z63_menu_install`（1516–2027，28,454 B）

| 行段 | 字节 | 去向 |
|---|---:|---|
| 1516–1653 | 7,027 | (B) `z63.menu`：stock 校验、状态分配、导航表 |
| 1654–1687 | 2,047 | (C) `dev-cfgmenu`：主开关页、状态、温控、分类、恢复默认入口 |
| 1688–1698 | 734 | (B) `z63.menu`：四个分类页构建 |
| 1699–1706 | 约 470 | (C) `dev-h265-quality`：H.265 选项页 |
| 1707–1712 | 约 400 | (C) `dev-nraw-tier`：N-RAW 选项页 |
| 1713–1722 | 约 650 | (C) `dev-desqueeze`：反挤压选项页 |
| 1723–1728 | 约 420 | (C) `dev-video-color-lut`：N-Log 降噪选项页 |
| 1729–1748 | 1,406 | (B) `z63.menu`：公共 profile 和菜单构建样板 |
| 1749–1771 | 1,291 | (B) `z63.menu`：视频原生页克隆；grade/log/R3D 钩子由插件注册 |
| 1772–1789 | 1,162 | (C) `dev-video-color-lut`：VA 菜单 |
| 1790–1799 | 646 | (B) `z63.menu`：监视器页克隆 |
| 1800–1804 | 158 | (C) `dev-blacklevel`：黑电平菜单安装 |
| 1805–1809 | 208 | (C) `dev-video-color-lut`：LUT 菜单安装 |
| 1810 | 32 | (B) `z63.menu`：布局同步 |
| 1811–1848 | 2,133 | (C) `dev-wav-shutter`：声音页/WAV 菜单 |
| 1849–1945 | 5,006 | (C) `dev-photo-tools`：照片画幅/区域/SDR 页面 |
| 1946–1971 | 1,415 | (C) `dev-opengate`：帧率页 Open Gate 行 |
| 1972–2027 | 2,815 | (B) `z63.menu`：Setup 行、文字库、原子发布和回滚 |

### 6.3 `fx_z63_menu_page`（2038–2221，9,897 B）

| 行段 | 字节 | 去向 |
|---|---:|---|
| 2038–2073 | 1,954 | (B) `z63.menu`：安装触发、分类页、布局同步 |
| 2074–2098 | 1,311 | (C) `dev-photo-tools`：照片图像/画幅/tone/SDR 路由 |
| 2099–2102 | 201 | (C) `dev-opengate`：帧率页 |
| 2103–2115 | 643 | (C) `dev-pixel-shift`：像素位移页 |
| 2116–2124 | 约 330 | (B) `z63.menu`：原生视频页能力分发 |
| 2125–2129 | 约 110 | (C) `dev-h265-quality` |
| 2130–2132 | 约 70 | (C) `dev-nraw-tier` |
| 2133–2135 | 约 70 | (C) `dev-desqueeze` |
| 2136–2155 | 约 1,770 | (C) `dev-video-color-lut`：N-Log 降噪、LUT/设置页 |
| 2156–2162 | 约 400 | (C) `dev-video-color-lut`：监视器/VA 页 |
| 2163–2165 | 约 90 | (C) `dev-blacklevel` |
| 2166–2168 | 112 | (B) `z63.menu`：未注册自定义页拒绝表 |
| 2169–2175 | 272 | (C) `dev-wav-shutter` |
| 2176–2204 | 1,731 | (B) `z63.menu`：AI/AF 行合成，页面提供者为 `ai_model_switch`/`af_overlay` |
| 2205–2207 | 约 190 | (C) `dev-af-overlay` |
| 2208–2215 | 约 370 | (C) `dev-ai-model-switch` |
| 2216–2221 | 216 | (B) `z63.menu`：拒绝表和原厂 fallback；最终原生调用留 Port |

### 6.4 `fx_z63_menu_text`（2319–3068，39,179 B）

| 行段 | 字节 | 去向 |
|---|---:|---|
| 2319–2356 | 2,204 | (C) `dev-cfgmenu`：总开关、状态、恢复默认、分类、开关后缀 |
| 2357–2450 | 4,562 | (C) 按组拆：H.265→`h265-quality`；N-RAW→`nraw-tier`；反挤压→`desqueeze`；Log/N-Log 降噪/VA 及 LUT 选项→`video-color-lut`；ProRes→`prores-ctrl`；Open Gate→`opengate`；黑电平→`blacklevel` |
| 2451–2473 | 1,044 | (C) `dev-ai-model-switch`：AI 模型静态文案 |
| 2474–2486 | 712 | (C) `dev-photo-tools`：SDR、画幅、RAW 不裁切 |
| 2487–2697 | 10,448 | (C) `dev-video-color-lut`：LUT 动态行、文件名、错误前缀、翻页、强度和照片 Log |
| 2698–2699 | 101 | (C) `dev-pixel-shift`：像素位移文字委托 |
| 2700–2756 | 2,513 | (C) `dev-ai-model-switch`：AI 动态选项文字 |
| 2757–2839 | 5,567 | (C) `dev-cfgmenu` 外壳；其中 R3D 文案→`r3d-ne`，温控→`thermal-guard`，AF→`af-overlay`，去雾档位→`dehaze` |
| 2840–2938 | 5,704 | (C) 按行 ID 拆到各自插件，映射同 2357–2450，禁止保留中央功能分支 |
| 2939–3045 | 5,365 | (C) `dev-cfgmenu`：总开关/状态/分类/恢复默认动态文案 |
| 3046–3068 | 959 | (C) `dev-video-color-lut` Log 标签 + `dev-thermal-guard` 温控回退文案 |

### 6.5 `fx_z63_menu_navigate`（3079–3153，4,154 B）

- 3079–3095：(C) `dev-video-color-lut`，LUT 扫描和 VA 原生值同步。
- 3096–3100：(B) `z63.menu`，分类页导航。
- 3101–3127：(B) `z63.menu`，检查插件注册的“允许进入”谓词；不得在此硬编码 H.265/N-RAW/LUT/黑电平名称。
- 3128–3138：(C) 分别转 `ai_model_switch`、`af_overlay`、`pixel_shift`、`wav_shutter`。
- 3139–3153：(B) `z63.menu` 记录拒绝/路由；最后的 `fx_z63_navigate_original` 调用留 (A) Port。

## 7. `fenestra_gate.c` 逐函数/功能组映射

| 行段 | 函数/块 | 字节 | 归属 | 说明 |
|---|---|---:|---|---|
| 1–35 | include、`strchr/strcmp` 兼容壳、外部声明 | 1,610 | (B) `z63.gate` | 服务头替代；删除重复字符串实现 |
| 37–65 | `GATE.CFG` 路径、三家 magic、V1/V2/V3 记录 | 865 | (C) `dev-cfgmenu` | ABI 格式必须保持 24/20/16 B |
| 67–79 | `gate_crc32` | 434 | (C) `dev-cfgmenu` | CRC 算法不变 |
| 81–93 | `s_gate_save_diag` 与访问器 | 320 | (B) `z63.gate` | 保存诊断属于服务合同，devtools 只读消费 |
| 95–114 | `sync_port_mirrors` | 1,002 | (B) `z63.gate` | 主开关/字体/Item51 镜像 |
| 115–130 | `lut_config_restore_on_ready` | 641 | (C) `dev-video-color-lut` | 监听 gate READY，经 `z63.file` 读取 |
| 131–135 | `feature_bit` | 114 | (B) `z63.gate` | feature ID 位图辅助 |
| 136–141 | `fx_z63_r3d_ne_record_result` | 207 | (C) `dev-r3d-ne` | R3D 结果记录 |
| 143–239 | `r3d_type_get`、`r3d_restore_selector`、`r3d_set`、`r3d_retry_pending` | 4,079 | (C) `dev-r3d-ne` | 选择器保存/恢复、忙/中止检查、pending 重试 |
| 240–333 | `host_feature_arm` | 4,096 | (B) 分派 + (C) 插件 | 拆分见 §8.1 |
| 334–369 | `reset_item51_extension` | 1,919 | (B) 壳 + (C) `dev-video-color-lut` | N-Log 降噪、Log、VA、LUT 状态复位 |
| 371–499 | `host_feature_rollback` | 5,267 | (B) 分派 + (C) 插件 | 拆分见 §8.2 |
| 501–561 | `host_feature_reset` | 2,456 | (B) 分派 + (C) 插件 | 拆分见 §8.3 |
| 563–657 | `host_state_load` | 4,295 | (C) `dev-cfgmenu` | `GATE.CFG` 优先、`MODULES.CFG` 仅兼容回退；读经门控文件服务 |
| 659–704 | `gate_verify_exact_record_readback` | 1,640 | (C) `dev-cfgmenu` | 写完精确读回和 5–8 步诊断 |
| 705–724 | `host_state_save` | 795 | (C) `dev-cfgmenu` | V3 编码和 PERSIST 策略；底层写原语仍在 Port |
| 725–785 | `fx_z63_fenestra_gate_boot` | 2,806 | (A) Port | 保留启动顺序/失败关闭；字体、LUT、菜单同步改调服务/插件 |
| 786–813 | `r3d_retry/clear/restore` 导出实现 | 992 | (C) `dev-r3d-ne` | Port 只留同名薄入口 |
| 814–837 | `fx_z63_fenestra_gate_set_master` | 876 | (B) `z63.gate` | 通用主开关转换；关断时通知 Open Gate/ProRes/devtools |
| 838–860 | `fx_z63_fenestra_gate_set_feature` | 967 | (B) `z63.gate` | 通用 busylock 和插件回调路由 |
| 861–867 | `fx_z63_fenestra_gate_feature_enabled` | 215 | (B) `z63.gate` | 只读查询 |
| 868–892 | `fx_z63_fenestra_gate_restore_factory` | 1,198 | (C) `dev-cfgmenu` | 主开关/功能恢复语义；B 只暴露 `RESTORE_FACTORY` 操作 |
| 893–909 | `fx_z63_fenestra_gate_dispatch`、`feature_allowed` | 716 | (B) `z63.gate` | 事件路由和 fail-closed 放行判断 |

表内函数行合计 37,510 B，其余 18 B 是函数间空行，迁出时消失；文件总量仍为 37,528 B。

## 8. `fenestra_gate.c` 开关回调拆分

### 8.1 `host_feature_arm`（240–333）

- 240–244：(B) 参数校验和公共后置位。
- 245–247：(C) `dev-photo-tools`。
- 248–252：(C) `dev-prores-ctrl`。
- 253–263：(C) `dev-r3d-ne`，保留 `APP_READY` 前 pending。
- 264–272：(C) `dev-gyro-gcsv`。
- 273–285 → `dev-video-color-lut`（N-Log 降噪）。
- 286–289、290–303、321–326 → `dev-video-color-lut`（Log、VA、3D LUT）。
- 304–316：(B) `z63.gate` 的调试桥/写卡 arm 钩子；完整调试功能归 M6GA-devtools，不为此新建 M6GA-Plugins 分支。
- 317–320：(C) `dev-dehaze`。
- 327–333：(B) 默认路径和 armed mask 置位。

### 8.2 `host_feature_rollback`（371–499）

公共 switch 和 armed mask 清除留 (B) `z63.gate`；各 case 归插件：

- `GYRO_GCSV` → `dev-gyro-gcsv`；`NRAW_TIER` → `dev-nraw-tier`；`H265_QUALITY` → `dev-h265-quality`。
- `PRO_RES_CTRL` → `dev-prores-ctrl`；`R3D_NE` → `dev-r3d-ne`；`DESQUEEZE` → `dev-desqueeze`。
- `PAIRED_HDR` → `dev-paired-hdr`；`VIDEO_COLOR_LUT` → `dev-video-color-lut`；`AI_MODEL_SWITCH` → `dev-ai-model-switch`。
- `AF_SUBJECT_OVERLAY` → `dev-af-overlay`；`PIXEL_SHIFT` → `dev-pixel-shift`；`NRAW_OPENGATE` → `dev-opengate`。
- `DEBUG_BRIDGE`、`CARD_WRITE` → (B) `z63.gate`，调用 devtools 的弱钩子；禁止回滚失败后放行。
- `DEHAZE` → `dev-dehaze`；`WAV_SHUTTER` → `dev-wav-shutter`。
- `NLOG_NR`、`LOG_TYPE`、`VIEW_ASSIST`、`3D_LUT` → `dev-video-color-lut`。
- `PHOTO_TOOLS` → `dev-photo-tools`。

### 8.3 `host_feature_reset`（501–561）

- `NRAW_TIER`、`H265_QUALITY`、`PRO_RES_CTRL`、`DESQUEEZE` → 各同名插件。
- `PAIRED_HDR`、`PIXEL_SHIFT`、`PHOTO_TOOLS` → 各同名插件。
- `3D_LUT` → `dev-video-color-lut`；`BLACKLEVEL` → `dev-blacklevel`；`THERMAL_STOP` → `dev-thermal-guard`。
- `PHOTO_ENHANCE` → `dev-photo-enhance`；`DEHAZE` → `dev-dehaze`。
- 公共校验和默认返回留 (B) `z63.gate`。

### 8.4 迁移前的时序门

插件改为 WLM 后，必须先记录并测试注册顺序：

1. 插件能否在 `fx_z63_fenestra_gate_boot` 恢复持久化 mask 前注册 arm/rollback/reset。
2. 若不能，`z63.gate` 必须保存 pending 状态，插件注册且 `APP_READY` 后才应用；不得在回调缺失时把功能标记为已启用。
3. 用 host trace 证明新路径在 `APP_READY` 前没有打开 `GATE.CFG`/`MODULES.CFG`、没有 `PERSIST`、没有任何卡 I/O。
4. 以上未证明前，该功能的回调保留在服务内临时兼容表，不删除旧实现。

## 9. M6GA-Plugins 分支与字节预算

两个目标文件合并计算。顺序按“小叶子 → 视频组合 → 配置/启动核心”，每行一个插件 PR。

| 顺序 | 精确分支 | 插件 | `menu.c` B | `gate.c` B | 合计 B | 迁移内容 |
|---:|---|---|---:|---:|---:|---|
| 1 | `dev-zh-font` | `zh_font` | 320 | 0 | 320 | 菜单字体钩子策略；boot 后字体重试保持门控 |
| 2 | `dev-af-overlay` | `af_overlay` | 625 | 297 | 922 | AF 行、帮助映射、arm/rollback |
| 3 | `dev-pixel-shift` | `pixel_shift` | 966 | 184 | 1,150 | 页面路由、文字委托、rollback/reset |
| 4 | `dev-photo-enhance` | `photo_enhance` | 0 | 96 | 96 | gate reset 回调 |
| 5 | `dev-paired-hdr` | `paired_hdr` | 0 | 449 | 449 | rollback/reset 回调 |
| 6 | `dev-gyro-gcsv` | `gyro_gcsv` | 0 | 490 | 490 | arm/rollback 回调 |
| 7 | `dev-dehaze` | `dehaze` | 1,375 | 219 | 1,594 | 去雾循环、档位文字、arm/rollback/reset |
| 8 | `dev-thermal-guard` | `thermal_guard` | 1,870 | 103 | 1,973 | 温控文案/循环、reset |
| 9 | `dev-h265-quality` | `h265_quality` | 2,697 | 500 | 3,197 | 选项页、当前值、文案、rollback/reset |
| 10 | `dev-nraw-tier` | `nraw_tier` | 2,687 | 526 | 3,213 | 选项页、当前值、文案、rollback/reset |
| 11 | `dev-desqueeze` | `desqueeze` | 2,879 | 664 | 3,543 | 选项页、文字、rollback/reset |
| 12 | `dev-opengate` | `opengate` | 3,303 | 98 | 3,401 | 帧行过滤/映射、Open Gate 文案和页、rollback |
| 13 | `dev-wav-shutter` | `wav_shutter` | 4,088 | 95 | 4,183 | WAV 页面/菜单/文字、rollback |
| 14 | `dev-ai-model-switch` | `ai_model_switch` | 4,106 | 184 | 4,290 | AI 页面路由、动态文字、rollback |
| 15 | `dev-blacklevel` | `blacklevel` | 5,389 | 141 | 5,530 | 黑电平菜单/文字/行钩子、reset |
| 16 | `dev-prores-ctrl` | `prores_ctrl` | 5,623 | 560 | 6,183 | ProRes 档位/徽标/文字/菜单、arm/rollback/reset |
| 17 | `dev-r3d-ne` | `r3d_ne` | 1,574 | 6,058 | 7,632 | R3D 文件/色调/文字、选择器保存恢复、pending/retry |
| 18 | `dev-photo-tools` | `photo_tools` | 8,239 | 342 | 8,581 | 照片画幅/区域/SDR 页面与文字、arm/rollback/reset |
| 19 | `dev-video-color-lut` | `video_color_lut` | 30,346 | 7,177 | 37,523 | Log、N-Log 降噪、VA、3D LUT、LUT 动态文案、ready 恢复和全部 gate 回调；合并 wlm-src 同名模块 |
| 20 | `dev-cfgmenu` | `cfgmenu` | 28,696 | 9,231 | 37,927 | FXGT1/2/3 + MODULES 回退、PERSIST、主开关页面、功能开关/标签/帮助、restore factory |

插件合计 **132,197 B**。`cfgmenu` 必须最后合并：此前各功能已自行注册回调，cfgmenu 只负责通用开关与持久化，不再集中知道所有功能的硬件动作。

`dev-video-color-lut` 在合并前必须按三个独立提交跑完整检查：Log/N-Log 降噪 → VA → 3D LUT；同一分支内逐提交构建、宿主回归和导出闸门通过，防止 37.5 KB 一次吞掉回归定位。

`dev-cfgmenu` 同样按固定顺序提交：读取兼容和 CRC → V3 保存/精确读回 → 主开关页面 → 开关标签/帮助。任何时候都不得改变 `FXGT1`、`FXGT2`、`FXGT3` 或 `MODULES.CFG` 的已写配置可读性。

## 10. 安全增量 PR 顺序

### PR 0：服务壳与快照（Fenestra）

- 建议主题：`refactor(menu): add menu and gate service contracts`
- 建议分支：`refactor-menu-gate-contracts-20261221`
- 增加 `z63.menu` / `z63.gate` 操作和描述符类型，添加 before/after 行表、文字字节、gate 配置快照夹具；运行时仍走 `9085628` 旧路径。
- 先记录 `menu.c`、`fenestra_gate.c` 文件大小和上述归属清单，后续每个 PR 对账。

### PR 1：`z63.menu` 通用引擎（Fenestra）

- 建议主题：`refactor(menu): move generic menu engine behind z63.menu`
- 迁出本文归 (B) 的 52,289 B：通用状态、注册表、布局、文字分派、安装发布。
- `menu.c` 暂时导出临时功能表给服务调用，行为、页面表、文字字节不变；功能回调仍原样存在。
- 因为触碰 `fx_z63_menu_install`，跑完整 `tools/w1-verify.ps1 -Worktree .`（含 QEMU 冷启）和公开导出闸门。

### PR 2：`z63.gate` 通用引擎（Fenestra）

- 建议主题：`refactor(gate): move generic gate runtime behind z63.gate`
- 迁出本文归 (B) 的 7,306 B，Port 只留 boot 顺序和 ABI 薄入口。
- 临时保留逐功能回调表，先不改 arm/rollback/reset 结果；诊断步骤、主开关镜像和 fail-closed 结果逐项对比。
- 必须跑完整 `tools/w1-verify.ps1`（含 QEMU 冷启）。

### PR 3–22：按 §9 的 20 个 `dev-*` 分支逐项迁移

每个插件 PR 只做一行：

1. 在该 `dev-*` 分支注册菜单行或 gate 回调，接上 `z63.menu` / `z63.gate`。
2. 用服务接口替换旧功能的静态表项或 switch case。
3. 删除对应旧实现和临时兼容表项；不保留双份文案，不新增默认开启项。
4. 跑对应 host 回归、包构建和 `check_public_export.py`。触碰 boot、gate、字体重试、R3D pending 或菜单安装的 PR 必须再跑完整 QEMU 冷启；纯文案迁移若宿主快照证明启动路径未变，可按仓库规则只跑 host + 包，不能把宿主结果写成真机验收。
5. 全部插件迁完后，删除临时功能表；此时 `menu.c` 必须 < 9,216 B，`fenestra_gate.c` 只余启动/恢复壳和薄转发。

## 11. 必跑不变式

### 菜单

- 同一组 `FxNativePage` 输出逐字段相同：`identity`、`descriptor`、`rows[]`、`events[]`、`row.word[0..6]`、顺序和数量不变。
- 对每个 `language`/文字 ID/状态组合，`fx_z63_menu_text` 的 `*text` 内容和 `*bytes` 相同；中英文都覆盖。
- 新功能仍是默认关；`toggle_card_write`、`one_click_all` 的排除集合不变。
- `fx_z63_menu_page` 对未注册/未允许页仍返回空，不把原厂页误替换。

### 门控

- V3 记录 24 B、V2 20 B、V1 16 B 和 CRC 输入区完全不变。
- `GATE.CFG` 存在时优先，`MODULES.CFG` 仅在缺失时兼容读取；保存继续精确读回并填 0–8 保存诊断。
- 录制忙、启动中止、能力缺失、回滚失败分别保持原错误码；失败后不得显示已启用。
- 新路径在 `APP_READY` 前无卡读写、无 `PERSIST`；`CARD_WRITE` 不因总开关或一键全开自动开启。

## 12. 完成定义

- 本文逐函数表全部有归属，§2 对账与两个文件实际字节相等。
- `z63.menu` 和 `z63.gate` 服务落地，插件只经服务拿句柄和具名操作，不拿 Port 裸地址写能力。
- §9 的全部 `dev-*` 分支内容合入后，`menu.c` < 10 KB，`fenestra_gate.c` 只剩启动/恢复与薄入口。
- 每次 PR 的公开导出检查 0 违规；本地提交完成，不推送；最终报告给出提交 SHA、文件大小、迁移字节对账、已跑验证和未跑验证。
