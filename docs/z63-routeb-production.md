# Z6III C2.01 路线 B（2.39:1 / 65:24 照片真裁切）接入说明

状态：卡包构建默认编译路线 B（`host/build_z63_card_port.py` 的
`routeb_enabled()` 默认真，`make-card-pkg.ps1` 不设置 `FENESTRA_Z63_ROUTE_B`，
编译传 `-DFX_Z63_ROUTE_B_PRODUCTION=1`）。运行仍由默认关的 `photo_tools`
特性约束；宿主测试默认不定义该宏，`tests/test_z63_routeb_production.py`
是唯一按卡包配置执行路线 B 代码的回归。真机只读证据/三位 evidence 位
不作为启用前提，只保留前像指令字自检；3/6 仅作为 Port 私有选区，不写
stock `0x07000501` 的 2/3/6。

依据：原厂 C2.01 EG 镜像逐指令反汇编（地址口径 `VA = 文件偏移 + 0x40160000`）。

## 根因（2026-12-20）

「QEMU 过而真机无效」有两个根因，都在 Port 侧，不在原厂链路：

1. `routeb_enabled()` 在本分支的 `dff5bd1` 里从默认 `'1'` 改成了默认 `'0'`，
   而 `make-card-pkg.ps1` 从不设置 `FENESTRA_Z63_ROUTE_B`：四条路由不安装、
   `FX_Z63_ROUTE_B_PRODUCTION` 未定义、菜单两行因 `#if` 不追加、
   `routeb_preimage_ok()` 恒 0。`org/main`（`175fe8a`）仍是默认 `'1'`，所以这是
   本分支引入的回归，不是主线继承的默认值。QEMU 只验证到 `APP_READY`，冷启
   通过不能证明路线 B 在包里。现恢复默认开（与主线一致），并把 `ROUTE_B=`
   加入 port 构建指纹，避免切换开关时复用陈旧产物。
2. 生产路径从未被宿主测试执行：`FX_Z63_ROUTE_B_PRODUCTION=1` 下约 600 行
   路线 B 代码没有任何测试覆盖。新增的回归在第一次运行时就暴露了队列
   适配器先解引用 `request`/`job`、后做选区准入的顺序错误（功能未启用时
   也会读调用方指针），已改为准入优先。

## 默认门控

1. 编译门：卡包默认 `routeb_enabled()` 真并定义
   `FX_Z63_ROUTE_B_PRODUCTION=1`；`$env:FENESTRA_Z63_ROUTE_B='0'` 可显式关闭
   （不安装 4 条路由、不编译路由适配代码）。头文件默认仍为 `0`，只影响未显式
   定义宏的宿主测试。
2. 运行门：`photo_tools` 特性开启（catalog 中 `Z63_EXT_FLAG_DEFAULT_OFF`）、
   原厂前像自检通过（LR/AF/LV 入口、四个 stock 被调用目标、禁止修改的共享
   getter/构造器）即允许路由生效；三位 evidence 位不作为启用前提。
3. 私有选区：`fx_z63_photo_tools_routeb_select()` 只接受 2.39:1(3) / 65:24(6)
   私有状态，不写 stock ImageFrame；任一条件失败或队列失败立即回退原厂路径。
   照片影像区域页（44）追加私有 `2.39:1` / `65:24 (XPan)` 两行，选择后菜单
   打勾；再次选择同一行（或重启/关闭功能）清除私有选区。
   `arm/reset/rollback` 清空私有选区、证据位并回收尚未挂出的独立缓冲。

## 已接入的 4 个已证实消费点

| 消费者 | 覆写点（BL） | 原目标 | 适配器 |
|---|---|---|---|
| JPEG 队列 | `0x40E8F278` | `0x40E60064` | `fx_z63_photo_tools_routeb_jpeg` |
| HEIF 队列 | `0x40E8F764` | `0x40E5FD64` | `fx_z63_photo_tools_routeb_heif` |
| LiveView | `0x40E7A570` | `0x41058664` | `fx_z63_photo_tools_routeb_lv_route` |
| AF 坐标 | `0x40FDD540` | `0x41050128` | `fx_z63_photo_tools_routeb_af_route` |

不修改禁止共享点：`0x4105FB64`、`0x4105F830` 及其表、`S+0x390`、`C+0x26C`、
`0x410565B0`、`0x410568FC`，也不原地改共享 `P+0x30`（`D`）。

