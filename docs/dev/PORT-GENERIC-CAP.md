# Port 通用能力层（hooks.json，`m6ga.hooks/v1`）

> 2026-12-23：下列功能已从本仓拿掉，本文提到它们的地方只作历史记录：3:2（Open Gate）录制、ProRes 422/LT/Proxy 档位、H.265 码率档、变形还原、黑电平修正、RAW 预拍、N-Log 高 ISO 降噪、S-Log3/Log3G10 监看还原表、自定义 Log 图标。见 [z63-removed-features.md](../z63-removed-features.md)。

状态：可运行原型。基线 `integ/split-20261221` 的 `e1adc051`。两个现有插件（`blacklevel`、
`h265_quality`）的挂钩站点已从 Port 的硬编码表搬进各自的 `hooks.json`，Port 构建出的路由表
与基线逐索引一致（252/252）。本文只描述公开接口、盘点结论与安全边界；固件地址只在插件仓的
`hooks.json` 里，解析产物、镜像、密钥一律不进本仓。

## 0. 一页结论

**做法**：Port 不再认识任何功能。站点地址、原值、目标、站点种类和原厂函数地址由插件随包携带
（`plugins/<id>/hooks.json`），Port 构建脚本只做三件事：对原厂镜像逐条校验、把通过校验的行编进
路由表、把 owner 编号写进路由行。Port 运行时安装器一行没改逻辑，只多写一个 owner 位图到诊断槽。

**为什么这样最小**：原来的 `H265_SITES`、`BL_TARGETS`、`BL_FLAGS`、`H265_FLAGS` 四张表与
`h265_routes()`、`blacklevel_routes()` 两个函数，和清单行是同一个东西的两种写法
`(site, before, link, target)`。把表搬到插件、让构建脚本读表，比新造一套运行时挂钩机制少得多，
而且安装器、veneer 岛、关机还原、预像校验全部原样复用。

**代价**：Port 体积 -8 B（文件）、-32 B（rw 内存）、重定位 -2；路由数 252 不变。
每迁一个功能大约删掉 Port 里一张表和一个 `*_routes()` 函数（几十行 Python），`--defsym`
地址常量跟着走。

**边界**：清单只搬“站点在哪、原值是什么、调谁”。站点上的 gate 代码（依赖调用点寄存器布局的
那十几条指令，或与原厂签名一致的 C 包装）仍然编在 Port 里。见 §6。

## 1. 盘点：现有插件实际用到的底层动作

依据：`M6GA-Plugins` 各 `dev-*` 分支的 `plugin.json`（`requires` 字段）、
`out/split-equiv-video/REPORT.md`、`out/split-equiv-system/REPORT.md`、
`out/split-equiv-photo/CHECKLIST.md`（照片类 8 个插件逐个核对，报告未落），
以及 `src/platform/z63_c201/sdk_services/` 的 27 个服务实现。

### 1.1 插件与服务依赖

