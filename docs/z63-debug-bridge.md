# Z6III C2.01 debug bridge and card IO devtools

`debug_bridge.wlm` is a portable EL0 menu module. The C2.01 Port owns the
USB/PTP endpoint and the privileged probes; the module only presents an
explicit `Enable USB debug` / `Disable USB debug` switch and polls the bound
`z63.debug.bridge` provider. Default state after every boot is **disabled**.
The FDBG v2 protocol also exposes the controlled card IO devtools described in
[卡 IO DevTools](fenestra-dev/CARD-IO-DEVTOOLS.md); card write permission is a
separate menu feature (`Fenestra -> System -> 卡写入 Card write`, feature id
31) and defaults **OFF**.

## Safety boundary

- No operation writes memory, Flash, NOR, NAND, NVM, firmware or native code.
- Card writes are restricted to `A:\FENESTRA\` and require the on-camera menu
  toggle. `GATE_GET` accepts the Card write feature id 31, while `GATE_SET`
  rejects feature ids `>= 24`, so the host cannot enable
  card write remotely. Path traversal, absolute paths, wildcards, `BACKUP/`
  and `AUDIT.LOG` are rejected; per-file 16 MiB and managed total 64 MiB.
- No arbitrary native-call, shell, binary loader or Flash install path exists
  through this protocol. `WRITE_MEMORY` is a deliberately rejected wire opcode
  for fail-closed testing.
- Memory reads are restricted to the C2.01 DDR window
  `0xa00000000..0xa40000000`, length `1..512`, and every touched 4 KiB page is
  translation-probed before a volatile byte read. Device/MMIO is outside the
  accepted range.
- Registers are a fixed read-only list: `CurrentEL`, `DAIF`, `TTBR0_EL1`,
  `TTBR1_EL1`, `TCR_EL1`, `MAIR_EL1`, `VBAR_EL1`, `TPIDRRO_EL0`, `CNTPCT_EL0`,
  `CNTFRQ_EL0`.
- Host triggers are a fixed whitelist: `selftest` and `ui-refresh`. They are
  delivered to `debug_bridge.wlm`, acknowledged back to the Port and exposed
  as status readback. They do not navigate the stock menu, synthesize inputs
  or call firmware functions by address.
- Closing the module binding, disabling the menu switch, a module panic,
  PTP session change or shutdown revokes the endpoint.

## C2.01 stock preimages

The exact 88,830,365-byte C2.01 EG (`SHA-256 <stock-image-sha256>`) is checked by
`host/z63_ptp_profile.py` and the card FS routes in `host/build_z63_card_port.py`;
mismatches abort Port generation before output. The whole-image digest may be
pinned locally with `FENESTRA_C201_IMAGE_SHA256`; per-window and per-site
preimages are always verified byte-for-byte.

| Item | Address | Length | SHA-256 |
| --- | ---: | ---: | --- |
| PTP lookup hook | `0x40830ce4` | 16 | `e7a0eaaf88320d5ef968d15c8dc951f897a1eb0710b84ff341da5f9a633c8e7c` |
| PTP session hook | `0x4082f8dc` | 16 | `16af5555c915553621fbc027032c6a295e86d76ea60ee7aa3c15122e251e6d20` |
| PTP operations hook | `0x40363bb4` | 16 | `0b5edb347f954483ab00f9ef40d860b249ac4f7ec3aaa1c23a169c9fbfb513e6` |
| PTP payload | `0x40831300` | 16 | `4bf0d5929cf7585759315d760e9cc2ffdcecd4d286cd895946c6ea790b8be892` |
| PTP capacity | `0x4083133c` | 8 | `e7faac6675aa155fee654b059e50adb7f4436b1f67906ac00edd187decebb138` |
| PTP incoming | `0x408313e4` | 8 | `c97468c646b68f998803e298ac602e1ab354727f5b2a5208b55f1780dcc807a7` |
| PTP response | `0x408313f0` | 16 | `55eca13144a775733578609eb8c07992a8179dff19321fafb2bb0c2253e42b1d` |
| PTP send | `0x408316c0` | 16 | `b06d974d4768a724878aab443d55dd8893191c505357142cc14b4bd94fd3b90b` |

The build also verifies call sites, the session word `0xa04afda4c`, the
operations array `0xa04afe2f0` with capacity `0x200`, and exact original
instruction words. At runtime `fx_z63_ptp_probe()` rechecks the unmodified
callback/continuation words before the endpoint can be enabled. Failure logs
`PTP stock preimage mismatch; bridge disabled`, forces PTP off, and makes the
binding attach fail with `FX_INTEGRITY`.

## Wire protocol

USB uses the existing Fenestra `FXP2` vendor operations `0x95e0..0x95e3` on
Windows WPD/WinUSB, Linux/macOS PyUSB, or the pure-Python USB/IP transport
(`host/ptp_usbip.py`). The debug backend operation is `10`. Requests are 32
bytes: `FDBG`, protocol version `2`, operation, nonzero request id, arg0,
address/u64, arg1 and reserved zero. Replies are `FDBR` with status, length,
flags (including `write_enabled` for v2 status), completed trigger sequence and
reserved zero. Payloads are bounded to 768 bytes; card FS chunks are 512 bytes.

Core operations: `STATUS(1)`, `REGISTERS(2)`, `READ_MEMORY(3)`, `MODULES(4)`,
`LOGS(5)`, `MENU(6)`, `TRIGGER(7)`, `GATE_GET/SET`, `DIAG_DUMP/READ`,
`FS_STAT`, `FS_LIST`, `FS_READ_CHUNK`, `FS_WRITE_BEGIN/CHUNK/COMMIT/ABORT`,
`FS_DELETE`, `FS_BACKUPS`, `FS_ROLLBACK`, `FS_AUDIT` and explicitly denied
`WRITE_MEMORY(9)`. Reads and mutations require the bridge to be enabled and
the preimage check to pass; mutations additionally require `write_enabled`.
Logs are the bridge's 16-record in-memory lifecycle/trigger ring, not a full
firmware log export. Module records describe active C2.01 workers and native
residents (`phase` 1 = running, 4 = fault, 3 = stopping/stopped).

## Build and test

```powershell
$env:PATH = '<toolchain-bin>;<python-dir>;' + $env:PATH
python -B fenestra.py module modules\debug_bridge\module.c --id debug_bridge --portable --required 0x310000 --output-dir build\debug_bridge --overwrite
$env:Z63_STOCK_EG_201 = '<local-root>\out\fenestra-c201-followup\known-control-c201\<stock-image.bin>'
python -B tools\verify_c201_ptp_preimages.py $env:Z63_STOCK_EG_201
python -B -m unittest tests.test_z63_debug_bridge tests.test_fenestra_devtools tests.test_z63_boot -v
```

Copy `debug_bridge.wlm` to `A:\FENESTRA\` through the normal authorized card
workflow; this repository's build and tests never write a card, run QEMU or
claim physical-camera acceptance.

Control CLI (`z63_debug_cli.py`) and card IO CLI (`fenestra_devtools.py`) both
open USB only on explicit invocation; importing them does not:

```powershell
python -B host\z63_debug_cli.py status
python -B host\z63_debug_cli.py registers
python -B host\z63_debug_cli.py modules
python -B host\z63_debug_cli.py logs --all
python -B host\z63_debug_cli.py menu
python -B host\z63_debug_cli.py read --address 0xa00000000 --length 256
python -B host\z63_debug_cli.py trigger --action selftest
python -B host\z63_debug_cli.py deploy --name debug_bridge.wlm --input build\debug_bridge.wlm --backup
python -B host\z63_debug_cli.py deploy-batch --pair build\debug_br.wlm build\debug_br.jsn --backup
python -B host\fenestra_devtools.py doctor --require-write
python -B host\fenestra_devtools.py read-all --output out\card-read
```

`z63_debug_cli.py` exposes guarded `A:\FENESTRA\` card operations only over a
protocol-v2 bridge whose attached, enabled and preimage checks pass. Importing
the module opens no transport. Flash, NOR, NAND, NVM and firmware writes remain
unavailable. `fenestra_devtools.py` supports the separate guarded card IO
workflow; see [卡 IO DevTools](fenestra-dev/CARD-IO-DEVTOOLS.md).

## Batch card deployment

`deploy` and `deploy-batch` run over USB/PTP without using a card reader and
never target camera Flash, NAND, NVM or firmware:

- `deploy --name <file> --input <local>` validates the destination before USB
  open, snapshots an existing file, uploads with SHA-256, reads the whole file
  back, clears `B_236BBD.FLG`, and dumps then reads `DIAG.TXT`.
- `deploy-batch --pair <wlm> <jsn>` accepts one or more local pairs. The local
  manifest may end in `.jsn` or `.json`; the card destination is always
  `<wlm-stem>.jsn`. Every pair is parsed and checked before USB open:
  `fenestra.module-manifest/v1` is validated when `schema` is present, and
  `sha256`, `bytes`, `package_id` and optional `file` must match the WLM. One
  bad pair rejects the whole batch before any card write.
- All batch destinations are snapshotted before the first write. Each upload
  is verified by whole-file readback; failure clears the residual flag only
  after all uploads succeed. A runtime failure restores prior files and
  deletes newly created files through `FS_DELETE`, reporting per-file status in
  `rollback.items` and the aggregate in `rollback.all_restored`.
- `--retries N` (default 2) restarts a failed transfer from a fresh staged
  `.TMP` session. `--reconnects N` (default 2) reopens the transport while
  retaining the original pre-deploy snapshot. Both accept `0..10`.
- `--backup` keeps the residuals flag backup `B_236BBD.BAK`. Without it, the
  flag is cleared without a backup.

On physical C2.01 hardware, inspect the returned `diag-read` content and the
on-card `DIAG.TXT` fields `master=1`, `preimage=1`, `ptp_ready=1`,
`ptp_enabled=1`, `ptp_route`, `armed_mask`, `logs`, and
`gate_save=step:rc:bytes`. In `armed_mask`, `id_code` is the bit index: bit 24
(`0x01000000`) is the debug bridge and bit 31 (`0x80000000`) is card write.
Host `GATE_SET` rejects ids `>= 24`, so these two switches are enabled only on
the camera menu. After upload, the numbered debug log lines show the current
session; a successful deployment only proves the card files and bridge
session. Module loading and behavior must be checked after the next boot.
Host mock tests do not establish physical-card rename atomicity or real-camera
acceptance.

## Verification boundary

Host tests compile and run the protocol fixture, the card FS fixture
(`tests/z63_card_fs_fixture.c`), the module state-machine fixture, fake
FXP2/WPD-style transports and the real portable `.wlm` compiler path. Static
preimage verification uses the pinned stock EG when `Z63_STOCK_EG_201` is set.
Detailed contract coverage in `tests/test_batch_c_debug_usb_linux_tools.py`:
FXP2 operations `9` (`WRITE_MEMORY`, rejected), `10` (debug backend) and `11`
(`CALL_EXT`); the 16-slot x 16 MiB loader ring (`BIN_MAX_BYTES = 16 MiB`);
256 KiB PTP buffers; and the 128 KiB FXL3 Linux binary staging path. The
host-side Windows WPD/WinUSB, Linux/macOS PyUSB and FXL3 checks are offline
contract tests only. None of the three host platforms (Windows, Linux, macOS)
has been exercised against a physical Z6III over USB, and QEMU USB/IP bulk
PTP full-card read was not completed.

When the first physical-camera run is performed, read `A:\FENESTRA\DIAG.TXT`
before and after toggling `Enable USB debug` in the menu. The first line carries
`master=`, `armed_mask=` (bit `id_code`, so bit 24 = `0x01000000` for the debug
bridge and bit 31 = `0x80000000` for card write), `preimage=` (debug preimage
check), `ptp_ready=`, `ptp_enabled=`, `ptp_route=`, `logs=`, `workers=`,
`native=`, `native_running=`, `native_fault=` and `native_error=` (first
module index and `FxResult` in hex; zero when no native start failed); the second line
is `gate_save=step:rc:bytes` for the last gate/`MODULES.CFG` store. Host
`GATE_SET` rejects feature ids `>= 24`, so debug bridge (24) and card write (31)
must be toggled on the camera menu. The FDBG `STATUS` reply exposes the module
binding, PTP endpoint and runtime preimage recheck state; a runtime preimage
mismatch disables the bridge and forces `FX_INTEGRITY`.

Physical USB/PTP enumeration, real menu rendering, actual card read/write,
low-battery threshold binding and runtime acceptance are intentionally
unverified here. QEMU USB/IP bulk PTP full-card read was not completed.
Concurrent page unmapping while a memory read is in progress is not an atomic
snapshot; reads are best-effort and report `atomic_snapshot: false`.
