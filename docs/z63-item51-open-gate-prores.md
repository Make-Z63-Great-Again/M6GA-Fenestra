# Z6III C2.01 Item 51 第二批：N-RAW Open Gate + ProRes 422

状态：宿主夹具与构建通过；未连接相机。真机几何按 z63patch 语义移植的有 N-RAW 与 H.265
（8-bit/10-bit 3840x2560）；H.264/ProRes 422 HQ/ProRes RAW/R3D NE 保持 fail-closed。
H.265 的 z63patch 文档自己标注"partly working, experimental, never run on a camera"。

## 功能落点

- `视频记录 > 帧尺寸/帧速率`：当 Fenestra 总开关开启且当前文件类型为 N-RAW 时，返回原生页
  `0x118` 的克隆，保留 127 行原厂表，只给 10 个隐藏 `[FX 3:2]` 行中的可用行赋标签并接通图标/显隐。
  默认开放 6K 6048x4032 与 4K 4032x2688 的 30/25/24p；50p 仅在以
  `FENESTRA_Z63_OPEN_GATE_50P=1` 构建且通过显式资格开关后出现；60p 行不接通、保持原厂隐藏。
  总开关关闭或切到其他文件类型时返回原厂页和原厂行状态。
- 原生 i-menu 的 N-RAW 帧尺寸条带：在 17 个原厂档位后追加 6 个默认 Open Gate 档位（50p
  资格开启时追加 8 个），复用对应原厂档位的图标、标签和条件，拨盘可在原厂档位与 Open Gate
  档位间切换，标题绑定并显示 `[FX 3:2]`。
- 记录/几何：整合树的半切换根因是只改计划记录（`0x4105AE3C`）和 N-RAW 头，传感器读出表、
  6K 有效区、尺寸函数矩形、4K 记录字段与 4 个几何 leaf/分类器仍是原厂 3432 行；现按 z63patch
  语义移植 63 个几何站点：计划 latch（只在原厂重新规划处或计划后修正处写入）、共享几何表
  `og_sync`（10 个字只在原厂值/全开值之间交换，遇到未知值整套回原厂）、live-view applier
  重规划（`0x40F681FC`）、传感器二次拷贝（`0x410AD7AC`）、尺寸查询 5 处（`0x4105B32C`）、
  尺寸函数 3 个块尾、4 个 leaf 与 17 处分类器。所有写入在输出不是已知原厂值时不发生，原样
  返回原厂结果（fail-closed）。
- N-RAW 录制沿用原厂 5 槽 `0x9F3400` 预留，不再走已删除的 `0xBB5600` 四槽换槽分支；6K
  全开 4040 行按 `0x670E00`（6,753,792 B）可用区封顶：原厂 High 2.5 bit/px 会写越界，
  统一降到 index 1（2.0 bit/px，6,120,960 B）。N-RAW 画质档位关闭时该封顶也生效，且只传给
  原厂一份每次调用的拷贝，不改调用方共享 request，只回写原厂真正写出的 `+0x88`。
- `视频 > N-RAW Open Gate`：`nraw_opengate` 取消 hidden、仍默认关闭，可显式开关；一键全开
  不自动打开它；录制忙态拒绝开关与行选择。
- H.265 Open Gate（8-bit 文件类型 2、10-bit 文件类型 3，帧尺寸 UHD，30/25/24p）：同一开关下，
  帧尺寸页的 6 个隐藏行 `0x3109..0x310B`（索引 12-14）与 `0x311A..0x311C`（索引 36-38）显示为
  `[FX 3:2] 3840x2560`，图标复制自各自 UHD 孪生行 `0x3110..0x3112` / `0x3121..0x3123`；选择时
  `frame.select` 把隐藏行号映射为孪生行号（+7），原厂设置里存的仍是 UHD，3:2 选择只存在
  Fenestra 状态里并与文件类型严格绑定（类型切换即清空）。i-menu 不接管 H.265（仅 N-RAW）。
