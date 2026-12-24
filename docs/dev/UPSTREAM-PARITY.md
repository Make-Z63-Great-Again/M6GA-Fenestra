# Z6III C2.01 与上游 Fenestra v1.0 差距表

更新时间：2026-12-20。范围以 Fenestra v1.0 README 与 docs/anyzcam.md、card-payload.md、design-decisions.md、porting.md、module-format.md 为准。初版基于 `w1-v4-features`（`003b411`）静态核对；Safe Format 行已按分支 `safe-format-c201-20261220` 更新，其余行未重新核对。未执行真机或实体卡。

| 上游特性 | 状态 | 证据 | 结论与缺口 |
|---|---|---|---|
| AnyZCam `.zplugin` 免密钥安装 | 部分 | `host/` 有 zplugin/card 构建入口，`docs/anyzcam.md` 描述 SAPLUGIN 与前像校验 | 有生成链但须用 C2.01 原厂固件夹具 复跑，确认 loader 产物与离线 replay。禁止真机写入。 |
| FNB3+FPI1 PIE DDR Core & Ports | 部分 | `host/build_z63_card_port.py`、`host/card_payload.py`、`src/card_boot_entry.c`、`src/core_port.c` | 代码存在，需针对 C2.01 原厂镜像完成前像校验、包构建与 phase=4 验证。 |
| FNOR v1/v2 叠加（SOLID、SNOR_USER、Live DDR） | 部分 | `host/nor_file.py`、`docs/nor-porting.md`、`src/nor_overlay.c` | 具备格式/解析基础，需核实 Z6III profile 的 SOLID/SNOR_USER/Live DDR 路径。机身 NOR 写擦保持禁用，只做内存/卡上叠加。 |
| 槽 0 独占的多机单卡 | 部分 | `src/card_boot_entry.c`、`src/storage_paths.h`、`docs/anyzcam.md` | 已有 A: 路径与 Port 选择逻辑，需补齐 slot 1 不探测、TAG6 选择和无匹配 stock fallback 的独立测试证据。 |
| Safe Format 格卡保护 | 已实现（C2.01，默认开，真机未验） | `docs/z63-safe-format.md`、`src/platform/z63_c201/safe_format.c`、`safe_format_routes.S`、`host/z63_safe_format_preimages.py`、`tests/test_z63_safe_format.py` | C2.01 的格式化入口不是 PrFILE2 的 `0x18`/`0x1e` 函数，而是 EG「按槽存储类」接口表；只挂 A 卡（slot 0）位点，B 卡保持原厂。开关在 SETUP 菜单「格卡保护」（GATE.CFG 最后一位，默认关）。核心算法复用上游 `src/card_safe_format.c`：只清 `A:\DCIM`、`A:\MISC`，保留 `A:\FENESTRA` 与其他目录。fail-closed：卡未挂载、启动中止、IO 回调缺失、`A:\FENESTRA` 探测返回「不存在」以外的错误 → 拒绝格式化，不回落原厂。QEMU phase=4 通过，但 QEMU 不派发原生卡挂载，格式化行为只有静态与 host 证据。 |
| DataService NVM 守护与卡备份虚拟 NVM（A/B CRC-32） | 部分 | `src/platform/z63_c201/nvm_guard.c`、`src/virtual_nvm.c`、`host/inspect_nvm_guard.py` | 已有守护与虚拟存储代码，需以 C2.01 原厂地址完成静态前像校验，验证 A/B 原子写、CRC、Volatile 降级和 Clear。禁止内部 NVM 写。 |
| USB Debug op 9/10/11、16×16 MiB loader、256 KiB PTP、128 KiB FXL3 Linux 桥、Win/Linux/macOS 工具端 | 部分 | `src/debug.c`、`src/z63_debug_protocol.c`、`modules/debug_bridge`、`host/z63_debug_cli.py`、`docs/z63-debug-bridge.md` | 协议和工具存在，需补齐 op/容量边界与三平台工具验证。默认关闭、只读白名单，禁止 Flash/NVM 写。 |
| Core 冻结 / Port 不受限分离 | 部分 | `src/core_port.c`、`include/fenestra_core_port.h`、`docs/card-payload.md` | 已有 ABI/身份校验和分层入口，需验证 Core 更新无需 Port 重编译且不破坏 stock fallback。 |
| 外部模块启用开关 | 部分 | `include/fenestra_switches.h`、`core/extension_gate/fenestra_switches.c`、`src/platform/z63_c201/menu.c` | 有开关声明和菜单，需核对 `MODULES.CFG` 持久化、默认关闭、故障回退，并与 WLM manifest 统一。 |
| 原生驻留模块（`fenestra-z6iii` PR #1 `c201-native`） | 部分（待审 PR） | `src/native_modules.c`、`include/fenestra_native_modules.h`、`docs/native-extensions.md` | 本地有 native 框架。需先审组织仓 PR #1 的绑定/入口 ABI/生命周期，统一 MODULES.CFG 与 WLM 自声明菜单，避免两套开关。 |
| `.wlm` v1-v4 格式与前置校验 | 已支持（静态） | `host/module_header.py`、`host/pack_module.py`、`include/fenestra_module.h`、`src/module.c`、`docs/module-format.md` | 格式、SHA-256、identity、segments、relocations、capability fail-closed 均有实现。仍需把验证纳入本次卡包回归。 |
| APP_READY 前无卡 I/O / 启动回退 | 部分 | `src/platform/z63_c201/boot_timing.c`、`src/platform/z63_c201/startup.c`、`src/card_boot_entry.c` | 有时序门与 stock fallback 代码，需 hook-audit 和 coldboot phase=4 证明所有早期写卡路径被阻断。 |

