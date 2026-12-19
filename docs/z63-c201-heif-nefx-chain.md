# Z6III C2.01 10-bit SDR HEIF 编码提交链 & 像素位移合成适配器

## 1. 静态反汇编核实结论（`<stock-image.bin>`，88,830,365 B，SHA-256 `<stock-image-sha256>`）

### HEVC Still 单帧提交与封装链（证据 A：Ghidra 12.1.4 逐指令复核）

- 静止任务 `0x402fd540` 建立 `0xf0` 描述符，经 `0x40c32b50` 校验（宽 `[+8]` 按 32 字节对齐、位深 `+4` 为 8/10）后组 `0x220` 配置块（`0x402ffe60`），由 `0x40c33034` 下发。
- 工作线程 `0x40c39c40` 事件位 6 在状态 `*piVar7 == 2` 时构造 32 B 描述符：`desc[0]=帧地址`、`desc[1]=字节长度`、`desc[2]=0x18/0x1c`、`desc[3]=1`，调用 `0x40c3483c(op=0x33, desc)`。
- `0x40c537d0`（本次导出复核）：`dev[0x22a8]==0` 时写寄存器 `0x184=desc[0]`、`0x188=desc[1]>>10`、`0x180=desc[2]|flag8`，提交后经 `0x40c3f700` 等待完成；成功回读输出寄存器 `dev[0x4b0]`，把**真实编码字节数**写回 `desc[1]`。
- 封装挂接在 `0x406f67b4` 照片写出函数内：`0x406f77e0 bl 0x40ccf56c` 初始化 BMFF 写对象（`memset 0x3d48` → `b 0x40ccfcfc` → `0x40cd2744` 初始化 `0x42b6c7d8` 品牌表及各 box 子对象），`0x406f7804 bl 0x40ccf5d8` 把 `{ptr, len}` 码流写入 `mdat` item。
- 色彩边界：`heif_box_core` 支持 sRGB（nclx 1/13）与 BT.709/BT.470BG/SMPTE170M 矩阵；**AdobeRGB/ICC 不合成、不重标**，fail-closed 返回 `Z63_PORT_UNSUPPORTED`。

### SDR HEIF 模式到编码/写出调用点静态复核（2026-12-19）

同一未修改 C2.01 `<stock-image.bin>` 上核实：`0x40e94108` 读取 `ctx+0x2fc` 模式，`0x40e9410c` 比较 `#1`，`0x40e94110` 进入 HEIF 编码分支；唯一作业入口 `0x40e941dc bl 0x40e5fae4`，后者 `0x40e5fb20 bl 0x40c9662c` 进入串行状态机。状态机在 `0x40c96764` / `0x40c96868` 两次调用 `0x40c96dac`；该步以 `0x40c96df8 bl 0x40c98378`、`0x40c96e04 bl 0x40c98564` 准备配置/描述符，并在 `0x40c96e44`/`0x40c96e4c`/`0x40c96e5c` 把 `[param+24]==1` 写入描述符首字节（该字段在参数块初始化时被 `0x4105cc3c` 写 1，尚未证明与 `ctx+0x2fc` 同值），再由 `0x40c96e64 bl 0x40c5b220` 校验、`0x40c96eb4 bl 0x40c5b238` 提交。提交分派 `0x40c41c58`/`0x40c41c5c`/`0x40c41c60`/`0x40c41c78 b 0x40c537d0` 落到寄存器写/等待/编码长度回写链（`0x40c53848`、`0x40c5385c`、`0x40c538cc`、`0x40c5391c`、`0x40c539b0`）；结果经 `0x40e941e8`/`0x40e941ec`/`0x40e941f0` 状态判断后从 `0x40e9421c bl 0x40e5fef0` → `0x40e5ff04 bl 0x40c964d4` 拷贝到输出缓冲。以上仅为静态调用点证据，本片未安装 stock 路由，`wired` 仍为 0，未做硬件编码/像素/命名验收。

### 像素位移合成回调链（证据 A/B）

- C2.01 官方指南明确“照片合成由 NX Studio 完成”，机内 EG 负责 4/8/16/32 张电子快门序列与异步任务状态。
- 异步工作对象收尾函数 `0x40e83108`（本次导出复核）：清除共享对象 `0xa03d420f8` 与回调 `0xa03d43c60`，若原状态码 `+0x688c==0` 则采用 `+4` 标记字节，经 `0x41044e14`/`0x4103ec18` 释放并回调 `0x40e0009`。
- 适配器将机内“重排 RAW”扩展为基于 `nefx_merge_core` 的已注册 Bayer/RGB 样本流式合成（不解 NEF、不估计位移、不做亚像素超分）。

## 2. Port 适配器契约（`adapters/fenestra/c201_heif_nefx_port.h/.c`）

- **72 KiB 固定缓冲，零堆分配**：`z63_c201_port_ctx.storage[73728]`，HEIF 封装与 NEFX 合成共用同一块缓冲；超出容量返回 `Z63_PORT_NO_SPACE` 且不写出。
- **SHA-256 前像 fail-closed**：`z63_c201_preimage_verify` 按 stage-6 映射范围 `[0x41800000, 0x451f9000)` / `[0xa00000000, 0xa40000000)` 校验；**超出该范围的窗口标 `flags=0x3`**（`DEFERRED | HOST_VERIFIED`），跳过运行期读取但必须带宿主已验证标记，否则拒绝。
- **op `0x33` 门控**：`z63_c201_hevc_submit_validate` 校验 `flags ∈ {0x18, 0x1c}`、`count==1`、非零长度与 16 字节对齐，并在任何提交前完成前像校验。
- **事务式合成与回退**：NEFX `begin/stage/commit/abort` 将输出暂存于 72 KiB 缓冲，读取失败、取消、提交不完整或容量不足时调用 `abort` 清空发布指针，不暴露部分结果。

## 3. 宿主验证

```powershell
pwsh -File tests\run_c201_heif_nefx_tests.ps1
```

- `test_port.exe`：23 组用例通过（窗口边界 `0x3` 标记、700 B 跨块 SHA-256 校验与篡改拒绝、op `0x33` 参数门控、真实 10-bit Main 10 HEVC 主图+缩略图封装、AdobeRGB 拒绝、>72 KiB 拒绝、4 帧 Bayer 偶位移与 4 帧 RGB 奇偶混合位移数值逐像素核对、读取失败/取消回滚）。
- `clang --analyze` 对 `nefx_merge_core.c:187` 报一处潜在除零告警；经核查 `plan()` 已对全部 RGB 输出奇偶站点检查 `counts>0`，属跨过程分析误报，未改动 Dot 核心。
- 未验证：未修改主集成树、未 push、未刷机、未启动 QEMU、未做实机编码或像素位移验收。
