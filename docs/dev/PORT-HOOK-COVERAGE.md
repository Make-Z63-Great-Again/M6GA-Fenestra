# Z6III C2.01 还缺哪些插件 hook

建议下一版 Port 先解决三件事。**普通插件能用新身份入包，菜单能查到真实可用的条件和按键，多个插件能独立读取同一次录制的状态。** 现有代码已能提供多项菜单读数和录像会话状态。需要新增原厂入口的部分单独验证，避免把所有插件绑在同一次 Port 发布上。

验收目标是保留同一份 Port 二进制，只换 WLM 或启动包，就能新增普通插件、调整已有菜单与规则、增加录像观察者。允许重新打包、重启和重新授权。热更新还要满足原有的授权和资源限制。

## 盘点依据

2026-12-28 静态审计。主线取 `5c5498bb`，另查本地 `a5-all-20261227` 的 `be027025` 和 M6GA-Plugins 集成快照 `fbfafb5`。两条 Port 线的共同祖先为 `99d60bb3`。下文未标版本的 Port 源码均取 A5，Port 短文件名可在 `src/platform/z63_c201/` 及其子目录查找，插件路径相对插件仓的 `plugins/`。A5 能力不能当作主线已发布能力。

| 核对项 | 主线 | A5 | 统计范围 |
|---|---:|---:|---|
| 模块路由表里的站点 | 62 | 285 | `targets/z63-c201-module-services.json` 的 `routes`，主线 62 行在 A5 都保留。另有启动、UI、Fn3 等来源，此数只计该表 |
| 内建模块服务 | 17 | 37 | `z63_features.c` 的 `k_ms`。另计基础绑定和目录注册的服务，如 `services/pixel_shift/service.json` |
| 32 份插件清单中的 43 个必需服务名 | 22 | 43 | 对 `plugins/*/plugin.json` 的 `requires` 去重，对照 `z63_features.c`、`z63_ext_abi.h`、`include/fenestra_debug_control.h`、目录注册和 `host/platform_profiles.py` 的 `card.files`。主线有 16 个插件至少缺一个名字 |

在 `5c5498bb..be027025` 范围内，162 个非合并提交改过 C2.01 目录，14 个同时改过模块路由表。43 个改过 `native_menus/`，其中 3 个同时改表。可用 `git rev-list --no-merges 5c5498bb..be027025 -- <路径>` 分别取集合求交。表外路由和已有入口的实现也会变化，这些数字只能定位常改的代码，无法推算能省多少次发版。

## 第一批建议在 A5 上补的公共能力

### 1. 普通插件的启动注册和能力检查

`z63_plugin_catalog.c:15–79,107–118` 的 `boot_bit` 固定匹配 31 组文件短名、`feature_id` 和 `switch.id`。静态目录里有一个未知身份时，`parse_catalog_rows` 失败，`src/platform/common/port_loader.c:243–265` 终止该包的加载。`z63_menu_svc.c:68–77` 能动态分配菜单门禁，但要等插件启动后才能使用。`src/platform/common/port_state.h:38` 限制启动表为 64 行，`z63_features.h:72` 的 128 槽只供菜单 v2 使用。

- 给已通过包校验、只用获准普通能力、默认关闭的 portable WLM 增加通用开关。沿用已验证的身份组合来保存用户授权。调整目录顺序后授权仍跟随原插件，新增身份不得继承旧槽位的权限。保留旧 FXGT 位及保留位，禁止由清单指定持久位。特殊权限、场景预载和按需触发仍走审核过的表。见 `z63_ext_gate.c`、`z63_scene_policy.h`、`tools/make-boot-package.py:161–246`。
- 打包前按目标 Port 校验身份、服务版本、必需操作和菜单位置。沿用 `src/platform_bindings.c:155–175` 的版本规则，非零请求版本需精确匹配。`vidrate/src/module.c:285` 和 `vidrate/include/port_video_rates.h:13` 打开 `camera.video.quality` v2，同名服务在主线只有 v1。可选能力缺失时隐藏对应项或降级。
- 继续区分冷启与热更。`z63_plugin_update.c` 的 `changed_slot`、`eligible` 和 `inspect_pair` 限制为原目录中一个符合条件的已授权槽位，还核对能力和栈。新增身份走冷启，不把当前授权交给别的插件。

### 2. 补齐菜单条件、按键来源和页面定位

