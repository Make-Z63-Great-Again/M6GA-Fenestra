# Z6III C2.01 Log 类型 × View Assist 互锁

## 结论

`Log` 扩展与自定义 `View Assist` 表只在当前录制格式为 H.265 10-bit
(`file_type=3`) 或 ProRes (`file_type=4`)，且对应原生 tone 为 `2`
(N-Log) 时生效。SDR (`tone=0`)、HLG (`tone=1`)、其他文件类型、总开关关闭
或 feature 未允许时一律回原厂路径；Log 文件标签和 LV 图标也沿原厂路径，
不会显示 S-Log3 / Log3G10 图标。

共享判定集中在 `src/platform/z63_c201/log_interlock.h`，由三处调用：

- `view_assist_runtime.c`：决定是否替换原厂 View Assist 矩阵/曲线表。
- `menu.c`：决定原厂 `0x30fc` (ProRes) / `0x30ff` (H.265) 的 Log 值标签。
- `log_display.c`：决定 LV 图标 pair、文件标签和 PNG value。

## 互锁表

| 文件类型 | tone | 选定 Log | View Assist key | 有效自定义 Log | 自定义 VA 表 | Log 标签/图标 |
|---|---:|---|---|---|---|---|
| 3 H.265 10-bit / 4 ProRes | 0 SDR | 任意 | Off / On | N-Log (stock) | 否 | 否 |
| 3 / 4 | 1 HLG | 任意 | Off / On | N-Log (stock) | 否 | 否 |
| 3 / 4 | 2 N-Log | N-Log | Off / On | N-Log (stock) | 否 | 原厂 N-Log |
| 3 / 4 | 2 N-Log | S-Log3 | Off | S-Log3 | 否 | S-Log3 |
| 3 / 4 | 2 N-Log | S-Log3 | On | S-Log3 | S-Log3 | S-Log3 |
| 3 / 4 | 2 N-Log | Log3G10 | Off | Log3G10 | 否 | Log3G10 |
| 3 / 4 | 2 N-Log | Log3G10 | On | Log3G10 | Log3G10 | Log3G10 |
| 其他文件类型 | 任意 | 任意 | Off / On | N-Log (stock) | 否 | 否 |
| 任意 | 任意 | 任意（master/feature Off） | 任意 | N-Log (stock) | 否 | 否 |

补充约束：

- 原生 `0x06001862` 是 View Assist 的运行时真值；镜像值只在 key 不可读时
  作为回退，并且始终要求 `item51.view_assist` feature 已允许。
- 切到 SDR/HLG 时不会清除已保存的 View Assist 偏好，但它在非 `tone==2`
  下不产生任何自定义表或图标效果。
- 原生 key 不可读、文件类型不可读、tone key 不可读或 Log 类型越界都按
  fail-closed 返回原厂路径。

## 来源与许可

- `view_assist_runtime.c`、`item51.c/runtime.c`、`menu.c` 的互锁补丁：
  本项目本地实现，基于 `cc35389` 修改。
- `log_display.c`、`log_display_gate.S`、四路 PNG 映射：
  改编自 `local/astra-log-hud` @ `8eb13a39bde1508969e9091a828f005752c19ec4`
  和 `local/ds-fix-bugDE-hud-prores-20261219` @
  `3ae11e3d8e445484eea06e3aa0b77b12b4eb7550`（作者 J-X-C-Z，2026-12-19），
  并新增 `tone==2` 门控。
- 四张 Log 图标现随 `video_color_lut` 插件发布（插件仓
  `tools/make_log_icons.py` 从零按几何笔画生成，保持 64×32 填充和 68×36
  描边尺寸，不来自第三方图像），经 `camera.video.log_display` 上传到 Port
  的只读缓存；`log_display.c` 只读取已发布缓存并保留原厂 hook。

## 验证边界

- 宿主：`tests/z63_log_display_fixture.c` 覆盖文件类型 3/4 × tone 0/1/2 ×
  三种 Log、feature/master 关闭、View Assist 开关、PNG 索引/value 回退；
  `tests/z63_item51_runtime_fixture.c` 覆盖 View Assist 表选择；
  `tests/z63_fenestra_port_fixture.c` 覆盖 `0x30fc/0x30ff` 的 tone 门控。
- 前像：`tests/test_z63_log_display.py` 在精确 C2.01 EG 上校验 9 个新路由。
- 未验证：QEMU 截图与真实 LV/菜单刷新、真机渲染和外部预览链路。本文件不
  代表硬件验收通过。
