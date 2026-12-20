# Z6III C2.01 Fenestra 集成测试包说明

本包把 FN3、SDR-J/HEIF、C60/C120 RAW 预拍、格卡保护、宽画幅、陀螺仪侧车、DevTool、去雾、R3D NE 和拔卡保护合成到同一张卡包中。所有新增功能默认关闭，由测试者在相机菜单中按需开启。

安全边界：本包只更新存储卡上的 `FENESTRA\` 文件，不包含相机固件，也不指导刷写固件、Flash、NOR、NAND 或 NVM。不要用电脑直接修改相机内部存储；不要执行任何固件升级或写入机身存储的测试。实体卡由维护者写入，测试者只读拷贝诊断和成片。

## 安装与首次开机

1. 维护者备份整卡内容，尤其是 `FENESTRA\FN3.CFG`、`FENESTRA\GATE.CFG`、`FENESTRA\DIAG.TXT` 和已有照片视频。
2. 把本包的 `FENESTRA\` 合并复制到已装好 Fenestra 卡启动加载器的存储卡根目录；写入时跳过包内 `FENESTRA\FN3.CFG`，保留主人卡上原有的 FN3 分配。不要用包里的文件去删除卡上已有的 `GATE.CFG` 或 `DIAG.TXT`。
3. 插卡开机，等待 APP_READY 后再操作菜单。首次进入 `Setup > Fenestra Z63-Ultra` 时总开关应为「关闭」；先做普通拍照/录像/回放冒烟，再打开总开关和对应分项测试。

本包不包含固件镜像；卡启动加载器的安装与升级由维护者按 AnyZCam/ZFlashKit 流程单独处理。

## 通用开关与诊断

- 打开总开关：`Setup > Fenestra Z63-Ultra > Fenestra 总开关`，切到「开启」。
- 分项菜单：同一页下有「照片功能」「视频功能」「对焦与模型」「系统与调试」四个分类，进入分类后逐项开启。
- 读诊断：关机后取卡，用电脑只读拷贝 `FENESTRA\DIAG.TXT`。不要修改、覆盖或删除该文件；下一次开机或拍片后相机会更新它。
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

开关：总开关；在录像空闲时开启 R3D NE 分项（`视频功能` 或 WonderLantern 的「R3D NE」模块页）。若菜单里没有可用的 R3D NE 开关或提示不可用，保持默认关闭并连同菜单路径、DIAG 一起回报。

1. 等 APP_READY 且未录像时先看 DIAG：`r3d_state=0`、`r3d_written=0`、`r3d_pending=0`；开启后应变为 `r3d_state=2`、`r3d_written=1`、`r3d_pending=0`、`r3d_last_result=0`。
2. 在原生视频菜单把文件类型选为 R3D NE，录一段至少数帧后正常停止；确认卡上生成 `.R3D` 文件。
3. 只读复制首段 `.R3D` 和 `DIAG.TXT`，并记录 RED 工具或第三方解码器能否打开（不预设兼容）。空闲时关闭 R3D NE 再重启，确认状态和文件类型选择恢复原厂。

### 10. 拔卡与插回

开关：无需新分项；保持总开关开启即可验证运行中拔卡保护。

1. 开机等 APP_READY，先拍一张/录一小段确认相机正常，然后在不读写时拔出 A 槽存储卡。
2. 确认出现原厂无卡提示，菜单和按键仍可操作，不死机；随后把卡插回 A 槽，确认出现原厂挂载提示并恢复正常拍照/回放。不要拔电池，不要强制断电。
3. 只读复制插回后的 `DIAG.TXT`，记录 `media_removed`、`media_epoch`、`card_io_rejected`、`first_media_error`、`workers` 的变化（拔卡期间 `media_removed` 应锁存为 1，插回后归 0，`media_epoch` 递增）。若死机或必须拔电池，记录屏幕状态并回报。

## 出问题回传什么

优先只读复制 `FENESTRA\DIAG.TXT`；它记录了各功能的开关、路由和错误字段。其次回传：

- 出问题的准确菜单路径、操作顺序、发生时间、卡槽（A/B）、卡格式（exFAT/FAT32）和是否重启过；
- 相关原始文件：`.HIF`/`.JPG`、成对 NEF+JPG、`.MOV` 与其同名 `.gcsv`、`.R3D` 首文件；
- DevTool 的 `doctor`/`list`/`read-all` 命令输出与报错文字；
- 如涉及 FN3，附只读复制的 `FENESTRA\FN3.CFG`；不要发送与问题无关的个人照片视频。

不要在回传前删除 `DIAG.TXT`、清空卡或执行格式化来“恢复”；先把诊断和样片保留下来。
