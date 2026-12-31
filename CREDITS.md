# 致谢与参考仓库（Credits & References）

本文件列出 **M6GA-Fenestra** 在设计、逆向核对、架构对照、离线仿真、安装工具与功能研究过程中致谢或参考过的上游项目与公开仓库。

本项目本身沿用上游 Fenestra 的 **[PolyForm Noncommercial 1.0.0](LICENSE)** 及**[商业摄影例外](EXCEPTIONS.md)**，版权与署名声明见 [NOTICE](NOTICE)。

## 使用与合规边界

- 除本项目上游底座 **WonderLantern/Fenestra**（同为 PolyForm Noncommercial 1.0.0 + `EXCEPTIONS.md`）外，本清单中其余项目**仅作参考与致谢，不并入与本仓库许可证不兼容的代码或资产**。
- 各上游项目的实际许可证以对应仓库的 `LICENSE`、`NOTICE` 或 `README` 为准；未声明统一许可证的仓库仅列出链接，不构成代码、模型权重、字体或固件资产的再分发许可。
- 本仓库不包含原厂固件镜像、密钥、第三方模型权重、商业字体文件或从不兼容许可仓库直接复制的源码/PNG 资产。
- 历史清理记录见 [docs/z63-removed-features.md](docs/z63-removed-features.md)：原 `camera.sensor.black_level`（`blacklevel`）服务、路由、构建项与测试已彻底移除；`src/platform/z63_c201/module_services/log_png.h` 为本项目纯几何笔画原创生成（源自 `tools/make-log-icons.py`，提交 `97012bc1`），不含 `NikonFirmwarePatch` 或 `z63patch` 的 GPL-3.0-only 原 PNG 字节。

## 上游底座

| 仓库 / 贡献者 | 用途说明 | 上游许可证 | 关系与合规声明 |
| --- | --- | --- | --- |
| [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra)（WonderLantern、R3tr0ooo 与贡献者） | 核心运行时、EL0 `.wlm` 模块 SDK、ABI 3 PIE 底座、Safe Format 与卡启动设计 | PolyForm Noncommercial 1.0.0 + `EXCEPTIONS.md`（早期 `release/v1.0` 为 CC BY-NC-SA 4.0 + `EXCEPTIONS.md`） | 本仓库上游底座，遵循同一许可证与商业摄影例外 |

## 参考与致谢仓库

以下全部项目仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产。

| 仓库 / 作者 | 主要用途 | 上游许可证 | 使用边界 |
| --- | --- | --- | --- |
| **NLoader Developers**（[ShiSheng233/NLoader](https://github.com/ShiSheng233/NLoader)、[ShiSheng233/NLoader-apps](https://github.com/ShiSheng233/NLoader-apps)） | EXPEED 7 加载器架构、插件 ABI 与相机端应用思路对照 | MIT + Commons Clause v1.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [RdWing/z63patch](https://github.com/RdWing/z63patch) | Z6III C2.01 固件补丁结构、菜单与功能研究对照（上游注明仅限模拟器研究 `DO_NOT_FLASH`） | AGPL-3.0-only | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产；原 `blacklevel` 移植代码已彻底移除 |
| [RdWing/z8-qemu](https://github.com/RdWing/z8-qemu) | Nikon Z8（C3.11）QEMU 实验性仿真器与多图层 UI / 存储参考 | GPL-2.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [XinmiaoZhao/NikonFirmwarePatch](https://github.com/XinmiaoZhao/NikonFirmwarePatch) | Z8（C3.11）社区补丁与视频/色彩/预拍功能行为参考 | GPL-3.0-only | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产；原 GPL-3.0-only Log 图标已由本项目原创几何笔画替代 |
| [WonderLantern/z63-qemu](https://github.com/WonderLantern/z63-qemu) | Z6III QEMU 补丁与 USB/IP PTP 调试工具链参考 | 仓库未发现顶层统一许可证（派生使用须按 QEMU GPL-2.0 核实） | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [71031123/z63-qemu](https://github.com/71031123/z63-qemu) | `nikon-z63-s31` 全硬件基线、虚拟存储与显示/录制扩展参考 | GPL-2.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [WonderLantern/zr-qemu](https://github.com/WonderLantern/zr-qemu) | Nikon ZR 独立 QEMU 仿真器参考 | GPL-2.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [WonderLantern/nikon-fw-key-tool](https://github.com/WonderLantern/nikon-fw-key-tool) | 早期 Nikon 固件密钥方案对照研究 | GPL-3.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [WonderLantern/z30-sapp](https://github.com/WonderLantern/z30-sapp) | Nikon Z30 裸机 `SAPP.BIN` 引导参考 | MIT | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [WonderLantern/e7-bird-network](https://github.com/WonderLantern/e7-bird-network) | `resource744` 鸟类识别网络 CPU 复现与逐位验证参考 | 未声明统一软件许可（`NOTICE` 明确模型资产不附统一许可） | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [AnyZcam/zplugin-examples](https://github.com/AnyZcam/zplugin-examples) | SAPLUGIN v6 / v7 `.zplugin` 格式规范与示例 | AGPL-3.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [AnyZcam/ZFlashCore](https://github.com/AnyZcam/ZFlashCore) | AnyZCam 免密钥安装、校验与回滚核心 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [AnyZcam/ZFlashKit](https://github.com/AnyZcam/ZFlashKit) | ZFlashKit 桌面安装与回退工具 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [AnyZcam/ZFlashCli](https://github.com/AnyZcam/ZFlashCli) | ZFlashCli 命令行安装、信息检查与回退工具 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [AnyZcam/cardtool](https://github.com/AnyZcam/cardtool) | AnyZCam 启动卡工具与 MBR 转换 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [Ran-ying/Z63](https://github.com/Ran-ying/Z63) | EXPEED 7 固件容器与解密思路参考 | MIT | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [PIPA12344/Fenestra-Z8-C311-source](https://github.com/PIPA12344/Fenestra-Z8-C311-source) | Nikon Z8（C3.11）Fenestra 移植源码与工具链参考 | CC BY-NC-SA 4.0（附商业摄影例外） | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [QHXWL/zf-burst-precapture](https://github.com/QHXWL/zf-burst-precapture) | Nikon Zf（C3.01）Fenestra 连拍/预拍模块参考 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [QHXWL/zf-topscreen](https://github.com/QHXWL/zf-topscreen) | Nikon Zf（C3.01）肩屏电量、连拍与剩余张数模块参考 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [JKWTCN/z7ii-extensions](https://github.com/JKWTCN/z7ii-extensions) | Nikon Z7 II（EXPEED 6）固件扩展参考 | MIT | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [PuzzleFF/zfc-patchkit](https://github.com/PuzzleFF/zfc-patchkit) | Nikon Zfc 功能补丁工具参考 | MIT | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产 |
| [YCX81/expeed7-models](https://github.com/YCX81/expeed7-models) | EXPEED 7 主体识别模型研究与元数据说明 | 未检测到顶层统一许可证（`measurement/` 为 AGPL-3.0-only；模型/权重权利未确认） | 仅作参考/致谢，不并入与本仓库许可证不兼容的代码或资产；本仓库不含模型权重二进制 |

## 说明

本仓库与 Nikon 或 RED 无隶属或背书关系。如任何上游作者对署名、链接或表述有更正意见，请通过 Issue 或 Pull Request 联系维护者处理。
