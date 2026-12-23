# Z6III C2.01 照片色彩与白平衡键修正

## 修正后的原厂键证据

本结论来自原厂 `<stock-image.bin>` 的静态代码与数据，不依赖旧 Port 的符号名。样本 SHA-256 为 `<stock-image-sha256>`，VA 到文件偏移按 `VA - 0x40160000` 换算。解析器和清单写在 `out/fenestra-v1-next/shooting-presets/`。

`0x44268D4B` 起的原厂 DSID 名称串依次列出 `WbMode`、Auto/微调字段、`WbColorTemperature`、`PresetWbImageIndex`、`PictureControl`。对应设置 ID 键来自原厂表 `0x42B747B8` 与键名索引 `0x4539BB48`：照片 WB `0x07000510`、Auto 类型 `0x07000F0A`、色温微调 `0x0700051A`、荧光子档 `0x07000515`、手动白平衡图像索引 `0x0700051C`、Picture Control `0x07000F12`、Active D-Lighting `0x07000F14`。这推翻了两个旧映射：

| 键 | 原厂身份 | 可见静态证据 |
| --- | --- | --- |
| `0x05000590` | 美肤效果（Skin softening） | 2026-12-23 更正，此前误写为 Active D-Lighting。菜单行 `0x2DEA…0x2DED`（表在 `0x43EC18C0`）的原厂文字是 High、Normal、Low、Off，帮助标题是 Skin softening；`0x40615F54` 把“行号减 `0x2DEA`”写入该键，`0x40606B78…0x40606BD8` 按同一顺序显示。 |
| `0x07000526` | 外置闪光灯 TTL 闪光补偿 | DSID 顺序表中是 `ExtFlashTTLFlashCompensation`；照片选择值 `0x1C..0x24` 没有由此键证明。 |
| `0x07000F12` | Picture Control | 原厂 DSID 名称和设置表一致；stock UI 的 Picture Control 操作会取得此键。 |
| `0x07000510` | 照片白平衡模式 | `0x40608864…0x4060886C` 读取；原厂菜单分支对 0–9 和手动设置路径写入。 |
| `0x07000F0A` | Auto WB 类型 | 原厂 DSID 名称及 Auto 菜单路径；原先称 `0x07000511` 的键实际是 Auto AB 微调。 |
| `0x07000511` | Auto WB A/B 微调 | DSID 名称为 `WbAdjustAutoAB`；不是 Auto 类型子档。 |

原厂 WB 标签/分支显示 0 Auto、1 自然光自动、2 白炽灯、3 荧光灯、4 冷白荧光、5 昼白荧光、6 日光荧光、7 直射阳光、8 闪光灯、9 阴天；10 Shade、11 Choose color temp、12 手动预设的写入口未闭合。`0x07000528` 是视频菜单字段附近的 Movie Remote Group C 闪光补偿；照片流程没有使用它作为 WB 子档。原厂在 WB 菜单确认时按模式落到不同字段：自动类别写 `0x07000F0A`，色温用 `0x0700051A` 及其 A/B 与 GM 偏移字段，荧光用 `0x07000515`，手动预设用 `0x0700051C` 和图像索引。Auto 的“Keep warm lighting colors”是 Auto 类型选择，并非通用 `0..2` 写入 `0x07000511` 的证据。

手动色温对应 Choose color temp 模式 11，但可写的基础 Kelvin 数值保存在独立 `0x0700051A` 字段；该键在多个原厂字段中被作为带符号的微调增量处理。入口目前没有可信证据确定 Kelvin 目标值的合法编码、步进及对应的色温菜单提交字段，因此不猜测该偏移字段。NP3/创意 Picture Control 的选择器也尚无可靠写值映射。视频共享/独立 Picture Control 键仍须按上下文单独判断。

## 本地修正

`src/platform/z63_c201/photo_color.c` 将旧键改为已证实的 Picture Control、WB 与 Auto 类型键；原先 NEXT_NP3 操作现在失败关闭，避免把闪光补偿误当配方选择器。原 ABI 的 16 字节回复、READ/NEXT_PC/NEXT_WB/NEXT_WB_VARIANT 形状保留；NEXT_PC 只轮换已证的 0–7 基础风格，NEXT_WB 只轮换 0–9。

## 验证与边界

本步骤以离线静态原厂镜像及宿主服务验证为范围；没有 QEMU、实体卡、机身、刷机、推送或上游发布证据。宿主 fixture 覆盖颜色服务注册、READ/NEXT_PC/NEXT_WB/NEXT_WB_VARIANT、NEXT_NP3 失败关闭、录像拒写、读写叶前像、锁和 Port 准入。该修正不证明原厂菜单渲染或实拍效果，也不证明设定在断电后持久化。
