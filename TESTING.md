# Z6III C2.01 Fenestra 集成测试包说明

本包把 FN3、SDR-J/HEIF、C60/C120 RAW 预拍、格卡保护、宽画幅、陀螺仪侧车、DevTool、去雾、R3D NE、拔卡保护、Log3G10/S-Log3 与 N-RAW Open Gate 合成到同一张卡包中。所有新增功能默认关闭，由测试者在相机菜单中按需开启。

安全边界：本包只更新存储卡上的 `FENESTRA\` 文件，不包含相机固件，也不指导刷写固件、Flash、NOR、NAND 或 NVM。不要用电脑直接修改相机内部存储；不要执行任何固件升级或写入机身存储的测试。实体卡由维护者写入，测试者只读拷贝诊断和成片。

## 安装与首次开机

1. 维护者备份整卡内容，尤其是 `FENESTRA\FN3.CFG`、`FENESTRA\GATE.CFG`、`FENESTRA\DIAG.TXT` 和已有照片视频。
2. 把本包的 `FENESTRA\` 合并复制到已装好 Fenestra 卡启动加载器的存储卡根目录；写入时跳过包内 `FENESTRA\FN3.CFG`，保留主人卡上原有的 FN3 分配。不要用包里的文件去删除卡上已有的 `GATE.CFG` 或 `DIAG.TXT`。
3. 插卡开机，等待 APP_READY 后再操作菜单。首次进入 `Setup > Fenestra Z63-Ultra` 时总开关应为「关闭」；先做普通拍照/录像/回放冒烟，再打开总开关和对应分项测试。

本包不包含固件镜像；卡启动加载器的安装与升级由维护者按 AnyZCam/ZFlashKit 流程单独处理。

## 通用开关与诊断

- 打开总开关：`Setup > Fenestra Z63-Ultra > Fenestra 总开关`，切到「开启」。
- 分项菜单：同一页下有「照片功能」「视频功能」「对焦与模型」「系统与调试」四个分类，进入分类后逐项开启。
- 读诊断：关机后取卡，用电脑只读拷贝 `FENESTRA\DIAG.TXT`。不要修改、覆盖或删除该文件；下一次开机或拍片后相机会更新它。首行 `diag_step=0` 表示本次写出成功；`diag_step=1` 卡未挂载、`3` 内容超长、`4`/`5` 打开或写入失败、`6` 回读不符、`8` 改名失败。文件不存在时，用 DevTool 读桥日志里的 `DIAG store failed at step N` 行，并回报 N 和 `boot app_ready` 行是否出现。
- 测试新功能前记录当前菜单路径和选项；测试结束后把对应分项和总开关关回去，重启确认恢复原厂行为。

## 逐项测试

### 1. FN3 自定义键

开关：FN3 不需要总开关；`FENESTRA\FN3.CFG` 默认为 1 字节 `0`（关闭），写卡时必须保留卡上已有文件。

1. 进入 f2、f3、g2 的「自定义控制」，确认有 FN3 行；查看 DIAG 首次应为 `fn3_cfg=0`、`fn3_applied=0`。
2. 在任一页面给 FN3 分配一个可见功能并保存，重启确认分配仍在；按一次 Fn1、一次 Fn2，再同时按 Fn1+Fn2，确认单键保持原功能、组合键触发 FN3。
3. 只读复制 `FENESTRA\DIAG.TXT` 和 `FENESTRA\FN3.CFG`，记录 `fn3_cfg`、`fn3_cfg_valid_mask`、`fn3_applied`、`fn3_save_count`、`fn3_save_rc`。测完可恢复默认关闭后重启确认回原厂。

### 2. SDR-J / SDR HEIF

开关：总开关 + `照片功能 > 照片画幅与格式`。

1. 用普通静止照片模式，关闭连拍、预拍和 RAW；先选 Tone HLG，再回到 Tone 选 SDR-J，确认页面能返回且不卡住。
2. 进入 SDR-J 子页选 HEIF 拍一张，确认卡上新增 `.HIF` 且相机可回放；再改选 JPEG 拍一张，确认新增 `.JPG`。两类各拍 3 张。
3. 只读复制 `DIAG.TXT` 和这几组成片；记录 `tone_set_rc`、`tone_readback`、`sdr_result`、`sdr_heif`、`sdr_route_ready`、`ctx_callbacks`、`ctx_combo`、`ctx_mode`、`sdr_effective_mode`。卡住或无 `.HIF` 立即停测。

### 3. C60 / C120 RAW 预拍

开关：总开关 + `照片功能 > 高速连拍 RAW`。

1. 设 C60、RAW+JPEG、RAW 记录 HE★；半按对焦约 1 秒后全按拍一组，再切 C120 重复一次。
2. 回放确认 NEF+JPG 成对，NEF 可用 NX Studio 打开，张数符合预拍设置。
3. 只读复制 `DIAG.TXT` 和一组 NEF+JPG；查看 `raw_pc` 行的 `release`（C120/C60 应为 4/5）、`quality`、`compression`、`hsfc`、`pc_admit`、`pc_refuse`、`pc_refuse_why`、`ring_used`。`pc_refuse>0` 时停止并回报。

### 4. Safe Format 格卡保护

开关：总开关 + `系统与调试 > 格卡保护`（默认关闭）。

1. 只在已备份的测试卡上测试：先在 A 槽卡的 `A:\DCIM\` 放几个测试文件，进入相机 A 槽「格式化存储卡」。
2. 用电脑只读检查：`A:\FENESTRA\` 必须完整，`A:\DCIM\` 存在且为空（或只剩相机新建的空目录）。
3. 只读复制 `DIAG.TXT`，查看 `safe_format=<on>:<hits>:<passes>:<intercepts>:<errors>:<last_status>`，期望 `intercepts>=1`、`errors=0`。若 `FENESTRA` 被删，立即停测并回报。B 槽不在此保护范围。

### 5. 宽画幅 2.39:1 / 65:24

开关：总开关 + `照片功能 > 照片画幅与格式`。

1. 进入原生照片「影像区域 / Choose image area」，确认多出 `2.39:1` 和 `65:24 (XPan)`；从 3:2 切到 2.39:1，再测 65:24。
2. 确认菜单有勾选、LiveView 上下遮幅/取景变窄；拍 SDR JPEG L 与 HEIF，检查输出尺寸为 6048×2528（2.39:1）或 6048×2232（65:24，尾行可能按 MCU 补齐到 2240）。
3. 切回 FX/DX/16:9/1:1 或重启再拍，确认恢复原厂；只读复制 `DIAG.TXT` 和样片，记录 `wide_routeb_preimage`、`wide_liveview`、`wide_af`、`wide_geometry_record`、`wide_shot_record`、`wide_encoder_config`、`wide_snor_descriptor`、`wide_failed_stage`、`wide_rollback`、`wide_roi`。

### 6. 陀螺仪侧车 `.gcsv`

开关：总开关 + `系统与调试 > 陀螺仪导出`。如 WonderLantern 里出现「陀螺仪导出」页，确认「自动导出」为开。

1. 等 APP_READY 后查看 DIAG：`gyro_gate_enabled=1`、`gyro_app_ready=1`、`gyro_route_installed=1`、`gyro_hook_armed=1`、`gyro_module_loaded=1`。
2. 录一段带运动的视频至少数秒，正常停止；不要拔卡或断电。确认视频同目录出现同名 `.gcsv`（例如 `clip.MOV` 对应 `clip.gcsv`），且没有残留 `.tmp`。
3. 用 Gyroflow 导入 `.gcsv` 和视频，确认可读、时间轴合理；只读复制这对文件和 `DIAG.TXT`，记录 `gyro_video_start_events`、`gyro_video_end_events`、`gyro_samples`、`gyro_rows`、`gyro_clips_done`、`gyro_open_rc`、`gyro_write_rc`、`gyro_close_rc`、`gyro_commit_rc`、`gyro_recording`、`gyro_last_error`、`gyro_path_captured`。

### 7. DevTool USB 调试桥

开关：总开关 + `系统与调试 > 只读调试桥`；只读测试保持 `卡写入 Card write` 为关闭。

1. 等 APP_READY 后开启只读调试桥，USB 连接电脑；在带 `host\fenestra_devtools.py` 的 Fenestra 仓库运行 `python -B host\fenestra_devtools.py doctor`、`list`、`read-all --output out\card-read`。
2. 读 `doctor` 结果确认 `protocol_v2`、`preimage_ok`、`debug_enabled`、`module_attached`、`gate_master`、`gate_debug_bridge` 通过；`write_permission` 为 false 是卡写入保持关闭的预期结果。
3. 断开 USB 再重新连接，重跑 `doctor`；只读复制 `DIAG.TXT` 和命令输出，记录 `debug_loaded`、`debug_phase`、`debug_attached`、`debug_enabled`、`fdbg_protocol`、`fdbg_job_sequence`、`fdbg_job_pending`、`fdbg_job_completed`、`fdbg_job_result`、`fdbg_job_ready`。

### 8. 去雾（Route B）

开关：总开关 + `照片功能 > 去雾`。该行每按一次循环切换：关 → 低 → 中 → 高 → 关；第一次开启为低档。

1. 同一场景、同一曝光、同一构图，先保持「关」拍一张；再依次切「低」「中」「高」各拍一张。
2. 比较四张成片，确认高低档有可见差异且关闭后恢复正常基线，不出现死机或自动回滚。
3. 只读复制四张成片和 `DIAG.TXT`；记录 `dehaze`、`dehaze_preimage`、`dehaze_provider`、`dehaze_error`、`dehaze_route`、`dehaze_strength`（关/低/中/高对应 0/1/2/3）。若 `dehaze_preimage=fail`、`dehaze_error` 非 0 或开关自动回滚，停止并回报。

### 9. R3D NE 录制

开关：总开关 + `视频功能 > R3D NE 录制`，新增分项默认关闭，必须显式开启。只有 APP_READY、录像空闲且原厂前像检查通过时才会在 RAM 中安装 writer；不要在前像失败或录像中强迫开启。

1. 等 APP_READY 且未录像时，确认 `视频功能 > R3D NE 录制` 可见且默认关闭；先看 DIAG 应为 `r3d_state=0`、`r3d_written=0`、`r3d_pending=0`。空闲时打开总开关和 R3D NE 分项，期望变为 `r3d_state=2`、`r3d_written=1`、`r3d_pending=0`、`r3d_last_result=0`。
2. 打开原生视频文件类型页，确认 R3D NE 行只在 writer 已安装后出现；选择后确认只保留 SDR 阶调，录一段至少数帧后正常停止，确认卡上生成 `.R3D` 文件。
3. 只读复制首段 `.R3D` 和 `DIAG.TXT`，记录 RED 工具或第三方解码器能否打开（不预设兼容），并检查 BMFF 中 `stsd` 含 `NR3D`、每帧长度/偏移与 `mdat` 一致。空闲时关闭 R3D NE，确认文件类型选择恢复启用前值且诊断显示恢复结果；重启再确认状态回到 stock、无残留 writer。

### 10. 拔卡与插回

开关：无需新分项；保持总开关开启即可验证运行中拔卡保护。

1. 开机等 APP_READY，先拍一张/录一小段确认相机正常，然后在不读写时拔出 A 槽存储卡。
2. 确认出现原厂无卡提示，菜单和按键仍可操作，不死机；随后把卡插回 A 槽，确认出现原厂挂载提示并恢复正常拍照/回放。不要拔电池，不要强制断电。
3. 只读复制插回后的 `DIAG.TXT`，记录 `media_removed`、`media_epoch`、`card_io_rejected`、`first_media_error`、`workers` 的变化（拔卡期间 `media_removed` 应锁存为 1，插回后归 0，`media_epoch` 递增）。若死机或必须拔电池，记录屏幕状态并回报。

### 11. Log3G10 / S-Log3 与卡上 3D LUT

开关：`视频功能 > Log 格式`、`视频功能 > Log/View Assist`、`视频功能 > 自定义 3D LUT` 三项均默认关闭；确认总开关与这三项的初始状态后，只开启本次要测的功能，测完关回。LUT 按当前 Log 隔离扫描 `FENESTRA\LUTS\NLOG`、`FENESTRA\LUTS\SLOG3`、`FENESTRA\LUTS\LOG3G10`；不要把不同 Log 的 `.cube` 混放。`LOG3G10` 目录随包附带 RED LUT；`NLOG`、`SLOG3` 可按目录内说明放入自己的有效 `.cube`。

本版（基线 9085628 之上）只换了**曲线**：两种自定义 Log 都走原厂 N-Log 载体（`tone=2`），六槽主曲线和第七槽被换成 Log3G10 或 S-Log3 的 229 点表。**色域没有转换**：录到的仍是 N-Log 的 BT.2020 原色，不是 REDWideGamutRGB，也不是 S-Gamut3.Cine；MOV 里的 `colr` 仍是原厂的 `1/1/0`。不要把它当成 RWG/S-Gamut3.Cine 素材去套 LUT，套 RED/Sony 官方 LUT 会偏色。菜单名 "Log3G10"/"S-Log3" 只指曲线。以上全部是静态证据，未经真机验证。

1. 保持相机原设置不变，先选一个与默认状态明显不同的原厂 View Assist 选项并记录当前值。打开扩展总开关和 `Log 格式`，视频菜单进入 H.265 10-bit（`视频文件类型` = MOV H.265 10-bit）。Log3G10/S-Log3 只在 H.265 10-bit 和 ProRes 422 10-bit 下生效；SDR、HLG 和 N-RAW 不变。
2. 在 `Log 格式` 选 Log3G10，录一段短片段并正常停止。画面应是灰、低对比的 Log 画面。
3. 关机取卡，只读复制 `FENESTRA\DIAG.TXT`。确认 `diag_step=0`、`log_type=2`、`tone=2`、`tone_key=0x06000F3E`、`tone_read_ok=1`、`tone_write_ok=1`、`log_selected=1`、`log_detect=2`。
4. 用 ffmpeg 抽一帧看亮度分布（full range，10-bit 码值 0..1023）。判定：画面最暗处（镜头盖或黑物体）亮度应在 **Log3G10 约 94、S-Log3 约 95** 附近（±6），不能再是 0；18% 灰卡对焦平面应约 **341（Log3G10）/ 420（S-Log3）**；90% 反射率白卡应约 **494 / 598**。三者都对才算曲线生效。原厂 N-Log 的黑位实测约 127（12.4%），若黑位仍在 127 附近、灰卡明显高于上表，说明仍是 N-Log 曲线，回报 `log_detect` 和 `gamut_probe` 行。
5. 切到 S-Log3 重复第 2–4 步：确认 `log_type=1`、`tone=2`、`log_detect=1`，黑位/灰卡/白卡按上表 S-Log3 列。
6. 切回 N-Log 录一段：`log_type=0`、`log_detect=0`、`gamut_probe=none`，黑位回到约 127，与原厂 N-Log 一致。再关闭 `Log 格式` 分项并重启，再录一段确认与原厂相同。普通 N-Log 用户不受影响。
7. 找一段有饱和红、绿、蓝的景物（色卡最好）分别用 Log3G10 和 S-Log3 各录一段，只读回传成片；这三段用于核对色域方向，本版不预期颜色与 RWG/S-Gamut3.Cine 一致。
8. 在 `FENESTRA\LUTS\LOG3G10` 放一个有效 `.cube`（包内已带 RED LUT），重新扫描并选中它，依次测试 `MONITOR`、`BURN`、`BOTH`、`OFF`，每档录一小段。确认监看只在 `MONITOR`/`BOTH` 生效，烧录只在 `BURN`/`BOTH` 生效；记录 `lut_selected`、`lut_active`、`lut_generation`、`lut_route`、`va_native` 和 `lut_error`，任一非零 `lut_error` 立即记录并回报。
9. 每次切回 `OFF` 后确认此前记录的原厂 View Assist 精确值恢复，且用户显式选择未被 LUT 预览覆盖。再对 S-Log3 用 `FENESTRA\LUTS\SLOG3` 内的 `.cube` 重复第 8 步。
10. 切到 N-Log 并用 `FENESTRA\LUTS\NLOG` 内的 `.cube` 验证目录隔离；切换 Log 后不应误用其他 Log 目录的 LUT，错配的旧恢复项应隐藏或回退到原厂标签，记录菜单表现与 `lut_*` 字段。
11. 关闭自定义 3D LUT，再重新开启并重启；APP_READY 后确认保存的 LUT 状态恢复，同时用户显式 View Assist 值保持不变。再次记录 `lut_selected`、`lut_active`、`lut_generation`、`lut_route`、`lut_error`、`va_native`、`va_native_ok`。
12. 切到 ProRes 422 10-bit，分别选择两个自定义 Log，确认 `tone=2`、`log_detect` 与所选一致。真机观察必须单独记录，不能以宿主夹具或 QEMU 结果代替；测完关闭各分项并重启，确认回到原厂菜单、Log 与 View Assist 行为。

DIAG 里 `gamut_probe=` 这一组只读字段（开自定义 Log 后才有，N-Log 下为 `none`）：`nlog`（应为 1）、`idx`（应为 2 = N-Log 档）、`cct_idx`、`gain_idx`、`cfg`，以及 `gamut_row0..3`、`gamut_cct`、`gamut_gain` 的原始 int16 和每行的 `rsum`/`csum`（行和/列和）。请原样回传这几行：它们决定固件矩阵的行/列向量约定，是下一步做色域替换的依据。`gamut_probe=none` 而日志里有 `boot app_ready`，说明 `Log 格式` 没有真正生效。

### 12. N-RAW Open Gate

开关：总开关 + `视频功能 > N-RAW Open Gate`；该新增开关默认关闭，必须显式打开，一键全开不会自动打开它。仅 N-RAW 支持 Open Gate；H.265、H.264、ProRes 422 HQ、ProRes RAW、R3D NE 均保持 fail-closed，不应出现 Open Gate 选项。

1. 打开开关前确认 `N-RAW Open Gate` 为关闭、帧尺寸为原厂选项。打开后进入 `视频记录 > 帧尺寸/帧速率`，确认只新增 6K `6048x4032` 和 4K `4032x2688` 的 30p、25p、24p；50p/60p 不支持，不应出现或应不可选。若不是 N-RAW 文件类型，确认原厂页面与选项不变。
2. 在 N-RAW 下分别录 30p、25p、24p 的 6K 和 4K 各一段，共 6 段；每段确认能正常开始、稳定录制并正常停止，不冻结、不自动回滚。
3. **不要在相机取景器回放 Open Gate N-RAW 片段**：回放修复尚未移植，现有 z63patch v0.2.0 记录每帧约 390 KB 越界风险。要检查成片时关机取卡，用电脑或 NLE 读取；需要机内回放时先停测并回报，等待后续回放修复。
4. 用电脑/NLE 逐段确认实际文件几何分别为 6048×4032（6K）与 4032×2688（4K）且帧率正确。记录主文件、代理文件和元数据中的实际尺寸；NCTG 高度/proxy/crop 与代理 SPS 修正未接入，若代理或元数据不一致，保留原文件并回报。
5. 确认实时取景/AF 仍是原厂 16:9 分区：3:2 蒙版和 Open Gate AF 尚未移植，不应把显示变化误判为 AF 已支持。测试完毕关闭 `N-RAW Open Gate` 和总开关，重启确认恢复原厂帧尺寸、录制与显示行为；若冻结或尺寸错误，记录具体帧率、6K/4K、菜单路径并只读回传 `DIAG.TXT` 与成片。

## 出问题回传什么

优先只读复制 `FENESTRA\DIAG.TXT`；它记录了各功能的开关、路由和错误字段。其次回传：

- 出问题的准确菜单路径、操作顺序、发生时间、卡槽（A/B）、卡格式（exFAT/FAT32）和是否重启过；
- 相关原始文件：`.HIF`/`.JPG`、成对 NEF+JPG、`.MOV` 与其同名 `.gcsv`、`.R3D` 首文件、Log/Open Gate 测试成片及对应 `.cube`；
- DevTool 的 `doctor`/`list`/`read-all` 命令输出与报错文字；
- 如涉及 FN3，附只读复制的 `FENESTRA\FN3.CFG`；不要发送与问题无关的个人照片视频。

不要在回传前删除 `DIAG.TXT`、清空卡或执行格式化来“恢复”；先把诊断和样片保留下来。
