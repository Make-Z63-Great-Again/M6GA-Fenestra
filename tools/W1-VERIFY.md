# W1 统一验收脚本（Z6III C2.01）

位置：`tools\w1-verify.ps1`。在仓库根目录执行。

## 用法

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\w1-verify.ps1 -Worktree <工作树路径>
```

跳过 QEMU（其余 5 步照跑，JSON 里 `qemu.verdict=skipped`，不影响退出码）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\w1-verify.ps1 -Worktree <工作树路径> -SkipQemu
```

可选参数：`-QemuTimeoutSec 90`（单次 QEMU 探测超时）、`-LockTimeoutSec 1800`（QEMU 锁等待上限，默认 30 分钟）、`-Hif <ZH_CN.HIF>`（或环境变量 `FENESTRA_W1_HIF`）。

## 脚本执行内容

脚本不内置任何本机路径，工具位置全部来自环境变量：

| 变量 | 含义 |
|---|---|
| `FENESTRA_LLVM_BIN` | 必填。clang、ld.lld、llvm-nm、llvm-objcopy 所在目录，与 Python 目录一起放到 `PATH` 最前 |
| `FENESTRA_Z63_ORIGINAL` | 必填。本地保存的原厂固件镜像；脚本同时写入 `Z63_STOCK_EG_201` / `Z63_STOCK_EG` |
| `FENESTRA_QEMU_FIXTURES` | QEMU 夹具根目录（含 `scripts\fenestra_flow.py` 与 `fixtures\fenestra-c201\`）；`-SkipQemu` 时可不设 |
| `FENESTRA_QEMU` | `qemu-system-aarch64.exe` 的路径；`-SkipQemu` 时可不设 |
| `FENESTRA_QEMU_LOCK` | 可选。QEMU 互斥锁文件，默认 `%TEMP%\fenestra-qemu.lock` |
| `ZFLASHCORE_HOST` | 可选。ZFlashCore 的 `mksappatch.py` |
| `FENESTRA_W1_HIF` | 可选。中文界面字体 `ZH_CN.HIF` |

脚本另外设置 `FENESTRA_CLANG`、`FENESTRA_LLD`（由 `FENESTRA_LLVM_BIN` 推出）和 `PYTHONUTF8=1`。

按顺序执行，日志写入 `<Worktree>\build\w1-verify\`：

1. `card-core` → `core\FENESTRA\BOOT.BIN`、`card-core.log`
2. `card-port --target z63-c201 --firmware <FENESTRA_Z63_ORIGINAL>` → `port\FENESTRA\PORTS\P_236BBD.BIN`、`card-port.log`
3. 全部 WLM：`wlm-src\build_wlm.py` 构建剩余 6 个旧本地化模块；若存在 `modules\debug_bridge\module.c` 则用 `--emit-manifest` 额外构建 `debug_bridge.wlm` 及 manifest，共 7 个 → `card\FENESTRA\`、`wlm-build.log`、`wlm-debug-bridge.log`、`wlm-verify.log`。同时把 BOOT/Port 与 MiSans `ZH_CN.HIF` 放入 `card\FENESTRA\`，并镜像到测试约定的 `build\c201-integrated\card\FENESTRA\`（`test-card-mirror.log`）。
4. 宿主全量 unittest：`python -B -m unittest discover -s tests -v` → `host-unittest.log`
5. `check_zh_ui.py --card-dir <card>\FENESTRA --wlm-src <Worktree>\wlm-src` → `check-zh-ui.log`
6. QEMU 冷启一次：用 `FENESTRA_QEMU_LOCK` 互斥（最多等 30 分钟，结束必删自己的锁）。以夹具原厂镜像 + `loader.zplugin` + `S_236BBD.0` + `GYRO.ON` 和刚构建的 FENESTRA 目录生成独立虚拟卡，调用 `<FENESTRA_QEMU_FIXTURES>\scripts\fenestra_flow.py`（`--style default`）与 `FENESTRA_QEMU` 指定的可执行文件冷启，记录 `qemu-install.log`、`qemu-card.log`、`qemu-run.log`、`qemu-judge.log` 与 `qemu\run\result.json`。

QEMU 判定：`phase == 4` 且 `result == 0` 且 `worker_count > 0`。通过后删除虚拟卡的 `card.raw`、`eg.installed.bin`、`plugin-store.bin`、`snor.bin`、`nand.img` 大文件，保留 `result.json` 与日志；失败时保留现场便于排查。

## 输出

最后一行是单行 JSON，例如：

```json
{"ok":true,"worktree":"...","branch":"...","head":"...","steps":{"card_core":"pass","card_port":"pass","wlm":"pass","host_unittest":"pass","check_zh_ui":"pass","qemu":"pass"},"host_unittest":{"status":"OK","ran":226,"skipped":4,"failures":0,"errors":0},"wlm_built":15,"boot_sha256":"ecbb8026...","port_sha256":"29a515dd...","qemu":{"phase":4,"result":0,"worker_count":3,"stage":8,"ready_seconds":6.5,"verdict":"pass","lock_waited_seconds":0,"lock_removed":true},"logs":"...","duration_seconds":...}
```

所有非跳过步骤通过时退出码 0，否则 1。`BOOT/Port SHA` 为本轮新构建文件的 SHA-256。

## 验收记录（2026-12-19）

在独立的分离工作树（`git worktree add --detach`，基于 `cc35389b68d46b297946d2d64ac0865fd767f9c5`，未改原整合工作树）执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\w1-verify.ps1 -Worktree <验收工作树>
```

结果：`ok=true`，6 步全部 `pass`；宿主 `Ran 226 tests` / `OK (skipped=4)`；`wlm_built=15`；QEMU `phase=4 result=0 worker_count=3 stage=8`，`lock_removed=true`；BOOT SHA-256 `ecbb80263149f634dbf0208bfc44d7164d825737828386fabc68f0e4190f3541`，Port SHA-256 `29a515ddef95aeb24a4433b1f028225106653b48869c0b6aaa300db76520ec59`。通过后大体积 QEMU 临时文件已清理，只保留 `result.json`、`qemu.err.log` 与各步日志（约 6 MB）。

## 夹具与边界

- 字体 `ZH_CN.HIF` 不入库：按 `-Hif` / `FENESTRA_W1_HIF` → 工作树内 `out\c201-integrated-20261219\FENESTRA\FONTS\` → `fonts\` → `out\fonts\` 的顺序查找。
- 固定夹具与 QEMU 可执行文件只通过 `FENESTRA_QEMU_FIXTURES` / `FENESTRA_QEMU` 提供，均不入库。
- 脚本拒绝实体卡盘符（`E` 盘）路径，不读写实体卡、不写 Flash/NVM、不 push；QEMU 仅操作 `<Worktree>\build\w1-verify\qemu\` 下的私有虚拟盘与 NOR 副本。