| 插件 | `requires`（节选） | Port 侧站点/服务 |
|---|---|---|
| `blacklevel` | `camera.sensor.black_level` | 11 个站点（1 尾调 + 10 调用），`blacklevel_bridge.c` |
| `h265_quality` | `camera.video.quality` | 2 个站点（1 尾调 + 1 调用），`h265_routes.S` |
| `desqueeze` | `z63.menu`、`z63.gate` | `desqueeze_routes.S` |
| `opengate` | `z63.opengate`、`z63.menu`、`z63.gate` | `opengate_routes.S` + `opengate_af.c` |
| `prores_ctrl` | `z63.prores`、`z63.menu`、`z63.gate` | `prores_row_routes`、`prores_writer_routes.S` |
| `nraw_tier` | `z63.nraw.tier`、`camera.video.codec_nraw`、`camera.sensor.window` | `nraw_routes` |
| `r3d_ne` | `camera.video.r3d_ne`、`card.files` | `r3d_ne` 路由 + `z63_r3d_ne.c` |
| `video_color_lut` | `z63.log_curve`、`z63.view_assist`、`z63.tone`、`z63.file` | `log_display_gate`、`view_assist_routes`、cave 写入 |
| `af_overlay` | `item51.af_overlay`、`camera.af.subject_overlay` | `AF_OVERLAY_TARGETS`（2 站点，走服务 hook 表）+ `z63_af_overlay.c` |
| `nlog_nr` | `z63.tone`、`z63.log_curve`、`z63.nlog_nr` | `nlog_nr_routes` |
| `dehaze` | `z63.dehaze`、`z63.gate` | `z63_dehaze.c`（cave + 预像） |
| `photo_tools` | `z63.photo.tools` | `photo_routeb_routes`、`photo_enhance_routes` |
| `pixel_shift` | `camera.photo.pixel_shift` | `z63_pixel_shift.c` |
| `raw_precapture` | `z63.raw.precapture` | `raw_precapture_routes` |
| `photo_enhance` | `camera.photo.color`、`camera.photo.enhance` | `z63_photo_enhance.c` |
| `gyro_sidecar` | `camera.motion.gyro`、`card.files` | `movie_trace_routes`、`z63_file.c` |
| `cfgmenu` | `z63.gate`、`z63.menu` | `z63_gate.c`、`z63_menu.c` |
| `fn3` | `camera.controls.fn3` | `fn3_report` 路由、`z63_fn3.c` |
| `wav_shutter` | `camera.photo.wav_shutter` | WAV 路由、`z63_wav_shutter.c` |
| `false_color`、`raw_quality`、`photo_presets` | 旧 `wlm-src/` 只读绑定 | 无站点 |

### 1.2 归并成通用原语

把 20 个插件用到的动作按“Port 需要提供什么”归并，只有下面 9 类。括号内是现在已经有的载体，
没有的新造。

| # | 原语 | 现有载体 | 哪些插件在用 |
|---|---|---|---|
| P1 | **改写一条指令并登记还原**（站点挂钩） | 路由表 + veneer 岛 + `k_undo` | blacklevel、h265_quality、desqueeze、opengate、prores、nraw、r3d、log、af、fn3、wav、raw_precap… |
| P2 | **按地址读内存**（带只读地址常量） | `--defsym` 绝对跳板、`volatile` 读 | blacklevel（ctx/step/skip）、opengate、nlog_nr |
| P3 | **调用原厂函数** | `--defsym` 绝对跳板（`fx_z63_*_stock_*`） | 几乎全部 |
| P4 | **改写数据 cave**（RX 区曲线、矩阵、slot） | `z63_log_curve.c`、`z63_view_assist.c`、`z63_dehaze.c` | video_color_lut、dehaze、log |
| P5 | **读写相机属性**（DSID setting key） | `z63_tone.c`（白名单 key） | nlog_nr、video_color_lut、opengate |
| P6 | **注册菜单行 / 扩展功能行** | `z63.menu` v1（按 id）/ v2（自声明，`docs/dev/MENU-V2-SELF-DECLARE.md`）/ v3（原生菜单抽象原语，`docs/dev/MENU-V3-NATIVE-PRIMITIVES.md`） | 全部有 UI 的插件 |
| P7 | **订阅事件**（录制起止、拍照、模式切换、关机、就绪） | `z63.callbacks`、`camera.video.record_session` | gyro_sidecar、thermal、raw_precap、blacklevel |
| P8 | **分配内存与后台任务** | `module_worker.c`（`budget_ms≤100`、`period_ms 10..1000`） | 全部 EL0 插件 |
| P9 | **限速的卡文件读写** | `z63.file`、`card.files`、`camera.card.*` | gyro_sidecar、video_color_lut、r3d_ne |

对照任务书列的 9 个例子：按地址读写内存 = P2（读）；写没有暴露给 EL0，全部经 P1/P4 由 Port 在
EL1 执行。挂钩函数入口/指针槽/立即数 = P1（入口与尾调 B）；指针槽和立即数改写目前没有插件用，
是 §6 列出的“仍需改 Port”项。

**原型覆盖范围**：本次只把 P1、P3 做成清单（`hooks.json` 的 `routes` 与 `stock`）。P2–P9 已经是
按名字 open 的服务，插件不改 Port 就能用，不需要新接口。

### 1.3 固件依据

