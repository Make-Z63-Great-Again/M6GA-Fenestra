# C60/C120 Pro 预拍摄（Pre-Release Capture）RAW

状态：宿主实现与单测通过；QEMU 冷启动结果见 PR；**未上真机**。C15/C30 RAW 预拍已由
主人真机确认可用，本页把它扩展到 C60（释放值 5）与 C120（4）。功能默认关闭
（`raw_precapture` 为 `DEFAULT_OFF`），需在 Fenestra 菜单手动打开。

## 结论

C60/C120 与 C15/C30 在 C2.01 里走**同一条**原厂高速预拍代码：同一个 HSFC 谓词、
同一个强制组合门、同一个 RAW 谓词、同一组释放动作形状。四档的差别只有传感器
窗口（FX 6064×4040 或 DX 4000×2664），因此 strip 几何随档位变化。本实现把
C60/C120 加入与 C15/C30 相同的 mark/keep/restore/fill 钩子，并把所有写死的
strip 几何改为**逐帧读取编码器实际产出并校验**；任何越界一律回落原厂 JPEG
路径（fail-closed），不扩大传感器带宽、帧池或编码器吞吐。

## 静态证据（C2.01 EG，VA = 文件偏移 + 0x40160000）

等级：**A** 指令/表项可直接复核；**B** 结构成立但缺运行期值；**C** 推断。

| 事实 | 地址 | 等级 |
| --- | --- | --- |
| C60 动作写键向量 `0x42BD9A48`（`[0x0600020A,06000209,0600020B]`）值 `[0,1,5]`，经 `0x403FFCEC` | `0x4061D0E0`，值表 `0x42BD9A3C` | A |
| C120 动作同形，值 `[0,1,4]` | `0x4061D150`，值表 `0x42BD9A54` | A |
| 与 C15/C30 动作逐条同形（仅 `MOVZ/MOVK` 的值表偏移不同） | `0x4061D000`/`0x4061D070` 对照 | A |
| HSFC 谓词：`[0x2100]==1 && [0x208c]==0 && u32([0x2026]-3)<4`，四档共用 | `0x403BDD94` | A |
| 释放档 3..6 且 `[sp+0x90]==1` 时组合强制置 3（纯 JPEG/HEIF） | `0x40EC1DBC` | A |
| RAW 谓词只接受组合 0/1 | `0x41051880` | A |
| RAW job gate：谓词假则跳过；真且 `ctx+0x2fc==1` 分配 type `0x61` 66 MiB（HEIF 模式） | `0x40E8A580` | A |
| strip 填充：`E+0x48 = 请求长度 [x0+16]`（`str w11,[x19,#72]`），`E+0x40 = payload`，`E+0x38 = dims` | `0x40E5D998` | A |
| TDEC 提交：读 `E+0x38/0x40`、`E+0x30`、`E+0x48` 打包送 op `0x33` | `0x40E89784..0x40E897D8` | A |
| C60 DX 3:2 60fps 用窄读出 `4000×2664`（行预算有余）；FX 3:2 60p 行率不足 | SNOR `0x38` 表 `0x4531DEF8` | A（表）/ B（归属） |
| C60 下 `E+0x48` 实际值、是否为 3 bpp、HE★ 码流是否在该池生成 | — | **C（真机待验）** |

关键修正：`0x40E5DD80` 是 1.5 B/px 的传感器帧池（FX 294 MB），**不是** strip 的
3 bpp 大小；不要把它与 `6064×4040×3/8 = 9187968` 混用。

## 实现

`src/platform/z63_c201/raw_precapture.c`：

- `pc_he_release()` / `fx_z63_pc_combo_enabled()` 放行释放值 3/4/5/6（命名枚举
  `FX_Z63_PC_C30/C120/C60/C15`），压缩仍只接受 HE★（3）/HE（4）。