插件仓有 15 个插件在各自 `src/` 下的 C 文件中引用 `FX_Z63_M3_CMD`。现有 `z63.menu` 已通过子命令支持 v3，包含插行、子页、互斥选项、列表、滑杆、页面事件、i 菜单和批量提交。下面三处会让插件仍需依赖具体 Port 代码。

| 缺口 | 当前证据 | 建议补法 |
|---|---|---|
| 画幅、画质、AF 模式、回放 | `native_menus/menu3_registry.c:99–150,244–251` 返回全条件位图并按值求真。`module_services/video_log_display_svc.c:366–381` 的 `m3_read_facts` 清零后没填这四项，等于零的条件可能误命中 | 先复核 `photo_tools_svc.c` 的原厂画幅、`raw_precapture.c:178` 的画质、`af_overlay_observation.h:36–39` 的对焦模式。明确原厂值和生效值的区别。回放单独找可靠信号。提供支持位和当前有效位，未知值不能因零值或取反而命中 |
| 右键、i、Fn1、Fn2、DISP 和上下文 | `z63_menu3_abi.h:123–124` 列了 6 个键。`native_menus/menu3_projection.c:382–387` 只把 Fn3 上升沿送到 `CTX_ANY`，`menu3_registry.c:413–421` 的指定场景监听会错过它 | 先让 Fn3 带真实场景。右键和 i 从已验证的页面事件尝试复用。Fn1、Fn2、DISP 逐键确认输入来源。分开报告键和场景支持，默认只观察，保留原厂行为 |
| 主菜单与 i 菜单的落点 | `menu3_registry.c` 的 `QUERY_CAPS` 返回全局能力和容量。`native_menus/photo_sdr_slot.h:27,33` 识别 `phototls.sdr`、`phototls.gate`，`menu2_projection.c:502` 仍按 `videocol.lut` 查备用行 | 增加按页面、原厂行、操作、主菜单或 i 菜单的查询。让插件用自身句柄声明开关、选项和备用行的关联。原厂选择、返回、主/i 同步复用现有投影，缺目标就回退。拍摄授权仍由 Port 复核 |

### 3. 提供可共享的录像、设置和介质事件

`module_services/recording_state.c` 和 `recording_state_gates.S` 已跟踪同一段录像的 `session`、准备、写入器确认、录制、收尾和空闲。`z63.gate` 的 `EVENT_POLL` 却只有设置事件，所有读取者共用一个会出队的 8 槽队列。`camera.plugin.callback` 有指定功能的请求和应答，菜单 v3 也有按 token 取事件的实现。可复用菜单按订阅者区分事件的做法。

建议给插件提供一份只读快照和按订阅者独立读取的事件。首次打开或漏事件后先取快照。事件带序号和会话号，跟不上时报告丢失。慢插件不能阻塞录像任务或取走其他插件的事件。沿用 `module_services/services.c` 的共享服务分发，关闭、故障或卸载时按所有者和代次释放。先接下面三组信号。

| 信号 | 可以直接利用的证据 | 还需补齐的语义 |
|---|---|---|
| 录像起止 | `recording_state.h` 的 `fx_z63_recording_snapshot` 可一次读到会话号和阶段。`recording_state.c` 的 `fx_z63_recording_resolve` 已核对写入器确认 | 发布实际成功的阶段变化。区分启动被拒、录制中止和正常结束，保留回到空闲前的会话号。让陀螺仪和录制提示共享观察结果，方向和码率仍由 Port 在准备阶段锁定 |
| 设置和模式变化 | `z63_ext_gate.c:195–230,515–519`、`z63_scene_policy.h` 和上面的菜单读数 | 让菜单和 WLM 共用同一份有效值。分开标记用户请求与实际生效，原厂菜单直接改值也要能同步。只读查询无需抢写权限 |
| 介质与写入许可 | `z63_media.c:6–14` 记录启动盘掉卡，`module_services/port_abi/port_power_status.h` 提供电量和写入限制 | 插件能查询当前许可和失效原因。掉卡后立即由 Port 拒绝旧请求，不依赖插件收到最后一条通知。已有 worker STOP 继续负责退出 |

依据另见 `z63_features.h:97–99`、`z63_core_svcs.c`、`native_menus/menu3_registry.c:154–180` 和 `src/platform/common/port_module_worker.c:104–147`。建议用新操作提供快照和订阅，保留旧 `EVENT_POLL` 的读取语义。

