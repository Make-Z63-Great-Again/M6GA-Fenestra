# Z6III C2.01 格卡保护（Safe Format）

更新时间 2026-12-20。本页有静态（原厂 EG 反汇编）、host 与 QEMU 冷启动证据；
真机格式化验收尚未执行。

## 结论

1. **C2.01 的格式化入口不在 PrFILE2 内部，而在 EG 的「按槽存储类」里。** 每个槽一张
   C++ 类接口表，格式化是其中一个槽位，最终都落到文件服务 IPC 的两个 opcode。
   *A*
2. **A 卡（SD）用 opcode `0x1e`，B 卡（XQD 位）用 opcode `0x18`。** 这与上游
   （C2.02/ZR/Z9）把 `0x18` 当逻辑格式、`0x1e` 当 MBR+分区格式的标注不同，但
   hook 的判据不是 opcode 含义，而是「哪张表、哪个槽」。*A*
3. **hook 点是 A 卡类里唯一的那条 `BL`，不是函数入口。** 入口 `0x403282f0` 的
   `w0` 才是槽号，到 `BL` 处槽号已不在参数寄存器里；可用的是 `x0` = 该槽的
   上下文对象，gate 用它反查槽表判定是否 slot 0。*A*
4. **目录操作包装在 C2.01 全部有 A 级前像**，且形态与上游一致：`unlink` 与 `rmdir`
   共用同一个删除内核，只差传入的属性掩码有没有 DIR 位（`0x10`）。

## 静态证据

镜像为 Nikon Z6III C2.01 stock EG（SHA-256 `<stock-image-sha256>`），`VA = 文件偏移 + 0x40160000`。
全部断言在 `host/z63_safe_format_preimages.py`，由 `tests/test_z63_safe_format.py`
对真实镜像执行。

| 项 | 地址 | 证据 |
|---|---|---|
| A:/SD 类接口表 | `0x42b6b860` | `+0x68 → "A:"`(0x42114629)，`+0x78 → "SD"`(0x44b5db2d)，`+0x90 → 0x403282f0` |
| B:/XQD 类接口表 | `0x42b6b7d0` | `+0x68 → "B:"`(0x42b6ba09)，`+0x78 → "XQD"`(0x42114738)，`+0x00 → 0x40328418` |
| A 卡格式化函数 | `0x403282f0` | 72 字节窗口 SHA-256 `ef2cd70d…f288` |
| **hook 点** | `0x40328388` | `BL 0x402e428c`，指令字 `0x97feeffc1`；`0x402e428c` 写 opcode `0x1e` 到包 `+0x10c` |
| B 卡格式化函数 | `0x40328418` | 72 字节窗口 SHA-256 `7f9a4a28…0fd71`，其 `BL 0x403284f4 → 0x402e3d28`（opcode `0x18`） |
| 槽上下文取值 | `0x40328998` | `x0 = [ [0xA0305DD28] + slot*0x90 + 8 ]` |
| 文件服务 IPC 客户端 | `0x402e34c0` | 拷 0x118 字节包到槽缓冲 `0xA02FB5DF0`(槽0)/`0xA02FB5CD8`(槽1)，调 `0x40c00298` 跨核提交 |
| unlink 包装 | `0x402e673c` | 已钉（`JOURNAL_CALLS.remove`）→ 内核 `0x40907fa4`：`mov w1,#0x10000000; b 0x40907c88` |
| rmdir 包装 | `0x402e692c` | → 内核 `0x40907c7c`：`mov w1,#0x10000010; b 0x40907c88` |
| mkdir 包装 | `0x402e68cc` | 已钉（`CARD_FS_CALLS`） |
| setattr 包装 | `0x402e687c` | → `0x40908c14(path, attr)`：写 `[obj+0x209a]` 属性半字，保留 DIR 位 |
| dir_open/next/close | `0x402e695c / 0x402e6a0c / 0x402e6a5c` | 已钉；返回 `0x80000010`=不存在、`0x80000030`=枚举结束（`catalog.c`、`debug_bridge.c` 同此解释） |

调用点唯一性（全镜像直接 `BL/B` 扫描）：`0x402e428c` 只有 `0x40328388` 一个调用者，
`0x402e3d28` 只有 `0x403284f4` 一个调用者。