- `pc_strip_ok()` 取代写死的 `PC_DIMS`/`PC_HE_BYTES`：校验 `E+0x30==3`、`E+0x34==5`、
  dims 非零且 `w≤6064, h≤4040`、`E+0x48` 长度非零且 `≤ w*h*3/8`、payload 512 对齐
  且在窗口内；返回**实际长度**，`pc_fill` 把它写入 `desc+0x18`。
- 拒绝原因码（`pc_refuse_why`）：1 帧对象、2 strip 地址、3 格式对、4 尺寸、
  5 长度、6 payload。
- 8 槽账本（`FxZ63PcRing`）语义不变：满则回落原厂释放，丢该帧 RAW，不泄漏。

`core/extension_gate/z63_feature_catalog.c`：`raw_precapture` 改为 `DEFAULT_OFF`。
`src/platform/z63_c201/debug_bridge.c`：DIAG.TXT 新增 `raw_pc` 行，APP_READY 后
`fx_z63_diag_dump_now` 落一次快照（尽力而为，不阻塞 APP_READY）。

`host/z63_raw_precapture_preimages.py` 新增两个固定窗口：
`release.c60_c120_actions`（`0x4061D0E0`，0xE0，flags=3）与
`release.c60_c120_values`（`0x42BD9A3C`，0x30，flags=0），并在 `validate()` 里
核对两组值向量 `(0,1,5)`/`(0,1,4)`。

## DIAG.TXT 要看的字段

`FENESTRA\DIAG.TXT` 的 `raw_pc` 行：

| 字段 | 含义 |
| --- | --- |
| `release` | 当前释放档 `0x0600020b`：3=C30 4=C120 5=C60 6=C15 |
| `quality` / `compression` | `0x06000502` / `0x06000507`（3=HE★ 4=HE） |
| `hsfc` | 0 = Port 已为该档打开原厂 JPEG-only 谓词；1 = 原厂行为 |
| `pc_admit` | 原厂 member tables 处保留 RAW 成员的帧数 |
| `pc_keep` / `pc_fill` | 保活 / 回填 RAW 描述符的 strip 数 |
| `pc_refuse` / `pc_refuse_why` | 选中 RAW 但被 fail-closed 的帧数与原因码 |
| `ring_used` / `ring_rejected` | 账本占用 / 因满回落原厂释放的次数 |

注：APP_READY 快照在拍摄前写入，计数器此时通常为 0；真机判断主要看
`hsfc=0` 是否成立，以及拍摄后经调试桥再次 dump 的计数。

## 真机测试步骤（≤3 条）

1. 刷卡前确认包内 `manifest` 的 `raw_precapture` 为默认关；开机后进 Fenestra 菜单
   打开“高速连拍 RAW”，设释放模式 C60、画质 RAW+JPEG、RAW 记录 HE★。
2. 半按对焦 1 秒后全按，拍一组；再用 C120 重复。回放检查 NEF+JPG 成对、
   NEF 可被 NX Studio 打开、张数与预拍设置一致。
3. 读 `FENESTRA\DIAG.TXT`：`hsfc=0` 且 `pc_refuse=0` 为通过；若 `pc_refuse>0`，
   按 `pc_refuse_why` 定位（4/5 = strip 几何与静态假设不符，立即关闭开关并回报）。

## 未验证 / 已知边界

- QEMU 只验证加载、路由安装与冷启动到 phase=4；**不验证**传感器、strip 几何、
  码流或写卡。
- C60/C120 真实 `E+0x48` 长度与 HE★ 码流未在真机采集；本实现不假设 12-bit RAW，
  只复用原厂 HE strip。
- C60 FX 14-bit 60fps 受行带宽/卡速限制（静态分析），本实现不扩大带宽；
  如真机出现存储/热警告应立即关闭开关。
- 前像窗口 `release.c60_c120_actions` 位于 stage-6 安全区外（flags=3），
  只在宿主构建时核对哈希，不在卡上盲解引用。