## 实施与证据边界

1. 复用 `w1-v4-features` 与组织仓 `fenestra-z6iii` PR #1 的代码，不另写平行实现。
2. 以 `本地配置的 C2.01 原厂固件夹具` 做 C2.01 静态前像分析，构建失败即停止。
3. Safe Format 已实现，证据与真机步骤见 `docs/z63-safe-format.md`。其余各行没有补齐：NVM 守护的 C2.01 前像校验、USB Debug op/容量边界、槽 0 独立测试、Core/Port 分离验证都仍是「部分」。
4. NVM 只允许卡上 A/B CRC-32 虚拟存储，任何必须写机身 Flash/NOR/NAND/NVM 的项标为需主人决定，不实现。
5. 每组完成后运行 `tools/hook-audit.py` 与 `tools/qemu-coldboot.ps1`，要求 phase=4。

## 2026-12-22 上游对齐（release/v1.0 `a799bb5`）

基线：本支 `J-X-C-Z/upstream-sync` 自 `integ/split-20261221`（`14186a8a`）切出，对照上游 `WonderLantern/Fenestra` 的 `release/v1.0` 最新提交 `a799bb5e0e2abadff298200718fdc2f344b2663f`。文档旧记录的上次对齐点为 `c88c51d`；此后共 15 个上游提交，其中 `0338193` 之后的新提交 10 个。上游 `b0c9ef7` 之前的 5 个提交（`130c069`、`d306895`、`c588eff`、`20145a3`、`0338193`）即 v1.0 软限制批次，本支在拆分基线中已有其主体实现，本次只复核结果，不整体重放。

范围约束：只读拉取并本地合入自包含的 Core/SDK/宿主修复；不覆盖本支已经真机验证的 `src/platform/z63_c201/` Port 与启动流程；Loader/固件写入类改动只记录不合入；不写相机 Flash/NOR/NAND/NVM，不写实体卡，不推送。

### 逐提交结论（15/15）

