# Fenestra for Nikon Z6III (C2.01)

**当前唯一主线为 Z6III C2.01（三仓拆分架构）**：本仓负责共享 Core（`BOOT.BIN`）、Z6III C2.01 Port（`PORTS/P_236BBD.BIN`）、SDK/宿主工具与测试。

| 仓库 | 职责 |
| --- | --- |
| [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) | NOR card-boot Loader `.zplugin`（Z6III C2.01，推荐 `v0.1.5+`） |
| **M6GA-Fenestra（本仓）** | 共享 Core（`FENESTRA/BOOT.BIN`）+ Z6III C2.01 Port（`FENESTRA/PORTS/P_236BBD.BIN`）+ SDK / 工具 / 测试 |
| [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins) | 可移植 EL0 `.wlm` 插件（如 `lang_switch`、`grid_unlock`、`shutter`、`vorient`） |

> 若仓库中保留 `z63-c202`（`src/platform/z63_c202` 等）目录，仅为历史参考与结构对照；它不是 C2.01 地址、门禁、构建或验收入口。C2.01 开发与验收请以 `src/platform/z63_c201/` 为准。

## 本地测试版 `v0.5.2-beta.16`（USB 直连 R12.1）

个人开发测试包使用已核对的 13 项开关配置，默认开启开发者模式。机身正常启动并确认配置后，在卡上保存选择。手动关闭后重启仍关闭，关闭总开关或恢复默认也会撤销授权。普通构建不设此默认值。机身更新只需替换插件包和启动文件，不能经 USB 写入受保护的偏好文件。

Z6III C2.01 已通过 USB 写入机内卡并完整读回。重启后两次独立连接均报告 13 个模块处于活动状态、开发者权限和受控卡写入已开启且已保存。菜单截图仍需要确认当前处于空闲菜单。ProRes 四档的真实取景和编码、HEIF 实际成片、RAW 预拍及 GVR 实拍需要另行验收。

## 本地测试版 `v0.5.2-beta.15`（开发者设置 R12）

测试卡可在正常启动完成后恢复开发者模式。进入「扩展功能 → 系统与调试 → 开发者模式」可以手动关闭，测试卡会保存选择。调试权限与受限卡写入同步变化。关闭总开关或恢复默认会撤销授权。普通卡仍默认关闭。详见[测试卡配置与权限](docs/fenestra-dev/CARD-IO-DEVTOOLS.md)。

沿用 13 项配置，将调试桥更新至 0.3.4。重新建立会话后按最新状态刷新调试桥可用性，录制中或取景内存不足时拒绝菜单截图。保留原有录像、照片与动作采集模块。此版完成离线验证，未在机身验收。

## 本地测试版 `v0.5.2-beta.14`（取景、菜单与动作采集 R11）

菜单打开与插件更新同时到达时只绘制一次。返回上一级时不再重绘离开的 H.265 列表，插件短暂忙时保留已有行。照片工具的开关和帮助同时标明 SDR HEIF。普通单张下将图像品质设为 JPEG 或 RAW+JPEG，在照片拍摄菜单的色调模式中选中 SDR，按右键选择 HEIF。纯 RAW 保留原厂的色调菜单。

未启用 Open Gate 时，原厂视频任务不再为未使用的策略预留大块栈空间。动作采集在分配前后检查共享内存，保留原厂任务所需的 2 MiB 总空间和 1 MiB 连续空间。优先保留原始采样，空间紧张时缩小历史与结果队列。内存不足时缩减或跳过本次采集。只有历史队列时，不再把未采集的结果计成丢失而阻止 GVR 导出。检查每段的溢出计数及标定标志。

保留 R10 的 13 个插件及调试桥 0.3.3。新的电脑端可在相机开启开发者模式后请求菜单截图，等容量查询完成再分配传输缓冲。此版本没有更改 Core 或插件包。离线测试覆盖已复现的开销、内存申请失败和菜单刷新问题。四档 ProRes 的取景、录像、菜单观感、HEIF 实际输出与防抖数据完整性需要机身复测。

## 本地测试版 `v0.5.2-beta.13`（视频与动作数据 R10）

视频品质（H265）沿用相邻 N-RAW 值控件的对齐方式。进列表时将光标放在已保存的档位，列表刷新期间保留当前光标。ProRes 的容量预览读取已发布的档位，录制开始前仍校验完整参数。普通录像打开成功后锁定当前段的首个主文件名，隔离跨段样本和迟到的路径回调。保留 13 个模块的配置，采用调试桥 0.3.3，有效 USB 握手时才启动插件。

