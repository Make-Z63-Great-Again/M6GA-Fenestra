---
name: fenestra-devtools
description: Read the Z6III C2.01 card over standard PTP/MTP with FDBG fallback, safely write only A:\FENESTRA, and run deploy/verify/rollback.
---

# Fenestra DevTools

Never touch `<external-drive>` or a physical card during QEMU/host work. Never flash, write
NOR/NAND/NVM, upload firmware binaries, or call arbitrary native/shell paths.
Card writes are restricted to `A:\FENESTRA\` and are **disabled by default**:
enable the debug bridge and toggle **Extensions menu -> System -> 卡写入 Card write**
on the camera before using `put`, `delete`, `rollback`, or `deploy`. The host
cannot enable this permission remotely.

## Commands

Run from the worktree with Python 3.12:

```powershell
python -B host\fenestra_devtools.py doctor --require-write
python -B host\fenestra_devtools.py read-all --output out\card-read
python -B host\fenestra_devtools.py put --name debug_bridge.wlm --file build\debug_bridge.wlm
python -B host\fenestra_devtools.py delete --name old.wlm
python -B host\fenestra_devtools.py rollback --name debug_bridge.wlm
python -B host\fenestra_devtools.py backups --name debug_bridge.wlm
python -B host\fenestra_devtools.py list
python -B host\fenestra_devtools.py audit
python -B host\fenestra_devtools.py diagnose
python -B host\fenestra_devtools.py smoke
```

`read-all` prefers standard PTP/MTP (`GetStorageIDs`, `GetObjectHandles`,
`GetObjectInfo`, `GetPartialObject 0x101b` chunked, `GetObject 0x1009`
fallback). FENESTRA/config/log files not exposed by standard PTP come from the
FDBG v2 `FS_LIST`/`FS_STAT`/`FS_READ_CHUNK` fallback. Downloads resume from
`.part` offsets, verify SHA-256, and use safe relative output paths. Windows
uses WPD; Linux/macOS uses PyUSB; `--usbip host:port` selects the USB/IP
transport.

Writes are atomic: chunked upload to a temp file, camera-side SHA-256/CRC32
readback verification, backup of the old version into
`A:\FENESTRA\BACKUP\`, rename into place, and readback verification again.
Limits: 16 MiB per file, 64 MiB managed total. Recording or card busy refuse
mutations. A low-power refusal hook is reserved, but its C2.01 battery
threshold binding is not yet verified. Refusals and operations are recorded in
`A:\FENESTRA\AUDIT.LOG` (also `audit`).

## Closed loop

```powershell
python -B host\fenestra_devtools.py deploy `
  --item debug_bridge.wlm=build\debug_bridge.wlm `
  --item GATE.CFG=local\GATE.CFG --state deploy-state.json
# Safest reload is a manual power-cycle: Z6III C2.01 has no
# preimage-verified safe WLM/config hot-reload path.
python -B host\fenestra_devtools.py conclude --state deploy-state.json
python -B host\fenestra_devtools.py rollback --state deploy-state.json
```

`deploy` backs up and uploads files, persists a transaction state, and exits
2 while awaiting restart. After reconnecting, `conclude` runs `doctor`,
`diagnose` (DIAG dump/logs/audit) and `smoke`; any failure automatically
restores previous files (or deletes newly created ones). `deploy
--wait-reconnect SECONDS` polls for the camera after the manual restart.

`doctor` checks FDBG v2, preimage, debug enable, module attach, gate bits for
debug/card-write, and limits. `smoke` runs the camera module health smoke and
compares deployed card fingerprints with the transaction state.

Host-only import never opens USB; every CLI invocation does. Real-camera
acceptance (USB enumeration, menu toggle, recording/low-battery refusal) is
pending physical testing.
