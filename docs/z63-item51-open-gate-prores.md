# Z6III C2.01 Item 51 第二批：N-RAW Open Gate + ProRes 422

状态：宿主夹具、构建与 QEMU 冷启通过；未连接相机，未推送。N-RAW 录制几何按 z63patch 语义移植；
**ProRes 422 的 Open Gate 默认关闭（缓冲区不够，见「ProRes 422 3:2 为什么关闭」）。**
ProRes 422（HQ/422/LT/Proxy 共用 422 编码器）与 ProRes RAW 的 Open Gate 已接入录制路径
（ProRes RAW 6K 30p 因码率超原厂包络而关闭）；H.265 8-bit/10-bit 3840x2560 已按 PR #31 移植
（四槽换槽、几何、3:2 录制视图）；H.264/R3D NE 与 H.265 4800x3200 仍保持 fail-closed。
`z63.dehaze` 未在本轮实现，见下文「延后项」。

## 功能落点

- `视频记录 > 帧尺寸/帧速率`：当扩展功能总开关开启且当前文件类型为 N-RAW 时，返回原生页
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
  `[FX 3:2] 3840x2560`，图标复制自各自 UHD 孪生行；选择时 `frame.select` 把隐藏行号映射为孪生
  行号（+7），原厂设置里存的仍是 UHD，3:2 选择只存在 Fenestra 状态里并与文件类型严格绑定
  （类型切换即清空）。i-menu 不接管 H.265（仅 N-RAW）。
- H.265 3:2 会话只在显式选择后成立：预约时 id 0x50 的槽字临时换成四槽 `0xBB5600`、count 4，
  并以 `auto_active` 计入录制忙态；所有 4040 行几何都只对该会话生效，普通 H.265 录制保持原厂
  五槽与原厂几何。预约在 video service 锁下执行，锁超时按原厂预约失败处理。
- H.265 3:2 录制视图：录制开始的那一次 view pass 把输出 0 的 16:9 窗口 `{0,54,1024,630}` 改为
  `{0,0,1024,682}`（再套现有 Desqueeze 挤压）；录像结束事件 `0x40F6E398`（模式事件 9）在待机
  计划之前把窗口换回 16:9。录制期间打开再关闭菜单会让视图回到 16:9（z63patch 同样行为）。
- AF/放大/显示尺寸/点亮 AF 点（仅 N-RAW latch 非 0 时，`opengate_af.c`）：移植 z63patch
  `open_gate_af` 的纯参数映射 30 站点——坐标族 7、AF 区域属性读取 1、AF 网格记录 13、放大区域
  属性 5、放大显示边界 2、回退显示尺寸 1、点亮 AF 点模式 1；latch 为 0 时全部是恒等。
- 回放保护：回放 fit 结果超过一个输出槽时，按原厂请求重新 fit 并截到一个槽，避免 z63patch
  v0.2.0 记录的每帧约 390 KB 越界。
- ProRes Open Gate（文件类型 ProRes 422 与 ProRes RAW）：复用同一开关 `nraw_opengate` 与同一
  帧尺寸/帧速率页，标签按编码器标出实际写出的帧（422 6K `[FX 3:2] 5376x3584`、4K
  `3840x2560`；RAW 6K `6060x4040`、4K `4040x2692`）。latch 记住它为哪种文件类型升起，
  切到别的类型后所有几何读取回原厂，旧 latch 不会跟到别的格式。ProRes 没有自己的尺寸/速率
  槽，latch 改读原厂类型前端准入起始请求用的两个请求字（422 两字都在 1..3，RAW 都在 3..5），
  用与原厂相同的判定，所以 latch 永不跟随原厂自己会拒绝的起始请求；速率取菜单值。
  录制路径接三处：剩余时间码率行（原厂行高改写为全高，bps 按开放高度/原厂高度缩放，先档位
  缩放再高度缩放，与 writer 开关无关）、MOV 样本描述（apch/aprh 写入期间临时把对象高度换成
  全高，由原厂按自己的大端格式写入，调用后恢复；宽度必须仍等于原厂行宽，否则不动）、
  以及与 N-RAW 共用的 63 个几何站点。
