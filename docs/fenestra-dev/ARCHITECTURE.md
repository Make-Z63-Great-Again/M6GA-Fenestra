# Z63 Fenestra 架构（C2.01）

本文描述本仓（`M6GA-Fenestra`）三仓拆分后的 Z6III C2.01 card-boot 架构。这里的 `z63-c201` 指 C2.01 原厂 EG（88,830,365 B，SHA-256 `<stock-image-sha256>`）。`src/platform/z63_c202` 是 C2.02 移交代码，不是 C2.01 地址来源。

## 四层职责（三仓分工）

| 层 | 所属仓库 | 产物与位置 | 职责 | 关键契约 | 依据 |
| --- | --- | --- | --- | --- | --- |
| Loader | [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) | NOR 中的 `loader_abi=3` 补丁（`v0.1.4+` `.zplugin`） | 在系统早期接管卡片挂载与引导，从启动盘只读加载 `FENESTRA/BOOT.BIN`，校验 `FNB3+FPI1`、重定位 PIE、设置 RX/RW 权限并调用 Core | `FxCardPayloadBoot` v3 为 144 B，向 Core 传 `loader_abi=3`、DDR 基址、`protect_rx`、动态别名与控制页；不修改 Nikon `LOADER` 分区 | `include/fenestra_card_payload.h:6-39`, `include/fenestra_card_payload.h:60-84`, `src/card_boot_entry.c:44-64`, `src/card_boot_entry.c:424-429`, `docs/card-payload.md:3-24` |
| Core | **M6GA-Fenestra（本仓）** | 卡上共享 `FENESTRA/BOOT.BIN`（`FNB3+FPI1` PIE，最多 16 MiB） | 与机型无关的运行时：模块格式/加载、调度、内存账本、消息、UI/资源框架、统一原生适配器 | `FxCorePort` v2（248 B）用语义 `core_abi` SHA-256 与动态导出表解耦；Core 修复且 ABI 不变时无需重编 Port | `include/fenestra_core_port.h:4-28`, `include/fenestra_core_port.h:44-76`, `src/core_port.c:69-159`, `src/core_port.c:193-230`, `docs/architecture.md:5-14` |
| Port | **M6GA-Fenestra（本仓）** | 卡上 `FENESTRA/PORTS/P_236BBD.BIN`（C2.01 专用 PIE） | 持有 C2.01 地址、菜单/文本/文件/启动/NVM/视频/资源路由和 `z63.*` provider；负责 Setup 扩展、状态发布和模块 worker | 由 Core 按 `application_sha256` 前 6 位标签选择；每个站点先做原字节/哈希匹配，再用 24 B/routing veneer 安装，失败回滚 | `src/platform/z63_c201/port.c:42-94`, `src/platform/z63_c201/catalog.c:100-122`, `src/platform/z63_c201/sdk.c:170-214`, `src/card_port_install.c:70-110`, `host/build_z63_card_port.py` |
| EL0 `.wlm` | [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) | 卡上 `<A\|B>:\FENESTRA\*.wlm` | 功能策略、设置状态机、UI 页面和 provider 调用；通过服务 ABI 反复进入 `fenestra_module_entry()`，不直接依赖 Core 地址 | 包格式 `FENESTRA`，服务入口 ABI 1，目标身份为 C2.01 stock SHA-256 或 `--portable` 身份；外部调用以命名绑定和 owner/generation 约束 | `docs/module-format.md:5-34`, `docs/module-development.md:19-43`, `src/loader.c:10-62`, `src/loader.c:155-175`, `src/platform/z63_c201/sdk.c:170-214` |

Loader 在 C2.01 上启用 `FX_BOOT_NON_BLOCKING_BOOT`：Stage-4 不能阻塞等待 `PrFILE2` 请求队列，否则会触发机身启动监督保护。Loader 在后台完成 Core/Port 装载，Port 在卡片挂载就绪后惰性绑定。见 `src/card_boot_entry.c:424-429` 与 `src/platform/z63_c201/port.c:42-62`。

## 运行链路

```text
M6GA-Loader (.zplugin) -> NOR Loader (abi=3)
  -> <A|B>:\FENESTRA\BOOT.BIN (Core, PIE DDR)
  -> <A|B>:\FENESTRA\PORTS\P_236BBD.BIN (Port, PIE DDR)
  -> Port.install 装路由 -> Port.attach 检查启动日志/挂载卡 -> dispatch/menu
  -> <A|B>:\FENESTRA\*.wlm (EL0 workers, M6GA-Plugins) -> z63.* named providers
```

Core 会校验 Port 的 magic/ABI/整包 CRC-32、`application` 身份、`core_abi` 摘要、重定位表和 Core 导出符号哈希，然后把 Port 装入 4 KiB 对齐的 DDR 堆并设置 W^X，再建立 veneer 岛与路由。见 `src/core_port.c:69-159`、`src/core_port.c:193-230`。C2.01 Port 当前把 `fx_native_display_profile` 之外的 `linux/ptp/rtos/ui_dispatch` 运行时 profile 保持为零（`src/platform/z63_c201/port.c:82-94`），因此“地址已在报告中静态核准”不等于“当前 Port 已启用对应子系统”。

模块只在启动时激活：`fx_z63_startup_activate()` 要求启动日志状态为 `FX_Z63_JOURNAL_ON`，再扫描当前启动盘 `<A|B>:\FENESTRA` 的 EL0 包、创建工作 worker 并等待入口进入；模块准入还要求 NVM guard 已锁存、worker 窗口开放且卡已挂载。见 `src/platform/z63_c201/activation.c:19-21`、`src/platform/z63_c201/activation.c:51-97`。`Enable` 默认 Off，属于下一次启动开关，见 `docs/architecture.md:20`。