## 需要独立核实的原厂入口

按建议顺序列出。每一项先看现有入口能否证明所需事件，只有覆盖不足才增加站点。

| 优先级 | 待核实的 hook | 已知边界与验收重点 |
|---|---|---|
| 1 | 录像文件创建成功、切段、最后关闭与失败 | `gyro_hooks.c:206` 只在采集活动时为片段记录首个路径，`r3d_ne_writer.c` 有指定 RAW 会话的命名和分段逻辑。需要跨格式的会话号、写入器、段号和结果。双写、重开、切段不得重复开始，编码器停止时文件仍可能没有关完 |
| 2 | 照片释放被接受、曝光、连拍组结束或取消、文件完成 | `photo_enhance.c` 可调整曝光参数，`raw_precapture.c` 有释放和画质，`port_abi/port_photo_finish.h` 提供显影后、压缩前的行处理。应分清按键、实际曝光和落盘结果，用拍次和组号关联连拍、预拍和 JPEG+RAW。不能用快门音或单个 JPEG 回调代替 |
| 3 | 取景、回放和输出目标发生变化 | `port_abi/port_scene_view.h` 已给取景矩形，`desqueeze_ops.c:249` 的回放入口仍交给原厂。先核实后屏、EVF、外接输出的目标和坐标。未知目标保持原厂，避免画框或变形还原作用到错误输出 |
| 4 | 监看与编码前的独立色彩处理 | `port_abi/port_video_color.h` 已支持曲线和监看表。插件仓 `video_color_lut/README.md:46–49` 的 RGB16 双路验证在宿主，机内逐像素链路未证实。先核对输入色域、位深、缓冲所有权、时限和旁路效果。若需求只改现有曲线或菜单，继续用现有服务 |

表中 Port 文件均位于 `module_services/`。

**C40 不能只改打包规则。** 32 份清单中，只有 `burst_c40` 没有匹配的静态身份。`tools/make-boot-package.py:176–181` 明确排除它，插件 `burst_c40/src/module.c:35` 要求的 `NATIVE_RELEASE` 也不在 `z63_menu_registry.h` 支持列表里。`module_services/burst_c40_svc.c` 已有基于 C60 的策略，模块路由表有两行指向 `fx_z63_burst_c40_skip_gate`。独立释放档、计数及回读仍需分别验证，现阶段应保留限制。

## 哪些变更可以只发插件

- **已有能力内的策略和数据**。可参考 `module_services/rewrite/h265_quality/h265_quality_record.h` 的档位策略、`module_services/port_abi/port_video_color.h` 的分阶段提交和 `module_services/port_abi/port_orientation.h` 的多读单写。插件提交有界数据，Port 在录制准备或拍摄前校验并固定当次策略，实时路径不等待 WLM。新增规则超出已验证范围时继续走专项评审。
- **新服务或新原厂调用约定**。A5 的 `host/z63_port_services.py` 能发现 `services/*/service.json`、检查路由冲突并校验链接后的注册表。`host/build_card_fenestra.py:497–500,707,898` 在构建时完成这些工作。它减少手改公共表的次数，新增服务仍需发布 Port。
- **历史方案**。`docs/dev/PORT-GENERIC-CAP.md` 记录的是早期 `hooks.json` 构建原型。两个快照的 `tools/` 仍可传递清单环境变量，`host/` 没有对应读取逻辑。`core.hooks` 需要 `FX_SDK_NATIVE`，portable WLM 不具备该权限，见 `host/platform_profiles.py` 和 `include/fenestra_module.h`。保留 Port 对原厂入口、前像检查和撤销的控制。

A5 已有 `z63.file` 目录枚举、姿态共享读取、陀螺仪片段元数据和 `camera.photo.pixel_shift` v2 注册。可查 `z63_core_svcs.c:306–410`、`module_services/orientation.c`、`module_services/gyro_ops.c:431–435` 和 `services/pixel_shift/service.c`。这些能力不再列入新增 hook。

## 如何证明减少了 Port 更新