- `视频记录 > 视频质量 (ProRes 422)`：新增总开关控制的子页，提供 HQ/Standard/LT/Proxy；
  选中时调用现有 ProRes 服务写入文件类型/色调/档位，并启用 G4 writer 的 type、MOV sample
  description、NCTG class 和 FourCC 修正。关闭总开关会恢复捕获前设置并立即让 writer 路由
  回到原厂。Port 默认开启 writer；需要旧默认时设 `FENESTRA_Z63_PRO_RES_WRITER=0`。

## 逐格式状态

| 格式 | 状态 | 依据 |
| --- | --- | --- |
| N-RAW | 已移植录制几何（6K 6048x4032 / 4K 4032x2688，30/25/24p） | z63patch `open_gate_geom.py`/`open_gate_rec.py` N-RAW 部分；63/63 站点前像匹配 |
| H.265 8-bit / 10-bit 3840x2560 30/25/24p | 已移植（四槽换槽、几何、3:2 视图），默认关闭 | PR #31；z63patch `open_gate_hevc.py`/`open_gate_hevc.c`/`open_gate_view.c`；z63patch 文档自标 "partly working, experimental, never run on a camera" |
| H.265 10-bit 4800x3200 | fail-closed，不提供 | z63patch 文档：模拟器 20 次中冻结 2 次、编码器余量约 2 MB、原因不明；行 `0x31A8..0x31AA` 与孪生 `0x31FC..0x31FE` 不路由、不可选 |
| H.264 | fail-closed，未移植 | z63patch 无此格式的 Open Gate 几何与编码器预留证据 |
| ProRes 422 HQ/422/LT/Proxy | **默认关闭**；几何已接入（6K 5376x3584、4K 3840x2560，30/25/24p），录制缓冲未接入 | 原厂 422 码率表 6K 行最高 2.013 Gbit/s，全高 30p 约 2.38 Gbit/s，在原厂 RAW 行 4.998 Gbit/s 包络内；样本描述写入器读对象宽高，临时换高即可，不改模板字节 |
| ProRes RAW | 已接入 4K 全开与 6K 25p/24p；**6K 30p 关闭** | 原厂 RAW 码率表 6K 30p 行 4.998 Gbit/s，全高 6060x4040 帧按原厂每像素码率约 5.9 Gbit/s，高于原厂给该编码器分配过的最大码率，fail-closed；25p（约 4.9 Gbit/s）与 24p（约 4.7 Gbit/s）在包络内 |
| R3D NE | fail-closed，未移植 | 同上 |

## ProRes 422 3:2 为什么关闭

非 RAW 的录像帧先存进 id 0x50 的环，每帧大小是 `宽 × 行 × 40 / 80` 字节
（`0x40E67E5C`，每像素 4 bit），写入寄存器前只检查尺寸范围和对齐，不与槽大小比较
（`0x40CC065C`、`0x40C31074`）。Open Gate 把 `0xA02BC7970` 从 3432 改成 4040 后：

| 帧 | 需要 | 原厂槽 `0x9F3400` |
| --- | --- | --- |
| 6064x3432（原厂） | 10,405,376 | 够，余 28,160 |
| 6064x4040（3:2） | 12,249,088 | 不够，每帧越界 1,815,552 |

前四个槽会写进下一个槽，最后一个槽写到环后面的内存。H.265 3:2 会话把环换成四槽
`0xBB5600`（同样余 28,160），并改了编码器输入面；ProRes 422 两样都没有，所以 Port 在准入处
拒绝它，与插件发布的策略无关。只有继续开发时才用 `FENESTRA_Z63_OPEN_GATE_PRORES_422=1`
构建。编码器的输出槽也是固定的（`0x42B72380`：6K `0x7FEC00`，约等于一帧原厂高度的码率），
3:2 按比例每帧约大 18%，开放前要一并确认。以上来自静态分析，未在真机验证。N-RAW 6K 每像素最多 3 bit，6060x4040 需要
9,181,184 字节，装得下。

