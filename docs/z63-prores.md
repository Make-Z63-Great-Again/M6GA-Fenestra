# Z6III C2.01 ProRes 422 档位（独立 ProRes 线）

> 2026-12-23：3:2（Open Gate）录制已从本仓移除，下文提到它的地方只作历史记录。

本分支从 `ext/fenestra-v1-c201` 的 `2986507`（`port/z63-c201-v1`）开工，并已 rebase 到本地集成 `0c15162`（Open Gate 会话 + RAW 基座 + inventory 刷新；含色彩、GCSV 与普通 RAW 写入），分支为 `ds-native-prores/fenestra-v1`。行为基线沿用 12-10 的 Z63-Ultra `73f9c74`、Ultra `113b2cb`、fw-D `47c98e8` 与 Ultra `0a4ed88`；z63patch `9ccef10` 的 AGPL 源只在外部作为事实参考，不复制、不链接。N-RAW 不在本分支内；R3D NE 的原生站点核对见 [z63-r3d-ne](z63-r3d-ne.md)，预拍只列下一段可执行入口。

## 原厂路径

| 项目 | C2.01 入口 | 当前行为 |
| --- | --- | --- |
| 文件类型 | getter `0x41006700` / setter `0x403FFCD4`，键 `0x06000F06`，ProRes `4` | `STATUS` 经 getter 回读；`SET` 写后立即再读。 |
| ProRes Tone | 同 getter/setter，键 `0x06000F3D`，SDR `0`、N-Log `2` | 切到 ProRes 时保留合法 Tone；非法 Tone 回 SDR 并回读。 |
| 档位 | 模块行 `Z63_VIDEO_PRORES_422`：HQ / 422 / LT / Proxy | HQ 原生可用；422/LT/Proxy 仅在 G4 writer 前像可用且当前租约已激活 NCTG 时启用。 |
| 停止恢复 | `FX_RESOURCE_DETACH` / `FX_RESOURCE_PANIC` | 恢复首次 `SET` 前捕获的文件类型与 Tone，并回读；结果记录在 `prores_restore`。 |

`src/platform/z63_c201/prores.c` 只调用原厂 getter/setter，不写原始固件地址。`video_controls.c` 在同一个 `video_lock` 与本机 `video_revision` 下合并耳机音量与 ProRes 状态；`SET` 先校验调用者 revision、录像状态、Port 准入和可写位，再落到原厂设置接口。任何回读不一致返回 `FX_INTEGRITY`，写失败返回 `FX_IO`，录像中返回 `FX_BUSY`。

## 绑定所有者与停止恢复

ProRes 的首次成功 `SET` 记录实际 binding 所有者与 token；`DETACH`/`PANIC` 只有同一所有者、同一 token 才能触发恢复，其他模块的租约不能改写这项设置。`fx_z63_video_resource` 从 SDK 的 `resource` 分发接收 `owner/token/cookie`，不再只按 `owner` 猜测。

录像中（`0xA03D857E0 != 0`）的 `DETACH`/`PANIC` 不在原厂 stop/release 之前写设置：Port 清除所有者绑定，保留捕获的 type/tone 与 `prores_pending`；状态查询在 movie state 回到 0 后重试原厂 setter 并回读。恢复成功清空 `prores_captured/pending/owner/token`；失败保留捕获供重试，不伪造干净 detach。宿主 fixture 覆盖非所有者 detach、录像中 defer、idle 重试与 panic 恢复。

## G2/G4 与 writer FourCC

原厂 `MovieFileType=4` 只有一条 HQ 路径。422/LT/Proxy 需要 G4 writer 同时改写三处：录制起始块的 type 字段 `0xA03324DF4`、MOV sample description `0x42B7145A`、以及 NCTG class。外部 AGPL `native/arm_time/groups/prores.c` 的对应关系为：

| grade | FourCC | 说明 |
| --- | --- | --- |
| 0 HQ | `apch` | 原厂接受路径 |
| 1 422 | `apcn` | 需 writer 改成 `apch` 才被原厂 parser 接受 |
| 2 LT | `apcs` | 同上 |
| 3 Proxy | `apco` | 同上 |

`tests/verify_z63_prores_fourcc.py` 在精确 C2.01 EG 上核验 `apch` sample description、`0x40CEB2C0` 的 FourCC 读取 BL、`0x40CEB330` 的 `apch` 接受比较、Tone/文件类型行、以及 AGPL writer 的 FourCC/速率/名称表。结果写入 `fourcc-consistency.json`。writer 钩子未链接进本 Port，因此本分支只启用 HQ；这是“先确认一致，再启用”的门槛，不是探针假成功。

原厂写入器三个入口和逐档描述符已在 `fourcc-consistency-45.json` 中固定：

