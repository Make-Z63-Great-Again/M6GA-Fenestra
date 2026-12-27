# Z6III C2.01 像素位移组浏览与合成

## Alpha 5 配套实现

当前 `camera.photo.pixel_shift` v2 只管理目录、已选索引、受限工作区和文件事务。配套 WLM 在原厂润饰页处理选帧与二次确认，在 EL0 验证 HE、解码并生成 LinearRaw DNG。扩展菜单只显示总开关，默认关闭。原有无载荷 RUN 继续拒绝，未授予文件或内存能力时不提供输出。Core ABI 3 不变。

- 仅在 APP_READY、总开关和功能开关允许后枚举启动盘。每次最多处理请求中指定的目录项数。满 32 帧即关闭目录，按需重新定位到上批末帧之后或唯一选择的起始帧，核对路径和大小。
- STATUS 用 `runner_present` 和 `value[0]` 标识可选协议。RUN 先保留内存池余量。SLICE 只交换经模块边界检查的解码历史和已选原片的受限窗口。STAGE 独占创建 FENESTRA 目录中的 PXxxxxxx.DNG，重名时依次尝试 P1 至 P9 前缀。占用状态不明、十个名称全被占用或创建时发生竞争均停止。原厂改名有替换目标的路径，故不使用改名或按路径删除。
- 首字节先留零。COMMIT 在同一描述符上核对总长度、回到文件开头并补齐 TIFF 首字节，关闭后回读 512 字节头和长度。失败或取消只关闭本次描述符并释放内存，卡上可能留有不完整的 DNG。关闭和回读失败时不能断定文件是否完整。校验不覆盖整份图像数据，也无法保证突然断电后的持久性。
- 识别为外部供电或电量至少 10% 且未耗尽时才启动与继续写入。保留电池防护设定的更高阈值。电源状态不明、录像、停用或介质异常会中止。原片必须保持不变，无法识别从外部换入的同长度文件。
- 运行 `python -B -m unittest tests.test_z63_pixel_shift -v`。现有证据为宿主内存文件系统、C2.01 帧码和位移命令回放，仍待真实位移组、机身性能、存储与断电验收。

## 历史方案存档

下文记录早期 Item 51 原型。当时的隐藏开关、FNX1 文件名和打开方式已不适用于上述配套实现。

本批次在 C2.01 原版 `<stock-image.bin>` 上独立反汇编并固定了“润饰 > 像素变化合成”的原生落点、四组像素位移设置键与 `0x040E0009` 完成事件。功能接入扩展功能总开关和 `extension_gate`：provider 绑定为 `camera.photo.pixel_shift`，门控查询使用 catalog id `pixel_shift_merge`。对应条目保持 `Z63_EXT_FLAG_HIDDEN`，不发布菜单行、不能由菜单启用，总开关/功能关闭时直接返回原厂润饰页和原厂模型。

实现已包含：

- 原生润饰页 `0x33B` 的只读复制与“像素变化合成”行注入；
- 4/8/16/32 张组档位切换、NEF 组扫描（最多 32 帧）及逐帧勾选；
- 直接复用 `nefx_merge_core.h/.c` 的纯 C99、零堆分配、72 KiB 固定工作区流式核心；
- 固定的 4096 样本分块、4/8/16/32 帧、14/16-bit Bayer/RGB、取消与失败回滚事务；
- `FNX1` 64 B 头 + 原始小端样本的流式文件 sink：仅写 `_MERGED.NEFX.TMP`，以 C2.01 `0x301`（write|create|truncate）打开，因此中断遗留的同名临时文件会被截断复用；完整提交后重命名为 `_MERGED.NEFX`，失败/取消删除临时文件，拒绝覆盖既有成品，绝不改原片；
- 新前像表与 fail-closed 校验：映射区 `flags=0`，超界 `pixel.retouch_registry`（`0x45303170`）标记 `flags=0x3` 由宿主验证，运行时不越界访问。

**边界**：C2.01 原版没有任何 `NEFX` 字符串/UTF-16、扩展名或 NEFX writer（本轮已复核为 0），`FNX1` 是本项目的基础流式容器，不是 Nikon/NX Studio 兼容 `.NEFX`。本轮也没有接入 NEF RAW 解码器，因此设备端菜单的“合成”动作在未安装解码 runner 时明确返回 `FX_CAPABILITY`（“缺少 RAW 解码后端”）；宿主夹具提供原始采样 reader/sink 完成闭环验证。没有伪称机内已能生成可被 NX Studio 打开的 `.NEFX`。

### C2.01 原版 `<stock-image.bin>` 证据（独立反汇编）

- 镜像 SHA-256：`<stock-image-sha256>`。
- 144 B 配置块 `0x441E473C`，SHA-256 `8877b6bdf874e1edc1df7883292bfb930dfa7818cf94626db6eb09b312e6f5e0`。
- 设置键（只读核实；实现只在扫描时读取张数键作为默认档位，不写回拍摄设置）：
  - `0x06000600` 模式：`0x40894D00` 读键、`0x40894E08` 写回。
  - `0x02000601` 张数：`0x40894FB4` 读键、`0x408950BC` 写回、`0x40FAA6D8` 拍摄引擎读取。
  - `0x02000602` 延时：`0x4089526C` 读键、`0x40895368` 写回、`0x40FAA6FC` 加一后读取。
  - `0x06000603` 组内间隔：`0x40895518` 读键、`0x408955C0` 写回、`0x40FAA6EC` 引擎读取。
