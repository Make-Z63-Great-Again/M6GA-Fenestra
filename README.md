# Fenestra for Nikon Z6III (C2.01)

**当前唯一主线为 Z6III C2.01（三仓拆分架构）**：本仓负责共享 Core（`BOOT.BIN`）、Z6III C2.01 Port（`PORTS/P_236BBD.BIN`）、SDK/宿主工具与测试。

| 仓库 | 职责 |
| --- | --- |
| [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) | NOR card-boot Loader `.zplugin`（Z6III C2.01，推荐 `v0.1.5+`） |
| **M6GA-Fenestra（本仓）** | 共享 Core（`FENESTRA/BOOT.BIN`）+ Z6III C2.01 Port（`FENESTRA/PORTS/P_236BBD.BIN`）+ SDK / 工具 / 测试 |
| [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) | 可移植 EL0 `.wlm` 插件（如 `lang_switch`、`grid_unlock`、`shutter`、`vorient`） |

> 若仓库中保留 `z63-c202`（`src/platform/z63_c202` 等）目录，仅为历史参考与结构对照；它不是 C2.01 地址、门禁、构建或验收入口。C2.01 开发与验收请以 `src/platform/z63_c201/` 为准。

## 本基线已包含（`v0.4.0-alpha.2`）

- **同步上游 `WonderLantern/Fenestra` `release/v1.0` ABI 3 PIE 底座**：
  - 共享 `FENESTRA/BOOT.BIN`（Frozen Loader 不变）、原生安全格式化（Safe Format）与 NVM 虚拟持久化保护。
  - 动态启动盘符透传（`A:` / `B:`）、Loader/Port 版本透传、`--m6ga-body-identity`（`P_236BBD.BIN`）。
- **Z6III C2.01 PIE Port（`114` 条 PIE 安全路由）**：
  - **关机与热恢复修复（Milestone 1.5 + boot-flag drain）**：关机时无缺口恢复全部路由、代码页与菜单根，并等待 loader 排空关机 tick，确保 `B_236BBD.FLG` 正常删除。
  - **菜单、字体与扩展服务（Milestone 2A + 6 类菜单重构）**：统一 6 大分类菜单（拍摄辅助 / 照片功能 / 视频功能 / 对焦与识别 / 系统设置 / 调试功能）、MiSans 中文字体运行时、易失性开发者模式、统一 `FENESTRA/PLUGINS/` 目录（加载器、插件管理与 `make card` / `release-zip` 均对齐），以及 6 项核心扩展服务（`z63.menu`、`z63.gate`、`z63.font`、`z63.file`、`z63.card_config`、`z63.callback`）。
  - **多插件并发与 SD DMA 读取修复**：`z63.menu` v2 槽位锁与实时状态诊断（`A`/`F`/`E`/`M`，已移除缺失字形 `@`）；新增 `port_card_dma.h`，所有 Port 读卡均经 512 B 对齐 2 KiB bounce buffer 与前后 `dc civac`/`dsb sy` 同步，修复 Z6III 多插件加载时的 `FX_BOUNDS (E9)`。
  - **17 项便携业务服务（Milestone 2B + 3A，已真机验证 `lang_switch` + `grid_unlock`）**：`camera.system.language` v1（含 `LANG_SET_CUSTOM`）、`camera.display.grid` v1（19-hook 原厂 d16/g17 9 档网格解锁 + `GRID_SET_UNLOCK`）、`camera.photo.wav_shutter` v2（慢门/B门/尾音）、`camera.video.orientation` v1、`camera.power.status` v1、`camera.exposure.highlight` v1、`camera.af.subjects` v1、`camera.af.prefer` v1、`camera.ui.theme` v1、`camera.audio.record` v1、`camera.photo.finish` v1、`camera.photo.log` v1、`camera.display.scene` v1、`camera.stabilizer.guide` v1、`camera.video.quality` v1、`camera.video.prores` v1、`module.memory` v1（`QUERY` 可用；`BORROW` 返回 `FX_CAPABILITY`）。
- **历史分支与重型 Hook 归档**：旧版 `v0.3` 主线与关键历史分支已保留为只读归档 Tag（`archive-legacy-v0.3-main`、`archive-pr84-font-subset`、`archive-dev-pack2plus-20261224`），仓库分支列表仅保留唯一主线 `main`。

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