队列适配器校验：`C+0x26C==0`、`C+0x2FC` 与 JPEG(0)/HEIF(1) 一致、
`C+0x294∈{0,3}`、`C+0x71==0`、`C+0x2578!=0x11`、`K+0x600/0x620/0x710`
与 `P/F/C` 一致、`D` 的 FX 基线宽高 6048×4032（两对宽高）、原点 (8,4)、
行跨 `align32(width)`(JPEG) 或 `align32(3*width/2)`(HEIF)、基址/末端容量；
随后分配独立缓冲，按原行跨整行复制 ROI（2.39:1 y=752,h=2528；
65:24 y=900,h=2232），独立复制 0x28 B 描述符并只临时替换队列请求里的
描述符指针（调用后恢复原指针，原 `D` 字节不变）。任一步失败直接调用 stock。

LiveView 在 stock 返回的显示窗口内按 ROI 比例居中适配（例如 1600×1066 →
1600×668 / 1600×590），不改 `S+0x390`。AF 将 `0x41050128` 输出的全帧 8.8
定点四角平移并裁剪到 ROI 内；坐标域不符时保持 stock 输出。

反汇编核实（C2.01 EG）：

- 队列请求布局：`0x40E8F220` 把 `P+0x30` 存到 `[sp+0x88]`（请求 = `sp+0x80`），
  所以 JPEG 请求 `+0x08` 是源描述符 `D`，`+0x10` 是 `F+0x38`；`0x40E600A8`
  `ldr x1,[x19,#8]` 取同一指针。HEIF 请求的 `D` 在 `+0x00`
  （`0x40E8F6F4` `str x8,[sp,#0x270]`，`x8 = K+0x600 再 +0x30`）。
- `K` = `[x0+0x18]`（`0x40E8F118`）。`K+0x00` 是拍摄作业号：`0x40F5B2B0..C4`
  读运行期计数器、加一、存回，并 `stp w22,wzr,[x20]` 写 `K+0/K+4`；`K+8`
  起由 `0x4163B940` 清零 `0x11D8` 字节。`K+0x710 ← C`、`[K+0xA58]` 是配置
  对象（`0x40F5B2D8/DC`）。适配器的 `K+0 != 0` 是作业号校验。
- `C`（记录对象）由 `0x41051A80(cfg,C)` 从配置拷贝：`C+0x26C ← cfg+0x390`
  （区域，`0x41051C9C/A4`）、`C+0x294 ← cfg+0x3D0`（画质组合）、
  `C+0x2FC ← cfg+0x3E0`（HEIF/JPEG 模式，`0x41051CD4/D8`）。`cfg+0x390`
  在 `0x40F271D8..E0` 取自运行期键 `0x201A`，不是直接读设置键 `0x07000501`。
- `D+0x10/+0x12` 被 `0x40E6016C..74` 读取并相乘（`ldrh [x13,#0x10]`、
  `ldrh [x13,#0x12]`、`mul`），用于码率/容量估算，所以独立描述符填 ROI 宽高
  与原厂用法一致。`D+0x08/+0x0A` 是行跨距。
- `C+0x2578` 在 `0x41051FB4` 被构建器清零；`0x40E8F19C` 只在另一上下文
  （`[x21+0x18]+0x710`）读它。`C+0x71` 在构建器里没有写点，值来自对象初始
  状态——这是未经证实的准入前提，保留为保守门，真机若因此恒 fail-closed
  会体现在 DIAG 的 `wide_failed_stage=4`。
- 原厂 ImageFrame 只有 `{0,1,2,4,8}`，尺寸表 XIP `0x42BCE4B0` 没有任何
  6048×2528 / 6048×2232 行。所以「接入原厂 ImageFrame 全链路」字面上不存在
  可接入的档位；本路线用 FX 3:2（6048×4032）做底，在已证实的消费边界叠加
  自建裁切。

已知限制：每会话只允许一个未回收的独立裁切缓冲，第二个队列请求在完成回调
回收语义经真机确认前直接 fail-closed 回退 stock；独立缓冲原点 (0,0) 假设、
`D+0x0C/+0x0E` 与 `D+0x10/+0x12` 之外字段（`D+0x00`、`D+0x14/+0x16` 的
编码器侧读点）仍需真机只读/控制停点确认。RAW（NEF）本身不裁切，EXIF/XMP
几何字段与传感器窗口/SNOR 描述符未接，按 fail-closed 处理。这不是“已在
传感器侧裁切”的声明。

## 真机测试步骤（v3c）

