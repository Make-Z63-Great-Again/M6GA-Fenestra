# C2.01 卡槽写盘链与录像落卡断点

静态反汇编对象：原版 C2.01 EG `<stock-image.bin>`，SHA-256 `<stock-image-sha256>…9fe87`，88,830,365 B，文件偏移 = VA − `0x40160000`。
工具：`tools/z63dis/z63dis.py`（capstone；`movk_refs_to` 是为本镜像补的 MOVZ+MOVK 绝对地址扫描，ADRP 扫描在这个 BSS 上零命中）。
本轮没有起 QEMU、没有真机、没有刷写；"QEMU 边界"一节引自模型源自述与既有 qemu.log。

## 结论

录像码流落卡只有一个物理通道，固件功能完整。此前 QEMU 只能宿主替身，断点不在 CMovieFileService，而在 SD HAL 之下：模型把 DMA 模式判为全部不可用，传输被迫走 PIO，而 PIO 循环依赖的 Buffer Data Port 被模型双向拒绝，写事务失败，`card.write` 返回错误。

## 真实写盘链（已逐段核对指令）

| 层 | 地址 | 作用 |
| --- | --- | --- |
| 写包装 | `0x402E37E0` | `card.write(op 8)`，构造 0x118 B 请求：`[8]=1,[0x114]=op,[0xf0]=slot,[0x38]=handle,[0x40]=buf,[0x48]=len,[0x50]=*written,[0x110]=result`。全镜像 274 个调用点（码流、THM、LOG、设置文件全部经此） |
| 分派器 | `0x402E34C0` | 按 `req[0xf0]` 选槽；`sem_wait` → `memcpy` 0x118 到槽缓冲 `0xA02FB5CD8/0xA02FB5DF0` → 置标志 → 锁 → `0x40D32618` 等完成 → 返回 `buf[0x110]` |
| 文件服务任务 | 入口 `0x402E23A0(slot)`，任务名 `FILSVSM1/2` | 由 `0x402E21E0` 以 `0x40C00204(mbx, entry, prio=1)` 创建；`rcv_mbx` 后按 `req op` 查跳转表 `0x42114562`（33 项，目标 = `0x402E23F4 + e*4`） |
| op 8 臂 | `0x402E26DC`，`BL` 站点 `0x402E2704` | `0x402E4000` 取请求 → `0x402E6474(slot, buf, len, &written, 0)` |
| 文件写实现 | `0x402E6474` | 锁 `0xA02FB6080` → 循环 `0x40906078` 直至写满或错 |
| exFAT 写 | `0x40905DE8` | `0x40905A1C` 定位 → `0x40909314` 簇分配 → 簇写 |
| 簇写循环 | `0x402E45FC` / `0x402E49C8` | 按簇边界拆成 kind 0/2/3 块（缓冲表 `0xA02FB5C38 + slot*0x38`，每槽 3×0x18 B） |
| 块原语 | `0x402E4D60(req, buf, len, &done, flag, kind)` | `0x40D32D00(0x38/0x20)` 取块缓冲 → SD HAL |
| SD HAL | `0x4029B834` DMA 模式判定（SDH40 HC1 `0x17828240` 掩码 `0x101100000000`）；`0x402A2F88` 写保护探测（Present State `0x17828304` bit15）→ `0x402A2BF0` 写事务 | PIO 循环 `0x402A3324` / `0x402A3670` 走 Buffer Data Port `0x17828230` |

请求控制面（供会话门控参考，未接入路由）：录像请求 `0x40F8D514(op, arg)`，跳转表 `0x42B0C71A`，发 mailbox 并等完成 `0x40D32678(0xA03D85618, op, 0, 0x2710)`；movie state `0xA03D857E0`（写点 `0x40F8CC2C`、`0x40F8E4E8`；stop handler `0x40F8E518` 置 3）；PTP start `0x40F8E328` / stop `0x40F8E518`；录像键 family 2 入口 `0x41013384`。