1. 固定一份 Port 并记录文件摘要。用两个启动包做对照，第二包新增一个普通默认关的状态插件，同时调整一个已有插件的菜单和规则。冷启后旧开关仍对应原插件，新插件经用户启用后工作。检查前后 Port 摘要相同。独立测试未知特殊权限和服务版本不符在打包时被拒绝。
2. 两个观察插件订阅同一段录像。覆盖启动失败、双写、切段、停止、快速重录及一个消费者停顿。验证各自收到正确序列或能从快照恢复。菜单测试覆盖未知条件、场景快捷键、原厂主菜单与 i 菜单同步，以及插件退出后的恢复。
3. 宿主可扩展 A5 的 `tests/test_static_gate_pack.py`、`test_z63_menu3.py`、`test_ms_recording_state.py` 和 `test_z63_plugin_update.py`。改动启动流程后，出包前必须通过 QEMU 冷启，检查 `APP_READY` 前零卡 I/O 和关机还原。实际按键、输出路由、曝光时序和成片另做真机验收。

本次只核对 Git 历史、源码和清单，未构建或运行以上验收。固件范围参考 `FEATURE_MAP`、`FUNCTION_CATALOG`、`EG_SYSTEM_RUNTIME`、`MENU_ENABLE` 与 `PORTING_GAPS`，新站点须重新核实 C2.01。

## 2026-12-28 第二批落地记录（port-hooks-20261228）

已落地的改动（验证状态以当批提交记录和 RESULTS 报告为准，文档不代替真机验收）：

- 普通插件通用授权（FXGT7 按 `(stem,id)` 存名，默认关）与按身份授权的运行时服务白名单（9 个绑定）。普通插件槽位仍为 10（FXGT7 定长 344 B）；扩到 64 槽需要新的持久记录版本和旧 Port 回退兼容，留作下一独立变更。
- 菜单 v3 条件与按键补齐（画幅、画质、AF 模式、有效位、Fn3 场景、右键、op18/op19 目标查询）。
- `camera.events` v1：初始 14 种事件、独立游标，本批新增 7 种事件（`FILE_OPEN`、`FILE_CLOSE`、`FILE_WRITE`、`SHUTTER_KEY`、`PHOTO_REQ`、`PRECAP`、`OUTPUT`）并把历史扩到 64 条。新增 10 个观察站点挂在现有 `camera.events` 服务下，不新增合并绑定名，普通插件白名单无需扩充。无订阅时汇编门直接跳到原厂路径；native 发布不等待。
- 容量层：安装临时数组移到一次性堆分配（单块 8 字节对齐，安装后释放），不再挤占冷启 32 KiB 启动栈与热恢复 64 KiB 栈；路由页数在 `install_prepare` 显式限制为 496 页（`alias+0x10000` 到 `alias+0x200000` 的硬窗口容量），超出返回 `FX_BOUNDS` 而不部分写入；`Z63_PAGE_UNDO_MAX` 256→512 并修正 `+1u >` 累计边界判断；合并绑定表 `Z63_MAX_MERGED_BINDINGS` 256→512（仅改堆上的 `FxZ63FeatureState`，不改 Core/SDK ABI）。冻结的 `card_boot_native.c` 未改。

容量上限的精确边界：当前 339 个路由占 179 个代码页；本批新增 10 个站点后 349 个路由占约 186 个代码页，距离 496 页别名窗口仍有 300 页以上余量。真正限制继续扩 Hook 的不再是撤销表或栈，而是每个新站点的前像与寄存器语义核实，以及无订阅路径不能拖慢原厂实时路径。

本批**故意没有加**的 Hook（静态证据不足或已有覆盖）：

- 物理 Fn1/Fn2/DISP 按键：现有 `0x40d2b658` 已被私有解析证实是曝光/传感器参数块分发，不是按键报告；物理键位表引用未闭合。Fn 上下文菜单触发继续走 `camera.controls.fn3` 和 menu v3 键上下文，远程键注入已有调试桥入口。
- 标为“曝光开始/结束”的站点：CSEQ 到传感器曝光的逐段语义未在解析文档闭合，本批只发布可证明的 `SHUTTER_KEY`（合并键级别）、`PHOTO_REQ`（拍摄请求受理返回码）与 `PRECAP`（预拍提交返回码）。
- 全系统最后文件关闭：`close_core` 包装点 `0x402e6268` 只覆盖本地卡服务封装层，直接调底层核心关闭的路径不经过它，已在 `camera.events` 文档明确标注，不夸大为全系统语义。

## 2026-12-28 第三批落地记录（port-hooks-20261228）

