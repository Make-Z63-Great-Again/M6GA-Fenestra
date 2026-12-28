# Port 与插件（`M6GA-Plugins`）跨仓协同开发指南

本文面向 **`M6GA-Fenestra` Core / Port 维护者**，定义本仓（共享 Core + Z6III C2.01 PIE Port）与独立插件仓 **`M6GA-Plugins`**（Portable EL0 `.wlm`）之间的架构边界、接口新增流程、菜单 v2/v3 协作规范、联合出包与真机联调闭环。插件侧完整编码手册见 `M6GA-Plugins/docs/DEVELOPMENT_GUIDE.md`，第三轮内测实时状态见 `M6GA-Plugins/docs/handoff.md`。

---

## 一、三仓职责与版本对齐

| 仓库 | 分支与通道 | 当前基线 | 责任边界 |
|---|---|---|---|
| `M6GA-Loader` | 独立发版 | `v0.1.5+`（8 KiB NOR） | 早期卡挂载、`FNB3+FPI1` 加载 Core、`FxCardPayloadBoot`（ABI 3）交接；**保持冻结**，除启动适配外勿轻易修改 |
| **`M6GA-Fenestra`（本仓）** | `0.5.1`（发布 Prerelease Tag） | `v0.5.2-beta.3`（Core ABI 3） | 共享 Core（跨 EXPEED 7 冻结）+ Z6III C2.01 薄能力层 Port + `plugin_catalog` + SDK 与宿主工具 |
| `M6GA-Plugins` | `main`（稳定）/ `dev`（第三轮内测） | `dev`（32 源码 / 31 入包，不含 `burst_c40`） | 全部 Portable EL0 业务策略、配置、文件/LUT 解析、菜单交互与双通道 `catalog` 索引 |

### 版本号与发版联动规则

1. **先底座、后插件**：需要新原语或菜单挂点时，先在 `M6GA-Fenestra` 合入并发布预发布 Tag/Prerelease（例如 `v0.5.2-beta.3`），严禁覆盖或删除已发布的历史 Tag/Release。
2. **`FX_PORT_VERSION_STR` 5 处同步点**：本仓升版时必须同步更新：
   - `Makefile`（`PORT_VERSION`）
   - `README.md`（当前基线标题）
   - `src/platform/common/port_about_ui.c`（`FX_PORT_VERSION_STR`）
   - `src/platform/z63_c201/z63_menu_text.c`（`FX_PORT_VERSION_STR`）
   - `tools/make_card_file.py`（`--version` 默认值）
3. **CI 与清单联动**：云端插件编译通过 `M6GA-Plugins` 仓库变量 `FENESTRA_SDK_REPO` 与 `FENESTRA_SDK_REF` 锁定底座版本；新服务或修复要求新底座时，插件侧同步提升 `min_port_version` 与 `compat.min_port_version`。
4. **安全与内容红线**：严禁写相机 Flash/NOR/NAND/NVM；严禁 `APP_READY` 前卡 I/O；默认不合入、不打包任何彩蛋功能。

---

## 二、何时在 Port 新增/扩展接口（准入评审清单）

收到来自 `M6GA-Plugins` 的接口需求时，依次按以下清单判定，符合任意一项反例则退回 EL0 实现：

- **允许放入 Port（最小原子原语）**：
  - 需要 EL1 特权态、贴近固件调用约定、字节级前像校验或批量切换代码页/TLB 刷新；
  - 需要跨多插件共享并统一仲裁的底层通道（如 `z63.menu` v2/v3、`z63.gate`、`camera.events`、`camera.plugin.callback`、`camera.assets.font`）；
  - 受控卡 I/O 沙箱、安全格式化、Virtual NVM 拦截与关机无间隙回滚；
  - 无租约/未启用/无订阅时可 **零开销直跳原厂路径**。
- **严禁放入 Port（必须下沉 EL0 `.wlm`）**：
  - 业务策略、多步编排状态机、预设与长列表文案、文件/配置/LUT/模型解析；
  - 协议编解码与审计/备份逻辑（**标准典范**：`camera.debug.control` v2 Plan A 精简 Port，Port 仅保留 PTP 邮箱、零拷贝 FD、受控读寄存器/内存、遥控按键/截图原语与沙箱卡系统调用，全部 FDBG v2 业务逻辑均驻留 `debug_bridge` WLM）；
  - 在视频编码/音频热回调里进行逐帧 EL0↔EL1 RPC（正确模式是 WLM 一次性下发策略参数，薄 Port hook 直接读取应用）。

---

## 三、新增/修改 C2.01 Port 服务标准步骤

详细底层规则见 [docs/dev/MODULE-SERVICES.md](dev/MODULE-SERVICES.md) 与 [docs/porting.md](porting.md)。