### 对前一会话候选的更正

`0x402e4d60` 是分块读写数据面（按 `[x26+0xc]` 分片、调 `0x40c00c5c`、错误码
`0x420c1001`），`0x402e6e28` 是互斥锁 `0xA02FB6080` 包着的驱动就绪判定
（`0x409092d8` 后测 `[x8+2] & 0x32`）。两者都不是格式化，不作为 hook 点。

## 实现

- `src/platform/z63_c201/safe_format.c`：slot-0 判定 + route gate；核心算法直接复用
  上游 `src/card_safe_format.c`（`fx_safe_format_handle`），不另写一套。
- `src/platform/z63_c201/safe_format_routes.S`：route veneer（与 `MOVIE_TRACE_ROUTES`
  同形，LR = site+4，原厂 epilogue 自己恢复 x19/x20/x30/sp）与原 `BL` 的重放桩。
- `core/extension_gate/z63_feature_catalog.c`：新条目 `safe_format`，`id_code=32`，
  占 GATE.CFG `enabled_mask` 的 bit 31，**默认关闭**，SETUP 菜单「格卡保护」行。
  「一键开启全部」不碰它（与 `card_write` 同样是显式选择）。
- `src/platform/z63_c201/debug_bridge.c`：`DIAG.TXT` 增加 `safe_format=<on>:<hits>:<passes>:<intercepts>:<errors>:<last_status>`。

### fail-closed 判据

| 条件 | 行为 |
|---|---|
| 主开关关 / 功能关 / `x0` 不是 slot-0 对象 | 原样调用原厂 `BL`，不碰卡 |
| slot 0 且 `A:\FENESTRA` 不存在（`0x80000010`） | 普通卡：放行原厂格式化 |
| slot 0 且 `A:\FENESTRA` 存在 | 拦截：只清 `A:\DCIM`、`A:\MISC`，保留 FENESTRA 与其他目录，返回 0 让原厂后续通知照常跑 |
| 卡未挂载 / 启动已中止 / IO 回调缺失 / 路径越界 | **拒绝格式化**（返回 `0x80005010`），绝不回落到原厂 |
| B 槽（XQD 位） | 不挂 hook，永远是原厂 |

## 验证

| 层 | 命令 | 结果 |
|---|---|---|
| host | `python -m pytest tests/test_z63_safe_format.py` | 4/4：真实原厂镜像前像链、漂移拒绝、只挂 slot 0、gate 7 个决策场景（镜像路径取环境变量 `FENESTRA_Z63_ORIGINAL`，缺省跳过前两项） |
| 静态 | `python tools/hook-audit.py` | PASS |
| 包 | `make-card-pkg.ps1 -Out out\safe-format-c201-card` | 通过；`build.json` `safe_format_protection=true`、`routes=118`，`FEATURES.txt` 含 `safe_format default-off` |
| QEMU | `tools\qemu-coldboot.ps1`（scenario=cold 与 all-on-cold） | 两次均 `phase=4 stage=8 result=0` |
| 真机 | — | **未做** |

QEMU 通过只说明包能冷启动到 phase=4。它不证明格卡保护的行为：QEMU 不派发原生 CARD_MOUNT，格式化路径走不到；
`-InjectAppReady` 在该夹具上派发不返回（`app_ready_ok=False`），所以「开关打开后」的启动路径也没有在 QEMU 里跑到。
启动日志里的 `gate` 字段是启动控制页的 gate，不是 GATE.CFG 的功能位图，不能用来判断格卡保护是否开启。

### 包记录

`<local-root>\out\<branch>-card`（2026-12-20）：

- 文件清单与 SHA-256 见包内 `SHA256SUMS.txt`；`build.json`（构建输出目录）里 `safe_format_protection=true`、`routes=118`

## 真机验收步骤

1. 写入本包，开机进 SETUP 菜单把「格卡保护」打开，重启确认它仍是开。
2. 在 A 卡放任意文件到 `A:\DCIM\`，执行相机内「格式化存储卡」（A 槽）。
3. 用电脑读卡：`A:\FENESTRA\` 完整、`A:\DCIM\` 已清空且存在、`A:\FENESTRA\DIAG.TXT`
   里 `safe_format=1:…:intercepts≥1:errors=0`。
