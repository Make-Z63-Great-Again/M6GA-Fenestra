# Fenestra for Nikon Z6III (C2.01)

Nikon Z6III (C2.01) 纯卡加载扩展发布仓库（基于 AnyZCam `.zplugin` + `A:\FENESTRA\`）。

## 安全边界
- **零 Flash / NOR / NAND 写入**：仅从主卡槽（Slot 1 / `A:\`）加载 `BOOT.BIN`、`PORTS\P_236BBD.BIN` 与 `.wlm` 模块，不改写机身固件区。
- **随时恢复原厂**：拔卡或删除卡根目录 `FENESTRA\` 即可 100% 退回官方 C2.01。

## 快速安装步骤
1. 下载 **[AnyZCam (ZFlashKit)](https://github.com/AnyZcam/ZFlashKit)**（或访问 [anyz.cam](https://anyz.cam)），按 AnyZCam 教程进入服务模式并安装 Release 中的 `z63-fenestra-c201-loader-candidate.zplugin`。
2. 下载 Release 中的 `Fenestra-Z6III-C2.01-c98c21e.zip`，将解压出的 `FENESTRA/` 目录放入存储卡根目录（`A:\FENESTRA\`）。
3. 插卡开机，进入 `设定 > Fenestra` 即可启用。**若首次开机未加载出 Fenestra 菜单，请将相机电池拔出重新装入，再彻底冷启开机一次。**

## 相关仓库
- 开发工具链：[Z63-Ultra/fenestra-devtools](https://github.com/Z63-Ultra/fenestra-devtools)
- 仿真环境：[Z63-Ultra/qemu-z63](https://github.com/Z63-Ultra/qemu-z63)