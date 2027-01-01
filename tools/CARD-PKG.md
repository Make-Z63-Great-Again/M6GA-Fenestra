# Fenestra 卡包编译与写卡

`make-card-pkg.ps1` 在一条命令内编译 `card-core`、`card-port`、其余旧 WLM（6 个本地化模块）和 `debug_bridge`（共 7 个 WLM），再组装卡包。它不运行 host 测试、`check_zh_ui` 或 QEMU，也不触碰 Flash/NVM。

## 可选的单机型启动包

默认仍用通用 `BOOT.BIN` 加独立 Port。根目录很大、Core 打开 Port 耗时高时，可将已经编译的 Port 与支持 FPB1 的 Core 组合，输出到新目录。

```powershell
python -B host/pack_boot_port.py --core <card-core-dir> --port <port-bin> --output <new-dir>/FENESTRA/BOOT.BIN
```

组合包沿用 FNB3 校验与 FPI1 重定位。Loader 顺序读取一次文件，Core 在自身 BSS 后的独立页面校验 Port 的固件身份、ABI 和 CRC，重定位后再清空 Port BSS、解析导入和设置页权限。内嵌 Port 校验失败时停止加载。原有 `BOOTPKG.BIN`、插件与配置独立保留。

**组合模式忽略外置 Port。** 更新 Port 后需用新二进制重新组合，无需重新编译 Core。切回独立模式时恢复原来的通用 `BOOT.BIN` 和匹配的外置 Port。此选项不会自动启用。

### Z63 启动时预读 BOOTPKG.BIN

V2 静态包先读取并校验头、目录和文件长度。选中至少一个启动模块且剩余正文不超过 2 MiB 时，Port 按实际长度一次请求全部 WLM 和内嵌字体。短读按原路径补齐。正文超限、未选中启动模块或临时缓冲分配失败时沿用分段读取。读取或关闭失败时终止加载。模块仍按开关选择并逐项校验，字体仍需通过摘要校验。按需加载和更新不使用预读缓存。

`LOADTIME.TXT` 中的 `preload_bytes` 表示预读正文大小，`preload_seek_ms`、`preload_read_ms` 和 `preload_close_ms` 分别记录定位、读取和关闭耗时。`wlm_reads` 和 `wlm_seeks` 在预读时包含内嵌字体，不含头和目录，也不代表物理扇区传输次数。`read_ms` 还包含模块校验耗时。

检查 `LOADTIME.TXT` 中的 `port_crc32` 和 `core_port_read_calls=0`。组合后 `core_image_bytes` 包含 Port。比较开机到加载完成应使用 `loader_start_uptime_ms + load_finish_after_loader_ms`，避免遗漏增大启动包的读取成本。小根目录可能变慢。

## 生成卡包

在仓库根目录执行（`<worktree>` 是要出包的源码树）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\make-card-pkg.ps1 `
  -Worktree <worktree>
```

可选参数：

```powershell
-Out <package-dir>        # 默认 <Worktree>\out\card-pkg
-Luts <cubes-dir>         # 复制到 FENESTRA\LUTS\
-j 16                     # 并行编译数，默认 CPU 核数
```

脚本与 `w1-verify.ps1` 使用同一组环境变量，不内置任何本机路径：

| 变量 | 含义 |
|---|---|
| `FENESTRA_LLVM_BIN` | 必填。clang、ld.lld、llvm-nm、llvm-objcopy 所在目录，脚本把它和 Python 目录放到 `PATH` 最前，并据此设置 `FENESTRA_CLANG` / `FENESTRA_LLD` |
| `FENESTRA_Z63_ORIGINAL` | 必填。本地保存的原厂固件镜像；脚本同时写入 `Z63_STOCK_EG_201` / `Z63_STOCK_EG`。固件不进仓库，由主管提供 |
| `ZFLASHCORE_HOST` | 可选。ZFlashCore 的 `mksappatch.py`，供 `card-port` 生成补丁 |
| `FENESTRA_W1_HIF` | 可选。中文界面字体 `ZH_CN.HIF`，不进仓库 |

字体查找顺序：`FENESTRA_W1_HIF` → `<Worktree>\out\c201-integrated-20261219\FENESTRA\FONTS\ZH_CN.HIF` → `<Worktree>\fonts\ZH_CN.HIF` → `<Worktree>\out\fonts\ZH_CN.HIF`。

生成的卡包结构：

```text
<Out>\
  FENESTRA\
    BOOT.BIN
    PORTS\P_236BBD.BIN
    15 个 *.wlm 和对应 *.manifest.json
    FONTS\ZH_CN.HIF
    LUTS\...              # 仅传入 -Luts 时
  FEATURES.txt             # 30 个条目，状态为 default-on / default-off / hidden
  SHA256SUMS.txt           # 相对路径、SHA-256，标准 sha256sum 格式
```

`FEATURES.txt` 直接从 `<Worktree>\core\extension_gate\z63_feature_catalog.c` 解析；带 `Z63_EXT_FLAG_HIDDEN` 记为 `hidden`（隐藏），否则带 `Z63_EXT_FLAG_DEFAULT_OFF` 记为 `default-off`（默认关），其余按 extension gate 注册逻辑记为 `default-on`（默认开）。

## exFAT 启动目录布局

保持卡根目录精简。大量与相机无关的散文件宜放在单独的子目录，保留原厂目录和 `FENESTRA` 的路径。新卡可以先放入 `FENESTRA`。已使用的卡不要为调整顺序删除、重建目录或清空 `NVM`。资源管理器中的显示顺序不能说明实际目录项顺序。