第三批目标是让后续插件在不改 Port 的前提下获得更多已闭合的只读观察与策略能力，仍不改 Core/SDK ABI、不新增 Core 绑定名。本批共新增 5 条路由（`camera.events` 净增 4 条，H.265 显示码率 1 条），总路由从 349 增至 354。

- **普通可移植服务白名单 9 → 18 项**：新增 `camera.power.status`、`camera.exposure.highlight`、`camera.af.prefer`、`camera.video.quality`、`camera.photo.log`、`camera.audio.capture_filter`、`camera.display.grid`、`camera.video.desqueeze`、`camera.system.language`。新增项均满足单租约或 detach/stop 恢复语义（`capture_filter` 校验极点单位圆并在 detach/panic 清零系数；`display.grid` 与 `desqueeze` 在 stop 时清窗恢复；`language` 恢复原 RAM locale）。`Z63_PORTABLE_BINDINGS` 变化会改变 `FxZ63FeatureState` 内偏移，构建后必须重算 `offsets.s`。
  - 审计后**未放行**的普通白名单候选：`camera.audio.record`（统计跨租约残留）、`camera.af.subjects`（原始固件记录指针未完整审计）、`camera.photo.finish`（复制等待边界未闭合）、`camera.motion.gyro`（需要普通插件不具备的 `FX_SDK_FILES` 能力）、`camera.photo.pixel_shift`（涉及卡目录扫描与文件创建）、ProRes 档位（见下）、`camera.debug.control` / `camera.card.open` / `debug_bridge`（特权或调试面）。
- **`camera.events` v1 新增事件与只读查询**（站点挂在现有服务下，不增加合并绑定名）：
  - `OSD`（kind 22）：挂在 `0x4074bac0` / `0x4074c3b4` 两个 `BL` 调用点（原厂 OSD 开启 `0x40e44aac`、关闭 `0x40e44b74`）返回后，读取 OSD ready 字节 `0xA03AB9788` 发布。语义是 OSD 模块 ready 标志，不是某个图层像素已上屏的证明。
  - `GESTURE`（kind 23）：挂在触摸事件转发入口 `0x40d2c71c`（原指令 `cbnz w0, #0x40d2c7b4`，`w0!=0` 时原厂直接返回 0）。`key = x | (y << 16)`，`value` 打包 `active`（b0..7）、`gesture`（b8..15，≤11）与 `dir`（b16..23）。不解码完整 64 字节手势负载。
  - `LENS_OP`（kind 24）：挂在镜头命令分发入口 `0x40f8d514`（补做被替换的 `str x30, [sp, #-0x20]!`）。`key = op`（≤0x16），`value` 为 payload 首个 u32（不可读或 NULL 为 0）。各 op 的 payload 布局未统一解码。
  - 只读命令 `SETTING_GET`（2）：通过 4 字节 `q->data` 传 DSID key（因为 `module_services/services.c` 统一拒绝 `arg[3]!=0`），限制 `0 < key < 0x10000000`，核对 getter 调用点前像后调原厂 DSID getter `0x410df0bc(key)`。`DISPLAY_GET`（3）返回 16 B `FxZ63CameraDisplay {view, evf_selected, osd_ready, disp_state}`。
- **H.265 剩余录制时间显示码率同步**：只在剩余时间显示链唯一调用点 `0x40D07664`（`bl 0x40D08C50`）挂包装器，按当前生效的 H.265 百分比缩放选中格式对应的精确表行码率。反算路径（`0x40D076F8`）、定时估算（`0x40D077FC`）和容量缓冲分配均不改。
  - **硬停止链未改，也刻意不碰**：硬停止走 `0x40D245E0 -> 0x40D25034` 读固定毫秒上限，与该码率表无关。因此降码率时**显示剩余时间会变长，实际原厂硬停止时长不变**。显示剩余时间与硬停止上限的差异已在 `docs/dev/MODULE-SERVICES.md` 明确记录。
  - **ProRes 剩余时间显示缩放（2026-12-28 内测反馈）**：应测试反馈（LT/Proxy 显示时长与 HQ 相同），在纯显示链 `0x40D20BC4` / `0x40D20C64` 内部的两个 `bl 0x40D22150`（`0x40D20C20`、`0x40D20CD0`）挂 `rwpr_display_rate_gate` 按当前选择/已确认档位 `rate_weight` 缩放字节速率。硬停止时长 `0x40D25034 -> 0x40CA2EC0`、开始检查与 `rwpr_current_rate` 仍走 HQ 容量，`RWPR_FACT_RATE_USE_VERIFIED` 保持 0；因此显示剩余时间可能比单段实际硬停止时长更长，已写入插件说明。

