# Z6III C2.01 视频互锁矩阵（ProRes / Log / R3D NE）

## 结论

本表对应 C2.01 集成基线 `J-X-C-Z/c201-integrated-20261219 @ cc35389` 与同版卡包构建链。
ProRes 与 Log 是可见、但受总开关/分项/录像忙/前像门控的运行时扩展；R3D NE 采用可见但默认关闭的分项，卡包内的 writer WLM 只有在总开关、分项、APP_READY 和空闲门控都满足时才会安装 26 个站点与 W2 cave。video_color_lut 也保持默认关闭，只有显式开启后才会 arm。

本项修复了一处互锁回归：`0x117` 在 ProRes 或 Log 开启时对**所有**文件类型返回自定义页，但非 ProRes / 非 H.265 10-bit 文件类型的原厂 tone 确认事件此前落到 `video_pick` 后被拒绝（事件被吞）。现在 `video_stock_fallback()` 把这些行交回原厂 `0x40590fc0`，原厂行为不变；自定义 ProRes/Log 行继续 fail-closed。

## 功能与隐藏矩阵

| 功能 | catalog id / id_code | flags | 分类与原生入口 | 同版卡包 WLM 与绑定 | 默认/首次开机 | 关闭或隐藏时 |
|---|---|---|---|---|---|---|
| ProRes 422 档位 | `prores_ctrl` / `Z63_FEATURE_PRO_RES_CTRL` | `UI_ROW`（可见） | `Z63_CATEGORY_VIDEO`；`video.record.quality.prores`；原生 `0x116` 追加 422/LT/Proxy 行、`0x117` 追加 ProRes Log 行 | `prores_ctrl.wlm`；绑定 `camera.video.controls`、`camera.video.codec_prores`、`camera.video.record_session`、`card.files` | 首次开机默认开启；422/LT/Proxy 另需 NCTG writer 前像 `0x40707038` | `set_feature` 关闭即回滚 type/tone 与 NCTG 指针；`0x116/0x117` 回原厂页；三个绑定返回 `FX_CAPABILITY` |
| Log 类型 | `item51.log_type` / `Z63_FEATURE_LOG_TYPE` | 无（可见开关，不绑独立原生行） | `Z63_CATEGORY_VIDEO`；`video.record.log_type`；原生 `0x117` 追加 S-Log3/Log3G10 行 | 无独立 WLM；由 Port 原生菜单消费 `item51.allowed` 的 `ALLOW_LOG_TYPE` 位 | 首次开机默认开启；具体类型默认 N-Log，需在 `0x117` 选择 | 关闭时回滚 cave 到 N-Log、清 `allowed` 与 `log_type_selected`；S-Log3/Log3G10 行隐藏，重开不保留旧选择 |
| R3D NE | r3d_ne / Z63_FEATURE_R3D_NE | UI_ROW \| DEFAULT_OFF | Z63_CATEGORY_VIDEO；video.record.quality.r3d_ne | r3d_ne.wlm；绑定 camera.video.r3d_ne、card.files（开启后 SDK 可写） | 分类页可见但默认关闭；Port attach 只读探测 26 站点与 W2 cave，APP_READY 后空闲时才安装 | 关闭时恢复保存的 MovieFileType、26 个 stock 字和 cave；录像中拒绝关闭并保留 pending/诊断状态 |
| 旧 Log/View Assist WLM | `video_color_lut` / `Z63_FEATURE_VIDEO_COLOR_LUT` | `UI_ROW \| DEFAULT_OFF` | `Z63_CATEGORY_VIDEO`；`video.record.color.log_lut` | `video_color_lut.wlm`；绑定 `camera.video.color`、`monitor_lut`、`noise`、`black_level`（`desqueeze` 绑定改看 `desqueeze`） | 可见但默认关闭，卡包存在，显式开启后才 arm | 同上；`camera.video.color` 等关闭的绑定 attach 返回 `FX_CAPABILITY`；`camera.video.desqueeze` 按独立的 `desqueeze` 特性门控 |
| 关联可见视频项 | `item51.nlog_nr`、`item51.view_assist`、`desqueeze`、`h265_quality`、`nraw_tier` | 均为可见（见 catalog） | 各自原生入口；与 ProRes/Log 行没有互斥复用 | 对应 WLM 按各自绑定名门控 | `h265_quality`、`desqueeze` 首次开机默认关闭，其余默认开启；已保存 `GATE.CFG` 保持原状态 | 各自关闭只回滚自身，不改变 `0x116/0x117` 的 ProRes/Log 行归属 |

