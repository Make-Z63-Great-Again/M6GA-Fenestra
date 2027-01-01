# Z6III C2.01 debug bridge and card IO devtools

`debug_bridge.wlm` is a portable EL0 menu module. The C2.01 Port owns the
USB/PTP endpoint and the privileged probes; the module only presents an
explicit `Enable USB debug` / `Disable USB debug` switch and polls the bound
`z63.debug.bridge` provider. On ordinary cards Developer Mode
starts disabled. The debug bridge (feature 24) and card write permission
(feature 31) share one switch under `扩展功能 → 系统与调试 → 开发者模式`.
Switching it off revokes both. See [Card IO](fenestra-dev/CARD-IO-DEVTOOLS.md).

### Optional test-card preference

The plugin selection at bit 41 does not grant access. The two volatile permission
bits are still stripped from `GATE.CFG`. A provisioned card can store the local
menu choice separately in `FENESTRA/S_236BBD.DEV`. Its 16 bytes are the 8-byte
magic `FXDEV01` with a trailing NUL, a little-endian 32-bit choice (0 or 1), and
the little-endian CRC-32 of the first 12 bytes. The checksum detects damage.
The temporary name `S_236BBD.DTP` is never loaded. Both names are protected
against remote writes. Removing the preference from an ordinary build restores
the session-only behavior.

After APP_READY, normal startup completion and debug module admission, the
loader checks the preference once. A transient read error gets one retry. A
bad record leaves access off. Master off, a local off, or factory reset
takes precedence. The existing settings writer saves menu changes. Check the
save error before removing power. Closing a PTP session or unloading the
module revokes current access without silently rewriting the menu choice.

### Personal development builds

To select the initial preference in a local C2.01 test build, pass
`--z63-developer-card <copy-of-GATE.CFG>` to `card-port`. The build
accepts an active, CRC-checked, 24-byte FXGT6 record with the bridge module
selected and no volatile access bits. The build receipt records the selected
mask. Omitting the option retains the ordinary disabled default.

After startup, an exact matching configuration and confirmed absence of both
the preference and its temporary file allow first-time initialization. The
normal settings writer saves the initial choice on the card. An existing OFF
record wins. Incorrect length, bad checksum, a pending temporary file without
a final record, unavailable media and failed reads do not authorize the
default. Closing the master switch or resetting the settings also revokes
access. Control requests cannot change this preference remotely.

The match is by configuration, not by unique camera or card identity. Keep
this test build private. Other cards with identical settings could also
initialize Developer Mode if given this build. Only install the two normal
startup files through the authorized card interface, preserving camera
settings and media. Retain verified local copies before an update.

## Safety boundary

- No operation writes memory, Flash, NOR, NAND, NVM, firmware or native code.
- Card writes are restricted to `A:\FENESTRA\` and require active Developer
  Mode. `GATE_GET` accepts the debug bridge id 24 and Card write id 31 for
  diagnostics, while `GATE_SET` rejects feature ids `24`, `31`, and `32` (plus
  non-catalog hole IDs), so the host cannot enable card write or change developer
  mode and format protection remotely. Other valid catalog IDs `1..40` and
  `master` are allowed. Path traversal, absolute paths, wildcards, `BACKUP/`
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

## USB menu screenshots

The C2.01 screenshot extension to FDBG v2 is available with a matching
`debug_bridge.wlm`. It requires Developer Mode, the installed menu and one
supported 1024 × 682 rear LCD menu layer. It samples display-controller
state and reads only translated DDR planes. The Port checks the UI and
display configuration before and after copying pixels. It retains one
bounded RAM frame until the next capture, bulk timeout, or session cleanup.
No display registers or card files are written.

After bulk negotiation, FDBG operation 38 accepts an empty capture request
with zero arguments and returns six little-endian words for frame token,
width, height, total bytes, page and row. A read request passes the token
in the 64-bit address field and byte offset and length in the two arguments.
The reply is the usual offset, length, total and CRC-32 header followed by
the data. The frame contains packed Y0/Y1/U/V samples, then the alpha plane.
The host composites the menu layer over black. Its transparent areas omit
the live-view video plane. The scope is the menu image before panel processing.
Multiple menu slots and incompatible geometry are refused. Request the menu
only when idle. Recording or insufficient memory headroom cancels capture.
The guard covers the retained buffer as well as allocation and copying.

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
firmware log export. Module records describe active C2.01 workers.

## H2 read-only media browser

Developer Mode, an authorized debug connection and a mounted active card
are required. FDBG v2 operation 39 (MEDIA_LIST) accepts an ASCII directory
relative to the active card. Empty selects the root. Use arg0 zero to start,
then send back the returned raw cursor with exactly the same directory.
A reply is two little-endian u32 values (next cursor and count) plus up to
eight FS_LIST records. UINT32_MAX means end. Empty intermediate pages are
possible. One walk per session remains open for up to ten idle seconds.
Each call inspects at most 64 raw records, including skipped names.
The 64-bit directory size field is preserved. Paged traversal is not a snapshot.

Operation 40 (MEDIA_READ_CHUNK) uses the FS_READ_CHUNK framing, offset,
32-bit total and chunk CRC. It accepts a file up to UINT32_MAX bytes.
Both operations use the existing 47-byte ASCII path budget, with up to
eight components of at most 31 bytes each. Use slash separators without a
drive or leading slash. In the internal control ABI only, the module adds a
leading slash for FS_DIR and read-only FS_OPEN. The Port checks Developer
Mode again on handle reads, including bulk reads. Media handles cannot write.
The debug state grows by 64 bytes to 216 bytes on C2.01. Existing card reads,
write transactions, deletion and rollback retain their FENESTRA scope.
No module-level card.files authority is added.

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
python -B host\fenestra_devtools.py doctor --require-write
python -B host\fenestra_devtools.py read-all --output out\card-read
```

`z63_debug_cli.py` never mutates the camera or card. `fenestra_devtools.py`
supports guarded `A:\FENESTRA\` writes only after the menu toggle; see
[卡 IO DevTools](fenestra-dev/CARD-IO-DEVTOOLS.md).

## Verification boundary

Host tests compile and run the protocol fixture, the card FS fixture
(`tests/z63_card_fs_fixture.c`), the module state-machine fixture, fake
FXP2/WPD-style transports and the real portable `.wlm` compiler path. Static
preimage verification uses the pinned stock EG when `Z63_STOCK_EG_201` is set.
Physical USB/PTP enumeration, real menu rendering, actual card read/write,
the low-battery refusal on a real battery and runtime acceptance are
intentionally unverified here. QEMU USB/IP bulk PTP full-card read was not completed.
Concurrent page unmapping while a memory read is in progress is not an atomic
snapshot; reads are best-effort and report `atomic_snapshot: false`.