| 上游提交 | 结论 | 说明 |
|---|---|---|
| `130c069` Wave 1 soft-limits | 基线已有 | 拆分基线已含 Core/Port 与软限制主体，本轮不重放。 |
| `d306895` MMU/NOR v2/虚拟 NVM | 基线已有，补合修复 | 后续 `1f4ef6a` 等修复已按文件合入；`src/nvm_virtual.c`、MMU L3 池与 NOR 路径已同步。 |
| `c588eff` 测试 MSVC 兼容 | 不适用 | 本支测试夹具已是可移植写法，无需引入。 |
| `20145a3` Domains 3-5 软限制 | 基线已有 | 本轮仅随上游修复补齐模块总线、文本/HUD、原生资源等文件。 |
| `0338193` Domain 6 软限制 | 基线已有 | 同上；`host/ptp_*`、`host/zplugin.py` 等宿主工具在本轮同步到最终修复版本。 |
| `b0c9ef7` loader/shutdown/NVM/NOR/Core purity | 部分合入 | NVM 激活、flush 锁与 Clear 语义已合入（`6dd2d285`）。Loader/卡启动/卡 payload/安装、观察默认段迁往 ZR 的部分暂缓（写路径类只记录，观察耦合 ZR）。 |
| `5f5e81b` 上游 clean-room Z6III C2.01 Port | 不合入（记录） | 上游新增 `src/platform/z63_c201/`、`host/build_z63_core.py`、`emulation/z63_core.ld` 等与自研 Port 冲突；保留本支真机验证 Port，不覆盖。 |
| `1f4ef6a` 5f5e81b 评审修复 | 部分合入 | NVM、`module.c` INIT_ARRAY 入口 ABI 校验、MMU、宿主 pack/header、UI 部分已合入（`db153e5e`、`c83c0894`、`c28ed5e8`、`4a122af2`）。display/scene/nor_redirect/startup/ZR/Z9/loader 暂缓。 |
| `e033e54` 回归修复（SafeFormat/NVM/MMU/scene/observation/tools） | 部分合入 | NVM、MMU、Safe Format 路径预算与只读属性清理已合入（`6dd2d285`、`c83c0894`、`7d71f1ef`）。scene/observation/display/loader 暂缓。 |
| `5a492c8` Core-Port ABI 扩展与安全加固 | 部分合入 | 不采纳 ABI descriptor 10→约 200 项扩展（与未合入的 startup/display/nor 头文件及真机 Port 耦合）；只合入 `core_port.c` 断言与校验/安装失败时清除已发布 port bounds（`d3de61a6`）。 |
| `b4870e7` shutdown_epoch 状态机与旧镜像清理 | 暂缓 | 引入 `fenestra_shutdown_epoch.h`、`fenestra_startup_service.h` 新 `stop(void*,ep)` 接口和 `FxStartupFiles` 布局改写，与本支 `startup.c`、`startup_service.c` 及 Port 启动路径 ABI 不兼容；需单独排期并做 QEMU 冷启与真机验证。 |
| `617fba0` 10 项审计/红队修复 | 部分合入 | 已合入平台/hooks owner fault latch、模块总线内存与批量权限、extensions/extensions_native、text_fit、native_text、native_resources/events、native_font、native_hook_pages、native_modules、resident、native_rtos/monitor、manifest/overlay/tasks/stream、host ptp/file_io 等（多个本地提交）。display/scene/nor_redirect/overlay 较大改动暂缓。 |
| `5eb2977` P1-P3 审计跟进 | 部分合入 | `PACKAGE_ID_MAX` 16→32 与 ABI 断言、保留路径段校验、file_io 迭代清理、native_rtos/resident 已合入（`0edadaf4`、`17a816c2`、`4fb13dd7`、`6b728f91`）。SDK 工具链（`build_sdk_module`/`export_sdk`/`build_dist`）暂缓。 |
| `7f7f183` 全量审计与两轮红队 | 部分合入 | 已合入 hooks/font/hook_pages/modules/resources/rtos/tasks/stream/overlay_file/nvm_virtual/platform/resident/core_port 安全段及宿主工具/测试修复。display/scene/nor_redirect/native_mapping/native_linux/observation/core_port descriptor/SDK 工具暂缓。 |
| `a799bb5` post-7f7f183 修复 | 部分合入 | 已合入 nvm_virtual、hud、file_io、native_rtos、resident、ptp/verify/region 宿主测试修复（`6dd2d285`、`971cdc3d`、`17a816c2`、`4fb13dd7`、`6b728f91`、`9fd0b63f`、`9a788d82` 等）。native_linux/scene/core_port descriptor 暂缓。 |

### 本轮合入的本地提交

`6dd2d285` NVM、`db153e5e` module INIT_ARRAY、`a7665930` owner fault latch、`11f6415b` module bus/extensions、`971cdc3d` text_fit/HUD、`0edadaf4` manifest/nor_file 路径、`17a816c2` file_io、`c83c0894` MMU L3 池、`dd92aed5` native_text、`c28ed5e8` host pack/header、`7dfbdcba` batch B 测试对齐、`4fb13dd7` resident、`6b728f91` native_rtos、`56884bb0` native_resources/events、`7ad6584c` native_font/hook_pages/modules/overlay/tasks/stream、`4f915990` native_files、`7d71f1ef` safe_format、`4a122af2` native_ui/module_manager、`9fd0b63f` host ptp/zplugin/verify、`d3de61a6` core_port bounds、`9196f200` ptp_observe 默认 DDR 范围、`1ecf7b58` 测试夹具桩、`9a788d82` ptp_regions 测试。

### 暂缓项、影响与测试方法