## 原生 `0x116` / `0x117` 互锁

`video_build()` 把原厂 `0x116`（10 行）扩为 14 行：原厂 0..3 保持原位，追加 4..6 = `PR_STD(11821)` / `+1(11822)` / `+2(11823)`，原厂 4..9 顺移到 7..12，末行 13 为 `R3D_NE_FILE(0x31e1)`；行 `word[6]` 不写文件类型 7 或 `11837`。R3D 行只在 R3D writer 已安装时显示，打开 `0x117` 时只保留 SDR（row 0），选择后显式写入并读回 `MovieFileType=7`；ProRes 行在 ProRes 不可用时隐藏。自定义页在 ProRes 或 R3D 任一可用时接管 `0x116`，对应的 `0x117` 在 ProRes、Log 或 R3D 任一可用时接管。
`0x117`（9 行）扩为 13 行：追加 9 = `PR_SLOG(11824)`、10 = `PR_SLOG+1(11825)`、11 = `HV_SLOG(11826)`、12 = `HV_LOG3(11828)`；新增行清除 `word[4]` 的 `0x221d` 隐藏位，由进入回调按当前文件类型动态隐藏。

| 当前文件类型（`0x116` 选中行，`video_parent()`） | ProRes/Log 开关 | `0x117` 可见行 | `0x117` 可选择（`video_admit`） |
|---|---|---|---|
| ProRes 家族：`PR_HQ(0x31b9)` 或追加档位 `11821..11823` | 仅 Log 开（ProRes 分项关，writer 不参与） | HQ：4 SDR、5 N-Log、9 S-Log3、10 Log3G10；追加档位：4/5 可见但不可选 | HQ 可选 4/5/9/10；追加档位因 `grade>0 && !grades` 全部拒绝 |
| ProRes 家族 | ProRes 开（writer 可用）+ Log 开/关 | 4/5，且 Log 开时 9/10 | 4/5/9/10（Log 行需 Log 开）；仍需录像空闲 |
| H.265 10-bit：`HV10(0x31ba)` | 任意（与 ProRes/writer 无关） | 6 SDR、7 HLG、8 N-Log；Log 开时追加 11 S-Log3、12 Log3G10 | 所有可见行；Log 行需 Log 开；仍需录像空闲 |
| 其余原厂文件类型（`0x3184/0x3185/0x30f7/0x30f8/0x30f9/0x30fa/0x31bb/0x31bc` 等） | 任意 | 0..8 沿用原厂 `0x405907dc` 布局；9..12 显式隐藏 | 自定义行全部拒绝；行 <9 经 `video_stock_fallback()` 交回原厂 `0x40590fc0` |
| 未知/伪造 parent（0、`UINT32_MAX` 等） | 任意 | 0 | 全部拒绝，fail-closed |

页面级互锁（`video_custom_page()`）：

- `0x116` 返回自定义页 iff 总开关开、`video_ready`、无 `video_fault`、`video_grades`（`prores_ctrl` 允许且 NCTG writer 路由可用）；
- `0x117` 返回自定义页 iff 总开关开、`video_ready`、无 `video_fault`、`video_grades || video_logs`；
- 否则返回原厂 `0x116` / `0x117`。`0x7007`（ProRes 子页）与 `0x700A`（Log 子页）故意返回 0，不在自定义分类页重复建页；分类页只有开关行。
- `video_pick()` 进入前还要求总开关开、无 `video_fault`、`record.requested/bound` 为 0；`video_admit()` 要求录像不忙（record session 空闲且 movie state=0）。
- 选择普通 tone 行（4..8）会把自定义 Log 复位为 N-Log；选择 9/11 为 S-Log3，10/12 为 Log3G10；ProRes/Log 写入任一步失败时回滚 `video_pair` 与旧 Log，ProRes 再走 pending/deferred 恢复。

