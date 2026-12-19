# Z6III C2.01 SDR-J 与 SDR HEIF 真机复测

本步骤用于验收两个行为。HLG 回到 SDR-J 时页面应返回且不再卡住，SDR-J
选择 HEIF 后应能拍摄并落盘 HIF 文件。当前实现已经过宿主夹具测试和
QEMU phase=4 冷启动，真机成片、命名、像素和长时间稳定性仍需单独验收。

## 复测前

- 相机必须是 Nikon Z6III C2.01。由主管按项目流程准备卡包和卡的备份。
- worker 不写实体卡，不写 Flash、NVM 或其他机身持久化存储。
- 开机后等 APP_READY 完成，再在 Setup 中打开 Fenestra 总开关和
  `photo_tools`。该功能默认关闭，未显式打开时应保持原厂菜单。
- 使用普通静止照片模式。先关闭连拍、预拍和 RAW 组合，避免把未验收的
  高速路径混入本项。

## 主流程

1. 进入 Photo shooting 的 Tone mode，先选 HLG。
2. 再次打开 Tone mode，选择 `SDR-J`。确认页面返回、菜单仍可操作，
   没有停在回调或条件判断上。
3. 打开 SDR-J 子页，选择 `HEIF`，返回拍摄界面。
4. 拍摄一张普通静止照片。确认卡上新增一个 `.HIF` 文件，文件可以在
   相机回放中打开。记录文件大小、回放结果和拍摄是否出现卡顿。
5. 回到 SDR-J 子页，改选 `JPEG`，再拍一张。确认新增的是 `.JPG`，
   且前一张 HIF 文件仍存在。
6. 重复 HLG → SDR-J → HEIF → 拍摄三轮。再重复 SDR-J → JPEG →
   拍摄三轮。每轮都确认 Tone 页面可以正常进入和退出。

## 诊断记录

APP_READY 后 Port 会通过统一的 `fx_z63_diag_dump_now` 接口写入
`FENESTRA\DIAG.TXT`，其中包含本项新增字段。复测完成后只读复制该文件，
至少记录以下字段。

```text
sdr_callbacks
sdr_result
tone_set_rc
tone_readback
sdr_heif
sdr_route_ready
ctx_callbacks
ctx_combo
ctx_mode
sdr_effective_mode
```

从 HLG 进入 SDR-J 后，预期 `tone_set_rc=1`、`tone_readback=0`、
`sdr_result=0`。选择 HEIF 并完成一次上下文回调后，预期
`sdr_heif=1`、`sdr_route_ready=1`、`ctx_callbacks` 大于 0，
`ctx_combo` 为 0 或 3，`ctx_mode=0` 且 `sdr_effective_mode=1`。
APP_READY 刚完成而尚未操作照片菜单时，回调次数和最后一次模式可以仍为 0。

## 失败处理

- SDR-J 仍卡住时停止继续拍摄，保留 `DIAG.TXT`，记录卡住前的菜单路径。
- HEIF 选择后没有 HIF、出现 JPG、黑帧、编码报错或相机冻结时停止复测。
- 只使用相机正常菜单恢复 SDR-J/JPEG，或换回主管保留的上一份卡备份。
- 不在复测过程中写 Flash、NVM，不使用实体卡写入工具强行恢复。
