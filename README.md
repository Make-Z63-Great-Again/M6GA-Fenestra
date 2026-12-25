# Fenestra for Nikon Z6III (C2.01)

**当前唯一主线为 Z6III C2.01（三仓拆分架构）**：本仓负责共享 Core（`BOOT.BIN`）、Z6III C2.01 Port（`PORTS/P_236BBD.BIN`）、SDK/宿主工具与测试。

| 仓库 | 职责 |
| --- | --- |
| [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) | NOR card-boot Loader `.zplugin`（Z6III C2.01，推荐 `v0.1.4+`） |
| **M6GA-Fenestra（本仓）** | 共享 Core（`FENESTRA/BOOT.BIN`）+ Z6III C2.01 Port（`FENESTRA/PORTS/P_236BBD.BIN`）+ SDK / 工具 / 测试 |
| [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) | 可移植 EL0 `.wlm` 插件（如 `safe_format`、`shutter`、`vorient`、`lang_switch`、`grid_unlock`、`debug_bridge`） |

> 若仓库中保留 `z63-c202`（`src/platform/z63_c202` 等）目录，仅为历史参考与结构对照；它不是 C2.01 地址、门禁、构建或验收入口。C2.01 开发与验收请以 `src/platform/z63_c201/` 为准。

## 本基线已包含（`v0.3.0-alpha.1`）

- **三仓职责拆分与一键构建**：已移除历史遗留的 `card-loader`、`build_dist`、`modules/`、`wlm-src/`；新增跨平台 `Makefile` 与 `tools/make_card_file.py`（自动探测 Homebrew LLVM，零环境变量即可构建）。
- **安全门禁与单卡槽兼容**：
  - 开发者模式（`debug_bridge` + `card_write`）严格易失，重启时在 `FXGT4` 编解码、`MODULES.CFG` 回退、启动包加载与同步路径全部剥离，不会跨重启保持开启。
  - `GATE.CFG` 损坏或解析失败时（含延迟校验）保持 `safe_format` 开启（fail-closed）。
  - `FxFileInfo.boot_drive` 暴露当前启动盘符（`'A'` / `'B'`），支持单 SD 卡（`B:\FENESTRA\`）与 CFexpress（`A:\FENESTRA\`）启动及受控路径隔离。
- **核心能力与菜单响应**：
  - 接入快门声（Type A–E、慢门/B 门拆分门控、尾音静音）、3-hook 录制起点方向锁定、`camera.system.language` v1（36 语言解锁）与 `camera.display.grid` v1（照片/视频参考线 0–8 解锁）。
  - 统一使用 `fx_z63_recording_phase()` 替代分散的录制状态裸地址读取。
  - 修复二级菜单（`menu2`）动态选项“慢一拍”显示延迟（`s_update_seq` + 文本即时刷新与最长 500 ms 等待）。
- **C2.01 `FX_SDK_NATIVE`（`core.hooks` 能力位）与 `FDBG v2`** 调试桥协议/CLI，以及卡 IO devtools：标准 PTP/MTP 读全卡、FDBG 卡 FS 回退、`A:\FENESTRA` / 启动盘 `FENESTRA\` 受控写入/备份/回滚/闭环部署。
- **3D LUT 与字体工具**：`src/platform/z63_c201/lut3d.c`（33³ `.cube`，4 槽 + OFF）；`tools/ttf2hif.py`、`tools/verify_hif_metrics.py` 与字体校验夹具（仓库不含字体文件）。
- 照片/视频工具、N-RAW、像素位移、WAV 快门、HEIF/NEFX 等 C2.01 Port 与宿主测试。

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

## 许可证

本项目使用 [PolyForm Noncommercial 1.0.0](LICENSE)，另附[商业摄影例外](EXCEPTIONS.md)，与上游 Fenestra 一致。版权和署名声明见 [NOTICE](NOTICE)。

- 可以非商业使用、修改和分享；分享时要一并附上许可证（或其网址）和 `NOTICE` 里以 `Required Notice:` 开头的那一行。
- 可以用于付费拍摄、商业影片等工作，拍出的照片和视频不受本许可证约束。
- 不可以出售本软件或模块，也不可以提供收费的安装、刷写服务。
- 含有 Fenestra 代码的 `.wlm` 模块同样适用本许可证和例外；另有许可证的第三方部分仍按各自的条款。
