# Z6III C2.01 与上游 Fenestra v1.0 差距表

更新时间：2026-12-20。范围以 Fenestra v1.0 README 与 docs/anyzcam.md、card-payload.md、design-decisions.md、porting.md、module-format.md 为准。本表基于当前 `w1-v4-features`（`003b411`）与 C2.01 源码静态核对，离线证据不等同于真机验收。

| 上游特性 | 状态 | 证据 | 结论与缺口 |
|---|---|---|---|
| AnyZCam .zplugin 免密钥安装 | 已支持（离线） | host/、	ests/test_zplugin.py | v6/v7 生成、CRC、窗口和拒绝用例已有宿主证据，C2.01 镜像重跑与真机安装仍待主人安排。 |
| FNB3+FPI1 PIE DDR Core & Ports | 部分 | `host/build_z63_card_port.py`、`host/card_payload.py`、`src/card_boot_entry.c`、`src/core_port.c` | 代码存在，需针对 C2.01 原厂镜像完成前像校验、包构建与 phase=4 验证。 |
| FNOR v1/v2 叠加（SOLID、SNOR_USER、Live DDR） | 部分 | `host/nor_file.py`、`docs/nor-porting.md`、`src/nor_overlay.c` | 具备格式/解析基础，需核实 Z6III profile 的 SOLID/SNOR_USER/Live DDR 路径。机身 NOR 写擦保持禁用，只做内存/卡上叠加。 |
| 槽 0 独占的多机单卡 | 已支持（宿主） | 	ests/test_multi_camera_card.py、	ests/multi_camera_card_fixture.c | 已验证 A: 独占、固件 tag、身份匹配、冲突和损坏包 fail-closed，实体多机单卡仍需真机项。 |
| Safe Format 格卡保护 | 部分（外部会话） | `docs/anyzcam.md`；实现由 `w1-safefmt` 会话 `ctx_bca6a1366189` 负责 | 本任务只登记依赖，不重复改动。验收须确认 fail-closed、仅清理媒体目录并保留 FENESTRA/SAPPLED.BIN。 |
| DataService NVM 守护与卡备份虚拟 NVM（A/B CRC-32） | 已支持（宿主） | src/nvm_guard.c、src/nvm_virtual.c、	ests/test_nvm_guard.py | 已验证 mask、CRC/表不匹配 fail-closed，故障注入与机身 NVM 均不做。 |
| USB Debug op 9/10/11、16×16 MiB loader、256 KiB PTP、128 KiB FXL3 Linux 桥、Win/Linux/macOS 工具端 | 已支持（宿主协议） | 	ests/test_z63_debug_bridge.py、	ests/test_fenestra_devtools.py | 已验证协商、只读标志、容量拒绝、分页、回滚和写入默认拒绝，跨平台实际设备连接仍待真机。 |
| Core 冻结 / Port 不受限分离 | 已支持（宿主 ABI） | src/core_port.c、include/fenestra_core_port.h、	ests/test_core_port.c | ABI、身份、CRC、边界、IAT 排序和缺失导出均 fail-closed，Core-only 包级复放仍待验证。 |
| 外部模块启用开关 | 已支持（静态/宿主） | src/module_manager.c、src/platform/z63_c201/fenestra_gate.c、	ests/test_z63_wlm_matrix.py | MODULES.CFG 按 manifest ID 读取，未知 ID 不启用，包先校验再进入，真实菜单读回仍待真机。 |
| 原生驻留模块（组织仓 PR #1 c201-native） | 已支持（代码已在基线） | src/native_modules.c、src/resident_native.c、组织仓 PR #1 commit 2127262 | 已审阅模块页/ABI2 rows，基线保留 resident 生命周期和 Port 卡白名单，真机驻留仍待验证。 |
| `.wlm` v1-v4 格式与前置校验 | 已支持（静态） | `host/module_header.py`、`host/pack_module.py`、`include/fenestra_module.h`、`src/module.c`、`docs/module-format.md` | 格式、SHA-256、identity、segments、relocations、capability fail-closed 均有实现。仍需把验证纳入本次卡包回归。 |
| APP_READY 前无卡 I/O / 启动回退 | 已支持（静态） | src/platform/z63_c201/startup.c、src/card_boot_entry.c、	ests/test_z63_boot.py | 启动回退及时序门有宿主覆盖，hook-audit 与 QEMU 冷启需在工具环境具备时重跑。 |

## 实施与证据边界

1. 复用 `w1-v4-features` 与组织仓 `fenestra-z6iii` PR #1 的代码，不另写平行实现。
2. 以 `C:\WorkSpace\Z63-Ultra\out\fenestra-c201-takeover\c201-eg-li\eg.bi` 做 C2.01 静态前像分析，构建失败即停止。
3. Safe Format 由 `w1-safefmt` 负责，本表只跟踪依赖。
4. NVM 只允许卡上 A/B CRC-32 虚拟存储，任何必须写机身 Flash/NOR/NAND/NVM 的项标为需主人决定，不实现。
5. 每组完成后运行 `tools/hook-audit.py` 与 `tools/qemu-coldboot.ps1`，要求 phase=4。