站点地址与原值来自各功能拆分前的 Port 路由表，本轮没有重新解包，也没有新增任何地址。
开工前按任务书查了私有解析仓的 `docs/`：`BLACKLEVEL_TABLES.md`（黑电平参数块来源追踪）、
`HEVC_FUNCTIONS.md`、`FUNCTION_CATALOG.md`、`MENU_PORTING.md`、`DIFF_Z63_ZR`、`PORTING_ZR_TO_Z63`。
交叉核对的结果只有一处直接吻合——h265 清单里 `fx_z63_h265_stock_copy` 的目标
`0x4163b5c0` 出现在 `BLACKLEVEL_TABLES.md` 的地址表里；blacklevel 的 11 个站点与 h265 的
rate 站点在那些文档中没有记录，它们的依据仍然只是“拆分前 Port 已在用的同一批数字 +
构建期/启动期两次原值校验”。不把这一点写成“已由解析文档确认”。
清单里的 `before` 字段就是构建期与启动期两次校验用的原厂指令字。

## 2. 接口

### 2.1 文件位置与打包

```
plugins/<id>/
  plugin.json     # 已有，id 必须等于 hooks.json 的 owner
  hooks.json      # 新增，可选；没有它的插件行为与以前完全一样
```

`tools/make-card-pkg.ps1 -PluginDir` 发现 `hooks.json` 时校验 `owner == plugin.json.id`，
收集后经环境变量 `FENESTRA_Z63_HOOK_MANIFESTS`（`;` 分隔）交给 `host/build_z63_card_port.py`。
清单文件本身不进卡，它的 SHA256 进 Port 构建缓存指纹。

### 2.2 格式 `m6ga.hooks/v1`

```json
{
  "schema": "m6ga.hooks/v1",
  "owner": "h265_quality",
  "after": "photo_log",
  "routes": [
    {"site": "0x402fbfcc", "before": "0x144cfd7d", "target": "0x4163b5c0",
     "kind": "tail",  "handler": "fx_z63_h265_selector_gate"},
    {"site": "0x402ff284", "before": "0x940001f1", "target": "0x402ffa48",
     "kind": "call",  "handler": "fx_z63_h265_rate_gate"}
  ],
  "stock": {
    "fx_z63_h265_stock_copy": "0x4163b5c0",
    "fx_z63_h265_stock_rate": "0x402ffa48"
  }
}
```

| 字段 | 含义 | 校验 |
|---|---|---|
| `schema` | 固定 `m6ga.hooks/v1` | 不等即拒绝 |
| `owner` | 插件 id | 必须等于 `plugin.json.id` |
| `after` | Port 路由段名（`photo_log` / `item51_runtime`）或 `null` | 决定插入位置，保持路由索引与基线一致 |
| `routes[].site` | 站点地址 | 字对齐、在镜像内 |
| `routes[].before` | 原厂指令字 | 与镜像实测值相等 |
| `routes[].target` | 原厂分支目标 | 与 `before` 解码出的目标相等 |
| `routes[].kind` | `call`（站点是 BL）或 `tail`（站点是尾调 B） | 与 `before` 的指令类型一致 |
| `routes[].handler` | Port 内已链接的 gate 符号 | 链接期解析，解析不到即构建失败 |
| `stock` | 原厂函数符号 → 地址 | 同一符号两个地址即拒绝 |

地址接受 `0x` 字符串或整数。`routes` 与 `stock` 至少一个非空。

**`handler` 永远是 Port 里的符号**：清单不携带代码，.wlm 也不能注册 gate。插件改的是“站点
归谁、调哪个 gate”，不是“gate 做什么”。

### 2.3 `kind` 的寄存器语义

安装后站点变成指向 veneer 的 BL/B，veneer 是 `stp x16,x17,[sp,#-16]!; ldr x16,[pc,#12];
br x16`，gate 入口先 `ldp x16,x17,[sp],#16` 再 `b handler`。

- `call`：站点 BL 把返回地址写进 `x30`，handler `ret` 回到站点下一条。
- `tail`：站点 B 不动 `x30`，handler `ret` 回到站点的调用者。

两种情况 veneer 都把 `x16/x17` 原样恢复，handler 看到的是站点处的寄存器现场。

