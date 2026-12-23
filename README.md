# Fenestra for Nikon Z6III (C2.01)

**当前唯一主线为 Z6III C2.01**：本仓公开 C2.01 Fenestra 源码、通用 Core/SDK、宿主工具、卡 IO devtools 与测试。本快照以 `J-X-C-Z/w1-owner-decisions`（`0b6c4a9`）为主干，并整合卡 IO devtools（`J-X-C-Z/devtools-cardio-20261219`，`37f5d30`）。

> 若仓库中保留 `z63-c202`（`src/platform/z63_c202` 等）目录，仅为历史参考与结构对照；它不是 C2.01 地址、门禁、构建或验收入口。C2.01 开发与验收请以 `src/platform/z63_c201/` 为准。

## 本基线已包含

- **C2.01 `FX_SDK_NATIVE`（`core.hooks` 能力位）与 `FDBG v2`** 调试桥协议/CLI，以及卡 IO devtools：标准 PTP/MTP 读全卡、FDBG 卡 FS 回退、`A:\FENESTRA` 受控写入/备份/回滚/闭环部署。
- **门禁与生命周期**：隐藏项拒绝激活；可见开关中 `h265_quality`、`desqueeze` 与 `cfgmenu`、`false_color`、`gyro_gcsv`、`af_subject_overlay`、`compose` 等默认关闭，旧 `GATE.CFG` 已保存的开关状态仍按原值加载、不被默认值覆盖；已停用的旧开关 `battery_guard`（bit 0）、`paired_hdr`（bit 8）标为隐藏位，位号保留、旧 `GATE.CFG` 仍可读取并忽略这些位；新增默认关闭的 `card_write`（仅相机菜单可开启，主机无法远程开启）。
- **隐藏服务首次打开被拒绝后的等待重试（hidden-open 15/15）**：六个 EL0 客户端不再因首次 `FX_CAPABILITY` 直接 FAULT。
- **`01-worker` 32 B 修复**，以及 15 个 C2.01 WLM 的显式能力/绑定矩阵。
- **视频菜单与文案**：`0x116` ProRes 422/HQ/LT/Proxy 档位与 `10-bit (MOV)` 文件类型、`0x117` N-RAW Open Gate 入口、View Assist 4 档位与卡上 33³ LUT 槽位；自定义子页不显示“返回”行，菜单与帮助文案已人话化。
- **3D LUT 与字体工具**：`src/platform/z63_c201/lut3d.c`（33³ `.cube`，4 槽 + OFF）；`tools/ttf2hif.py`、`tools/verify_hif_metrics.py` 与字体校验夹具（仓库不含字体文件）。
- 照片/视频工具、N-RAW、H.265/ProRes、像素位移、WAV 快门、HEIF/NEFX 等 C2.01 Port 与宿主测试。

