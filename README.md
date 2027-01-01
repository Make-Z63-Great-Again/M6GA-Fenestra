# Fenestra for Nikon Z6III (C2.01)

**当前唯一主线为 Z6III C2.01（三仓拆分架构）**：本仓负责共享 Core（`BOOT.BIN`）、Z6III C2.01 Port（`PORTS/P_236BBD.BIN`）、SDK/宿主工具与测试。

| 仓库 | 职责 |
| --- | --- |
| [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) | NOR card-boot Loader `.zplugin`（Z6III C2.01，推荐 `v0.1.5+`） |
| **M6GA-Fenestra（本仓）** | 共享 Core（`FENESTRA/BOOT.BIN`）+ Z6III C2.01 Port（`FENESTRA/PORTS/P_236BBD.BIN`）+ SDK / 工具 / 测试 |
| [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) | 可移植 EL0 `.wlm` 插件（如 `lang_switch`、`grid_unlock`、`shutter`、`vorient`） |

> 若仓库中保留 `z63-c202`（`src/platform/z63_c202` 等）目录，仅为历史参考与结构对照；它不是 C2.01 地址、门禁、构建或验收入口。C2.01 开发与验收请以 `src/platform/z63_c201/` 为准。

## 本基线已包含（`v0.5.0-beta.1`）

- **同步上游 `WonderLantern/Fenestra` `release/v1.0` ABI 3 PIE 底座**：
  - 共享 `FENESTRA/BOOT.BIN`（本版发布包沿用已完成多轮真机冷启验证的 `347,036 B` `BOOT.BIN`，含 `BOOTPKG.BIN` 顺序加载器与共享 CRC-32 表）、原生安全格式化（Safe Format）与 NVM 虚拟持久化保护。
  - 动态启动盘符透传（`A:` / `B:`）、Loader/Port 版本透传、`--m6ga-body-identity`（`P_236BBD.BIN`）。
- **Z6III C2.01 PIE Port（`340` 条 PIE 安全路由）**：
  - **原生菜单 v3 抽象与原厂体验重构**：`z63.menu` v3 原生菜单原语（插行/子页/互斥选项/列表/滑块/主菜单与 `i` 菜单同步）；扩展功能页全部开关与系统设置项改为 Z6III 原厂 ON/OFF 滑块控件，扁平化系统设置页并修复 `?` 问号帮助按钮与解释文案。
  - **首启性能大幅优化**：支持按需/分层 `BOOTPKG.BIN` 加载（常驻 + 按需唤醒 + 内嵌中文字体），结合 exFAT 单簇宽读与预读扇区零拷贝借用（`root_views`），真机冷启加载完成时间压至 `62 ms`（字体就绪 `69 ms`）。
  - **关机保护与热更新**：关机时无缺口恢复全部路由、代码页与菜单根，关机前尽早持久化开关；支持双槽安全格式化保护重挂保留 worker、启动失败分配回滚与单插件热更新。
  - **31 模块原生服务与 USB 调试**：覆盖 R3D NE 原厂 RAW 品质与逐段绑定、Open Gate 校验、Log 录像色域与 MOV 色彩元数据恢复、BirdFind 布局校验与 AF 页面让渡等 31 模块服务支持；默认开启 USB 调试（修复字号），分离只读诊断与受控写卡，仅开放 `A:\FENESTRA\` 白名单目录与原子审计日志。
  - **历史归档**：旧版 `v0.3` 主线与关键历史分支已保留为只读归档 Tag（`archive-legacy-v0.3-main`、`archive-pr84-font-subset`、`archive-dev-pack2plus-20261224`）。

首次发布前拿掉的功能见 [docs/z63-removed-features.md](docs/z63-removed-features.md)；已知问题见 [docs/z63-known-issues-20261224.md](docs/z63-known-issues-20261224.md)。

公开扩展仍须遵守前像、owner/generation 租约、回滚与生命周期门禁；Flash/NOR/NAND 写擦除、内部 NVM 写、刷机与任意地址写均被禁止。卡写入默认关闭，仅允许当前启动盘 `FENESTRA\` 下受控文件操作（单文件 16 MiB、总量 64 MiB），主机无法远程开启。

## 从源码构建

需要一个本地未加密的 Nikon Z6III C2.01 原厂应用镜像（不要提交到仓库），以及 Python 3.11+ 和 LLVM 工具链（`clang`、`ld.lld`、`llvm-objcopy`、`llvm-nm`）。

### 推荐：`Makefile` 一键构建（macOS / Linux）

`tools/make_card_file.py` 会自动探测 Homebrew LLVM 等常见路径，通常无需手动设置 `FENESTRA_LLVM_BIN`：

```sh
# 仅构建 Core（FENESTRA/BOOT.BIN）
make boot

