# AGENTS.md — fenestra-z6iii

本文件对本仓库所有目录生效。中文为主；提交说明用英文（方便提上游）。

## 仓库用途

Nikon Z6III（固件 C2.01）的 Fenestra 移植源码：通用 Core/SDK、C2.01 Port、`.wlm` EL0 模块、宿主工具与测试。只有 `src/platform/z63_c201/` 是现行开发与验收入口；若见到 `z63_c202` 目录，那只是历史结构对照，不要在里面改东西。

## 目录结构

| 目录 | 内容 |
|---|---|
| `src/platform/z63_c201/` | C2.01 Port、菜单、RAW/N-RAW、原生视频菜单、3D LUT、调试桥、照片工具 |
| `include/`、`core/`、`adapters/`、`src/` | SDK、扩展门禁、绑定、卡调试 FS、平台适配 |
| `wlm-src/`、`modules/` | EL0 模块源码与构建脚本 |
| `host/`、`tools/` | 构建入口、出包、验收、读卡 devtools、静态检查 |
| `tests/` | 宿主回归、编译夹具、前像检查 |
| `docs/`、`skills/` | 架构、模块开发、调试桥、Agent 工作流 |

## 本机工具

本机路径不写进仓库。工具位置全部来自环境变量，缺哪个脚本会直接报错并停下：

| 变量 | 含义 |
|---|---|
| `FENESTRA_LLVM_BIN` | 交叉编译器 bin 目录（`clang`、`ld.lld`、`llvm-nm`、`llvm-objcopy`） |
| `FENESTRA_Z63_ORIGINAL` | 本地保存的原厂固件镜像，仅供 `card-port` 校验前像；不要提交、不要外传 |
| `FENESTRA_QEMU_FIXTURES` | QEMU 夹具根目录（`scripts\fenestra_flow.py` 与 `fixtures\fenestra-c201\`），二进制不入库 |
| `FENESTRA_QEMU` | `qemu-system-aarch64.exe` 路径 |
| `FENESTRA_QEMU_LOCK` | QEMU 互斥锁文件，默认 `%TEMP%\fenestra-qemu.lock` |
| `ZFLASHCORE_HOST` | ZFlashCore 的 `mksappatch.py` |
| `FENESTRA_W1_HIF` | 中文界面字体 `ZH_CN.HIF`，不入库 |

本机这些变量的实际取值写在 `AGENTS.host.md`（已 gitignore，不会进公开仓）。没有这个文件就向主管要。

## 常用命令

在仓库根目录、PowerShell 下执行：

```powershell
# 出包：card-core + card-port + 15 个 WLM → <package-dir>\FENESTRA
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\make-card-pkg.ps1 -Worktree . -Out <package-dir>

# 统一验收：6 步（含一次 QEMU 冷启）；没有 QEMU 时加 -SkipQemu
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\w1-verify.ps1 -Worktree .

# 中文界面文案与字形检查（独立运行，不在出包流程里）
python -B tools\menu-lint.py --package <package-dir>\FENESTRA --source . --hif <ZH_CN.HIF>