## 原厂「文件类型」页上的 ProRes 四档（2026-12-22 起）

`prores_ctrl` 插件不再在「扩展功能 › 视频功能」里放 ProRes 页；它用 z63.menu v2 的
`FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE`（位置 9）声明一行 `prorctl.grade`（CHOICE，4 个选项），这一行只是
"声明 + 状态镜像"，不会被投影到任何分类页。Port 的 `video_grades()` 以该位置的可见行是否存在作为
`0x116` 自定义页的条件之一；四个档位直接列在原厂 `0x116` 页：
`ProRes 422 HQ 10位 (MOV)`（原厂行 `0x31b9`）之后依次是 `ProRes 422 10位 (MOV)`、`ProRes 422 LT 10位 (MOV)`、
`ProRes 422 Proxy 10位 (MOV)`（`PR_STD..+2`），文案取 Port 原厂文案库 `PRORES_OPT_TEXT+1..3`，不含
"原厂 / 未选 / 已生效" 等提示。

- **按下即生效**：`0x116` 四个 ProRes 行的 OK 键（`0x2b8/0x2db`）统一指向 `menu.c video_file_pick()`，
  它先在 UI 线程同步调用 Port 原语 `fx_z63_prores_menu_apply(owner, grade)`（代表 hook 中记录的租约持有者，
  flags 规则与插件 `prc_plan_apply` 相同：未捕获则 CAPTURE、非 ProRes 则 SET_TYPE、tone 超范围则
  RESET_TONE、HQ 用 WRITER_RESTORE / 其余用 WRITER_INSTALL），成功后把 place 9 行的 `value` 置为所按档位，
  再调用尼康自己的确认 `0x403c2c5c` 进入 `0x117` 色调页——与原厂 HQ 行完全一致。当前色调保持不变。
- **选中标记**：`video_file_entry()` 在文件类型为 ProRes 时清除 HQ 标记，并把标记放到 `PR_STD+grade-1`
  （`0x403c0f8c/0x403c0ffc`，与原厂同一套写法）；档位显示值先取 place 9 行的 `value`，插件随后用
  500 ms 状态轮询的 UPDATE 确认同一值。进入/退出菜单后标记保持。
- **右键进子页**：用右键（`0x2b3/0x2cc`）从档位行进入 `0x117` 再选色调时，`video_pick()` 同样先
  `fx_z63_prores_menu_apply()` 再写色调（先捕获用户原格式，再改写），不会把快照记成 ProRes。
- **回原厂**：总开关关、`prores_ctrl` 分项关、插件缺失（无 place 9 行）、无 ProRes 租约（`hook.bound=0`
  → `FX_STALE`）、writer 前像不符、录像中（`FX_BUSY`）任一成立时 `0x116` 返回原厂页，按 OK 不写任何设置。
  apply 失败置 `video_fault`，页面回原厂。
- **关机/总开关关**：`fx_z63_prores_master_off()` 用快照还原用户原格式与 tone、恢复原厂 writer、复位档位。

宿主证据：`tests/z63_prores_fixture.c test_menu_apply()`（四档逐一、快照为用户原格式、录像中拒绝、
写失败回滚并保留快照延后恢复、总开关关还原、插件卸载后拒绝）、`tests/z63_fenestra_port_fixture.c`
（place 9 注册 / 按值事件 / 总开关关不列出 / 卸载即清）、`tests/z63_video_interlock_fixture.c`
（`0x116` 追加行文字与 OK 键）。真机待确认：`0x116` 四行可见、点选后 `DIAG.TXT` 的一行
`pr=<grade>:<captured>:<saved_type>:<saved_tone>:<pending>:<writer_active><writer_ready>:<last_result>:<picks_ok>:<picks_refused>`
（期望：所选档位 `grade=1/2/3`、`captured=1`、`saved_*` 为进入前的文件类型与 tone、`pending=0`、
`writer_active=1`、`last_result=0`、`picks_ok` 递增；总开关关后 `grade=0`、`captured=0`），以及成片 FourCC。