上卡进入 `照片拍摄 → 影像区域/Choose image area`（原厂 5 行页应多出
`2.39:1` 与 `65:24 (XPan)` 两行；若没有，见失败表现）。先选 `3:2`，再选
`2.39:1`（或 `65:24`），确认菜单出现 ✓ 且 LiveView 上下黑边/取景变窄；拍摄
SDR JPEG L / HEIF 各一张，检查输出为 6048×2528（2.39:1）或 6048×2232
（65:24；编码器尾行可能补齐到 16 行 MCU=2240）。切换 FX/DX/16:9/1:1 或
重启后再拍，确认恢复原厂。当前为单缓冲保守实现：一次拍摄完成前第二次裁切
请求自动回退原厂，拍后重启可清空。

## 真机只读验证（可选诊断）

只允许运行调试桥 `read`；脚本不调用任何写操作，也不操作 E: 卡、Flash/NVM。
先用宿主核对原厂前像：

```powershell
$py = "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
& $py tools\z63_routeb_readonly.py --verify-stock `
  "<WorkSpace>/..."
```

上卡后（Fenestra 总开关与 USB debug 已由用户显式开启）保持同一镜头、曝光、
SDR，依次拍摄六组：FX JPEG L、FX HEIF、FX RAW、DX JPEG、16:9、1:1。每次拍摄后
用同一 `K` 指针采集快照（没有 `K` 时先只读上次场景快照/日志里的 `K`）：

```powershell
& $py tools\z63_routeb_readonly.py --camera --scene fx-jpeg-l `
  --k 0xA03D00000 --out out\routeb-fx-jpeg-l.json
& $py tools\z63_routeb_readonly.py --camera --scene fx-heif `
  --k 0xA03D00000 --previous out\routeb-fx-jpeg-l.json --out out\routeb-fx-heif.json
# fx-raw / dx-jpeg / 16:9 / 1:1 同上更换 --scene 与档位
```

脚本读取报告中的 DDR 固定地址（`0xA03D849E0` 拍摄计数、`0xA03D21CD8/0xA03D21D10`
HEIF 请求、`0xA02E62328/0xA02E623A8` JPEG 槽表、`0xA023DC418/0xA023DC41C`
LV 矩阵）以及 `K+0x00/0x600/0x620/0x710/0xA58`、`P+0x30`、`F+0x18/0x30/0x38`、
`C+0x71/0x26C/0x294/0x2FC/0x2578`、`S+0x380/0x388/0x390/0x394/0x3A4/0x3BC/0x3D0/0x3D4/0x3E0/0x8E8`。
代码点（`0x40E8F118`、`0x40E8F24C`、`0x40E8F278`、`0x40E60064`、`0x40E8F5FC`、
`0x40E8F694`、`0x40E8F764`、`0x40E5FD64`、`0x40E7A570`、`0x40E7A574`、
`0x40FDD4A8`、`0x40FDD540` 等）不在调试桥 DDR 可读窗口内，需用支持只读断点/执行
追踪的调试器在目标 PC 停下按报告表取现场，禁止在桥上写 RAM/寄存器/设置。

开启条件：六组快照证据齐全；`C+0x26C/S+0x390` 与场景 0/1/4/8 对应；K+0 每次新
作业递增且连拍复用情况明确；FX JPEG L/HEIF 确实进入 `0x40E8F278→0x40E60064`
与 `0x40E8F764→0x40E5FD64`；`D+0x0C..0x16` 源窗口/输出宽高/原点语义经停点确认；
真实输出文件裁切和 LV/AF 投影验收通过。未全部满足时保持
`FX_Z63_ROUTE_B_PRODUCTION=0` 与三位证据位默认缺失。

## 尚未验证

宿主：`tests/test_z63_routeb_production.py`（JPEG 裁切逐行内容、描述符临时
替换、共享 `P+0x30` 不变、fail-closed、LV/AF 与回滚）、
`tests/test_z63_item51_photo.py`、`tests/test_z63_item51_photo_raw.py` 已跑。
`tests/test_z63_routeb_readonly.py` 的 `STOCK_SHA256` 是公开迁移占位符，
本机必然报 SHA 不匹配，属已知状态。

QEMU：见本次出包记录（`phase=4`）。QEMU 只验证冷启到 `APP_READY`，不执行
拍摄队列，不能证明路线 B 在真机生效。

真机未做：LV 遮幅/取景、AF 实际对焦、JPEG/HEIF 文件实际裁切尺寸与内容、
连拍第二张回退、`C+0x71` 准入前提、独立缓冲原点假设、EXIF 几何、传感器读出。