## 防卡死：#22 几何 latch 与 #31 H.265 会话的调和

真机卡死的触发路径是「开启 N-RAW Open Gate 后从菜单切回实时取景」，即 LV 重新规划
（`fx_z63_opengate_replan`）。#22 的修法是把几何 latch 改成读取期规则：latch 只在它描述的
plan 真正在生效时才被读到（就绪字为 1，或录像实时取景仍在运行且 plan mode 开），每个写入点
先核对原厂值、遇到未知值整组回原厂，单写者自旋门不在 LV 路径上等待，N-RAW 4040 行按
`0x670E00` 封顶预算，50p/60p 全部拒绝。这些都保留在本分支。

#31 在此之上只加一条：H.265 3:2 会话期间 `fx_z63_opengate_replan` 不读不写 N-RAW latch
（`!fx_z63_record_h265_active()`），会话自己用 4040 行适配器，不 latch N-RAW plan。否则一次
H.265 会话里的 LV 重规划会按 N-RAW 的槽位升降 latch，把 3:2 会话和 N-RAW 几何混在一起。
`tests/z63_opengate_fixture.c` 的 `nraw_opengate_replan_guard` 固定这一条：去掉该守卫即在
第一个断言失败。

与 #31 上游的一处有意差异：#31 的重规划硬编码读 N-RAW 文件类型（`fx_z63_item51_opengate
(port, 6u, ...)`）。本分支改为读实时文件类型槽 `OG_SLOT_FILE_TYPE`，这样 ProRes 422/RAW 为
自己升起的 latch 同样会被重规划升降，切走类型后旧 latch 立即失效；N-RAW 行为不变。

## 延后项：z63.dehaze

`z63.dehaze` SDK 服务本轮**未实现**，按主人优先级有意延后，只在此确认。现状：
`sdk.c` 的 `bindings[]` 里没有 `z63.dehaze`，也没有任何 `z63_svc_dehaze*` 包装；公共 SDK 头
`include/fenestra_z63_sdk.h` 写明 "z63.dehaze is deferred"。功能侧目录项 `dehaze`
（绑定名 `z63.c201.dehaze`，`Z63_FEATURE_DEHAZE`）可见但默认关闭，且因 C2.01 没有 Haze 内核
而 fail-closed：`fx_z63_dehaze_arm` 的前像检查失败，`z63_fenestra_adapter_set_feature
(DEHAZE, 1)` 返回 `Z63_GATE_ERR_ARM`。本轮不实现、不开启该服务；Route B 去雾的照片处理
参数路线另案处理，不属于本分支。

## 未移植的部分

- `open_gate_play.c`（回放 fit，17 个 class 站点 + setup/attr + film 分类器）：z63patch v0.2.0
  记录取景器回放 OG N-RAW 片段每帧越界约 390 KB，v0.2.1 才限制画面尺寸。移植前真机上不要
  回放 Open Gate 片段；回放其他原厂片段不受影响。
- `open_gate_af.c` 的区域 alias（10 个 producer + 6 个 consumer 站点）：producer 需要在汇编里读
  调用者栈帧中的 plan 指针并复制 0x29 字节，consumer 需按保存的返回地址判定 provenance。这些
  偏移在宿主不可执行、只能靠真机或模拟器证实，所以未移植；后果是 N-RAW Open Gate 下 AF 变换
  仍按 16:9 裁切（AF 点可显示在 3:2 区域，但坐标映射仍是 16:9 的）。
- AF class 的两处存储修正与 AF 区域覆盖路径（3 个站点）：需要读 callee-saved 寄存器
  `x19`/`x21`/`w8`，Fenestra 的路由包装器只传 `x0..x7`。
- 导航器内缩（z63patch 同样 deferred，需与 Desqueeze 共享站点 `0x40429A64`）。
- LV 3:2 蒙版/录制边框：取景器/AF 仍按原厂 16:9 区域显示。
- 回放 fit 的 17 个 class 站点未移植，只做了"超过一个输出槽即截断"的保护；Open Gate 片段在
  取景器里的回放画面可能不是 3:2，但不再越界。
- `open_gate_rec.c` 的 NCTG 元数据（高度/proxy/crop tag）与代理 SPS 修正未接入：录制主文件
  几何由本轮站点保证，机内 NCTG/代理字段是否一致仍需真机确认。

## 前像与失败关闭

原始 C2.01 `<stock-image.bin>`：88,830,365 字节，SHA-256
`<stock-image-sha256>`。

`host/z63_item51_preimages.py` 固定 271 个字节窗口与 126 条指令站点；所有新增页、表、函数窗口
都以原版字节 SHA-256 固定，所有被替换的 BL/B 站点固定原始指令字、目标或链接位。运行期
`fx_card_port_preimage_check()` 在任何路由写入前核对整表，字节/标志/映射失败路径由宿主夹具覆盖
失败关闭；构建脚本还会在生成路由前核对每个站点的原始字。映射区外的窗口仍按原规则标
`flags=0x3`（当前仅 `nraw.factor` `0x45501514`）；flags 含 deferred 但缺 host-verified 位时
直接拒绝，不读取该地址。

完整机器可读校验表是 `host/z63_item51_preimages.py`，运行 `tests/verify_item51_preimages.py --json`
可生成含 271 个窗口摘要和 126 条站点字的 JSON。
其中 `frame.*`、`geom.*`、`nraw.header*`、`imenu.*`、`prores.*` 与 `stock.*` 覆盖本轮新增地址；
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
通过；z63patch 63 个 N-RAW 几何站点、6 个 H.265 行状态站点、30 个 AF 站点与 C2.01 镜像
逐字匹配。Open Gate 站点在构建时真正安装为路由（本分支之前构建脚本把它们保留为原厂，
几何从未生效），构建脚本拒绝与任何其他适配器重叠，并在插入启动路由前检查整表重复站点。

## 仍未验证

- 未连接真实相机；QEMU 只证明冷启到 phase=4，不证明录像几何。
- 未验证真实传感器的全高读出、24/25/30p 码流、6K High 封顶长录、热、卡速、代理、回放和 NLE。
- 50p/60p 全部拒绝，不是待测项；收紧依据是 50p 行率余量不足 2%、60p 需高出 17.7%。
- ProRes Open Gate 未在硬件编码器上成片：未验证全高读出下编码器实际写出的帧高、文件样本
  描述高度、剩余时间估算、码率、机内回放、NLE 打开、热与长录。真机 `DIAG.TXT` 要看：
  `file_type`（ProRes 422 为 4，ProRes RAW 为 5）、`og_latch`（4 或 6 表示已锁定的 plan，
  0 表示未锁）、`og_latch_file`（必须等于 `file_type`，不等则几何读取全部回原厂）、
  `og_plan_mode`、`og_rate`（6/7/8 = 30/25/24p）、`og_prores_rows`（剩余时间码率行被改写
  的次数，录制过开放画幅应大于 0）、`og_prores_samples`（样本描述被改写的次数，应大于 0）。
  另需在电脑上核对录得 MOV 的样本描述高度（422 6K 应为 3584，RAW 6K 应为 4040）与
  `tkhd`/`stsd` 的宽高。
- ProRes RAW 6K 30p 是按码率证据关闭的，不是待测项；要开放需要先有真机证明编码器能在
  5.9 Gbit/s 以上稳定写入。
- H.265 的 3840x2560 编码器接受度、四槽换槽在真机的稳定性、3:2 视图时序同样未验证。
- AF 的 30 个纯映射站点只做了宿主恒等/映射验证；AF 变换 alias、AF class、实时取景 3:2 蒙版/
  录制边框与回放 3:2 画面仍未移植，需单独真机验证。
