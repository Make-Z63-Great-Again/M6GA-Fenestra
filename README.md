# Fenestra for Nikon Z6III (C2.01)

**当前唯一主线为 Z6III C2.01**：本仓公开 C2.01 Fenestra 源码、通用 Core/SDK、宿主工具与测试。本快照对应稳定基线 `r4f-integrity`（`2633065`），与已部署的 C2.01 卡包一致。

> 若仓库中保留 `z63-c202`（`src/platform/z63_c202` 等）目录，仅为历史参考与结构对照；它不是 C2.01 地址、门禁、构建或验收入口。C2.01 开发与验收请以 `src/platform/z63_c201/` 为准。

## 本基线已包含

- **C2.01 `FX_SDK_NATIVE`（`core.hooks` 能力位）与 `FDBG v2`** 调试桥协议/CLI。
- **`01-worker` 32 B 修复**，以及 15 个 C2.01 WLM 的显式能力/绑定矩阵。
- **隐藏 13 个未就绪开关**：扩展门禁对隐藏项保持拒绝激活与访问。
- **隐藏服务首次打开被拒绝后的等待重试（hidden-open 15/15）**：六个 EL0 客户端不再因首次 `FX_CAPABILITY` 直接 FAULT。
- **`0x116` / `0x117` 原生视频菜单**与 5 条中文帮助文本。
- 照片/视频工具、N-RAW、H.265/ProRes、像素位移、WAV 快门、HEIF/NEFX 等 C2.01 Port 与宿主测试。

公开扩展仍须遵守前像、owner/generation 租约、回滚与生命周期门禁；Flash/NOR/NAND 写擦除、内部 NVM 写、刷机与任意地址写均被禁止。

## 开发入口

- `src/platform/z63_c201/`：C2.01 Port、菜单、RAW/N-RAW、原生视频菜单、调试桥、照片工具与原生服务。
- `include/`、`core/`、`adapters/`、`src/`：SDK、扩展门禁、绑定与平台适配。
- `wlm-src/`、`modules/`：C2.01 EL0 模块源码。
- `tests/`：宿主回归、编译夹具与前像检查。
- `host/`、`tools/`：离线主机工具、构建入口与静态检查。
- `docs/`：架构、模块开发、接口、调试桥与验证边界。

所有开发、构建和验证均在本地离线完成；不连接相机、不写卡、不启动 QEMU。

## 验证

```sh
python -B tools/check_public_export.py
python -B -m unittest \
  tests.test_public_export \
  tests.test_z63_services \
  tests.test_z63_item51_photo \
  tests.test_z63_fenestra_gate \
  tests.test_z63_debug_bridge \
  tests.test_z63_item51 \
  tests.test_z63_wlm_matrix \
  tests.test_z63_worker \
  tests.test_z63_hidden_open -v
```

构建 C 夹具需要 PATH 中有 `clang` 或 `gcc`。需要本地原厂镜像或已构建 C2.01 卡包的测试会在缺少输入时自动跳过，不会伪造通过。

## 脱敏与边界

- 仓库只包含 UTF-8 文本源码、文档和合成夹具；不包含原厂固件、ROM、镜像、密钥、凭据、本机绝对路径或大二进制产物。
- 公开包不内嵌整机固件 SHA-256；源码中的身份常量以全零占位。窗口前像仍在构建/验证时逐字节校验。
- 自动化检查不连接相机、不写卡、不启动 QEMU。
- `SHA256SUMS.txt` 是早期 `v0.1.0-c98c21e` 发布二进制的历史校验清单，不作为当前源码构建产物。

项目材料沿用 [LICENSE](LICENSE)、[NOTICE](NOTICE) 与 [EXCEPTIONS.md](EXCEPTIONS.md) 中的许可和商业摄影例外。