### 2.4 gate 的两种写法（都在 Port 里）

| 写法 | 含义 | 例子 | 能否进清单 |
|---|---|---|---|
| **签名一致包装** | C 函数，参数与原厂函数相同，先调原厂再决定是否附加动作，`ret` | `blacklevel_bridge.c` 全部 10 个 | 能：`call`/`tail` 都可，因为 `x30` 语义与原厂函数一致 |
| **站点专用 gate** | 十几条汇编，读取站点处调用者帧里的值（如 `[x29,#0x38]`）或搬运某个寄存器 | `h265_routes.S` 两个 | 能：但 gate 与站点一一绑定，换站点必须重写 gate |

原型对两种写法一视同仁：清单只负责把站点接到 gate。站点专用 gate 的寄存器假设写在它自己的
汇编注释里，不进清单。

## 3. 冻结规则

1. **`HOOK_ABI_VERSION = 1`，`MANIFEST_VERSION = "m6ga.hooks/v1"`。** 两者写在
   `host/z63_hook_manifest.py` 顶部，是唯一真源。
2. **`KINDS` 只追加。** 现在是 `("call", "tail")`。新增种类只能追加到元组末尾，已有的名字、
   顺序、语义不改。旧 Port 读到不认识的 `kind` 拒绝整份清单（不会静默降级）。
3. **字段只增不删不改义。** 新字段必须可选，且旧 Port 忽略它时行为不变。
4. **`schema` 升版才允许破坏性变化**（`m6ga.hooks/v2`）。v1 清单在 v2 Port 上必须继续可读。
5. **老插件不用改。** 没有 `hooks.json` 的插件不进 `FENESTRA_Z63_HOOK_MANIFESTS`；Port 构建
   不读任何插件清单时与基线行为一致（只是那 13 个站点不再被安装）。
6. **路由行第 4 字段（`reserved`）现在是 owner 编号。** 以前恒 0；0 保留给 Port 自己的路由。
   这是“只增”：旧构建脚本产出的 0 仍然合法。
7. **`after` 决定插入位置。** 取值是 Port 路由段名（当前 `photo_log`、`item51_runtime`）。
   清单点名了一个构建脚本不认识的段名（或 `null`）时构建失败，不会悄悄丢掉路由——已用负例
   验证：`after="no_such_section"` → `hooks.json after= must name a Port route section`。

## 4. 四条底线由 Port 强制

插件能给的只有 `hooks.json`，所以底线全部落在“清单进入 Port 之后”的路径上，EL0 代码绕不到。

| 底线 | 强制点 | 位置 |
|---|---|---|
| 不写 Flash/NOR/NAND/NVM | 路由页若在 SPI NOR XIP，先迁到私有 DDR 副本再改，NOR 原页不动 | `src/card_port_install.c:202`（`fx_card_boot_ensure_ddr_copy`）；NVM 守卫 `host/inspect_nvm_guard.py`（构建期扫描） |
| 改写前校验固件版本与原值 | 构建期对原厂镜像逐条比对 `before`；启动期写前再读一次实地址，不等即 `FX_INTEGRITY` 整体不装 | `host/z63_hook_manifest.py`（`validate_row`）、`src/card_port_install.c:225`、`fx_card_port_preimage_check` |
| 所有改动登记并在关机/停止/异常时还原 | 每个路由页记进 `k_undo`；`fx_card_port_uninstall` 按 `route_installed` 逐条写回原值 | `src/card_port_install.c:383-392`、`:411-453` |
| 就绪前不做卡 I/O | 卡文件服务全部先查 `app_ready` | `src/platform/z63_c201/sdk.c:396`、`z63_file.c` |

“固件版本”由两层保证：`before` 必须等于镜像实测字（任何固件版本差异都会让至少一条
`before` 对不上），加上 Port 原有的整机预像校验。清单没有单独的版本号字段——加了也只是
重复这两层。

### 4.1 同一处冲突：拒绝后来者并记日志

`read_manifests` 按清单顺序处理，第一个认领站点的清单成为 owner；后来的清单若点名同一
`site`，抛 `HookConflict("hook site 0x… is already owned by <先到者>; <后来者> is refused")`，
整个 Port 构建失败。`stock` 符号同样先到先得。