# 构建 Port（FENESTRA/PORTS/P_236BBD.BIN）
make port FIRMWARE=/path/to/eg2010_0201i0.bi

# 构建完整卡目录（card_file/FENESTRA/）
make card FIRMWARE=/path/to/eg2010_0201i0.bi

# 打包发布 zip（默认仅 Core + Port；传入 PLUGINS_DIR 可同时打包 M6GA-Plugins 插件与 BOOTPKG.BIN）
make release-zip FIRMWARE=/path/to/eg2010_0201i0.bi
make release-zip FIRMWARE=/path/to/eg2010_0201i0.bi PLUGINS_DIR=../M6GA-Plugins

# 导出 SDK / 脱敏检查 / 构建与前像测试 / 清理
make sdk
make check
make test FIRMWARE=/path/to/eg2010_0201i0.bi
make clean
```

产物默认输出至 `card_file/FENESTRA/BOOT.BIN` 与 `card_file/FENESTRA/PORTS/P_236BBD.BIN`（可通过 `CARD_DIR=...`、`BUILD=...`、`PORT_VERSION=...`、`ZIP_OUT=...` 覆盖）。若将 `Z63_STOCK_EG_201` 导出为环境变量，可省略 `FIRMWARE=...`。

### 直接调用 `fenestra.py`（Windows PowerShell 示例）

```powershell
$env:PATH = "<toolchain-bin>;<python-dir>;" + $env:PATH
# 可选：本地固定整机 SHA-256；不设置时由窗口前像逐项校验并从镜像推导标签
$env:FENESTRA_C201_IMAGE_SHA256 = "<64-hex-stock-sha256>"
python -B fenestra.py card-core --output build\core-z63 --overwrite
python -B fenestra.py card-port --target z63-c201 --firmware <stock-image.bin> --core build\core-z63 --output build\port-z63 --overwrite
```

产物位于 `build/port-z63/FENESTRA/BOOT.BIN` 与 `build/port-z63/FENESTRA/PORTS/P_236BBD.BIN`。源码不内嵌整机固件 SHA-256；`FENESTRA_C201_IMAGE_SHA256` 仅作可选的本地绑定，所有窗口/站点前像仍逐字节校验，任一不符即中止构建。

便携 `.wlm` 插件请在独立仓库 [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) 中使用 `make plugins` 构建。

## 开发入口

- `Makefile`、`tools/make_card_file.py`：一键构建 Core、Port、卡目录、发布 zip 与测试入口。
- `src/platform/z63_c201/`：C2.01 Port、菜单、RAW/N-RAW、原生视频菜单、3D LUT、调试桥、照片工具与原生服务。
- `include/`、`core/`、`adapters/`、`src/`：SDK、扩展门禁、绑定、卡调试 FS 与平台适配。
- `host/`、`tools/`：离线主机工具、构建入口、读卡/受控写卡 devtools 与静态检查。
- `skills/fenestra-devtools/SKILL.md`、`docs/fenestra-dev/CARD-IO-DEVTOOLS.md`：卡 IO devtools 操作说明与边界。
- `tests/`：宿主回归、编译夹具与前像检查。
- `docs/`：架构、模块开发、接口、调试桥与验证边界。

所有开发、构建和验证均在本地离线完成；不连接相机、不写实体卡、不启动 QEMU。

## 验证

```sh
make check
make test FIRMWARE=/path/to/eg2010_0201i0.bi
python -B -m unittest \
  tests.test_public_export \
  tests.test_z63_services \
  tests.test_z63_item51_photo \
  tests.test_z63_fenestra_gate \
  tests.test_z63_debug_bridge \
  tests.test_fenestra_devtools \
  tests.test_z63_item51 \
  tests.test_z63_worker \
  tests.test_z63_hidden_open -v
