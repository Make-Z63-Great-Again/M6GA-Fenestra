# C6 YCX81 IPU 模型与原生 AF 主体侦测适配

## 当前插件路径

本地构建使用 `host/z63_ai_layout.py` 校验 C2.01 原件与模型目录。旧版需要八个文件。新版采用同样的四个非鸟类模型和 `BIRDFIND.BIN`，沿用鸟类 V3 字段，单独校验实际内容。两套鸟类模型混放会终止构建。第二阶段的 `BIRDEXAM.BIN` 不属于该 IPU 槽位。

`ai_model_switch` 通过 `native_af_row` 在照片、照片 i 菜单和视频主体侦测列表中提供同一份模型列表。没有版本选择回调的只读桥不再覆盖原厂页面。下文为历史 C6 版实现记录，独立版本页、旧权重清单与联动策略不适用于当前组合。

## C6 历史结论

已将人物/动物/鸟类/车辆/飞机模型切换与 `YCX81/expeed7-models` 的
`PCNNP744_V2/V3/V3_CAL/V4` 元数据接入 C2.01 Port，并挂入原生照片、照片
i-menu 与视频 AF 主体侦测页面。扩展功能总开关关闭、或 `extension_gate`
未允许 `ai_model_switch` 时，新增行隐藏、模型版本页不可达，并回退全部原厂
ROM 模型。人物 700、动物 740、鸟类 V2/V3/V3_CAL/V4、车辆 750 与飞机 754
均按同一套 Z8M1/CRC 校验、互斥、应用和回退路径加载；754 的授权池端点为
`0x134C000`，超出该端点或描述符布局不一致时仍返回 `SLOT_RANGE`。

## 原生菜单位置

- 照片拍摄菜单 `0x1B` 第 35 行 `AF/MF subject detection options` 打开
  `0x92`（Auto/People/Animal/Birds/Vehicle/Airplanes/Off）。
- 照片 i-menu `0x258` 第 8 行打开 `0x266`。
- 视频记录菜单 `0x10A` 第 30 行打开 `0x169`（Subject detection / AF when
  subject not detected），`0x169` 第 0 行打开 `0x16A`。

当功能允许时，上述 `0x92/0x266/0x169/0x16A` 返回副本页并追加
`AI 模型版本` 行，打开 `0x7010` 模型版本页：

- People/Animal/Vehicle/Airplane：`原厂模型`、`优化模型`、`返回`。
- Birds：`原厂模型`、`鸟类 V2`、`鸟类 V3`、`鸟类 V3_CAL`、`鸟类 V4`、`返回`。
- Auto/Off：仅 `原厂模型`、`返回`。

主体选择回调先调用原厂设置写入函数
（照片 `0x4061dc30`、i-menu `0x40539700`、视频 `0x4059ced4`），再切换到
对应槽位并应用该槽位记住的模型变体；切换类别、切换到 Auto/Off 或关闭功能
都会先把非目标槽位恢复原厂。所有失败路径都会尝试恢复原厂槽位并把变体重置
为 Stock。

## 模型元数据

模型文件由用户本地放入 `A:\FENESTRA\MODELS\`，发布包不包含任何权重。
固定上游为 `YCX81/expeed7-models` commit
`ba7270a658793eb3cb0d1136e5aa2241d54ccb0c`：

| 槽位 | 变体 | 版本字段 | payload CRC32 | 文件 SHA-256 |
| --- | --- | --- | --- | --- |
| 700 | 优化 | 700 | `0x6C6F51CD` | `f5b08008…df556` |
| 740 | 优化 | 740 | `0xEE2F6617` | `7601c2aa…5d1b` |
| 744 | V2 | 2 | `0x4BAEC45A` | `608ef3d2…2196` |
| 744 | V3 | 3 | `0x1EDAC0E6` | `76ac843e…2543` |
| 744 | V3_CAL | 3 | `0xEBFCC41E` | `8b1d9042…7205` |
| 744 | V4 | 4 | `0xB141D808` | `e8bdffbb…694a` |
| 750 | 优化 | 750 | `0x0EAAFA29` | `943f6f89…992d` |
| 754 | 优化 | 754 | `0xDC47CABD` | `ebfdf5c2…2682` |

完整 SHA-256、文件长度与校验逻辑见 `host/z63_c6_preimages.py`、
`tests/test_z63_c6_preimages.py` 与 `tests/test_z63_assets.c`。
`z63_ipu_validate_z8m1_hdr` 只接受上表白名单内的（版本，payload CRC）组合；
`z63_ipu_apply_variant_file` 进一步核对指定变体的版本与 CRC。

## C2.01 地址与前像

`host/z63_c6_preimages.py` 独立对 `<stock-image.bin>`
（SHA-256 `<stock-image-sha256>`）
反汇编并固定 35 个窗口，全部位于 stage-6 已映射 EG/DDR 范围，`flags=0`：

- IPU：`0x40c98b40+0x1f30`、`0x40d32f60+0x58`、`0x40d322dc+0x1c`、
  池/描述符/槽表 `0xA02813268+0x2a8`，以及 5 个原厂 ROM 头与命令前缀。
  核实池基 `0x0A02FC43F0`、描述符 `0x0A02FC4470`、加载计数
  `0x0A02FC4478`、互斥 `0x0A02FC16C0`、OS mutex
  `0x40D32F60/0x40D32F98`、D-cache clean `0x40D322DC`。
  原厂 `0x40c9a708` 由 `pcnnp_off=0xAEC000` 与总跨度 `0x860000` 算出
  描述符末端 `0x134C000`；状态机 `0x40cc879c → 0x40cc87cc` 将模型表
  索引 9（754）送入 `0x40c9a3a8` 并复制整段 `0x180000`，写入范围
  `[pool+0x11CC000, pool+0x134C000)`。`0x40c99e48` 返回的 `0x1220000`
  只供 EXS15D8 寄存器配置，不是 PCNNP 池容量。
- 原生 AF 页面：`0x92`、`0x266`、`0x169`、`0x16A` 的 page/descriptor/
  header/rows/events/handlers 及三个设置写入回调。
- 所有窗口由 `host/build_z63_card_port.py` 合并进
  `fx_z63_item51_preimages`；`fx_card_port_preimage_check()` 在提交任何路由
  前做 SHA-256 fail-closed 校验。

## 验证边界

已通过：`test_z63_assets`（含合成 V3_CAL/V4/700/740/750/754 文件、
754 成功加载/检测/恢复与切换回退、越界和描述符布局拒绝、错误版本/CRC 拒绝、主开关回退、原生页面副本与
回调）、`test_z63_services`、`test_z63_fenestra_gate`、
`test_z63_item51`、`test_z63_c6_preimages`（固定 <stock-image.bin> 与 YCX81 文件向量）。
宿主编译 `host/build_z63_card_port.py` 成功生成 Port。

未做：未启动 QEMU、未在真机验证真实 IPU 消费者、AF 主体识别效果、切换
延迟、内存/缓存别名、冷启动或录制中切换。
