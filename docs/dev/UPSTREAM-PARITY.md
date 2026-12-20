# Z6III C2.01 与上游 Fenestra v1.0 差距表

更新时间：2026-12-20。范围以 Fenestra v1.0 README 与 docs/anyzcam.md、card-payload.md、design-decisions.md、porting.md、module-format.md 为准。初版基于 `w1-v4-features`（`003b411`）静态核对；Safe Format 行已按分支 `safe-format-c201-20261220` 更新，其余行未重新核对。未执行真机或实体卡。

| 上游特性 | 状态 | 证据 | 结论与缺口 |
|---|---|---|---|
| AnyZCam `.zplugin` 免密钥安装 | 部分 | `host/` 有 zplugin/card 构建入口，`docs/anyzcam.md` 描述 SAPLUGIN 与前像校验 | 有生成链但须用 C2.01 原厂固件夹具 复跑，确认 loader 产物与离线 replay。禁止真机写入。 |
| FNB3+FPI1 PIE DDR Core & Ports | 部分 | `host/build_z63_card_port.py`、`host/card_payload.py`、`src/card_boot_entry.c`、`src/core_port.c` | 代码存在，需针对 C2.01 原厂镜像完成前像校验、包构建与 phase=4 验证。 |
| FNOR v1/v2 叠加（SOLID、SNOR_USER、Live DDR） | 部分 | `host/nor_file.py`、`docs/nor-porting.md`、`src/nor_overlay.c` | 具备格式/解析基础，需核实 Z6III profile 的 SOLID/SNOR_USER/Live DDR 路径。机身 NOR 写擦保持禁用，只做内存/卡上叠加。 |
| 槽 0 独占的多机单卡 | 部分 | `src/card_boot_entry.c`、`src/storage_paths.h`、`docs/anyzcam.md` | 已有 A: 路径与 Port 选择逻辑，需补齐 slot 1 不探测、TAG6 选择和无匹配 stock fallback 的独立测试证据。 |
| Safe Format 格卡保护 | 已实现（C2.01，默认关，真机未验） | `docs/z63-safe-format.md`、`src/platform/z63_c201/safe_format.c`、`safe_format_routes.S`、`host/z63_safe_format_preimages.py`、`tests/test_z63_safe_format.py` | C2.01 的格式化入口不是 PrFILE2 的 `0x18`/`0x1e` 函数，而是 EG「按槽存储类」接口表；只挂 A 卡（slot 0）位点，B 卡保持原厂。开关在 SETUP 菜单「格卡保护」（GATE.CFG 最后一位，默认关）。核心算法复用上游 `src/card_safe_format.c`：只清 `A:\DCIM`、`A:\MISC`，保留 `A:\FENESTRA` 与其他目录。fail-closed：卡未挂载、启动中止、IO 回调缺失、`A:\FENESTRA` 探测返回「不存在」以外的错误 → 拒绝格式化，不回落原厂。QEMU phase=4 通过，但 QEMU 不派发原生卡挂载，格式化行为只有静态与 host 证据。 |
| DataService NVM 守护与卡备份虚拟 NVM（A/B CRC-32） | 部分 | `src/platform/z63_c201/nvm_guard.c`、`src/virtual_nvm.c`、`host/inspect_nvm_guard.py` | 已有守护与虚拟存储代码，需以 C2.01 原厂地址完成静态前像校验，验证 A/B 原子写、CRC、Volatile 降级和 Clear。禁止内部 NVM 写。 |
| USB Debug op 9/10/11、16×16 MiB loader、256 KiB PTP、128 KiB FXL3 Linux 桥、Win/Linux/macOS 工具端 | 部分 | `src/debug.c`、`src/z63_debug_protocol.c`、`modules/debug_bridge`、`host/z63_debug_cli.py`、`docs/z63-debug-bridge.md` | 协议和工具存在，需补齐 op/容量边界与三平台工具验证。默认关闭、只读白名单，禁止 Flash/NVM 写。 |
| Core 冻结 / Port 不受限分离 | 部分 | `src/core_port.c`、`include/fenestra_core_port.h`、`docs/card-payload.md` | 已有 ABI/身份校验和分层入口，需验证 Core 更新无需 Port 重编译且不破坏 stock fallback。 |
| 外部模块启用开关 | 部分 | `include/fenestra_switches.h`、`core/extension_gate/fenestra_switches.c`、`src/platform/z63_c201/menu.c` | 有开关声明和菜单，需核对 `MODULES.CFG` 持久化、默认关闭、故障回退，并与 WLM manifest 统一。 |
| 原生驻留模块（`fenestra-z6iii` PR #1 `c201-native`） | 部分（待审 PR） | `src/native_modules.c`、`include/fenestra_native_modules.h`、`docs/native-extensions.md` | 本地有 native 框架。需先审组织仓 PR #1 的绑定/入口 ABI/生命周期，统一 MODULES.CFG 与 WLM 自声明菜单，避免两套开关。 |
| `.wlm` v1-v4 格式与前置校验 | 已支持（静态） | `host/module_header.py`、`host/pack_module.py`、`include/fenestra_module.h`、`src/module.c`、`docs/module-format.md` | 格式、SHA-256、identity、segments、relocations、capability fail-closed 均有实现。仍需把验证纳入本次卡包回归。 |
| APP_READY 前无卡 I/O / 启动回退 | 部分 | `src/platform/z63_c201/boot_timing.c`、`src/platform/z63_c201/startup.c`、`src/card_boot_entry.c` | 有时序门与 stock fallback 代码，需 hook-audit 和 coldboot phase=4 证明所有早期写卡路径被阻断。 |

## 实施与证据边界

1. 复用 `w1-v4-features` 与组织仓 `fenestra-z6iii` PR #1 的代码，不另写平行实现。
2. 以 `本地配置的 C2.01 原厂固件夹具` 做 C2.01 静态前像分析，构建失败即停止。
3. Safe Format 已实现，证据与真机步骤见 `docs/z63-safe-format.md`。其余各行没有补齐：NVM 守护的 C2.01 前像校验、USB Debug op/容量边界、槽 0 独立测试、Core/Port 分离验证都仍是「部分」。
4. NVM 只允许卡上 A/B CRC-32 虚拟存储，任何必须写机身 Flash/NOR/NAND/NVM 的项标为需主人决定，不实现。
5. 每组完成后运行 `tools/hook-audit.py` 与 `tools/qemu-coldboot.ps1`，要求 phase=4。