- **上游 clean-room Z6III Port（`5f5e81b`）**：保留本支 Port。若未来评估，需单独立项做地址/前像/入口核对，不能直接覆盖 `src/platform/z63_c201/`。测试：静态编译、QEMU phase=4、真机 DIAG.TXT 分步字段。
- **Loader/固件写路径与卡 payload 安装（`b0c9ef7` 等）**：本地不实现、不合入写入路径；仅记录上游提交。任何涉及机身内部存储的实现保持禁止。
- **startup/shutdown_epoch 重构（`b4870e7`）**：影响 `startup.c`、`startup_service.c`、`startup_files.c` 接口；合入前需协调 boot-ready 工作线，重跑 `tools/qemu-coldboot.ps1` 到 phase=4（`-Icount 0`）并做真机 DIAG.TXT 启动/关机日志验证。
- **Core-Port ABI descriptor 扩展（`5a492c8` 等）**：影响 Core/Port 头文件与宿主构建大小校验；需与 Port 重编译和真机验证绑定，暂缓。当前保留 10 项 descriptor 与 40 字节宿主校验。
- **display/scene/nor_redirect/native_mapping/native_linux/observation**：与本地显示、校准及 ZR 观察策略耦合，暂缓。后续合入需跑对应宿主测试与 QEMU phase=4，真机以 DIAG.TXT 菜单/画面/卡访问字段为准。
- **SDK 工具链批次（`5eb2977` 等）**：独立工具链改动，未影响现有卡包构建；可后续单独评审。

### 证据边界

本轮验证均为宿主测试、静态编译与出包检查（详见本次完工报告）；QEMU 与真机结果需分开记录，宿主/QEMU 通过不等于真机通过。真机需检查 DIAG.TXT 的 APP_READY 阶段、启动/关机步骤、卡访问阶段与 PATH/LOAD 字段。

## 2026-12-23 上游同步（release/v1.0 `00c83d8`）

基线：`J-X-C-Z/upstream-align`（`8e1695f`）。它是当前唯一已做过上一轮上游对齐的分支。先把上一轮暂缓的公共部分补到 `f936442`（5 个提交：`35413b2`、`a30f152`、`78a2947`、`fefab48`、`f01f0d2`），再按顺序合入 `f936442..00c83d8` 的 29 个提交。每个提交保留原作者、原日期和上游提交号。

