# Z63-Ultra 展开 Fenestra v1.0 移植

> 2026-12-23：下列功能已从本仓拿掉，本文提到它们的地方只作历史记录：3:2（Open Gate）录制、ProRes 422/LT/Proxy 档位、H.265 码率档、变形还原、黑电平修正、RAW 预拍、N-Log 高 ISO 降噪、S-Log3/Log3G10 监看还原表、自定义 Log 图标。见 [z63-removed-features.md](z63-removed-features.md)。

行为基线为 12-10 的 `73f9c74`、z63patch `9ccef1092237865dd7c9237cfd51b9210c7da987` 和 Open Gate 补丁。Fenestra 采用 `release/v1.0` 的 `c88c51d0710f84f50798f618972809796ac30c93`，已有 C2.01 Port `91a3873` 及验收记录 `da909cb` 作为回归参考。Fenestra 作者为 WonderLantern、R3tr0ooo 与贡献者，许可为 CC BY-NC-SA 4.0 及 `EXCEPTIONS.md`。 [Fenestra v1.0](https://github.com/WonderLantern/Fenestra/tree/c88c51d0710f84f50798f618972809796ac30c93)

| 分组 | 功能与来源 | 难度 | QEMU 范围 |
| --- | --- | --- | --- |
| RAW 与 HDR | Z63-Ultra `73f9c74`、fw-C `f8e2d50`、Z-Firmware-Analysis NEF r5 `449e2f2`、HDR `b62d503` | 高 | 控制与元数据，实际高速连拍和逐帧曝光上机 |
| 视频与预拍 | RdWing z63patch `9ccef10`、Open Gate 本地补丁、fw-D `47c98e8`、fw-I `24df2f8`、ProRes 与 R3D `0a4ed88` | 很高 | 参数与路由，真实录像、裁切几何和码率上机 |
| 模型与显示 | YCX81 模型 `ba7270a`、fw-E `4448831`、fw-G `9060683`、方向 `e1150e8`、监看 `2e05b9d` | 高 | 资源读取与退出，实际识别及机背显示上机 |
| 颜色与陀螺仪 | fw-F `d4ea79d`、fw-H `1c4c5a8`、Fenestra C2.01 `91a3873`、NP3 `a9329ab`、Z-Firmware-Analysis | 很高 | 选槽、事件及侧车回放，色彩、实录和实际传感器采样上机 |

先对齐 C2.01 Loader、FNB3、Port 和 SDK，再接入原厂服务。最多四个功能子会话。逐项记录来源、版本、许可和实际验收层。z63patch 的 AGPL/GPL 与 Fenestra 的许可证（现为 PolyForm Noncommercial 1.0.0）都按其许可约束处理。模型权重、字体与原厂材料由使用者在本地准备并核验。 [来源与发行边界](<local-root>/z63-sources/SOURCES.md)