日志落三处：

- **构建日志**：`HookConflict` 的异常文本直接进 `make-card-pkg.ps1` 的失败输出。
- **构建产物**：`build.json` 新增 `hook_routes`（条数）与 `hook_owners`（`site → owner` 字典）。
- **相机诊断**：安装成功后 owner 位图写 `fx_card_port_diag(9, owners)`，bit n = owner id n
  有至少一条已安装路由。真机看 `DIAG.TXT` 槽 9。

`owner_names` 汇编进 `z63_port.S` 的 `fx_card_port_hook_owners`（16 字节对齐的 NUL 结尾名字）。
下标就是 owner 编号：0 = `"port"`（Port 自己的清单，不拥有路由），1 = 第一份插件清单，依此类推。
当前包里 `port / blacklevel / h265_quality`，诊断槽 9 的 bit1 = blacklevel、bit2 = h265_quality。

## 5. 性能路径

**结论：逐帧/逐行回调不能放进 EL0 插件；能跑的是 Port 侧的 thin gate，插件只发布策略。**

依据（本机宿主 `-O2`，x86 微基准，200 万次，`build/bench_h265.c`，两次运行）：

| 函数 | 耗时 | 说明 |
|---|---|---|
| `fx_z63_h265_select` | 6.9 ~ 9.1 ns/次 | 选档策略，读插件发布的表 |
| `fx_z63_h265_rate_rule_active` | 2.8 ~ 5.4 ns/次 | 读 selector key 再查表 |

这是 x86 上的数量级，不是相机 EL1 上的实测；真机上没有测过，结论只依赖“纳秒级 vs ≥10 ms 轮询”
这个三个数量级以上的差距，不依赖具体数字。

EL0 插件的硬下限由 `module_worker.c:262-263` 规定：`budget_ms ≤ 100`、`period_ms 10..1000`，
每个周期一次 `fx_z63_session_invoke`（EL1↔EL0 往返）。所以插件最短 10 ms 才被调度一次，
而 60 fps 一帧 16.7 ms、4K60 一行扫描时间在微秒级——轮询插件不可能跟上任何逐帧/逐行回调，
与耗时多少无关。thin gate 在 EL1 直接执行，纳秒级，与原厂函数同优先级、可重入。

**做法**：逐帧/逐行路径上的判断写成 Port 内的 thin gate（C 或十几条汇编），只读插件通过
服务发布到 Port 全局状态的策略（如 `fx_z63_h265_service` 表、blacklevel 的 `bridge.words`）。
插件负责“规则是什么”，Port 负责“在这一帧套用”。这已经是 h265 与 blacklevel 的现状，本文
没有改它。

blacklevel 的 thin hook 多了一次 `policy_active()`（两次原子读 + seqlock 重试）和一次
`send_action`；它是事件驱动（拍照/镜头通信时触发），不在逐帧路径上，未单独测时。

## 6. 仍然必须改 Port 的情况

尽量少。逐条：

| 情况 | 为什么要改 Port | 例子 |
|---|---|---|
| 新增一个**站点**且该站点没有现成 gate | gate 代码必须在 EL1、与原厂签名/寄存器布局匹配 | 新功能要挂一个新的原厂函数 |
| gate 需要**新的寄存器布局** | 现有 `call`/`tail` 两种 kind 不够表达 | 站点需要保留 `x8` 之外的另一个寄存器 |
| 需要**指针槽/立即数改写** | 现在的清单只覆盖指令站点（BL/B） | 替换一个函数指针表项、改一个常量 |
| 新的 **cave 写入**或新的 cave 布局 | 写入路径与回滚在 Port | 新的曲线表、新的矩阵 |
| 新的**服务绑定**或新服务操作 | 服务在 `sdk_services/`，是 Port 的一部分 | `z63.opengate` 加一个 `RECORD_HEIGHT` |
| 新的**原厂调用约定** | 跳板签名要对应 | 需要 `x8` 作为间接结果寄存器的原厂函数 |

**只改清单、不改 Port**：新增站点但复用已有 gate；换固件版本后改地址；两个插件互换站点
owner；把一个功能的站点从 Port 表搬到清单（迁移）。