1. **目录与声明**：仅在 `src/platform/z63_c201/services/<name>/` 下创建：
   - `service.json`：声明唯一 `binding`（≤ 63 ASCII 字符）、`version` 与 `routes`；
   - `service.c`：实现原子回调并调用 `FX_Z63_REGISTER_SERVICE(impl, tick)`，独占模式用 `.call`，共享模式用 `.shared`（自行校验 `owner`/`generation`/`token`）；**两种模式都必须实现幂等 `.stop`**；
   - `addrs.h` 与 `gates.S`（如有固件路由）：固件地址仅允许出现在 `addrs.h` 中，不得泄漏进逻辑 `.c` 文件（`R-ARCH-11`）。
2. **前像与安全门禁**：每条路由须固定 `site`、原指令字 `before`、`link` 与 `symbol`，构建期逐字节校验；参考组织私有解析仓 `Z-Firmware-Analysis` 文档名核对目标固件，严禁复制固件、哈希、密钥或解析原文进公开仓。
3. **目录白名单与默认开关**：
   - 如新服务需要开放给普通便携扩展插件，须评估纳入 `plugin_catalog.portable_bindings`（当前已开放 25 项，除 31 个既有审核身份外支持最多 10 个普通便携插件槽位，见 [docs/porting.md](porting.md)）。
   - 若新增内置门控开关，在 `core/extension_gate/z63_feature_catalog.c` 必须带 `Z63_EXT_FLAG_DEFAULT_OFF`（未就绪加 `HIDDEN`）。
4. **架构边界与复杂性门禁**：每次修改必须通过：
   ```sh
   python3 -B host/verify_architecture_boundaries.py
   ```
   确保 `R-ARCH-01..12` 全部 0 违规（0 include 循环、SDK 闭包纯净、Layer DAG 合规、单文件 SLOC ≤ 500、单函数 ≤ 100 行、CC ≤ 40、无裸固件地址、冻结 8 KiB Loader 未改动）。
5. **契约头文件冻结与对齐**：修改任何跨 ABI 结构体时，保留 `_Static_assert`、递增版本号或保证向后兼容，并明确通知 `M6GA-Plugins` 对应插件同步其 `plugins/<id>/include/` 下的自包含头文件。

---

## 四、菜单 v2/v3、原生页面与字体协同

底层完整 ABI 见 [docs/dev/MENU-V3-NATIVE-PRIMITIVES.md](dev/MENU-V3-NATIVE-PRIMITIVES.md)。Port 侧须守住以下协同契约：

1. **职责边界硬拒**：扩展功能分类页（`group == 2 && 0x7000 <= page_id < 0x7080`）只允许放开关与只读状态；`z63.menu` v3 在 Port 端硬拒绝向扩展页挂接业务选择项。
2. **原生页隔离与父行同步**：
   - 对 `INSERT_ROW` / `VALUE_SLIDER`，通过 `fx_z63_menu3_row_targets_own_page()` 跳过所有正向 `PARENT_ROW_EQ` 条件全部命中本页行的项，防止子页项泄露进 `0x117` 等上级根目录。
   - 在 `prepare_extra_rows` / `native_refresh` 中保持父行同步（如 `sync_tone_parent()` 调用 `fx_z63_video_native_tone_parent()`），消除退出 `OWN_PAGE` 后的父行残留。
3. **徽章刷新与幽灵选项防护**：
   - 原生页值变更后（如 `log_display` `COMMIT` / `CLEAR`），通过菜单脏刷新通知（如 `fx_z63_log_display_menu_changed()`）触发重绘，并放行相关原生文件页刷新。
   - 若对应插件尚未发布 UI 视图且未注册 `menu3` 选项，不要暴露幽灵假选项。
4. **列表标题回显与静态目录**：
   - `FX_Z63_MENU2_CONTROL_LIST` 由 `resolve_m2_label()` 拼接当前选中项（剥离前导 `'*'`，越界退化为纯标题）。
   - `FXMC02` 静态开关目录与 `M6GA-Plugins` 清单 `menus.extensions_switch` 保持标题、分类与 `?` 帮助文案完全一致（避免打开总开关瞬间标题跳变）。
5. **中文字体发布顺序与覆盖校验**：
   - `font_publish_block()` 必须先写 `Z63_C201_FONT_SIZES_SLOT`、执行 `dsb sy`，再写 `Z63_C201_FONT_PTRS_SLOT`、`dsb sy; isb`，避免切换瞬间按旧尺寸截断。
   - 修改菜单中文文案时，使用 `tools/verify_hif_metrics.py` 校验 `ZH_CN.HIF` 字形覆盖，严禁新增简体缺字。

---

## 五、联合出包、调试桥与三层验证流程