主机和 QEMU 覆盖了列表定位、码率、容量刷新、动作分段及回退。实机卡回读证实本版启动，三段 H.265 均生成 GCSV 和 GRAW，未见 GVR。实机反馈仍有切换菜单闪烁、SDR HEIF 入口不明显及四档 ProRes 预览黑屏，黑屏时菜单可打开。本版不作为上述问题的实机通过版本。

## 本地测试版 `v0.5.2-beta.12`（动作数据导出 R9）

修正动作数据导出申请缓存时漏传内存池编号的问题。照片取景信号短暂丢失时，系统可能按需启动视频插件。R8.1 在模拟回放的第二次申请时把上次申请的字节数当成池号，导致读表地址偏离 48 MiB。R9 的三块缓存统一通过 `fx_port_allocate` 申请，显式使用 0 号池。保留原有低内存降级、缓存复用和场景切换策略。

R8.1 的 13 项开关和插件包保持不变，只更新合并版 `BOOT.BIN`。QEMU 在模拟取景状态和内存池下复现了旧版错误，验证了 R9 的缓存申请、重复启停及热恢复条件。实机照片档开机定格和热重启黑屏仍需复测。

## 本地测试版 `v0.5.2-beta.11`（RAW 预拍摄 R8）

C120 现在和 C15、C30、C60 共用照片 i 菜单的原厂画质选择器及取景图标。启用 RAW 预拍摄并选择 HE 或 HE★ 后，可选 RAW、RAW+JPEG 或 JPEG。只对已确认的高速帧开放 RAW，C120 限于 DX。录像、全局高速连拍判断和用户的原厂设置不变。

修正此前只接受 FX 尺寸导致 C120 回退到 JPEG 的问题。写入前核对 DX 图幅、缓冲区容量和裁切范围，保留光圈信息。QEMU 使用原有 RAW 插件和打包后的 Port 验证了 104 组显示选择、148 个模拟 RAW 帧和 16 个 JPEG 回退场景。尚未验证实机连续拍摄、NEF 文件解码或关机稳定性。

## 本地测试版 `v0.5.2-beta.10`（RAW 预拍摄取景 R7）

修复 C15、C30、C60 使用 HE / HE★ 时，i 菜单选 RAW 后取景右上角仍显示 FINE 的问题。原厂取景控件从自己的画质快照选择图标、尺寸和组合部件。现在它和 i 菜单均按当前选择显示 RAW、RAW+JPEG、JPEG 档位及星标。仅改两处界面调用，保留原厂全局设置、拍摄处理和缓存估计。C120 仍保留原厂 JPEG。

在 QEMU 中复现 R6 的 FINE 残留，验证新版 78 组选择和无变化时的重绘判断。使用原厂设置读取、显示数据复制及图标选择指令，模拟设置存储、外围状态和显示输出。未验证机身屏幕或实拍文件。

## 本地测试版 `v0.5.2-beta.9`（视频品质 R6）

配套录像码率 0.1.5、N-RAW 档位 0.3.2。沿用「视频品质（N-RAW）」下方的「视频品质（H265）」及 R5 动作数据导出。4K 59.94p 选择 60%、45%、30%、20% 时，10 位的编码目标依次为 240、180、120、80 Mb/s，8 位为 216、162、108、72 Mb/s。100% 使用原厂值。仅对已核验的 C2.01 行放宽跨档限制，原厂表、缓冲区及录制硬时限不变。

底座为每次挂载保留最近 8 次 H.265 编码参数复制，便于插件在空闲后补记短录。关闭扩展总开关后撤销旧连接，重新开启或成功热恢复时可重新调档。N-RAW 热开时先确认原厂菜单就绪，再保存启用状态。QEMU 验证范围包括编码参数、状态、原厂菜单指令及模拟卡读写。实际文件码率、回放、显示和长录稳定性待真机复核。

## 本地测试版 `v0.5.2-beta.6`（视频品质 R3）

配套录像码率 0.1.4。开启「设定 → 扩展功能 → 视频功能 → 录像码率」后，「视频拍摄菜单」在「视频品质（N-RAW）」下方显示「视频品质（H265）」。使用 `z63.menu` v2 位置 21 的原生单选列表，父行右侧显示当前比例。100% 恢复原厂目标，60%、45%、30%、20% 沿用原来的下限。文件类型中仅保留 H.265 原厂位深选项，切换位深保留所选比例。ProRes 档位、色调选择、RAW 预拍摄和动作数据导出沿用 R2。