C2.01 当前 Port 只启用 `nvm_persistence_guard=True`，`nvm_virtual_persistence=False`。因此被 guard 拦截的 `DataService` 写入/擦除不会落内部 Flash，但本分支没有 card-backed virtual NVM 目录；模块自有配置应写到自己的卡文件。

## 构建链

| 步骤 | 命令入口 | 实际脚本与输出 |
| --- | --- | --- |
| 一键构建卡目录 | `make card FIRMWARE=<stock-image.bin>` | `Makefile` 调用 `tools/make_card_file.py`，自动探测 Homebrew LLVM，依次构建 Core 与 C2.01 Port，输出 `card_file/FENESTRA/BOOT.BIN` 与 `card_file/FENESTRA/PORTS/P_236BBD.BIN` |
| 打包发布 zip | `make release-zip FIRMWARE=<stock-image.bin> [PLUGINS_DIR=../M6GA-Plugins]` | 生成仅含 Core+Port 的 zip（或传入 `PLUGINS_DIR` 时一并打包 `.wlm`、`BOOTPKG.BIN` 与 `SHA256SUMS.txt`） |
| 单独生成 Core | `python -B fenestra.py card-core --output build/core-z63 --overwrite`（或 `make boot`） | `host/build_card_fenestra.py` 编译共享 `FENESTRA/BOOT.BIN`，导出表与 `core_abi` 摘要记录在 `build.json` |
| 单独生成 Port | `python -B fenestra.py card-port --target z63-c201 --firmware <stock-image.bin> --core build/core-z63 --output build/port-z63 --overwrite`（或 `make port FIRMWARE=...`） | `host/build_z63_card_port.py` 先校验各站点前像，再生成 `FENESTRA/BOOT.BIN` 与 `FENESTRA/PORTS/P_236BBD.BIN` |
| 导出 SDK | `python -B fenestra.py export-sdk --output build/sdk --overwrite`（或 `make sdk`） | 导出供 `M6GA-Plugins` / 外部模块构建使用的头文件与脚本 |
| 编译便携 `.wlm` | `python -B fenestra.py module <source.c> --id <id> --portable --output-dir build/<id>-z63 --overwrite` | `host/build_sdk_module.py` + `host/pack_module.py` 生成 `.wlm`、`module.elf` 和 `module.json`；正式插件源码位于 [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) |

NOR Loader `.zplugin` 由独立仓库 [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) 构建与发布；本仓不再包含 `card-loader`、`dist`、`zplugin-inspect`、`wlm-src/` 或 `modules/`。

卡上运行布局为（`A:` 为 CFexpress，`B:` 为 SD）：

```text
<A|B>:\FENESTRA\
  BOOT.BIN                         # 共享 Core
  PORTS\P_236BBD.BIN               # C2.01 Port
  B_236BBD.FLG                     # 启动激活标记
  S_236BBD.0 / S_236BBD.1          # 启动日志 A/B
  ZH_CN.HIF / FONTS\ZH_CN.HIF      # 可选中文 HIF 字体（用户自备）
  *.wlm                            # EL0 便携插件（来自 M6GA-Plugins）
```

路径前缀来自 `src/platform/z63_c201/storage_paths.h:7-10` 与 `src/platform/z63_c201/startup.c:29-32`；当前启动盘符通过 `FxFileInfo.boot_drive` 向插件暴露，`fx_card_boot_open` 兼容单 SD 卡（`B:`）路径。FAT32 卡上模块文件名主干保持 `<= 8` 字符更安全，目标模块 ID 最长 15 个字符且仅允许小写字母、数字、下划线、连字符。

## 目录地图

| 路径 | 用途 |
| --- | --- |
| `Makefile` | 一键构建入口：`boot`、`port`、`card`、`release-zip`、`sdk`、`check`、`test`、`clean` |
| `tools/make_card_file.py` | 跨平台卡目录与 zip 打包器（自动探测 Homebrew LLVM） |
| `fenestra.py` | 核心 CLI 入口：`card-core`、`card-port`、`module`、`export-sdk` 等 |
| `host/build_card_fenestra.py` | 共享 Core 与通用 Port 的 PIE 编译/链接/Core IAT 支持 |
| `host/build_z63_card_port.py` | C2.01 Port 路由表、前像门禁、`P_236BBD.BIN` 生成 |
| `host/inspect_nvm_guard.py` | C2.01 NVM 三写入原语和 block table 前像检查 |
| `host/build_sdk_module.py`, `host/pack_module.py` | `.wlm` 编译、打包、预检 |
| `include/` | SDK、Core/Port、原生 UI/菜单、字体与资产 ABI 头文件；不要绕过头文件私造结构 |
| `src/` | 共享 Core/原生适配代码 |
| `src/platform/z63_c201/` | C2.01 Port 实现、菜单、启动、资源、视频、记录、worker |
| `src/platform/z63_c202/` | 移交基线中的 C2.02 代码，只能作差异参考，不能把地址直接复制到 C2.01 |
| `emulation/` | Core 链接脚本及站点描述辅助文件 |
| `adapters/fenestra/` | 门禁适配层（`z63_fenestra_adapter.c`） |
| `examples/` | `.wlm` 最小示例 |
| `tests/` | 宿主回归、C fixture 和 Python 测试；`docs/validation.md:5-10` |
| `docs/` | 现有开发说明与设计文档 |
| `skills/z63-fenestra-dev/` | 面向 AI 代理的短操作流程 |