```

构建 C 夹具需要 PATH 中有 `clang` 或 `gcc`。需要本地原厂镜像或已构建 C2.01 卡包的测试会在缺少输入时自动跳过，不会伪造通过。

## 脱敏与边界

- 仓库只包含 UTF-8 文本源码、文档和合成夹具；不包含原厂固件、ROM、镜像、密钥、凭据、本机绝对路径、大二进制产物、字体文件或 LUT 素材。
- 公开包不内嵌整机固件 SHA-256；源码中的身份常量以占位值表示，本地构建从提供的镜像推导前 6 位标签。窗口前像仍在构建/验证时逐字节校验。
- 卡 IO devtools 的真机验收（USB 枚举、菜单开关、实际卡读写、低电量阈值绑定）尚未完成；QEMU 中的 USB/PTP 全卡读取也未验证。请先在本地/真机按边界单独验证。
- 自动化检查不连接相机、不写卡、不启动 QEMU。
- `card_file/` / `release-zip` 生成的 `SHA256SUMS.txt` 记录本仓构建的卡包产物校验清单（`FENESTRA/BOOT.BIN`、`FENESTRA/PORTS/P_236BBD.BIN`，以及传入 `PLUGINS_DIR` 时打包的 `FENESTRA/BOOTPKG.BIN` 与 `.wlm`）；不包含 `.zplugin` Loader 或用户自备的 `ZH_CN.HIF` 字体文件。

## 许可证与致谢

本项目使用 [PolyForm Noncommercial 1.0.0](LICENSE)，另附[商业摄影例外](EXCEPTIONS.md)，与上游 Fenestra 一致。版权和署名声明见 [NOTICE](NOTICE)，完整的上游致谢与参考仓库清单见 [CREDITS.md](CREDITS.md)。

- 可以非商业使用、修改和分享；分享时要一并附上许可证（或其网址）和 `NOTICE` 里以 `Required Notice:` 开头的那一行。
- 可以用于付费拍摄、商业影片等工作，拍出的照片和视频不受本许可证约束。
- 不可以出售本软件或模块，也不可以提供收费的安装、刷写服务。
- 含有 Fenestra 代码的 `.wlm` 模块同样适用本许可证和例外；另有许可证的第三方部分仍按各自的条款。
- 除上游底座 [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra) 外，下列所有上游开发者与参考仓库均仅作研究与参考致谢，不并入与本仓库许可证不兼容的代码或资产；完整说明亦见 [CREDITS.md](CREDITS.md)。

### 上游底座与历史致谢

- **[WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra)**（WonderLantern、R3tr0ooo 与贡献者）— 核心运行时、EL0 `.wlm` 模块 SDK、ABI 3 PIE 底座、Safe Format 与卡启动设计；许可证：`PolyForm Noncommercial 1.0.0` + `EXCEPTIONS.md`（早期 `release/v1.0` 为 `CC BY-NC-SA 4.0` + `EXCEPTIONS.md`）。本仓库上游底座，遵循同一许可证与商业摄影例外。
- **历史快照致谢（`RdWing/Fenestra` `z63-c201-port` 分支）** — 历史快照提交 `21098a6` 曾包含源自 `RdWing/Fenestra` `z63-c201-port` 分支（`CC BY-NC-SA 4.0`）的 6 个 `src/platform/z63_c201/` 文件（`module_session.c`、`private_call.S`、`user_call.S`、`address_space.c`、`exec_context.h`、`exec_time.h`）；上述文件已在同步上游 `WonderLantern/Fenestra` `release/v1.0`（`4cdae22`）的提交 `fc166ac7` 中从 `main` 移除，此处保留历史致谢与署名记录。

### 全部参考与致谢项目

本项目在设计、逆向核对、架构对照、离线仿真与功能研究过程中参考了以下上游开发者与公开仓库（特别是**参考了 RdWing 的 z63patch（https://github.com/RdWing/z63patch）的研究成果和思路**）：

| 仓库 / 作者 | 主要用途 | 上游许可证 | 使用边界 |
| --- | --- | --- | --- |
| **NLoader Developers**（[ShiSheng233/NLoader](https://github.com/ShiSheng233/NLoader)、[ShiSheng233/NLoader-apps](https://github.com/ShiSheng233/NLoader-apps)） | EXPEED 7 加载器架构、插件 ABI 与相机端应用思路对照 | MIT + Commons Clause v1.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [RdWing/z63patch](https://github.com/RdWing/z63patch) | 参考了 RdWing 的 z63patch 的研究成果和思路（Z6III C2.01 固件补丁结构、菜单与功能研究对照；上游注明仅限模拟器研究 `DO_NOT_FLASH`） | AGPL-3.0-only | 仅作参考与致谢，不并入不兼容代码或资产；原 `blacklevel` 移植代码已彻底移除 |
| [RdWing/z8-qemu](https://github.com/RdWing/z8-qemu) | Nikon Z8（C3.11）QEMU 实验性仿真器与多图层 UI / 存储参考 | GPL-2.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [XinmiaoZhao/NikonFirmwarePatch](https://github.com/XinmiaoZhao/NikonFirmwarePatch) | Z8（C3.11）社区补丁与视频/色彩/预拍功能行为参考 | GPL-3.0-only | 仅作参考与致谢，不并入不兼容代码或资产；原 GPL-3.0-only Log 图标已由本项目原创几何笔画替代 |
| [WonderLantern/z63-qemu](https://github.com/WonderLantern/z63-qemu) | Z6III QEMU 补丁与 USB/IP PTP 调试工具链参考 | 仓库未发现顶层统一许可证（派生使用须按 QEMU GPL-2.0 核实） | 仅作参考与致谢，不并入不兼容代码或资产 |
| [71031123/z63-qemu](https://github.com/71031123/z63-qemu) | `nikon-z63-s31` 全硬件基线、虚拟存储与显示/录制扩展参考 | GPL-2.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [WonderLantern/zr-qemu](https://github.com/WonderLantern/zr-qemu) | Nikon ZR 独立 QEMU 仿真器参考 | GPL-2.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [WonderLantern/nikon-fw-key-tool](https://github.com/WonderLantern/nikon-fw-key-tool) | 早期 Nikon 固件密钥方案对照研究 | GPL-3.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [WonderLantern/z30-sapp](https://github.com/WonderLantern/z30-sapp) | Nikon Z30 裸机 `SAPP.BIN` 引导参考 | MIT | 仅作参考与致谢，不并入不兼容代码或资产 |
| [WonderLantern/e7-bird-network](https://github.com/WonderLantern/e7-bird-network) | `resource744` 鸟类识别网络 CPU 复现与逐位验证参考 | 未声明统一软件许可（`NOTICE` 明确模型资产不附统一许可） | 仅作参考与致谢，不并入不兼容代码或资产 |
| [AnyZcam/zplugin-examples](https://github.com/AnyZcam/zplugin-examples) | SAPLUGIN v6 / v7 `.zplugin` 格式规范与示例 | AGPL-3.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [AnyZcam/ZFlashCore](https://github.com/AnyZcam/ZFlashCore) | AnyZCam 免密钥安装、校验与回滚核心 | CC BY-NC-SA 4.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [AnyZcam/ZFlashKit](https://github.com/AnyZcam/ZFlashKit) | ZFlashKit 桌面安装与回退工具 | CC BY-NC-SA 4.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [AnyZcam/ZFlashCli](https://github.com/AnyZcam/ZFlashCli) | ZFlashCli 命令行安装、信息检查与回退工具 | CC BY-NC-SA 4.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [AnyZcam/cardtool](https://github.com/AnyZcam/cardtool) | AnyZCam 启动卡工具与 MBR 转换 | CC BY-NC-SA 4.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [Ran-ying/Z63](https://github.com/Ran-ying/Z63) | EXPEED 7 固件容器与解密思路参考 | MIT | 仅作参考与致谢，不并入不兼容代码或资产 |
| [PIPA12344/Fenestra-Z8-C311-source](https://github.com/PIPA12344/Fenestra-Z8-C311-source) | Nikon Z8（C3.11）Fenestra 移植源码与工具链参考 | CC BY-NC-SA 4.0（附商业摄影例外） | 仅作参考与致谢，不并入不兼容代码或资产 |
| [QHXWL/zf-burst-precapture](https://github.com/QHXWL/zf-burst-precapture) | Nikon Zf（C3.01）Fenestra 连拍/预拍模块参考 | CC BY-NC-SA 4.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [QHXWL/zf-topscreen](https://github.com/QHXWL/zf-topscreen) | Nikon Zf（C3.01）肩屏电量、连拍与剩余张数模块参考 | CC BY-NC-SA 4.0 | 仅作参考与致谢，不并入不兼容代码或资产 |
| [JKWTCN/z7ii-extensions](https://github.com/JKWTCN/z7ii-extensions) | Nikon Z7 II（EXPEED 6）固件扩展参考 | MIT | 仅作参考与致谢，不并入不兼容代码或资产 |
| [PuzzleFF/zfc-patchkit](https://github.com/PuzzleFF/zfc-patchkit) | Nikon Zfc 功能补丁工具参考 | MIT | 仅作参考与致谢，不并入不兼容代码或资产 |
| [YCX81/expeed7-models](https://github.com/YCX81/expeed7-models) | EXPEED 7 主体识别模型研究与元数据说明 | 未检测到顶层统一许可证（`measurement/` 为 AGPL-3.0-only；模型/权重权利未确认） | 仅作参考与致谢，不并入不兼容代码或资产；本仓库不含模型权重二进制 |