## 隐藏规则汇总

1. **总开关 OFF**：所有特性 `allowed=0`；ProRes 调 `fx_z63_prores_master_off()`，Log 调 `fx_z63_item51_log_restore()` 回 N-Log；`0x116/0x117` 与 `0x10A` 回原厂页，字体/扩展行不投影。
2. **`Z63_EXT_FLAG_HIDDEN`**：`arm_entry` 跳过、`bind_row` 跳过、`feature_allowed/enabled` 恒 0、`set_feature` 返回 `GATED`、`build_category_menu`/`sync_setup_rows` 不渲染、SDK 只读绑定拒绝。隐藏项的卡包文件即使存在且 worker 进入运行态，也只是等待授权，不代表已启用。
3. R3D NE 空闲安装：r3d_ne.c attach 时只读 26 个站点字与 0x416F0000..+0x400 cave，返回 STOCK/CAVE/ARMED/FOREIGN 并写入 port->r3d_state。只有 APP_READY 后 gate 开启且录像空闲时才写 RAM；WLM CLEAR 只恢复保存的 MovieFileType，保留 writer 供再次启用；关闭 R3D 分项时恢复 MovieFileType、26 个 stock 字和 cave，不写 Flash/NVM。SDK 绑定 `camera.video.r3d_ne` 受同一 gate 门控，开启后可 ATTACH 并执行 STATUS/SET/CLEAR。
4. **`video_fault` 锁存**：ProRes/Log 提交部分失败后 `fx_z63_menu_page` 回到原厂页，不再展示自定义行。
5. **录像忙**：`fx_z63_item51_record_busy()`（record phase 非 IDLE 或 movie state 非 0）拒绝全部自定义选择；ProRes 录像中关闭/退出只置 pending+deferred，待 stock release/worker tick 在 movie=0 后恢复，不抢停止顺序。
6. **前像/读回失败**：ProRes 非 HQ 缺少 writer 前像或写回不一致返回 `FX_CAPABILITY/FX_IO/FX_INTEGRITY` 并回滚；Log 写入失败保持旧曲线与旧选型；非法枚举（`row>=13`、未知 parent、越界值）全部拒绝。

## 来源与许可

- 基线：`J-X-C-Z/c201-integrated-20261219 @ cc35389`；C2.01 原厂 EG `<stock-image-sha256>`。
- 本项代码：`src/platform/z63_c201/video_native_menu.h`、`menu.c` 的互锁规则与 `video_pick` 原厂回退；本地 Z63-Ultra 自研，未复制第三方实现。
- R3D NE 站点事实数据：Z63-Ultra `73f9c74` `core/r3d_ne/r3d_ne.c`（J·X·C·Z 自研，PolyForm Noncommercial 1.0.0，依据见 `z63-c201-assets.md`）；ProRes writer 参考 `RdWing/z63patch v0.2.1-c201`（AGPL，仅作外部事实参考，不复制不链接）；RED Log3G10 为公开传递函数参考，无 RED 二进制。
- 运行框架：Fenestra SDK/runtime，按仓库 `LICENSE`（PolyForm Noncommercial 1.0.0）与 `EXCEPTIONS.md` 使用。

## 验证与边界

- 宿主：`tests/test_z63_video_interlock.py`（fixture 覆盖 catalog 标志/默认关门控/16 种 parent × 14 行 × 2×2×2 可见与准入矩阵/页面条件/`0x116` 14 行与 `0x117` 13 行构建/原厂回退）与 `tests/test_z63_fenestra_gate.py`（分类页实测 ProRes/Log/R3D NE 行与开关、R3D/LUT 默认关闭、R3D SDK 只读变可写及 STATUS/SET/CLEAR、关闭分项后恢复与拒绝）。
- 构建：`card-core`、`card-port --target z63-c201` 与 15 个 `.wlm` 重建；AArch64 `card-core`/`card-port` 通过；宿主全量见交付报告。
- 未验证（按主人决定跳过 QEMU）：未做 QEMU 冷启/交互、真机菜单像素、实际编码成片、写卡/Flash/NVM、push 或 GitHub 评论。