| 入口 | 原厂位置 | 逐档结果 |
| --- | --- | --- |
| 起始块 type | `0x40D22B7C` → `0x40D220D4`，store `0x40D22AE4`，输出字 `0xA03324DF4` | HQ 保留 0；422/LT/Proxy 写 1/2/3 |
| MOV sample description | `0x40CEFD38` → `0x40CE5C60`，模板 `0x42B7145A`，86 B | `apch/apcn/apcs/apco`；名称长度 19/16/19/22；名称表固定 |
| NCTG class | `z63h_nctg_class_g4`（file type 4、class 0） | 仅 HQ 置 1；其余保持 0 |

速率为 220/147/102/45（分母 220），起始块与 sample description 的逐档 SHA-256 在 JSON 中。Type/Tone 本身四档共用 `MovieFileType=4`，Tone 走 SDR/N-Log 页面；差异只在 writer 的描述符与 type 字段。没有 G4 钩子时，422/LT/Proxy 即使写 type/tone 也不会被原厂 parser 接受为对应 FourCC，因此保持关闭。

`src/platform/z63_c201/prores_writer.c` 已实现三处 writer 的纯编辑核心：起始块 type 值、86 B MOV sample description、NCTG class 与 FourCC 替换。`tests/test_z63_prores_writer.py` 逐档验证 `apch/apcn/apcs/apco`、名称长度 19/16/19/22、type 0/1/2/3 与 NCTG 1/0/0/0。实际 route wrapper 已安装到最终构建；422/LT/Proxy 只在 `prores_writer_ready`（前像可用）且 `prores_writer_active`（本租约已安装 NCTG）时启用。

writer Port 现由 `host/build_z63_card_port.py` 默认启用（设 `FENESTRA_Z63_PRO_RES_WRITER=0` 可回到旧的关闭候选）；候选构建安装两条可溯源代码路由和 NCTG 指针：`0x40D22B7C 0x97FFFD56 → fx_z63_prores_type_gate`、`0x40CEFD38 0x97FFD7CA → fx_z63_prores_template_gate`；NCTG 指针 `0xA02993530` 的 stock 前像是 `0x40707038`，在租约首次选择非 HQ 时换成 `fx_z63_prores_nctg_route`，租约退出（含同租约回退 HQ、DETACH/PANIC）恢复。`tests/verify_z63_prores_writer_routes.py` 核验前像和生成的 `.word`；`tests/test_z63_prores_writer_routes.py` 覆盖 type/template/FourCC/NCTG 适配器与 NCTG 指针安装/恢复。FourCC parser 路由 `0x40CEB2C0` 的 stock BL（`0x97FFEAD1 → 0x40CE5E04`）与 `apch` 比较字 `0x528C6D08` 已由 `tests/verify_z63_prores_parser.py` 记录；build-time 安装曾在 boot 死锁，规则是只在 boot 屏障完成、UI ready 后的首个 ProRes 租约安装，租约结束/关机恢复原 BL，运行时仍未启用。

### 租约激活与恢复

`prores_writer_ready` 只表示前像可用（attach 时的 `NCTG_SLOT` 为 stock 或本 Port），`prores_writer_active` 表示当前租约已安装 NCTG 指针。`fx_z63_prores_writer_route_available` 每次 `STATUS` 都复查活的 `NCTG_SLOT`，前像在 attach 后被改动就不再公布非 HQ 可写。空闲 DETACH/PANIC 先恢复 type/tone，再由 `fx_z63_prores_writer_restore` 把 `NCTG_SLOT` 放回 `0x40707038`、清 active；ready 保留，第二次会话可再次 install。同一租约内改回 HQ 时 apply 直接调用 writer restore，HQ 录制不会被 ProRes NCTG 改写；再次选非 HQ 会重新 install。录像中 DETACH/PANIC 返回 `FX_BUSY` 并保留 type/tone/NCTG；`fx_z63_record_release` 在 stock release 后调用 `fx_z63_prores_stop_drained`，movie state 回 0 时完成恢复，无需重开模块。install 前像不符/失败时 ready=0、active=0，非 HQ 不公布可写；SET 部分失败（type 成功、tone 失败）或最终 GET 不一致都走 `fail_apply`：回退已写设置，回退无法验证时保留 captured 并置 pending，下一次服务请求重试。CALL 在锁被占用时返回 `FX_BUSY`；DETACH/PANIC 与录音 release 的 drain 回调短暂自旋等待同一把 `video_lock`，拿不到时把请求者身份写入 4 槽 `prores_retire` 队列（只在空槽用 CAS 认领，owner/token 原子发布），由下一个持锁者逐条核验后才退休；队列满返回 `FX_BUSY`，Core 的 stop/panic 会保留租约（panic 不记 `panic_status`，detach 不释放 lease）以便重试。延迟的恢复用 `prores_deferred` 原子镜像发布：模块 worker 每轮和常驻 settings worker 的 `fx_z63_startup_maintenance` 都会调用 `fx_z63_prores_service`，最后一个模块退出或 panic 后仍能收尾，即使没有任何服务请求；恢复与新租约因此串行、不会互相覆盖。耳机音量不依赖 ProRes getter：ProRes 行读失败只隐藏该行，`STATUS` 与耳机 `SET` 仍然可用。