- 润饰动态页：
  - 页 `0xA02916170`，identity `0x033B0002`，11 行；descriptor `0xA028C65E0`（flags `0x1002`），header `0x43C2F168`，rows `0x43C2F1F0`，events `0x43C2F3D8`；
  - callbacks `0xA028FAE00` = `{0x405622AC, 0, 0x403C32C8, 0x405622FC, 0}`；
  - 英文资源实解码：ID 2501=`Retouch`，2195=`Pixel shift shooting`，2196=`Pixel shift shooting mode`；页内 11 行依次为 RAW processing、Trim、Resize、D-Lighting、Disable、Straighten、Distortion control、Perspective control、Monochrome、Overlay pictures、Trim video；
  - 动态注册表 `0x45303170` 同时指向 identity/callbacks/descriptor，作为宿主侧第二重结构证据（该窗口在 stage-6 映射外，flags=3）。
- 完成事件 `0x040E0009`：
  - `0x40E831F8` `mov w0,#9` + `0x40E83200` `movk w0,#0x40e,lsl #16` + `0x40E83210` `br x2`；
  - 另一处 `0x40E81DC8/0x40E81DD4/0x40E81DDC` 同样发射；
  - 事件只带 `w1=status`，不带帧指针、文件句柄或帧数，所以本轮不把完成事件直接当合成数据入口，也不自动触发合成。
- `NEFX` ASCII 与 UTF-16LE 在原版镜像中均为 0 次。

前像及结构断言在 `host/z63_c24_preimages.py`，独立复验脚本为 `tests/verify_c24_preimages.py`。

### 代码落点（A2/A5 拆分后）

- M6GA-Plugins `dev-pixel-shift-port-split`：`nefx_merge_core.c/.h`、
  `pixel_shift_policy.c/.h`、`pixel_shift_file.c/.h`、`pixel_shift_menu.c/.h`
  与 `module.c` 承载合并核心、帧组/勾选/参数/策略、`FNX1` 事务和菜单值；默认关闭。
- `src/platform/z63_c201/sdk_services/z63_pixel_shift.c/.h`：Port v2 薄服务，只留
  分页 `A:\DCIM` 扫描游标、选中 scan index 列表、单步 runner 钩子、
  `completion_sequence`、取消/复位与 aarch64 卡调用桩；不含组档/策略/文案/菜单。
- `include/fenestra_z63_sdk.h`：`camera.photo.pixel_shift/v2` 纯数值固定布局。
- `src/platform/z63_c201/port.h`：按原 82,544 字节跨度保留旧 `FxZ63PixelShift`
  槽位，并在槽位头部复用为薄服务游标；所有既有字段偏移与结构总大小不变。
- `src/platform/z63_c201/fenestra_gate.c` + `core/extension_gate/z63_feature_catalog.c/.h`：
  `pixel_shift_merge` provider 注册和薄复位钩子；`menu.c` 仅保留功能开关行，
  不再内含像素位移页面、文案或状态机。
- `core/nefx_merge/nefx_merge_core.c/.h`：共享固定工作区合并核心仍供
  `adapters/` 的 HEIF/NEFX 路径复用，并支持 `FX_FREESTANDING`；Port 卡构建不再
  编译它。

### 已执行验证

- `tests.test_z63_pixel_shift`：通过；覆盖 v2 分页扫描、排序索引映射、选择清空、
  单步 runner、完成序号、能力缺口、取消、复位和卡桩 `0x301` 约束；
  4/8/16/32 张、14/16-bit、多 span、文件 sink 回滚和菜单动作由插件宿主测试覆盖。
- `tests.test_z63_c24_preimages`（含原版镜像）：通过；30 个窗口、16 个分支/指令站点、结构断言与 flags=3 边界。
- `tests/verify_c24_preimages.py --original .../<stock-image.bin>`：`passed=true`，镜像 SHA-256 匹配。
- `tests.test_z63_fenestra_gate`、`tests.test_z63_services`、`tests.test_z63_item51`、`tests.test_startup_journal`：通过。
- 宿主 C2.01 Port 构建：成功（`port_bytes=128096`、`routes=56`）。

### 未验证 / 未完成

- 按主管决定跳过 QEMU，未做真机菜单显示、真实卡目录/写入、NEF 解码、真实像素位移组与成片回放验证。
- 原厂没有 NEFX writer/扩展名；`FNX1` 不等同于 Nikon `.NEFX`，NX Studio/Nikon 兼容性未验证。
- 真实拍摄后自动收集该组文件的策略仍需 NEF 标签/解码证据；当前扫描按 `A:\DCIM` 下两层目录收集最多 32 个 `.NEF` 并让用户手工勾选，顺序按路径字典序。
- `0x040E0009` 完成事件只读核实并固定，未安装自动合成 hook。
