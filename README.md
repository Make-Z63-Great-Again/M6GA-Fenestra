# Fenestra for Nikon Z6III (C2.01)

Z6III C2.01 Fenestra 公开开发源码，同时保留通用 Core、SDK、宿主工具与测试。
本快照整合自本地只读提交 `6e10c33`，包含最近的 C2.01 修复：

- `c8e2539`：MENU 安装时通过 stock page lookup 解析相机声音页。
- `40bfc2b`：校验 stock RAW 指令；N-RAW Port 使用单次状态快照。
- `6e10c33`：图像区域缺行保护；SDR 子菜单标记为 `SDR(HEIF)` / `SDR(JPEG)`。

## 开发入口

- `src/platform/z63_c201/`：C2.01 Port、菜单、RAW/N-RAW、照片工具与原生服务。
- `include/`、`core/`、`adapters/`、`src/`：SDK、扩展、绑定与平台适配。
- `tests/`：宿主回归、编译夹具与前像检查。
- `host/`、`tools/`：离线主机工具、构建入口与静态检查。
- `docs/`：架构、模块开发、接口与验证边界。

面向协作者的 C2.01 扩展可使用 `core.hooks` 与 `FX_SDK_NATIVE`（`0x80000`）
能力位；仍须遵守前像、owner/generation 租约、回滚与生命周期门禁。
Flash/NOR/NAND 写擦除、内部 NVM 写、刷机与任意地址写仍被禁止。

## 验证

```sh
python -B tools/check_public_export.py
python -B -m unittest tests.test_z63_services tests.test_z63_item51_photo \
  tests.test_z63_fenestra_gate tests.test_z63_debug_bridge tests.test_z63_item51 -v
```

构建 C 夹具需要 PATH 中有 `clang` 或 `gcc`。涉及原厂镜像的测试在没有本地
镜像时会自动跳过。

## 脱敏与边界

- 仓库只包含 UTF-8 文本源码、文档和合成夹具；不包含原厂固件、ROM、镜像、
  密钥、凭据、本机绝对路径或大二进制产物。
- 公开包不内嵌整机固件 SHA-256。需要整机身份绑定时，在本地设置
  `FENESTRA_C201_IMAGE_SHA256`；窗口前像仍逐字节校验。
- 自动化检查不连接相机、不写卡、不启动 QEMU。
- `SHA256SUMS.txt` 是早期 `v0.1.0-c98c21e` 发布二进制的历史校验清单，不作为
  当前源码构建产物。

项目材料沿用 [LICENSE](LICENSE)、[NOTICE](NOTICE) 与 [EXCEPTIONS.md](EXCEPTIONS.md)
中的许可和商业摄影例外。