- H.265 3:2 会话只在显式选择后成立：预约时 id 0x50 的槽字临时换成四槽 `0xBB5600`、count 4，
  只在原厂返回 `{stock base, 0x2ED5800, 0xBB5600, 4}` 时记为会话；所有 4040 行几何、编码器
  描述符（`0x7E9000/0xF00/0x870 -> 0x960000/0x500000/0xA00`，10-bit
  `0xA8C000/0x1400 -> 0xC80000/0x640000`）、rate 行高 `0x870 -> 0xA00`、停止类 3 -> 2、
  分类器 10 -> 8、`ee00` 选择器 2 的 `{5760, 3240} -> 3840` 行都只对该会话生效；普通 H.265
  录制保持原厂五槽与原厂几何。预约在 video service 锁下执行，锁超时按原厂预约失败处理。
  NCTG 指针字 `0x40707244` 保持原厂（机内 NCTG 高度可能仍为 UHD）。
- H.265 3:2 录制视图：录制开始的那一次 view pass（模式字 8、就绪字 1、无录像进行）把输出 0 的
  16:9 窗口 `{0,54,1024,630}` 改为 `{0,0,1024,682}`（再套现有 Desqueeze 挤压）；录像结束事件
  `0x40F6E398`（模式事件 9）在待机计划之前把窗口换回 16:9（含挤压形式），其余任何 view pass
  也会结束该状态。录制期间打开再关闭菜单会让视图回到 16:9（z63patch 同样行为）。
- AF/放大/显示尺寸/点亮 AF 点（仅 N-RAW latch 非 0 时）：移植 z63patch `open_gate_af` 的
  纯参数映射 30 站点——坐标族 7 处、AF 区域属性读取 1 处、AF 网格记录 13 处、放大区域
  属性 5 处、放大显示边界 2 处、回退显示尺寸 1 处、点亮 AF 点模式 1 处；latch 为 0 时全部
  是恒等。
- 回放保护：回放 fit 结果超过一个输出槽时，按原厂请求重新 fit 并截到一个槽（`313752c`），
  避免 z63patch v0.2.0 记录的每帧约 390 KB 越界。
- `视频记录 > 视频质量 (ProRes 422)`：新增总开关控制的子页，提供 HQ/Standard/LT/Proxy；
  选中时调用现有 ProRes 服务写入文件类型/色调/档位，并启用 G4 writer 的 type、MOV sample
  description、NCTG class 和 FourCC 修正。关闭总开关会恢复捕获前设置并立即让 writer 路由
  回到原厂。Port 默认开启 writer；需要旧默认时设 `FENESTRA_Z63_PRO_RES_WRITER=0`。

## 逐格式状态

| 格式 | 状态 | 依据 |
| --- | --- | --- |
| N-RAW | 已移植录制几何（6K 6048x4032 / 4K 4032x2688，30/25/24p） | z63patch `open_gate_geom.py`/`open_gate_rec.py` N-RAW 部分；63/63 站点前像匹配 |
| H.265 8-bit / 10-bit 3840x2560 30/25/24p | 已移植（四槽换槽、描述符、几何、视图） | z63patch `open_gate_hevc.py`/`open_gate_hevc.c`/`open_gate_view.c`；模拟器各录一段通过，真机未知 |
| H.265 10-bit 4800x3200 | fail-closed，不提供 | z63patch 文档：模拟器 20 次中冻结 2 次、编码器余量约 2 MB、原因不明；行 `0x31A8..0x31AA` 与孪生 `0x31FC..0x31FE` 不路由、不可选 |
| H.264 | fail-closed，未移植 | z63patch 无此格式的 Open Gate 几何与编码器预留证据 |
| ProRes 422 HQ | fail-closed，未移植 | z63patch 无 ProRes Open Gate（文档写明不在构建内） |
| ProRes RAW | fail-closed，未移植 | 同上，缺少编码器几何/预留证据 |
| R3D NE | fail-closed，未移植 | 同上 |

## 未移植的部分

- H.265 4800x3200（见上表）。
- `open_gate_af.c` 的区域 alias（10 个 producer + 6 个 consumer 站点）：producer 需要在汇编里读
  调用者栈帧中的 plan 指针并复制 0x29 字节，consumer 需按保存的返回地址判定 provenance
  （FWD 帧 `0x190/+0x148`、INV 帧 `0x1B0/+0x158`）。这些偏移在宿主不可执行、只能靠真机或
  模拟器证实，所以未移植；后果是 N-RAW Open Gate 下 AF 变换仍按 16:9 裁切（AF 点可显示在
  3:2 区域，但坐标映射仍是 16:9 的）。需要：在模拟器或真机上逐站点核对这些帧偏移。
