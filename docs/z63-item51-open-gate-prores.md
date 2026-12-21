# Z6III C2.01 Item 51 第二批：N-RAW Open Gate + ProRes 422

状态：宿主夹具、构建与 QEMU 冷启通过；未连接相机，未推送。N-RAW 录制几何按 z63patch 语义移植；
ProRes 422（HQ/422/LT/Proxy 共用 422 编码器）与 ProRes RAW 的 Open Gate 已接入录制路径
（ProRes RAW 6K 30p 因码率超原厂包络而关闭）；H.265/H.264/R3D NE 仍保持 fail-closed。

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
| H.265 | fail-closed，未移植 | 还需要 `open_gate_hevc.c`（`0xBB5600` 四槽换槽、编码器描述符、停止类、存储档位）与 `open_gate_view.c`；z63patch 记为实验性，4800x3200 模拟器 20 次中冻结 2 次 |
| H.264 | fail-closed，未移植 | z63patch 无此格式的 Open Gate 几何与编码器预留证据 |
| ProRes 422 HQ/422/LT/Proxy | 已接入（6K 5376x3584、4K 3840x2560，30/25/24p） | 原厂 422 码率表 6K 行最高 2.013 Gbit/s，全高 30p 约 2.38 Gbit/s，在原厂 RAW 行 4.998 Gbit/s 包络内；样本描述写入器读对象宽高，临时换高即可，不改模板字节 |
| ProRes RAW | 已接入 4K 全开与 6K 25p/24p；**6K 30p 关闭** | 原厂 RAW 码率表 6K 30p 行 4.998 Gbit/s，全高 6060x4040 帧按原厂每像素码率约 5.9 Gbit/s，高于原厂给该编码器分配过的最大码率，fail-closed；25p（约 4.9 Gbit/s）与 24p（约 4.7 Gbit/s）在包络内 |
| R3D NE | fail-closed，未移植 | 同上 |

## 未移植的安全件

- `open_gate_play.c`（回放 fit，17 个 class 站点 + setup/attr + film 分类器）：z63patch v0.2.0
  记录取景器回放 OG N-RAW 片段每帧越界约 390 KB，v0.2.1 才限制画面尺寸。移植前真机上不要
  回放 Open Gate 片段；回放其他原厂片段不受影响。
- `open_gate_af.c`（AF 区域/alias/zoom/显示）与 LV 3:2 蒙版：取景器/AF 仍按原厂 16:9 区域显示。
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

本轮结果：前像 271/271 窗口、126/126 站点通过；`tests.test_z63_item51`、
`tests.test_z63_fenestra_gate`（除基线即为红的 Round 5 HIF 缺字形项）、`tests.test_z63_services`
通过；z63patch 63 个几何站点与 C2.01 镜像逐字匹配（宿主产物 117 条路由）。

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
- AF/触摸坐标、实时取景 3:2 蒙版/录制边框与回放越界修复不在本轮改动内，仍需单独真机验证。