## 7. 迁移顺序与 Port 缩小量

**原则：能搬就搬，不整体重写。** 每迁一个功能只做“删 Port 硬编码表 → 插件加 `hooks.json`
→ 跑 `tests/test_z63_hook_manifest.py` 与该功能 fixture → 出包比 `build.json` 的 `routes` 与
逐索引路由表”。route 数量和顺序不变才算迁完。

| 顺序 | 功能 | 站点数 | Port 里要删的 | 预计 Port 变化 |
|---|---|---|---|---|
| 已完成 | `blacklevel` | 11 | `BL_TARGETS`、`BL_FLAGS`、`blacklevel_routes()` | 含在下 |
| 已完成 | `h265_quality` | 2 | `H265_SITES`、`H265_FLAGS`、`h265_routes()` | 合计 -8 B 文件、-32 B rw、-2 重定位 |
| 下一步 | `wav_shutter` | 1 | `WAV_FLAGS`、`wav_shutter_routes()` | 约 -50 B |
| 下一步 | `af_overlay` | 2 | `AF_OVERLAY_TARGETS`、`AF_OVERLAY_FLAGS`、`af_overlay_routes()` | 约 -100 B |
| 之后再评估 | `desqueeze`、`opengate`、`prores`、`nraw`、`r3d_ne`、`log_display`、`nlog_nr`、`fn3`、`raw_precapture` | 各 1–20 | 对应 `*_TARGETS` / `*_FLAGS` / `*_routes()` | 每个约 -100 ~ -400 B |

“预计 Port 变化”一列是按 blacklevel+h265 的实测比例（13 站点 → 文件 -8 B、rw -32 B）外推的
数量级，不是实测；单个小功能可能只有几字节。

**Port 预计缩小量**：这张表里的站点 gate 代码（真正干活的部分）不会因为迁移而变小；
缩小的是 Python 端的地址表和 `--defsym` 列表，以及 Port 镜像里对应的少量 `.rodata`。
按 blacklevel + h265 的实测比例（13 个站点 → 40 B）线性外推，全部迁完约 **-0.5 ~ -1 KB**。
真正的 Port 瘦身（设计稿里的 ~75%）来自把业务逻辑搬进插件，那是拆分设计已经做完的事，
不是本层的目标。本层的目标是**以后新增功能的站点不再需要改 Port 的 Python**。

## 8. 验证记录（2026-12-22）

| 项 | 结果 | 证据 |
|---|---|---|
| Port 构建 | 通过，24 s | `out/port-generic-cap/port-build/build.json`：`routes=252`、`hook_routes=13` |
| 路由表等价 | 252/252 逐索引 `site/before/link/target` 与 r5 基线一致，仅 13 条 owner≠0 | 脚本比对 `z63_port.S` |
| 未知 `after` 拒绝 | 构建失败并报段名，不再静默丢路由 | 负例 `after="no_such_section"` |
| 出包 | 通过，27 s，`worker_count=2` | `out/port-generic-cap/card/FENESTRA/` |
| 宿主测试 | 19/19 OK | `test_z63_hook_manifest` 10 + `test_z63_blacklevel` + `test_z63_h265_quality` 5 + `test_card_payload` 4；`test_z63_services` 复跑在主机过载下 10/12 过、2 个 `clang` 120 s 编译超时（无断言失败），列为未复验项 |
| 插件仓测试 | blacklevel 36 checks / 32 host cases；h265 125 checks | 各自 `tests/run_tests.py` |
| `check_public_export.py` | Port 仓 0 违规；两个插件仓 0 违规 | |
| QEMU 冷启 / 点击生效 / 关机还原 | 通过 | 冷启 `phase=4`（18.04 s），3/3 插件进入；h265 五档与 nraw 五档菜单点击全部 settled、无重复高亮；关机 252/252 路由恢复、132/132 页恢复（ar3，验证包含 blacklevel、h265_quality 与 nraw_tier；工具缓冲适配见 `out/port-generic-cap/REPORT.md`） |

QEMU 通过不等于真机可用。真机要看的 `DIAG.TXT` 字段在 REPORT 里。
