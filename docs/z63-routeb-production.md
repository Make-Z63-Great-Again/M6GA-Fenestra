# Z6III C2.01 路线 B（2.39:1 / 65:24 照片真裁切）接入说明

状态：v3c 卡包构建默认开启（`host/build_z63_card_port.py` 的
`routeb_enabled()` 默认真，编译传 `-DFX_Z63_ROUTE_B_PRODUCTION=1`），用于
主人真机直接验证 2.39:1 / 65:24；宿主测试默认不定义该宏。真机只读证据/
三位 evidence 位不再作为启用前提，只保留前像指令字自检；3/6 仅作为 Port
私有选区，仍不写 stock `0x07000501` 的 2/3/6。

依据：`<WorkSpace>/...`。

## 默认门控

1. 编译门：v3c 卡包默认 `routeb_enabled()` 真并定义
   `FX_Z63_ROUTE_B_PRODUCTION=1`；`$env:FENESTRA_Z63_ROUTE_B='0'` 可显式关闭
   （不安装 4 条路由、不编译路由适配代码）。头文件默认仍为 `0`，只影响未显式
   定义宏的宿主测试。
2. 运行门：`photo_tools` 特性开启、原厂前像自检通过（LR/AF/LV 入口、四个
   stock 被调用目标、禁止修改的共享 getter/构造器）即允许路由生效；v3c
   已放宽三位 evidence 门以避免真机默认关闭。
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

已知限制：每会话只允许一个未回收的独立裁切缓冲，第二个队列请求在完成回调
回收语义经真机确认前直接 fail-closed 回退 stock；`D+0x0C/+0x0E` 与
`D+0x10/+0x12` 的独立语义、独立缓冲原点 (0,0) 假设仍需真机只读/控制停点确认。
这不是“已在传感器侧裁切”的声明。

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

宿主编译/单测、路线前像静态校验已做；未运行 QEMU，未做真机内存快照、停点 trace、
真实 JPEG/HEIF 文件裁切、LV/AF 显示、连拍 ID 唯一性、传感器读出/快门时序验收。