QEMU 分别验证 C2.01 视频根页的 45 行原厂数据、列表操作、原厂文件类型和色调指令与插件回读。显示外围与调度由测试程序模拟，未验证整机显示、开机和实拍。仅供本地联调。

## 本地测试版 `v0.5.2-beta.5`（视频 R2）

保留 R1 照片功能，配套录像码率 0.1.3、N-RAW 档位 0.3.1、动作数据导出 0.2.2 和视频色彩 LUT 0.1.4。视频文件类型沿用原生列表，H.265 的两个位深各提供四个降码率选项，10 位右键选择色调。ProRes 422、LT、Proxy 与 HQ 同组。两种编码的色调标签独立刷新。原厂项可撤销自定义选项，包括启动恢复尚未完成时。ProRes 的剩余时间估算只影响 422，单段时长上限沿用原厂。陀螺仪服务接受正式 MP4 文件名，参考帧率不可用时不宣称已校准。

QEMU 专项覆盖原厂控件、编码参数、MOV 描述及模拟三轴数据导出。未连接相机，未验证完整开机、屏幕、实际码率、拍摄和回放。仅供本地联调，未发布。

## 本地测试版 `v0.5.2-beta.4`（RAW 预拍摄 R1）

配套 `raw_precapture` 0.1.2，开启扩展功能里的 RAW 预拍摄后可在照片拍摄菜单的图像品质页操作同一个开关。在 C15、C30、C60 使用 HE / HE★ 时，照片 i 菜单两种布局使用原厂 13 项画质选择器。C120 和不支持的压缩方式保留原厂列表。仅调整 UI 调用处，保留全局高速连拍判断、设置服务和四处拍摄处理。

已通过宿主投影、AArch64 编译与 QEMU virt 控件测试。模拟设置读写与显示输出，未验证整机冷启动、屏幕实显和 NEF 实拍。以下历史实测数字仅适用于原基线。

## 本基线已包含（`v0.5.2-beta.3`）

- **同步上游 `WonderLantern/Fenestra` `release/v1.0` ABI 3 PIE 底座与 FPB1 组合包支持**：
  - 共享 Core（`FENESTRA/BOOT.BIN`）支持可选 **FPB1 单文件组合包**（Core 与 Z6III C2.01 Port 合为单个 `BOOT.BIN`，零额外读卡 `core_port_read_calls=0`）以及常规独立 `PORTS/P_236BBD.BIN` 模式。
  - 动态启动盘符透传（`A:` / `B:`）、Loader/Port 版本透传、`--m6ga-body-identity`（`P_236BBD.BIN`）、原生安全格式化（Safe Format）与 NVM 虚拟持久化保护。
- **Z6III C2.01 PIE Port（`357+` 条 PIE 安全路由）**：
  - **首启性能再突破**：结合 FPB1 原地组合包、`FXBPKG02` 按需分级启动包（内嵌中文字体）与最高 2 MiB 一次性预读，真机冷启实测：**Loader 启动 → 插件就绪 `28 ms`**、**字体就绪 `37 ms`**、**Core 进入 → 插件就绪共 `50 ms`**（31 个插件枚举、6 个冷启按需激活）。
  - **USB 调试桥与远程控制全面打通**：新增 op 38 后屏菜单截图代理（支持全菜单页），改用原厂按键入队（`GuiWcEv2` bit1），修复 `GATE_SET` 持久化与并发重试、`ui_tap` `action` 透传与 `fs_dir` 分页。
  - **便携服务与事件扩展**：便携插件服务绑定白名单扩展至 25 项；`camera.events` 扩展至 17 条路由（支持 OSD、手势、镜头与 DSID 提交监听及每读者 key filter）；同步 H.265 剩余时间显示、修复 AI 模型停用回滚重试、View Assist 缓存刷新与主题色彩动效。
  - **原生菜单 v3 抽象与原厂体验重构**：`z63.menu` v3 原生菜单原语（插行/子页/互斥选项/列表/滑块/主菜单与 `i` 菜单同步）；扩展功能页开关改为 Z6III 原厂 ON/OFF 滑块控件，修复 `?` 帮助文案。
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
- `docs/`：架构、模块开发、接口、调试桥、验证边界与 [Port ↔ 插件跨仓协同指南](docs/PLUGIN-PORT-COLLABORATION.md)。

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