## 证据

- 宿主：`tests/z63_prores_fixture.c` 覆盖健康回读、HQ 类型/Tone 切换、旧 revision、录像忙、422/LT/Proxy 拒绝、停止恢复与再次选择；新增 DETACH 部分失败后 pending 重试、writer 租约 install/HQ 回退/二次会话/前像漂移、最终 GET 不一致回退、锁占用时 DETACH/drain 延迟、ProRes getter 失效时耳机独立，共九组分支（`test_z63_prores.py` 同时编译 `FX_Z63_PRO_RES_WRITER=1` 变体）。`tests/test_z63_r3d_ne.py` 在 stock EG 存在时核验 R3D NE 站点。
- 构建：Core `e49099dd…`；`0c15162` + 本轮修正的 writer Port 53,800 B `a4dba74f…`，37 条路由（含 Open Gate 27 条、writer type/template 两条与 GCSV 条件）；WLM `z63video.wlm` 8,360 B `8c835766…`（v2 绑定，含 ProRes 422 行）。
- QEMU：`out/fenestra-v1-next/prores/qemu-final-45/control.json`。原厂叶子读 `file_type=2`、`tone=0`；写 `4` 后回读 `4`，Tone `0→2` 回读一致；恢复 `2/0`。Port 级 `fx_z63_prores_read` 返回 `value=0/readable=1/writable=1`，`fx_z63_prores_apply` 后 `file_type=4`，`fx_z63_prores_restore` 后回到 `2`。Core `stage=8 result=0`，Port 已附着。
- QEMU（本轮 Port `ffdeb785…`）：`probe-route/route-prores-45-11a.json`。同一租约 422 → `grade=1/NCTG=0x401e3e30`，改回 HQ → `grade=0/NCTG=0x40707038`，再选 422 → `grade=1/NCTG=0x401e3e30`；idle detach → stock NCTG、`file_type=2`；第二次会话再选 422 成功；movie=1 detach 保留指针，movie=0 + `stop_drained` 后恢复。卡 `probe-route/card-45-11.raw` 只在 `card-ceef.raw` 的 53,792 B Port 槽原位替换，无 FAT 元数据改动。
- QEMU（Port `a4dba74f…`）：`probe-route/route-prores-45-14b.json`。`tick_*`：movie=1 DETACH 延迟，movie=0 后只调 `fx_z63_prores_service` 即恢复，0 次 CALL。`life_*`：SET 后 movie=1，调用 `fx_z63_worker_request_stop` 让最后一个模块 worker 退出（phase 3/STOPPED），此时仍 `file_type=4`/NCTG 保留；movie=0 后只调常驻 settings worker 的 `fx_z63_startup_maintenance`，读回 `file_type=2/tone=0/NCTG=0x40707038`，期间 0 次 CALL、无其他 worker。`release_*` 仍是 stock release gate 诊断（REC_FLAG=0、无真实录像节点）；正常电源/录像消费者停录回路未复现。一次早期运行在空闲 detach 后立刻 STATUS 返回 `FX_INTERRUPTED`（admitted 的 card-mounted 瞬时窗口），重跑 14b 完整通过，判为探针时序而非租约逻辑。
- 菜单回读：QEMU 读 `0xA028CB1D0` 描述符，`rows=0x43CB5B80`、`events=0x43CB5D38`、`count=10`、HQ 行 id `0x31B9`；这是原厂 10 行基线，13 行扩展（新增 11821/11822/11823）未在本分支启用。
- FourCC：`fourcc-consistency-45.json` 的 `grade_table` 给出四档 sample description SHA-256、名称长度、起始块 type、NCTG class 与速率分子。

## EL0 WLM 验证

普通 EL0 WLM 已用回归组阳性对照的成功启动工件通过：`regression/inputs/snor-color-pc.bin` + `regression/probes/prep_card_regression.py` 生成的私有 raw 卡（`prores-card.raw`，含 `FENESTRA/S_236BBD.0` 与 `z63video.wlm`）。机器参数沿用 `color-priorcard`：`lens=on,nand=fenestra-v1-full/assets-qemu/z63color/linux-fixture.img,li-image=.../li2010_0201i0.bi,cpu3-entry=0xa07800000,snor-user-save=on,mcu-keys=power=on:mode=M:lever=video`。

