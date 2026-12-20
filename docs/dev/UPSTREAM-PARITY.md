# Z6III C2.01 与上游 Fenestra v1.0 差距表

更新时间：2026-12-20。范围以 Fenestra v1.0 README 与 docs/anyzcam.md、card-payload.md、design-decisions.md、porting.md、module-format.md 为准。本表基于当前 `w1-v4-features`（`003b411`）与 C2.01 源码静态核对，未执行真机、实体卡或 QEMU。

| 上游特性 | 状态 | 证据 | 结论与缺口 |
|---|---|---|---|
| AnyZCam `.zplugin` 免密钥安装 | 已支持（离线，默认关） | `host/z63_loader_profile.py`、`host/build_card_loader.py`、`host/zplugin.py`、`tests/test_z63_zplugin_loader.py` | C2.01 loader 生成 7056 B SAPLUGIN v6（679 条记录，仅触及 unit 15/107，LOADER 分区零改动），`zplugin-inspect` 离线 replay 与错误前像拒绝通过；真机安装未做。 |
| FNB3+FPI1 PIE DDR Core & Ports | 已支持（离线，默认关） | `host/build_z63_card_port.py`、`host/card_payload.py`、`src/card_boot_entry.c`、`src/core_port.c`、`tests/test_card_payload.py`、`tests/test_z63_boot.py` | C2.01 共享 Core（311300 B，655 个 RELATIVE 重定位，582 个导出）与 PIE Port（309256 B，749568 B 总内存，117 条 veneer 路由）通过 FNB3/FPI1 头、CRC-32、语义 ABI 与 PIE 重定位校验；phase=4 见每轮 `w1-verify` 记录。 |
| FNOR v1/v2 叠加（SOLID、SNOR_USER、Live DDR） | 已支持（C2.01 离线，默认关） | `host/inspect_nor_access.py`、`host/inspect_nor_resource.py`、`host/inspect_nor_cpu.py`、`host/build_z63_card_port.py`、`tests/test_z63_nor_overlay.py`、`docs/nor-porting.md` | C2.01 同步 profile：3 条资源指针前像 + 回调包装 + 3 条 MMU 门，共 7 条默认关路由；`0x40cb8098` 是同步缓存映射器，不是异步 `copy_submit`，已证实并刻意不挂错 ABI。SOLID/SNOR_USER/Live DDR 走 Core 叠加；纯缓存映射消费者未透明覆盖，机身 NOR 写擦仍禁用。 |
| 槽 0 独占的多机单卡 | 已支持（离线） | `src/card_boot_entry.c`、`src/storage_paths.h`、`host/platform_profiles.py`、`tests/test_z63_slot0_exclusive.py` | C2.01 只使用槽 0 的 `A:`；`236BBD` 唯一映射到 `P_236BBD`，loader/Port 选择不探测 `B:`；无匹配负载或不匹配 TAG6 走 stock CAS fallback，独立测试覆盖 TAG6 唯一性、`BOOT.BIN`/Port 名与无写卡。真机多机单卡切换未做。 |
| Safe Format 格卡保护 | 已支持（C2.01 离线，默认关，PR #16 待审） | `src/card_safe_format.c`、`src/platform/z63_c201/port.c`、`tests/test_z63_safe_format.py`、`docs/z63-safe-format.md` | C2.01 只挂槽 0 A 卡的存储类格式化入口（opcode `0x1e`），B 卡保持原厂；前像与门禁默认关，探测失败 fail-closed，不落入原厂格式化。仅清理媒体目录并拒绝 `A:\FENESTRA`、`A:\SAPPLED.BIN`；QEMU 看不到原生格式化路径，真机行为与 `DIAG.TXT` 的 `safe_format=` 字段未验。 |
| DataService NVM 守护与卡备份虚拟 NVM（A/B CRC-32） | 已支持（C2.01 离线，守护仅随模块启动） | `host/inspect_nvm_guard.py`、`host/build_z63_card_port.py`、`src/nvm_virtual.c`、`src/platform/z63_c201/data_service.c`、`tests/test_nvm_guard.py`、`tests/test_batch_a_mmu_nor_nvm.py`、`docs/z63-nvm-guard.md` | 3 条写/擦前像与 11 个持久块 ID 通过原厂 EG 校验；命中后不执行内部 NVM 写擦。模块启动前只 latch，APP_READY 后才读卡激活 A/B CRC-32 虚拟存储，退出前强制 flush，卡错误降级 Volatile；无模块时保持原厂行为。C2.01 读函数入口未见前像，故不伪造读路由，重启重放可能滞后于早期读取。禁止内部 NVM 写。 |
| USB Debug op 9/10/11、16×16 MiB loader、256 KiB PTP、128 KiB FXL3 Linux 桥、Win/Linux/macOS 工具端 | 已支持（离线合同，默认关） | `include/fenestra_native_rtos.h`、`src/native_rtos.c`、`src/z63_debug_protocol.c`、`src/platform/z63_c201/debug_bridge.c`、`host/z63_debug_cli.py`、`host/fenestra_devtools.py`、`tests/test_batch_c_debug_usb_linux_tools.py`、`tests/test_z63_debug_bridge.py`、`docs/z63-debug-bridge.md` | FXP2 op 9 `WRITE_MEMORY` 拒绝、op 10 调试后端、op 11 `CALL_EXT`；16 槽×16 MiB loader ring、64 KiB 输出、2048 B 命令、256 KiB PTP 上限与协商负载、128 KiB FXL3 staging 均有宿主 C/Python 合同测试；调试桥 feature id 24、卡写入 id 31，均默认关且主机 `GATE_SET` 拒绝 `id>=24`。真机 USB/IP 全卡读、Win WPD/WinUSB 与 Linux/macOS PyUSB 实机及三平台真机验收未做；禁止 Flash/NVM 写。 |
| Core 冻结 / Port 不受限分离 | 已支持（宿主回归） | `src/core_port.c`、`include/fenestra_core_port.h`、`tests/test_card_fenestra.py`、`tests/test_core_port_decoupling.c`、`docs/card-payload.md` | 旧 Port 在 Core 地址变化并新增导出、但语义 ABI 不变时仍通过 IAT 解析与安装；ABI 变化、缺导出、Port CRC 损坏、IAT 越界和 Port install 失败均在 attach 前 fail-closed，不安装/不挂接并保留 stock 路由。QEMU/真机组合验收未做。 |
| 外部模块启用开关 | 已支持（C2.01 离线，默认关） | `src/platform/z63_c201/fenestra_gate.c`、`src/platform/z63_c201/fenestra_gate.h`、`include/fenestra_switches.h`、`wlm-src/build_wlm.py`、`tests/test_z63_fenestra_gate.py`、`docs/dev/V4.md` | `A:\FENESTRA\MODULES.CFG` 使用 `FXMC` v1 20 B 头（魔数/版本/记录数/长度/CRC-32）加按模块 id 索引的 `master=`/`<id>=0/1` 正文；整份 CRC 或记录数不符即拒绝并回退 `GATE.CFG`/默认值，缺 `master=1` 不会开门，未知 id 保持关闭。保存先写 `GATE.CFG` 并精确回读，再写 `MODULES.CFG`，整张目录开关表与 WLM manifest `switch.id`/模块文件名统一；默认关、真机卡上掉电持久化未测。 |
| 原生驻留模块（`fenestra-z6iii` PR #1 `c201-native`） | 部分（待审 PR） | `src/native_modules.c`、`include/fenestra_native_modules.h`、`docs/native-extensions.md` | 本地有 native 框架。需先审组织仓 PR #1 的绑定/入口 ABI/生命周期，统一 MODULES.CFG 与 WLM 自声明菜单，避免两套开关。 |
| `.wlm` v1-v4 格式与前置校验 | 已支持（静态） | `host/module_header.py`、`host/pack_module.py`、`include/fenestra_module.h`、`src/module.c`、`docs/module-format.md` | 格式、SHA-256、identity、segments、relocations、capability fail-closed 均有实现。仍需把验证纳入本次卡包回归。 |
| APP_READY 前无卡 I/O / 启动回退 | 已实现（C2.01 离线，待 QEMU/真机复验） | `src/platform/z63_c201/boot_timing.c`、`src/platform/z63_c201/startup.c`、`src/platform/z63_c201/port.c`、`src/card_boot_entry.c`、`tests/z63_startup_fixture.c` | 精确 `FX_BOOT_APP_READY` 在控制页 `+4` 锁存 `8192`，Port attach 只建内存状态并做只读前像探测；gate/font、startup journal、settings worker、模块/菜单与 `LOADTIME.TXT` 延后到 APP_READY 后原子、单次执行，退出前清理。Loader 自身读取 `BOOT.BIN` 与 Port 是启动体系必需边界；真机掉卡、取消和完整启动时序未验。 |

## 实施与证据边界

1. 复用 `w1-v4-features` 与组织仓 `fenestra-z6iii` PR #1 的代码，不另写平行实现。
2. 以 `本地配置的 C2.01 原厂固件夹具` 做 C2.01 静态前像分析，构建失败即停止。
3. Safe Format 由 `w1-safefmt` 负责，本表只跟踪依赖。
4. NVM 只允许卡上 A/B CRC-32 虚拟存储，任何必须写机身 Flash/NOR/NAND/NVM 的项标为需主人决定，不实现。
5. 每组完成后运行 `tools/hook-audit.py` 与 `tools/qemu-coldboot.ps1`，要求 phase=4。