C2.01 的 `LOADTIME.TXT` 中，`install_uptime_ms` 是进入 Port 安装时的系统运行时间。`parent_scans` 和 `parent_hits` 只统计 Port 启动时参与复用的 exFAT 父目录查找。`replay_opens` 记录参与该优化的影子文件只读打开次数，包含不存在的槽位。每组仍分别检查两个槽位。这些计数不能用作物理读卡次数。

首次打开配置时，`gate_parent_ms` 记录原厂查找 FENESTRA 父目录的时间，`gate_other_open_ms` 记录打开调用中的其余时间，二者已包含在 `gate_open_ms` 内。仅在这次查找的文件系统锁内，512 字节扇区的 exFAT 卷可按簇预读。前三次读取分别最多为 1、3、32 个扇区，之后最多 256 个扇区，始终不越过当前簇。128 KiB 缓冲区分配失败时退回 16 KiB，再失败则逐扇区读。读错误交给原厂处理。查找返回即丢弃缓存。

`root_window_sectors` 是本次分配的窗口容量，单位为扇区。即便记录了容量，小目录也可能只用原厂缓存。`root_io_ms` 统计原厂扇区读取调用和 DMA 缓存同步时间，`root_other_ms` 为父目录查找的剩余时间，包含目录解析、数据复制和未经过该读取路径的工作。两项均已计入 `gate_parent_ms`。

`root_reads` 统计该查找向原厂扇区读取函数提交的请求数，`root_sectors` 是请求扇区总数（含预读），`root_hits` 是由预读缓冲区满足的后续请求数。其中 `root_views` 记录原厂父目录循环直接读取预读缓冲区的次数，每次省去 512 字节复制。含有效文件主条目或目录结束标记的扇区仍交给原厂缓存处理。这些计数均不包括 Core 加载 Port、叶子文件或插件数据读取。

## 冷启动分段计时

`LOADTIME.TXT` 中的 `loader_start_uptime_ms` 取自创建插件任务之前。将它分别加上 `load_finish_after_loader_ms`、`font_ready_after_loader_ms`，可估算装载结束和字体就绪的系统时刻。`report_after_load_ms` 含装载结束至报告取时之间的其他工作和延迟。不能将 `report_after_loader_ms` 当成插件就绪耗时。

诊断版冷启时先看 `boot_drive`、`loader`、`loader_crc32` 和 `port_crc32`。同一版本号可对应多个构建。Loader 标识为两页代码窗口的十进制 CRC32，离线对照时将构建产物 `bootstrap.bin` 尾部补零至 8192 字节。窗口无法安全读取时标记 `unavailable`。Port 标识取自已验证的文件头。两者仅供分组，不能用于认证。

`core_entry_uptime_ms` 包含原厂启动和 EG Loader 交接前的全部时间，无法单独给出 EG 耗时。加上 `core_to_install_ms` 应接近 `install_uptime_ms`，毫秒取整可能产生偏差。下列字段均在 `core_to_install_ms` 内，不能重复累加。

- `core_port_file_ms` 从 Core 入口计至 Port 文件关闭并交给校验。它包含首次打开前的准备、打开、读取、关闭和其余时间。`core_port_read_max_ms` 是单次读取的最大值，`core_port_read_calls` 统计 Core 请求（含 EOF），底层可能拆分。
- `core_port_validate_ms`、`memory`、`relocate`、`imports`、`protect`、`runtime` 各项分别记录校验、内存分配与复制、重定位、导入解析、内存保护及运行时初始化。

诊断版 `BOOT.BIN` 和 Port 必须成对更新、成对回退。直接将诊断 Port 配给缺少计时导出的旧 Core 会在导入解析时失败。使用旧 Core 重新构建的 Port 会记录 `core_port_timing=unavailable`。热恢复记录 `core_port_timing=warm`，不沿用冷启数据。报告仍在原有延迟写入时机生成，启动未到达报告阶段时无法取得这组数据。

## 增量编译

缓存位于 `<Worktree>\build\card-pkg`。脚本用源码、构建脚本和工具链的内容/版本指纹判断 `core`、`port`、15 个 WLM 是否需要重建；命中时直接复用，未命中只重建对应组件，不删除整个 `build` 目录。首次全量编译目标 5 分钟内，无改动或小改动目标 1 分钟内。

`card-core` 和 `card-port` 的 C/汇编对象编译使用 `-j`（默认 `[Environment]::ProcessorCount`，经 `FENESTRA_JOBS` 传入）；其余旧 WLM 由 `build_wlm.py` 顺序构建，`-j` 对它不生效。

## 写入卡

写卡只由主管执行。worker/agent 只出包并报包路径，不要调用 `write-card.ps1`。

`write-card.ps1` 只接受包内的 `FENESTRA` 目录，目标限定为驱动器根的 `FENESTRA`：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\write-card.ps1 `
  -Pkg <package-dir>\FENESTRA -Drive <卡盘符>:
```

先加 `-WhatIf` 只查看将替换多少文件，不写入：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\write-card.ps1 `
  -Pkg <package-dir>\FENESTRA -Drive <卡盘符>: -WhatIf
```

写入规则：

- 仅覆盖 `-Pkg` 中存在的对应文件；不删除卡上 `FENESTRA\` 里多出的文件，也不触碰 `FENESTRA\` 以外的任何文件。
- 写入前把每个会被覆盖的现有文件备份到 `<repo>\out\backup-<时间>\FENESTRA\...`，并校验备份哈希。
- 写入后调用 Win32 `FlushFileBuffers` 刷新整个卷，再逐文件比对源文件与卡上文件的 SHA-256；任何不一致都报错。
- 不格式化、不写 Flash、不写 NVM。卷刷新通常需要管理员权限，失败会直接报错而不是静默跳过。