## 名字表不是切入点

`MOVRAEV1/MOVRAMX1/MOVSRCY1/MOVRFEV1/MOVRFMX1/MOVRFFL1/MOVRWEV1/MOVSRCY2` 在 `0x42B71D08..`，`MOVCSEV2/MOVCSEV1/MOVCSFL1/MOVCSMX2/MOVCALM1` 在 `0x42B650F0..`，`CMovieFileService`(B) / `CMovieRecordService`(5) / `CProResRecordService`(6) 在服务类名表 `0x454F49A4`。全镜像 ADRP+ADD/LDR 与 ADR 零引用——它们是诊断/符号名，不是可挂的代码。
`0x454F5A60..` 的 `CARDPS0/CARDPS1/MOVCS_E/D/S/PROCS_E/D` 是 `{name[12], attr, prio, stack}` 任务属性记录，没有入口指针。

## QEMU 断点

`hw/arm/nikon-z63-storage.h` 自述：caps stub `0x00000000`（PIO only，无描述符引擎），"Buffer Data Port refused both ways. A write would make the firmware believe data left the host"，UHS-II 无链路。既有 `qemu.log` 第 2 行 `Z63_STORAGE_CAPS_STUB … caps[31:0]=0x00000000 (PIO only…)` 是同一事实；该 run 的 `argv.json` 甚至没有 `cfexpress=on`。
因此 `0x4029B834` 对所有 DMA 模式返回不可用，PIO 写事务 `0x402A2F88→0x402A2BF0` 失败，错误码沿 `[x19+0x110]` 回传到 `card.write` 调用者。`PTP-RECORD-ENTRY.md` 的 `scene.mov` 只是宿主模型 sink。

这是模型边界，不是固件缺陷，Port 侧无法"修复"；Port 能做的是受控门控与写盘追踪，让真实卡上的第一次落卡可观测、可 fail-closed。

## Port 侧接线（本分支）

- `src/platform/z63_c201/movie_trace.c` + `movie_trace_routes.S`：路由门替换 `0x402E2704`（`BL 0x402E6474`，原字 `0x94000F5c`）。只在 Fenestra 总开关 ON 时计数（`writes/bytes_lo/errors/last_result/first_write_movie_state/write_while_recording`），参数原样传给 stock 写，结果原样返回。总开关 OFF 时只调 stock 写。
- ProRes 422 安全门控：基线 `fx_z63_prores_read/apply` 与四个 writer 路由（type/template/fourcc/NCTG）只看 `prores_writer_ready/active`，不看总开关。本分支补上总开关：OFF 时行不可写、SET 返回 `FX_CAPABILITY`、路由透明；`fx_z63_prores_master_off` 在总开关关闭/恢复出厂时还原 stock 类型（录像中保持 captured 并置 deferred，不改录像中的文件类型）。
- 前像：`host/z63_item51_preimages.py` 新增 5 个代码窗口（`movie.task_entry/write_arm/dispatch/block_write/file_write`）与 1 个站点（`movie.write_arm`），SHA-256 对原版镜像计算，全在 stage-6 映射的 EG 代码区，`flags=0`。槽 mailbox `0xA02FB58B8/0xA02FB5928`、信号量、缓冲区是 BSS 运行时对象，无法哈希，不进窗口表。

## 未验证

- 真实 DMA 写盘、CFexpress 上实际落卡：未起 QEMU、未上真机。
- 路由门在卡槽任务上下文的实际开销与中断延迟：未测。
- Open Gate 几何修正：capricorn 分支 `J-X-C-Z/item51-open-gate-prores` @ `599e775` 已有 `opengate.c` 决策逻辑，本分支未引入（避免与该分支冲突）；引入时需在其 `og_active()` 上叠加总开关条件，该函数当前只看 `fx_z63_item51_opengate`。