容量更新：354 条路由映射 191 个代码页（别名窗口硬上限 496 页），撤销表 `Z63_PAGE_UNDO_MAX` 512 足够；剩余瓶颈仍是每个新站点的前像/寄存器语义闭合与实时路径开销审计。

## 2026-12-28 第四批落地记录（port-hooks-20261228）

本批路由从 354 增至 357（`camera.events` 移除 1 条旧 `0x410df470` 单键返回路由，新增 4 条底层 DSID 提交包装路由，净增 3 条），Core/SDK ABI 与 `camera.events` v1 结构/既有命令保持不变。

- **全 DSID 提交收口 + 按 key 过滤**（`camera.events`）：
  - 原厂底层写库函数 `0x410df484`（`x0=keys`、`x1=values`、`w2=count`、`w3=mode`、`x4=commit_ctx`，`w0 != 0` 成功）全镜像仅有 4 处 `BL`：`0x410df420`（单键 setter 内，`0x94000019`）、`0x410df790`（批量写 A，`0x97ffff3d`）、`0x410df88c`（批量写 B，`0x97fffefe`）、`0x410dfb08`（提交模式批量，`0x97fffe5f`）。4 处挂 `link=True` 包装器，原厂返回成功才调 `fx_z63_obs_dsid_commit`，覆盖菜单、硬件与批量/模式切换写入且单键只发一次。单次提交 `count > 64` 或数组不可读时递增 `gaps` 通知 `FX_STALE` 重读，不伪造 `key=0`。
  - 每个 Reader 改为独立 64 槽队列与独立序号；新增可选命令 `SETTING_FILTER`（4），`q->data` 传 `u32 count`（0..32）+ `count` 个 DSID key（`4 + 4*count` 字节），只过滤 `SETTING` 事件，非 `SETTING` 事件仍广播给所有读者。`count=0` 清除过滤；设置过滤会丢弃该读者旧积压。从不调用 `SETTING_FILTER` 的旧插件照常收到全部事件。
- **普通插件白名单 18 → 25 项**：新增 `camera.ui.theme`、`camera.video.orientation`、`camera.stabilizer.guide`、`z63.raw.precapture`、`camera.photo.enhance`、`camera.video.log_display`、`camera.af.subject_overlay`（均满足 stop/detach 回滚，不需卡文件权限）。`camera.ai.model` 未放行（APPLY 需 `fx_port_card_open` 读卡 `.BIN` 模型文件）。`Z63_PORTABLE_BINDINGS` 改变内部结构偏移，须重算 `offsets.s`（已重算）。
- **`ai_stop` 回滚修复**：`ai_stop` 原先抢不到 `s_ai_lock` 直接返回会残留替换的 AI 模型。现置 `s_ai_stop_pending` 并由 `fx_z63_ai_model_tick()` 重试回滚（挂在不受 `master_on` 门控的 `z63_on_loader_tick()`，weak 引用兼容宿主 reduced build），直到 `s_ai_applied_valid` 全部恢复 `STOCK` 才清标志。
- **菜单 v3 复审后暂缓的两项**（不要在没有新证据时硬加）：
  - `FX_Z63_M3_KEY_IMENU`：`0x40d2b658` 已证实是曝光/传感器参数块分发而非按键；`0x40505cc4`/`0x40505d08` 是 strip 光标/拨盘回调；已挂钩 `0x40480568` 内调用的 `0x404c5e28` 是全固件 131 处引用的通用 strip 构建器，且受 `im_enabled()` 门控；i 菜单命令表 `0x43b33080`（`cmd 0xb4..0xb9` → `0x404802f8`）未追到物理 i 键到一次性打开回调的闭环。
  - `FX_Z63_M3_COND_PLAYBACK_MODE` 与 `CTX_PLAYBACK`：`fx_z63_live_view()` 在回放时返回 `UNKNOWN`（要求 `SHOOTING_SCREEN==1` 且 `PIPE_STATE==2`），但非取景状态还包括菜单，不能反推回放；`0xa0343bdb0`（grid mode）在回放时仍报告照片/视频模式。未找到独立高置信回放 RAM 状态字，继续保持屏蔽并以 `FX_CAPABILITY` 拒绝，防止把菜单或未知态误判成回放。