# 公开闸门：每次提交前必须 0 违规
python -B tools\check_public_export.py
```

`tools\qemu-coldboot.ps1`（QEMU 冷启夹具）正在由另一条工作线编写，落在个人仓 `Z63-Ultra\tools\`，定稿后同步到本仓 `tools\`。在此之前用 `w1-verify.ps1` 的 QEMU 步骤。

## 硬约束

1. **绝不写相机 Flash/NOR/NAND/NVM，不刷固件。** 任何会向机身内部存储写入的代码、命令、实验都不做，包括"只试一次"。
2. **不写卡。** 实体卡（`E` 盘）只由主管写。worker 只出包并报包路径；`tools\write-card.ps1` 不要调用。
3. **新功能默认关。** 新开关在 `core/extension_gate/z63_feature_catalog.c` 里必须带 `Z63_EXT_FLAG_DEFAULT_OFF`（未就绪的用 `HIDDEN`），不得默认开启。
4. **开机早期禁止卡 I/O。** `APP_READY` 之前不得有卡读写；这条是死规定，没有例外。
5. **改开机流程必须 QEMU 冷启通过才能出包。** 没有冷启结果就出包，等于没验证。
6. **不自行 push。** 本地提交可以，推送由主管统筹；公开仓推出去收不回。
7. **提交前过 `tools/check_public_export.py`。** 本机路径、固件文件名/哈希、`out/` 报告、日志、二进制一律不进仓库。
8. **开发前先读 `docs/`；Port 只保留薄能力层，业务下沉 `.wlm`。** 改动功能、服务或开机链路前，必须先读已有文档：[docs/PLUGIN-PORT-COLLABORATION.md](docs/PLUGIN-PORT-COLLABORATION.md)（与 `M6GA-Plugins` 双向协同手册）、[docs/porting.md](docs/porting.md)（含三层边界、薄能力层与启动性能红线、准入 Checklist）、[docs/architecture.md](docs/architecture.md)、[docs/design-decisions.md](docs/design-decisions.md)、[docs/module-services.md](docs/module-services.md)（不要另起重复规范文档）。Port 仅承载特权/贴固件原子原语、受控卡 I/O、`BOOTPKG.BIN` 缓存读取、核心基础服务及关机回滚；策略编排、UI 业务逻辑、预设与长列表必须放进 EL0 `.wlm` 插件（如 `M6GA-Plugins`）。

## 提交规范

- 提交小而独立，一个提交只做一件事。
- 通用 Core/SDK 改动与 Z63 专有改动分开提交，方便把通用部分提上游。
- 汇报写明：commit、包路径、验证结果（哪一步跑了、哪一步没跑）。没验证的不要写成已验证。

## 已知边界

- 中文文案：`menu-lint.py` 目前在主线上有未清的缺字形项（`烧`、`項` 等），这是全线已知状态；改文案时不要新增缺字形，也不要把 lint 结果写成已通过。
- `debug_bridge` 在当前 catalog 里是 `default-on`，与"新功能默认关"不一致，是历史遗留，改动前先问主管。


## 固件解析参考

开发或修复任何相机功能前，先查组织私有仓 `Make-Z63-Great-Again/Z-Firmware-Analysis` 的 `docs/`，其中收录 ZR、Z6III 等 EXPEED 7 固件解析成果。公开仓只引用文档名，不复制解析产物、密钥、固件镜像或文档原文。

入口文档按用途使用：

- `README`：解析仓总览、范围和证据边界。
- `FEATURE_MAP`、`FUNCTION_CATALOG`：功能与函数索引。
- `DIFF_Z63_ZR`：Z63 与 ZR 的差异。
- `PORTING_ZR_TO_Z63`、`PORTING_PLAN`、`PORTING_GAPS`：移植路径、计划和缺口。
- `MENU_ENABLE`、`MENU_PORTING`：菜单启用与移植参考。

按主题查阅：

- 色彩：`LOG3G10_CURVE`、`COLOR_LUT_PORT`、`LUT_CONSUMERS`、`DSP_PIPELINE`。
- 视频格式/R3D：`R3D_PAYLOAD`、`FORMAT_WRITER`、`FORMAT_RECORD_FILL`、`MOVIE_CONTAINERS`、`CODEC_MATRIX`。
- 照片：`EG_PHOTO_PIPELINE`、`HEVC_STILL_*`、`STILL_CODEC_TASKS`。
- 陀螺仪：`VR_*`、`EG_VR_VIDEO_METADATA`。
- 系统：`EG_SYSTEM_RUNTIME`、`STORAGE_PLAYBACK`。

使用文档中已核实的地址前，仍需对目标固件版本重新核对。解析产物、密钥、固件镜像和文档原文不得复制进公开仓，公开仓只引用文档名。

## Collaboration rules

- Use a branch named `<topic>-<yyyymmdd>` from the current `main` or the explicitly documented dependency branch. Keep one theme per pull request.
- PR descriptions must include background, changed files and behavior, validation (QEMU and/or real camera), and known limitations.
- Run `tools/check_public_export.py` or this repository's documented public sanitization check before pushing, and require zero findings. Never include `out/`, logs, local absolute paths, private keys, or factory images.
- Never push `main`, force-push another developer's branch, or merge a pull request. Maintainers decide review and merge.
- Commit messages use `<type>(<scope>): <imperative summary>`, for example `fix(port): bound APP_READY retry`.
- Safety rules are mandatory: never write camera Flash, NOR, NAND, or NVM. No card I/O before APP_READY. New features default off. QEMU and host evidence must be labeled separately from real-camera acceptance.
- Repository roles are separate. `fenestra-z6iii` contains source, Port, Core, and WLM modules. `fenestra-devtools` contains the host debug bridge and deployment tooling. `qemu-z63` contains the offline emulator and fixtures. `Z63-Ultra` contains the public project portal and status documents.
- Machine-specific paths and credentials belong in the gitignored `AGENTS.host.md`, never in tracked files.
