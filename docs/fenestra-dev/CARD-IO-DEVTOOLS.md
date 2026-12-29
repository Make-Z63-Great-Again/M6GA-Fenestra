# Z6III C2.01 卡 IO DevTools

本目录的卡 IO 工具在 C2.01 Port + `debug_bridge.wlm` 之上提供读全卡、受控写
`A:\FENESTRA\`、备份/回滚和部署闭环。所有操作都要求显式调用 host CLI；
导入 Python 模块不会打开 USB。

## 入口与实现

- `host/fenestra_devtools.py`：CLI（`read-all`、`put`、`delete`、`rollback`、
  `list`、`backups`、`audit`、`doctor`、`diagnose`、`smoke`、`deploy`、
  `conclude`）。
- `host/fenestra_card_ptp.py`：仅使用标准 PTP/MTP 读操作
  （`GetStorageIDs`、`GetStorageInfo`、`GetObjectHandles`、`GetObjectInfo`、
  `GetObject`、`GetPartialObject 0x101b`）的卡清单与断点续传下载。
- `host/ptp_usbip.py`：纯 Python USB/IP PTP 传输，用于无 vhci 或 QEMU 夹具。
- `src/z63_debug_card_fs.c`、`include/z63_debug_card_fs.h`：相机侧卡 FS
  状态机（路径白名单、临时文件、CRC32/SHA-256 校验、备份、替换/删除/回滚）。
- `src/z63_debug_protocol.c`、`include/z63_debug_bridge.h`：FDBG v2 卡 FS
  协议操作；`Audio/Flash/NVM/固件写` 仍不存在或拒绝。
- 菜单项：`扩展功能 -> 系统与调试 -> 开发者模式`（Developer Mode）。普通卡开机默认关闭。
  打开即同时启用调试桥（catalog id 24）与卡写入（catalog id 31），关闭两者
  全关；FDBG `GATE_SET` 拒绝 feature 24、31、32，主机无法远程开启或修改。

## 命令示例

```powershell
python -B host\fenestra_devtools.py doctor --require-write
python -B host\fenestra_devtools.py read-all --output out\card-read
python -B host\fenestra_devtools.py put --name debug_bridge.wlm --file build\debug_bridge.wlm
python -B host\fenestra_devtools.py delete --name old.wlm
python -B host\fenestra_devtools.py rollback --name debug_bridge.wlm
python -B host\fenestra_devtools.py backups --name debug_bridge.wlm
python -B host\fenestra_devtools.py list
python -B host\fenestra_devtools.py audit
python -B host\fenestra_devtools.py diagnose
python -B host\fenestra_devtools.py smoke
```

`read-all` 优先使用标准 PTP/MTP 读取 DCIM 等标准对象，支持 `.part` 断点续传
和 SHA-256 校验；标准 PTP 不暴露的 `A:\FENESTRA` 文件通过 FDBG v2
`FS_LIST`/`FS_STAT`/`FS_READ_CHUNK` 回退读取（512 B 分块，CRC32 + SHA-256
校验）。

## 个人开发测试卡

本地 13 项直连测试包沿用开发者模式默认开启的选择。以后给这套测试配置升级时，保留机主的开关选择和受保护文件。制作专用包时，给 `card-port` 显式传入 `--z63-developer-card` 和已核对的 FXGT6 副本。普通构建不带这个参数。此匹配只识别开关配置，相同配置的其他卡也可能生效，因此专用包仅供本人测试。

首次运行要求正常启动、调试模块已获准加载、完整配置吻合、偏好文件和临时文件都明确不存在。机身会通过原设置保存流程生成偏好记录。开关已保存为关时，升级和重启都会保持关。文件损坏、读卡异常或仅剩临时文件时不会用默认值开启。不要将临时文件当作设置或通过调试桥改写偏好。

使用已授权的直连卡写接口时，先在本地保存并核验旧文件。相机空闲且卡灯熄灭后，依次更新 `BOOTPKG.BIN`、`BOOT.BIN`，分别查验大小、CRC32 和 SHA-256，重新连接后完整读回比对。出现提交结果不明时停止后续写入，用只读会话核对现状。重启后通过启动记录、两个门控和独立重连验证当前程序和权限。

## 写入权限与失败关闭

- 开发者模式同时授权调试与受限卡写入。普通卡每次开机默认关闭。已配置的测试卡在正常启动完成后按 `S_236BBD.DEV` 恢复选择。手动关闭、关闭总开关和恢复默认均优先于旧的开启记录。设置保存失败时，断电前检查卡状态并等候重试。
- 调试插件的第 41 位仅选择模块。原 `GATE.CFG` 的旧权限位不能打开开发者模式。调试桥拒绝远程写入 `GATE.CFG` 和 `S_236BBD.*`。机身菜单的开关控制持久选择。参见[记录格式和时序](../z63-debug-bridge.md#optional-test-card-preference)。
- 路径白名单限制在 `A:\FENESTRA` 根及其 `PORTS`/`FONTS`/`SND`/`PLUGINS`
  子目录；拒绝 `..`、绝对路径、冒号、通配符、保留设备名、`BACKUP/` 和
  `AUDIT.LOG`。
- 只允许模块/配置/日志/纹理等白名单扩展名；单文件上限 16 MiB，托管总量
  上限 64 MiB。
- 写入流程：分块上传到新建临时文件（`0x302` 创建并关闭提交）-> 相机端
  SHA-256/CRC32 校验 -> 旧版本复制并校验到 `A:\FENESTRA\BACKUP\` ->
  删除旧文件后用同目录 rename 替换 -> 再回读校验。断线会丢弃未提交临时
  文件，重连后重新上传即可。删除先备份；`rollback` 把最新备份原子恢复。
- 录像活跃、卡忙或已有写事务时拒绝修改；`fx_z63_card_write_power_ok()` 在
  相机自己判定电池耗尽时（电量等级 5 以上）也拒绝，外接供电或读不到电量时
  照常允许。读取地址由固件代码核实，模拟器改值验证过，真机未测。
- 操作与拒绝记录写入 `A:\FENESTRA\AUDIT.LOG`。
- Flash/NOR/NAND 写擦除、内部 NVM 写、固件刷写、任意地址写与任意
  native/shell 调用始终禁止。

## 部署闭环

```powershell
python -B host\fenestra_devtools.py deploy `
  --item debug_bridge.wlm=build\debug_bridge.wlm `
  --state deploy-state.json