- AF class 的两处存储修正与 AF 区域覆盖路径（3 个站点）：需要读 callee-saved 寄存器
  `x19`/`x21`/`w8`，Fenestra 的路由包装器只传 `x0..x7`。
- 导航器内缩（z63patch 同样 deferred，需与 Desqueeze 共享站点 `0x40429A64`）。
- N-RAW 的 NCTG 指针替换已删除（保持原厂 `0x40707244`）；主文件几何由站点保证，机内
  NCTG/代理字段是否一致仍需真机确认。
- 回放 fit 的 17 个 class 站点未移植，只做了"超过一个输出槽即截断"的保护；Open Gate 片段
  在取景器里的回放画面可能不是 3:2，但不再越界。
- `open_gate_rec.c` 的 NCTG 元数据（高度/proxy/crop tag）与代理 SPS 修正未接入：录制主文件
  几何由本轮站点保证，机内 NCTG/代理字段是否一致仍需真机确认。

## 前像与失败关闭

原始 C2.01 `<stock-image.bin>`：88,830,365 字节，SHA-256
`<stock-image-sha256>`。

`host/z63_item51_preimages.py` 固定 272 个字节窗口与 171 条指令站点；所有新增页、表、函数窗口
都以原版字节 SHA-256 固定，所有被替换的 BL/B 站点固定原始指令字、目标或链接位。运行期
`fx_card_port_preimage_check()` 在任何路由写入前核对整表，字节/标志/映射失败路径由宿主夹具覆盖
失败关闭；构建脚本还会在生成路由前核对每个站点的原始字。映射区外的窗口仍按原规则标
`flags=0x3`（当前仅 `nraw.factor` `0x45501514`）；flags 含 deferred 但缺 host-verified 位时
直接拒绝，不读取该地址。

完整机器可读校验表是 `host/z63_item51_preimages.py`，运行 `tests/verify_item51_preimages.py --json`
可生成含 272 个窗口摘要和 171 条站点字的 JSON。
其中 `frame.*`、`geom.*`、`nraw.header*`、`imenu.*`、`af.*`、`desq.*`、`prores.*` 与 `stock.*` 覆盖本轮新增地址；
`0xA034826F8/0xA03482D18/0xA03483CB8` 是运行期 BSS 对象，文件里没有可哈希前像，所以每个
使用点都先核对对象指针、条带计数、图标/标签数组指针，再写入；`0xA03F0EEE0` 是运行期
当前文件类型槽，和基线 `record_session.c` 共用，无法从文件哈希，读取后会再做类型与总开关判定。

## 宿主验证

```powershell
$env:FENESTRA_Z63_ORIGINAL = '<local-root>\<stock-image.bin>'
python tests/verify_item51_preimages.py --original $env:FENESTRA_Z63_ORIGINAL `
  --json build/item51-preimages.json
python -B -m unittest tests.test_z63_item51 tests.test_z63_fenestra_gate `
  tests.test_z63_prores tests.test_z63_prores_writer_routes `
  tests.test_z63_services tests.test_z63_boot -v
```

本轮结果：前像 272/272 窗口、171/171 站点通过；`tests.test_z63_item51`、
`tests.test_z63_fenestra_gate`（除基线即为红的 Round 5 HIF 缺字形项）、`tests.test_z63_services`
通过；z63patch 63 个 N-RAW 几何站点、6 个 H.265 行状态站点、30 个 AF 站点与 C2.01 镜像逐字匹配
（card-port 产物 235 条路由）。

## 仍未验证

- 未连接真实相机；QEMU 只证明冷启到 phase=4，不证明录像几何。
- 未验证真实传感器的全高读出、24/25/30p 码流、6K High 封顶长录、热、卡速、代理、回放和 NLE；
  H.265 的 3840x2560 编码器接受度、四槽换槽在真机的稳定性、3:2 视图时序同样未验证。
- 50p/60p 全部拒绝，不是待测项；收紧依据是 50p 行率余量不足 2%、60p 需高出 17.7%。
- ProRes 四档未在硬件编码器上成片，未验证文件样本描述、机内回放、NLE 打开、码率、热与长录；
  现有 FourCC parser 运行期路由仍按基线保持不安装，避免启动期递归。
- AF 的 30 个纯映射站点只做了宿主恒等/映射验证；AF 变换 alias、AF class、实时取景 3:2 蒙版/
  录制边框与回放 3:2 画面仍未移植，需单独真机验证。