| 上游提交 | 本地提交 | 标题 | 处理 |
|---|---|---|---|
| `7d568de` | `f74de8b` | fix: clear sticky display error, preserve unrestored baseline, unify attached atomics | 原样合入 |
| `164c3c7` | `52b61fa` | fix: fail-close raw shell launch latch, guard FXEC/1 mask width, document HW gates | 原样合入 |
| `627fc17` | `e74b3e3` | fix: unify strict printable-ASCII dirent decode across core, shim, and 3 ports | 合入；Z6III 目录扫描改用同一个文件名解码函数 |
| `b3e7da5` | `64e30b7` | test,docs: add R14 regression tests, align h05 assertion, and sync inventory | 合入 |
| `f1840a4` | `6fff70f` | license: switch to PolyForm Noncommercial 1.0.0 with commercial photography exception | 同步时只放入上游许可证原文；整体切换另做，见下文 |
| `2a1a359` | `421ee7c` | z9-c533: add verified displaced, inspector, UI and font site tables | 原样合入 |
| `e65e1bb` | `ddfeccc` | z9-c533: add coexisting Nikon Z9 C 5.33 profile and parameterize shared Z9 port | 合入；保留本仓库的 z63-c202 档案 |
| `e56eab4` | `78729a8` | perf(core): add enumerate-only discover, header scan, single-SHA resident, skip unchanged protect | 原样合入 |
| `b8c576c` | `7ec098a` | perf(port): add single-open preflight, single-pass map, event wait, and load timing (P2a) | 合入；Z6III 按同样做法改：页表一次走完，插件包只打开一次，读失败时到备用目录重试一次 |
| `6401f8c` | `c303e65` | perf(port): wire enumerate-only, single-open, and event wait on Z6III and ZR (P2b) | 合入；Z6III 菜单本来就没有这处扫描，不用改 |
| `5c3a589` | `fdc6b1d` | feat(ui): add Fenestra About page (0x7002) and reader (0x7003) across ZR/Z9/Z6III | 合入 ZR、Z9 和公共头文件；Z6III 见“关于”页一行 |
| `2935430` | `83eb182` | fix(port): replace freestanding strcmp with bounded single_open_same_name helper | 合入；Z6III 没有对应代码 |
| `6800a8f` | `b3a01f4` | zr-c200: add verified profile, displaced, inspector, and font site tables | 原样合入 |
| `419b0fa` | `e40200c` | zr-c200: parameterize ZR builder, inspectors, and add zr_target_addrs.h | 原样合入 |
| `557773f` | `aca212e` | zr-c200: parameterize ZR trampolines, services, text, and PTP | 原样合入 |
| `177bed7` | `45501f9` | zr-c200: parameterize USB debug, observation, RTOS shell, worker, and display | 原样合入 |
| `633955d` | `43f8680` | zr-c200: parameterize ZR menu, editor, layout, dialog, and UI events | 原样合入 |
| `718afbb` | `91c5e23` | fix(zr): expand ZR address macros via FX_ZR_U64 before UINT64_C paste (1/2) | 原样合入 |
| `6dcb596` | `46edafd` | fix(zr,test): finish FX_ZR_U64 fix, target check label, and update stale assertions | 合入；测试里的 Z6III 标签按本仓库档案填写 |
| `c955da7` | `b3b1e17` | chore: sync SOURCE-INVENTORY.json for R17 targets, perf, About page, and license | 空提交：只改 SOURCE-INVENTORY.json，本仓库没有这个文件 |
| `a86c299` | `75575a3` | fix(zr-c200): set verified STOCK_TEXT_COUNT=3491 and editor event pairs 0x335/0x337 | 原样合入 |
| `c0a68d8` | `6170d80` | fix(about,display): preserve backdrop, fix ZR dirty/backdrop/retry, text_regions, build-before-CAS, license URL | 合入；Z6III 见“关于”页一行 |
| `d7cd66f` | `98e4755` | fix(session,file): zero native/user stacks, restore fd<0 clear, tighten timing counters | 合入；Z6III 会话初始化也显式清零两个栈 |
| `37139c7` | `b8fc416` | fix(dist,sdk,test): ship license notices in dist, list all 5 targets, harden R17 tests | 合入；导出说明不列 z63-c201，因为本仓库的 Z6III 有自己的构建入口 |
| `b6d26d9` | `ab66ce5` | chore: sync SOURCE-INVENTORY.json after R18 red-team fixes | 空提交：只改 SOURCE-INVENTORY.json，本仓库没有这个文件 |
| `9f42daa` | `944dad6` | fix(about): eliminate ZR GUI mutex self-deadlock, FX_BUSY lockout, shade stacking, and registration race | 合入；Z6III 见“关于”页一行 |
| `d27455f` | `29bf624` | chore: sync SOURCE-INVENTORY.json after R19 About reader fixes | 空提交：只改 SOURCE-INVENTORY.json，本仓库没有这个文件 |
| `e3ddadd` | `1d6f6d9` | fix(about): enforce canonical 3-state reader FSM, validate bounds, check text_prepare | 合入；Z6III 见“关于”页一行 |
| `00c83d8` | `ad24ae5` | chore: sync SOURCE-INVENTORY.json after R20 About FSM fixes | 空提交：只改 SOURCE-INVENTORY.json，本仓库没有这个文件 |

### Z6III 的差别

- **“关于”页**（`341688d`）：本仓库的 Z6III Port 有自己的菜单，没有上游的模块界面绘图层，所以做成原厂样式的列表，放在“扩展功能”最后一行。内容相同：版本、机型固件、两份许可证、版权和声明。没有图标，也没有翻页阅读器。首次打开时才分配内存。
- **上游的 Z6III Port**：仍不采用，本仓库保留自己的 Port。
- **Loader**：`src/card_boot_entry.c`、`host/build_card_loader.py`、`host/build_z63_core.py` 的上游改动没有合入，Loader 继续用正式的 v0.1.1。
- **没有跟进的文件**：`.gitattributes`、`SOURCE-INVENTORY.json`、`.github/workflows/`、`README.md`、`PUBLICATION.json`、`fenestra.py` 的上游改动。它们描述的是上游仓库自己的文件清单、发布方式和检查流程。
- **ASID 页表切换**：上游 Z6III Port 用 ASID，本仓库用整表刷新。只影响速度，不在这 29 个提交内，没有改。
- `z63_c202` 是历史目录，用的是旧启动接口，不能再编译。

### 许可证

上游从 `f1840a4` 起改用 PolyForm Noncommercial 1.0.0。本仓库 2026-12-23 整体切换到同一许可证：根目录的 `LICENSE`、`NOTICE`、`EXCEPTIONS.md` 与上游 `00c83d8` 逐字节相同。以前按 CC BY-NC-SA 4.0 发出的副本，已给出的许可不变。

### 证据边界

宿主测试、静态编译和模拟器结果分开记录。以上都没有在真机上验证。
