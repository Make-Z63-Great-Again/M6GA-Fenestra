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
- 菜单项：`Fenestra -> System -> 卡写入 Card write`（catalog id 28，
  `Z63_EXT_FLAG_DEFAULT_OFF`；FDBG `GATE_SET` 拒绝 feature >= 24，主机无法
  远程开启）。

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

## 写入权限与失败关闭

- 卡写入默认关闭；先在相机 Fenestra 菜单打开 `卡写入 Card write`，并确保
  调试桥已启用。主机不能远程开启该权限。
- 路径白名单限制在 `A:\FENESTRA` 根及其 `PORTS`/`FONTS`/`SND`/`PLUGINS`
  子目录；拒绝 `..`、绝对路径、冒号、通配符、保留设备名、`BACKUP/` 和
  `AUDIT.LOG`。
- 只允许模块/配置/日志/纹理等白名单扩展名；单文件上限 16 MiB，托管总量
  上限 64 MiB。
- 写入流程：分块上传临时文件 -> 相机端 SHA-256/CRC32 校验 -> 旧版本备份到
  `A:\FENESTRA\BACKUP\` -> rename 原子替换 -> 再回读校验。删除先备份；
  `rollback` 把最新备份原子恢复。
- 录像活跃、卡忙或已有写事务时拒绝修改；预留了弱符号低电量钩子
  `fx_z63_card_write_power_ok()`，但 C2.01 电池阈值尚未绑定，真机在补齐前
  不会因低电量自动拒绝。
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