公开扩展仍须遵守前像、owner/generation 租约、回滚与生命周期门禁；Flash/NOR/NAND 写擦除、内部 NVM 写、刷机与任意地址写均被禁止。卡写入默认关闭，仅允许 `A:\FENESTRA\` 下受控文件操作（单文件 16 MiB、总量 64 MiB），主机无法远程开启。

## 从源码构建

需要一个本地未加密的 88,830,365 字节 Nikon Z6III C2.01 原厂应用镜像（不要提交到仓库），以及 Python 3.12 + LLVM 工具链（`clang`、`ld.lld`、`llvm-objcopy`、`llvm-nm`）。PowerShell 示例（PATH 按本机工具链调整）：

```powershell
$env:PATH = "<toolchain-bin>;<python-dir>;" + $env:PATH
# 可选：本地固定整机 SHA-256；不设置时由窗口前像逐项校验并从镜像推导标签
$env:FENESTRA_C201_IMAGE_SHA256 = "<64-hex-stock-sha256>"
python -B fenestra.py card-core --output build\core-z63 --overwrite
python -B fenestra.py card-port --target z63-c201 --firmware <stock-image.bin> --core build\core-z63 --output build\port-z63 --overwrite
```

产物位于 `build/port-z63/FENESTRA/BOOT.BIN` 与 `build/port-z63/FENESTRA/PORTS/P_236BBD.BIN`。源码不内嵌整机固件 SHA-256；`FENESTRA_C201_IMAGE_SHA256` 仅作可选的本地绑定，所有窗口/站点前像仍逐字节校验，任一不符即中止构建。

编译 15 个 WLM 与 `debug_bridge.wlm` 的示例见 [架构文档](docs/fenestra-dev/ARCHITECTURE.md) 和 [调试桥文档](docs/z63-debug-bridge.md)；也可运行：

```powershell
python -B wlm-src\build_wlm.py --fenestra-sdk . --python python --output-dir build\card\FENESTRA
python -B fenestra.py module modules\debug_bridge\module.c --id debug_bridge --portable --required 0x310000 --emit-manifest --output-dir build\debug_bridge --overwrite
```

## 开发入口

- `src/platform/z63_c201/`：C2.01 Port、菜单、RAW/N-RAW、原生视频菜单、3D LUT、调试桥、照片工具与原生服务。
- `include/`、`core/`、`adapters/`、`src/`：SDK、扩展门禁、绑定、卡调试 FS 与平台适配。
- `wlm-src/`、`modules/`：C2.01 EL0 模块源码。
- `host/`、`tools/`：离线主机工具、构建入口、读卡/受控写卡 devtools 与静态检查。
- `skills/fenestra-devtools/SKILL.md`、`docs/fenestra-dev/CARD-IO-DEVTOOLS.md`：卡 IO devtools 操作说明与边界。
- `tests/`：宿主回归、编译夹具与前像检查。
- `docs/`：架构、模块开发、接口、调试桥与验证边界。

所有开发、构建和验证均在本地离线完成；不连接相机、不写实体卡、不启动 QEMU。

## 验证

```sh
python -B tools/check_public_export.py
python -B -m unittest \
  tests.test_public_export \
  tests.test_z63_services \
  tests.test_z63_item51_photo \
  tests.test_z63_fenestra_gate \
  tests.test_z63_debug_bridge \
  tests.test_fenestra_devtools \
  tests.test_z63_item51 \
  tests.test_z63_wlm_matrix \
  tests.test_z63_worker \
  tests.test_z63_hidden_open \
  tests.test_z63_prores_ui_time -v
```

构建 C 夹具需要 PATH 中有 `clang` 或 `gcc`。需要本地原厂镜像或已构建 C2.01 卡包的测试会在缺少输入时自动跳过，不会伪造通过。

## 脱敏与边界

- 仓库只包含 UTF-8 文本源码、文档和合成夹具；不包含原厂固件、ROM、镜像、密钥、凭据、本机绝对路径、大二进制产物、字体文件或 LUT 素材。
- 公开包不内嵌整机固件 SHA-256；源码中的身份常量以占位值表示，本地构建从提供的镜像推导前 6 位标签。窗口前像仍在构建/验证时逐字节校验。
- 卡 IO devtools 的真机验收（USB 枚举、菜单开关、实际卡读写、低电量阈值绑定）尚未完成；QEMU 中的 USB/PTP 全卡读取也未验证。请先在本地/真机按边界单独验证。
- 自动化检查不连接相机、不写卡、不启动 QEMU。
- `SHA256SUMS.txt` 是本快照在本地用原厂镜像构建出的卡包产物校验清单（`BOOT.BIN`、`PORTS/P_236BBD.BIN`、15 个 `.wlm`/manifest、loader `.zplugin`）；用户自备的 `FONTS/ZH_CN.HIF` 不在清单内。

## 许可证

本项目使用 [PolyForm Noncommercial 1.0.0](LICENSE)，另附[商业摄影例外](EXCEPTIONS.md)，与上游 Fenestra 一致。版权和署名声明见 [NOTICE](NOTICE)。

- 可以非商业使用、修改和分享；分享时要一并附上许可证（或其网址）和 `NOTICE` 里以 `Required Notice:` 开头的那一行。
- 可以用于付费拍摄、商业影片等工作，拍出的照片和视频不受本许可证约束。
- 不可以出售本软件或模块，也不可以提供收费的安装、刷写服务。
- 含有 Fenestra 代码的 `.wlm` 模块同样适用本许可证和例外；另有许可证的第三方部分仍按各自的条款。