### 5.1 Core + Port（FPB1）与 `FXBPKG02` 联合构建

```sh
# 1. 构建标准 Core + Port（可加 --zip 产出发布压缩包）
python3 -B tools/make_card_file.py \
  --version v0.5.2-beta.3 --target z63-c201 \
  --firmware "$Z63_STOCK_EG_201" \
  --build-dir build/fen --card-dir build/card-std \
  --no-bootpkg --skip-plugins

# 2. 打包 FPB1 单文件组合包（Core + Port，启动零额外读卡）
python3 -B host/pack_boot_port.py \
  --core build/fen/core \
  --port build/card-std/FENESTRA/PORTS/P_236BBD.BIN \
  --output build/out/BOOT.BIN

# 3. 结合 M6GA-Plugins 产物构建 FXBPKG02 按需分级启动包（可选内嵌 ZH_CN.HIF）
python3 -B tools/make-boot-package.py \
  --dir /path/to/plugins/stage/PLUGINS \
  --port build/card-std/FENESTRA/PORTS/P_236BBD.BIN \
  --static-gates --on-demand --tiered \
  --font /path/to/ZH_CN.HIF \
  --out build/out/BOOTPKG.BIN
```

> **`FXBPKG02` 与 `FX_BUDGET` 提醒**：静态启动包模式下 Port 不会用散装 `.wlm` 覆盖包内模块；若冷启期间非回收静态插件遇到 `FX_BUDGET` 且仍有预载主体，加载器会等待已启动 worker 就绪后调用 `fx_port_bootpkg_drop_preload()` 释放预载主体并重开为稀疏读重试当前插件。

### 5.2 三层验证与提交检查

1. **宿主机单测 + 架构检查**：
   - `python3 -B host/verify_architecture_boundaries.py`（必须 PASS）
   - 针对改动域运行对应测试（如 `test_port_start_rollback.py`、`test_z63_menu3.py`、`test_z63_menu_paging.py`、`test_z63_font_load.py`、`test_ms_video_color.py` 等）
   - 如无本地原厂镜像，跳过的回放项必须如实标为「跳过 / 未测」。
2. **AArch64 freestanding 编译与公开导出脱敏**：
   - 确认改动 C 文件在 `--target=aarch64-none-elf -std=c11 -ffreestanding -O2 -Wall -Wextra -fPIE` 下 0 错误；
   - 在干净的临时 `git worktree add --detach` 上运行 `python3 -B tools/check_public_export.py`（必须 0 违规，避免被本地未跟踪 `out/` 目录干扰）。
3. **QEMU 冷启与 USB 调试桥真机验收**：
   - 改动启动链路、加载器或核心服务时，先过 QEMU 冷启（禁用 gdbstub）。
   - 真机通过 USB 调试桥 `z63_debug_cli.py`（配合 `M6GA-Plugins` 的 `debug_bridge`）验证 `status`（`write_enabled: true`）→ 先 `card-put BOOTPKG.BIN` 再 `card-put BOOT.BIN` → `card-stat` 校验 `size`/`crc32`/`sha256` → 重启后读取 `BOOTDIAG.TXT` / `LOADTIME.TXT` 与 `ui-state`/`menu`/截图核验。

---

## 六、双仓文档互链索引

- **本仓（`M6GA-Fenestra`）**：
  - [AGENTS.md](../AGENTS.md) — 仓库硬约束与私有解析仓引用索引
  - [docs/porting.md](porting.md) — 三层架构、Thin-Port 红线、性能准则与 `plugin_catalog` 准入
  - [docs/architecture.md](architecture.md) — 启动状态机、Virtual NVM 与 MMU 引擎
  - [docs/module-services.md](module-services.md) — 通用服务与 `camera.events` v1 契约
  - [docs/dev/MODULE-SERVICES.md](dev/MODULE-SERVICES.md) — C2.01 新增 `services/<name>/` 规范与现有服务明细
  - [docs/dev/MENU-V3-NATIVE-PRIMITIVES.md](dev/MENU-V3-NATIVE-PRIMITIVES.md) — `z63.menu` v3 原生菜单原语权威契约
- **配套插件仓（`M6GA-Plugins`）**：
  - `docs/DEVELOPMENT_GUIDE.md` — 插件开发全流程与跨仓协同 7 步 SOP
  - `docs/handoff.md` — 第三轮内测 32 插件实时状态台账与交接日志
  - `docs/MENU_V3_GUIDE.md` — 插件侧 `z63.menu` v3 接入五步流程
  - `docs/PLUGIN_LIFECYCLE.md` — 阶段 A–D 分级按需加载规范
  - `docs/RELEASE_GUIDE.md` — 单插件与合集包双通道发版手册