`qemu-el0-pos/control.json` 与 `qemu-el0-pos2/control.json` 两次运行一致：`core_return stage=8/7, result=0`；`prores_module owner=0xa1752aab0, token=0x1000000010001`；行 `control=3, revision=3`；原厂 `file_type=2, tone=0`；模块 SET `control=1, value=0, result=0` 后 `file_type=4`；STATUS `revision=2, readable=66, writable=2, grade=0`；同一 owner/token 的 detach `result=0` 后 `file_type=2`。该证据对应服务构建 `8e16499c…`；当前 `72ec8135…` 只多链接 writer 编辑核心，服务路径相同。

`probe-route/route-prores-ceef1.json`（ceefbc8 + `prores-45-10`）：

- HQ 经 UI 事件 SET `value=0` → STATUS `rev=2/r=66/w=2/grade=0`；同一 owner 直接 Port 422 → `rev=3/r=66/w=2/grade=1`；idle detach 后 `NCTG=0x40707038`、`file_type=2`。
- 第二次会话直接 SET 422 → `rev=5/r=66/w=2/grade=1`、`NCTG=0x401e3e1c`；detach 后 `NCTG=0x40707038`、`file_type=2`。
- 录像模拟（movie=1）DETACH：`file_type=4`、NCTG 保留；movie=0 + `fx_z63_prores_stop_drained` 后 `file_type=2`、`tone=0`、`NCTG=0x40707038`。

`probe-route/route-prores-45-11a.json`（ceefbc8 + 租约修正，Port `ffdeb785…`）用同一卡槽与 dispatch 返回点复跑：`published=true`、worker `entered=1`；UI 事件 HQ `rev=2/r=66/w=2/grade=0`；直接 Port 422 `rev=3/grade=1`、`NCTG=0x401e3e30`；同租约改回 HQ `rev=4/grade=0` 且 `NCTG=0x40707038`（本轮修正的直接证据）；再选 422 `rev=5/grade=1`；idle detach 后 `NCTG=0x40707038`、`file_type=2`；第二次会话 422 `rev=7/grade=1`；录像 defer 与 drain 恢复与上一轮一致。

最终含 writer route 的 Port（`prores-45-9`，53,784 B，`6fe08b7e…`，37 路由）用 `raw/qemu-awake` 的洁净卡 + dispatch 返回点复跑，`probe-route/route-prores13.json` 与 `route-prores17.json`：

- WLM 发布 10 个控件；ProRes 行 `id=3, kind=4 (CHOICE), flags=3, option_count=4`。
- 经 Core `fx_ui_route_observed` 的 **UI 事件**注入（非直接 Port 请求）返回 0；模块随后发 SET `control=1, value=0, result=0`，`file_type=4`；STATUS `revision=2, readable=66, writable=2, grade=0`。
- 同一 owner 的 **直接 Port 请求**再选 422：SET `control=1, value=1, result=0`，STATUS `revision=3, readable=66, writable=2, grade=1`，`file_type=4`；随后 detach `result=0`，`file_type=2`。
- 这证明最终 writer Port 的 ProRes 行事件、HQ 选档、422 选档、归属与退出恢复；实际录制 FourCC/描述符由宿主 route fixture 与静态 writer 表闭合，真实录像仍是机身门槛。

## 仍缺

1. 逐档录制核对 `apch/apcn/apcs/apco`、码率、时间估算和回放；NCTG 指针的真实录制调用与 parser 路由的 playback 解析仍待验。
2. 适用重启回读：用 `snor-user-save=on` 做两段启动，确认 `0x06000F06/0x06000F3D` 的持久化；本次探针在 Core 返回点注入后退出，未走原厂关机保存。
3. R3D NE：原生实现来自 Z63-Ultra `73f9c74`（`core/r3d_ne`，26 个 stock 站点并接入 RAM-only writer 安装器）；本轮已核验 stock 前像、零洞、回退契约与 N-RAW 组合（`tests/verify_z63_r3d_ne.py`、`r3d-ne-sites-73f9c74.json`），运行时默认关闭，见 [z63-r3d-ne](z63-r3d-ne.md)。
4. C15/C30 预拍：G11、`0x06000502`、半按历史帧与 NEF/JPEG 配对写者未接入；下一步先验证 G11 live 与原厂半按事件，再动写者。
5. 实体机、实卡与真实录像键不在本分支范围。

## 许可

Fenestra SDK 与运行时按仓库 `LICENSE`（PolyForm Noncommercial 1.0.0）与 `EXCEPTIONS.md` 使用。z63patch 的 AGPL-3.0-only `prores.c` 仅作为只读事实参考，未复制进本树、未链接进 Port。
