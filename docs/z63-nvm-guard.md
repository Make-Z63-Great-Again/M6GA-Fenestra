# Z6III C2.01 DataService NVM 守护与虚拟 NVM

## 结论

C2.01 的 DataService 写/擦前像已在原厂 EG 上核对，Port 默认不为任何新功能解锁内部 NVM 写入。
只有至少一个兼容 `.wlm` 即将启动时才置位 `nvm_guard_latched`，之后本次启动即使模块停止或关闭也保持置位。
守护命中时三条写/擦路由不执行原厂 NVM 写擦；`APP_READY` 前虚拟存储尚未激活，写/擦请求被吞并为
fail-closed 的虚拟成功且不落盘，`APP_READY` 后才更新 Port 的 RAM Shadow Store。

## 前像与路由

- 写 `write_schema`：`0x40d72e14`，前像 `ff8302d1fe3b00f9f65708a9f44f09a9`
- 写 `write_block`：`0x40d7294c`，前像 `ff4302d1fe3300f9f65707a9f44f08a9`
- 擦 `erase_block`：`0x40d72ee4`，前像 `ff0301d1fe1300f9f44f03a908040051`
- DataService 块表：`0x440be158`，共 `0x85` 条，有效持久块 11 个：
  `07, 0d, 0e, 0f, 10, 11, 4c, 4f, 54, 56, 58`
- 掩码：`FX_Z63_NVM_LO=0x3e080`、`FX_Z63_NVM_HI=0x1509000`

`host/inspect_nvm_guard.py` 在任何一条指令、块 ID 或 RAM 映射漂移时中止构建。
`host/build_z63_card_port.py` 只生成上述三个写/擦路由；C2.01 原厂镜像尚未独立定位 DataService
读函数入口，所以不伪造 `read_schema`/`read_block` 前像。缺少读覆盖时，已写入块在同一次启动内由应用
RAM 状态保持一致；重启后的卡上重放可能滞后于原厂早期读取，这是当前 C2.01 的已知边界。

## 生命周期（APP_READY 前零卡 I/O）

1. 模块装载前：`activation.c` 只做原子 latch 并调用 `fx_z63_nvm_on_latch()`，仅置 RAM 的
   `armed` 标志，不打开任何卡文件。
2. `APP_READY`：`port.c` 先置 `state->app_ready=1`，再调用 `fx_z63_nvm_on_app_ready()`；
   此时才调用 `fx_nvm_virtual_activate()`，读取 `A:\FENESTRA\NVM\236BBD\B_<XX>.0/.1` 并校验
   72 字节 FNVM 头、目标 SHA-256、代次、ERASED tombstone 和 CRC-32。
3. 运行期：设置 worker 每 33 ms 调 `fx_z63_nvm_poll()`；仅在 `app_ready=1` 且已尝试激活后
   才把 dirty 块按 300 ms 去抖写入交替 A/B 槽。写卡失败把状态降级为 `Volatile`（RAM-only），
   内部 NVM 仍由 guard 阻断。
4. 关机：`FX_BOOT_SHUTDOWN` 在调试桥与卡卸载之前强制 flush 一次；未到 `APP_READY` 或未尝试激活时
   不会触卡。
5. `fx_z63_nvm_clear()` 只允许在 APP_READY 之后调用，删除该目标的 A/B 卡文件并清空 RAM Shadow；
   当前没有新增可从主机远程触发的清除入口。

`src/nvm_virtual.c` 的 A/B 交替、CRC-32、错误目标拒绝、掉电恢复、读错误降级和 Clear 由
`tests/test_batch_a_mmu_nor_nvm.py` 的宿主夹具覆盖；C2.01 块表/掩码/前像与生命周期顺序由
`tests/test_nvm_guard.py` 覆盖；完整 Port 编译由 `tests/test_z63_nor_overlay.py` 覆盖。

## 真机核对字段

先经卡包写入并在相机内启用一个兼容模块，确保模块会使 guard latch。之后由已授权的调试桥执行
DIAG dump，读取 `A:\FENESTRA\DIAG.TXT`：

- `nvm_guard=1`：本次启动已 latch；`0` 表示未触发（例如没有兼容模块）。
- `nvm_virtual=0/1`：APP_READY 后是否已开启虚拟存储；`0` 时虚拟写/擦被丢弃，内部 NVM 仍阻断。
- `nvm_healthy=1`：卡上 NVM 目录可写；`0` 表示已降级到 Volatile。
- `nvm_status=0/1/2/3/4`：Normal/Volatile/Virtual/Clearing/Cleared。
- `nvm_writes` / `nvm_erases`：本次启动命中的写/擦请求计数，应随相机设置修改增加。
- `nvm_dirty` / `nvm_flush` / `nvm_errors`：待刷、已刷与写卡错误计数；稳定后 `dirty` 应回落。

真机步骤：修改一项会写 DataService 的相机设置；等待超过 1 秒；关机再开机；确认相机设置保留，
且卡上 `A:\FENESTRA\NVM\236BBD\B_<XX>.0` 或 `.1` 有对应文件、`nvm_errors=0`。不要用本仓库任何命令
写机身 Flash/NOR/NAND/NVM。该流程尚未在物理 Z6III 上执行；QEMU phase=4 只证明冷启动可进入用户空间。