# 重新上电后：
python -B host\fenestra_devtools.py conclude --state deploy-state.json
python -B host\fenestra_devtools.py rollback --state deploy-state.json
```

`deploy` 备份并上传文件、写事务状态，返回码 2 表示等待人工断电重启
（C2.01 没有经前像验证的安全热加载路径）。`conclude` 在重连后执行
`doctor`/`diagnose`/`smoke` 和文件指纹比对；失败自动恢复旧文件或删除新建
文件。

## 验证边界

- 已通过宿主测试（`tests.test_fenestra_devtools`、`tests.test_z63_debug_bridge`、
  `tests.test_z63_fenestra_gate`）与 AArch64 `card-port`/`debug_bridge.wlm`
  构建；测试覆盖路径逃逸拒绝、临时文件清理、CRC/SHA 校验、备份/回滚、
  标准 PTP 分块/续传回退和闭环自动回滚。
- 未完成真机验收：USB/PTP 枚举、菜单开关、实际卡读写、备份目录创建和
  低电量阈值绑定均待物理机身验证。
- QEMU 中的 C2.01 USB/IP bulk PTP 全卡读取未跑通（端点配置但无
  STARTTRANSFER），自测宏 `FX_Z63_QEMU_CARD_FS_TEST` 不在正式 Port 中。
- 超过 4 GiB 的 `GetPartialObject` 偏移受标准操作 32 位限制；当前回退
  `GetObject`，尚未实现 `0x101c` 64 位分块。
