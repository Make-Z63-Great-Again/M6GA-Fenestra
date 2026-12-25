# Getting started

> **Three-repo split for Nikon Z6III (C2.01):** this repository (`M6GA-Fenestra`) builds only the shared Core (`FENESTRA/BOOT.BIN`), the Z6III C2.01 Port (`FENESTRA/PORTS/P_236BBD.BIN`), and SDK/host tools. The NOR card-boot loader `.zplugin` lives in [M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader) (recommended `v0.1.4+`), and portable EL0 `.wlm` plugins live in [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins). Removed commands from the legacy monorepo (`dist`, `card-loader`, `build`, `zplugin-inspect`) are no longer part of this repository.

## 1. Choose a workflow

- **Install a release on camera**: install the Z6III C2.01 `.zplugin` loader from **[M6GA-Loader](https://github.com/Make-Z63-Great-Again/M6GA-Loader)** using **[AnyZCam](https://github.com/AnyZcam)** (**ZFlashKit** GUI or **ZFlashCli** CLI), then copy `FENESTRA/` from the `M6GA-Fenestra` release (`BOOT.BIN` + `PORTS/P_236BBD.BIN`) to the root of your CFexpress (`A:`) or SD (`B:`) card. Neither Python, LLVM, nor keys are required to install prebuilt releases.
- **Build Core and Port from source**: install Python 3.11+, LLVM (`clang`, `ld.lld`, `llvm-objcopy`, `llvm-nm`), and `requirements.txt`, and supply the unencrypted stock Z6III C2.01 `EG` application image. **No firmware repacking and no secret keys are required.**
- **Develop `.wlm` modules**: install Python 3.11+ and LLVM (no firmware images or keys required). Export the SDK with `make sdk` or build portable EL0 modules in [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins).

## 2. Prepare a workspace

Create local input and build directories in the extracted source tree (both are gitignored; NTFS, ext4, and APFS publish via `os.link()`, while FAT32/exFAT workspaces publish fully `fsync`ed sibling temporary files via atomic no-replace rename — `MoveFileW` on Windows or `renameat2(RENAME_NOREPLACE)` on Linux — so destinations never expose partial bytes):

```text
inputs/      Unencrypted stock MAIN/EG images or 128 MiB P0 SPI NOR dumps
build/       Build outputs, verification receipts, card bundles, and .zplugin files
```

Create a virtual environment and install build/test dependencies:

```sh
python -m venv .venv
python -m pip install -r requirements.txt
```

For USB/PTP host debugging tools, also install `requirements-host.txt`. Linux PyUSB requires system `libusb`; Windows uses the built-in WPD driver without replacing the camera USB driver.

Confirm that `clang --version`, `ld.lld --version`, `llvm-objcopy --version`, and `llvm-nm --version` are available on `PATH` and target `aarch64-none-elf`.

## 3. Quick build with `Makefile` (macOS / Linux)

`Makefile` wraps `tools/make_card_file.py` and automatically discovers Homebrew LLVM (no manual `FENESTRA_LLVM_BIN` needed in the typical macOS setup):

```sh
# Build card_file/FENESTRA/BOOT.BIN + PORTS/P_236BBD.BIN
make card FIRMWARE=inputs/eg2010_0201i0.bi

# Build a release zip (core + port only, or include M6GA-Plugins)
make release-zip FIRMWARE=inputs/eg2010_0201i0.bi
make release-zip FIRMWARE=inputs/eg2010_0201i0.bi PLUGINS_DIR=../M6GA-Plugins

# Export SDK headers/tools, run sanitization check, and run tests
make sdk
make check
make test FIRMWARE=inputs/eg2010_0201i0.bi
```

## 4. Build individual components (`fenestra.py`)

Build the shared card Core and the Z6III C2.01 card Port directly (useful on Windows PowerShell or custom build scripts):

```sh
python -B fenestra.py card-core --output build/card-core --overwrite
python -B fenestra.py card-port --target z63-c201 --firmware inputs/eg2010_0201i0.bi --core build/card-core --output build/z63-card --overwrite
```

Export the SDK bundle for out-of-tree `.wlm` plugin builds:

```sh
python -B fenestra.py export-sdk --output build/sdk --overwrite
```

Build a standalone portable EL0 `.wlm` module (official plugins live in [M6GA-Plugins](https://github.com/Make-Z63-Great-Again/M6GA-Plugins)):

```sh
python -B fenestra.py module path/to/module.c --id mymod --portable --output-dir build/mymod --overwrite
```

## 5. Run checks and tests

```sh
make check
make test FIRMWARE=inputs/eg2010_0201i0.bi
```

`tools/check_public_export.py` verifies there are no leaked firmware bytes, secrets, or local absolute paths (ignoring `.git`, `build`, `card_file`, `__pycache__`, and `.venv`).

## 6. Camera controls and modules

The Fenestra menu provides `Enable`, `Settings` (card-boot read-only status), `Clear virtual NVM` (card-boot), `Modules`, `USB Debug`, `Safe format` (card-boot), `Reset settings`, and `Back` on `zr-c110`, `z9-c532`, and `z63-c201` (standalone embedded builds omit the card-boot-only `Settings`, `Clear virtual NVM`, and `Safe format` rows — see the mode comparison table in [anyzcam.md](anyzcam.md)):

- **`Enable`** (unified boot-time master switch and live state, defaulting to `Off`): controls whether the **next boot** loads enabled `.wlm` / `.nor` modules in early boot (before Stage-4 `Create2nd`); modules no longer activate mid-session, so manage module switches in `Modules` first, toggle `Enable`, and reboot. All three ports share the canonical precedence table (`include/fenestra_startup_ui.h`) displaying `Off`, `Next On`, `Saving`, `Save error`, `Loading`, `On`, `Next Off`, `Safe mode`, `Checking card`, `Card error`, `Error`, or `Stopping`. If saving `Enable` encounters a card write or `B_<TAG6>.FLG` unlink failure, `Enable` shows `Save error` (never prematurely claiming `Next On`) and pressing `Enable` again retries the save/unlink cleanly. Existing strict-`8.3` per-firmware startup journals (`S_<TAG6>.0/1`) live on physical slot 0 (`"A:"`) and remain effective across updates.
- **`Settings`** (read-only status row in card-boot mode): directly reads `fx_card_port_nvm_status()` — displays `Normal` when stock camera settings write to internal Flash normally, `Virtual` when the Card-Backed Virtual NVM Shadow Store is active (`A:\FENESTRA\NVM\<TAG6>\B_<XX>.0/.1`, persisting settings across Fenestra-enabled reboots while keeping internal Flash untouched), `Volatile` if card storage is unavailable/degraded (RAM-only, internal Flash still protected), or `Clearing` / `Cleared` after invoking `Clear virtual NVM`.
- **`Clear virtual NVM`** (card-boot action): removes `<boot_drive>:\FENESTRA\NVM\<TAG6>\` and resets the Virtual NVM Shadow Cache on the worker thread so the next Fenestra-enabled boot starts fresh from the untouched stock internal-Flash baseline.
- **`Modules`**: enable/disable individual `.wlm` packages before booting with Fenestra enabled; WonderLantern hosts loaded module pages.
- **`USB Debug`**: decoupled from module activation on `zr-c110`, `z9-c532`, and `z63-c201` — usable whenever the port is online and not shutting down, including when `Enable` is `Off` or the camera booted into `Safe mode`.
- **`Safe format`**: `On` by default in card-boot mode — a Fenestra-preserving media-cleanup mode that wipes media directories instead of rebuilding the filesystem; switch `Off` when you need a true stock format to repair a card.
- **`Reset settings`**: greyed out during normal operation and on raw I/O errors; enabled only when all present startup journal slots `S_<TAG6>.0/1` — whether a sole slot or both slots — report `FX_INTEGRITY` corruption, restoring defaults with `Enable: Off` without touching valid foreign-identity records. If a crash flag `B_<TAG6>.FLG` is also present, `Reset settings` intentionally preserves `B_<TAG6>.FLG` so `Enable` transitions to `Safe mode` until you explicitly re-enable it.

If an abnormal shutdown leaves `FENESTRA\B_<TAG6>.FLG` on the card, Fenestra boots into `Safe mode` on the next boot (leaving modules unloaded while keeping `Modules` and `USB Debug` available). Toggling `Enable` from `Safe mode` clears `B_<TAG6>.FLG` and sets `Next On` for the following boot.

**Stock settings persistence (NVM guard & Card-Backed Virtual NVM):** in card-boot mode, once at least one enabled compatible `.wlm` begins loading on a boot, Nikon's persistent `DataService` internal-NVM writes and erases are blocked from touching internal Flash for the remainder of that boot including shutdown (`FEN-CASE-0001`). Instead, changes are saved asynchronously to atomic A/B CRC-32 files under `A:\FENESTRA\NVM\<TAG6>\` (and flushed synchronously on shutdown) so your settings persist across Fenestra-enabled reboots without ever risking a stock/cardless boot loop. Removing the card, switching `Enable` to `Next Off`, or pressing `Clear virtual NVM` returns cleanly to the untouched stock internal-Flash baseline. Whenever you want to permanently save ordinary stock camera settings into internal Flash, switch `Enable` to `Next Off`, reboot into clean stock mode (or disable all `.wlm` modules), make your changes, then switch `Enable` back to `Next On` and reboot.

Place `.wlm` modules (keep stems `<= 8` chars for FAT32 cards; FAT32 SFN-mangled `~` `.wlm` names are skipped during discovery) and `.nor` overlays in `A:\FENESTRA\` on your slot 0 memory card. Disabled modules use `.wlm.disabled` on exFAT (or `.off` on FAT32, mapped transparently across both ASCII SFNs and UTF-16LE LFNs strictly for direct children of `A:\FENESTRA\` without affecting ordinary `.off` files in `card.files`). On a shared multi-camera card, each camera loads matching target-pinned `.wlm` files and cross-camera `--portable` EL0 `.wlm` files while marking foreign-target `.wlm` packages as `Incompatible`. Both Module Manager and early-boot discovery isolate single-module problems — duplicate `<id>.wlm` / `<id>.wlm.disabled` conflicts (activating neither copy regardless of directory enumeration order), corrupt files, or incompatible packages — so unrelated valid modules remain usable. Global directory/read/close I/O or memory exhaustion errors still abort discovery.

## 7. Troubleshooting

| Failure | Action |
| --- | --- |
| Wrong original firmware length or identity | Supply an unencrypted stock `MAIN`/`EG` image (`88,157,349` B for `zr-c110`, `81,823,629` B for `z9-c532`, `88,830,367` B for `z63-c201`) or a `128 MiB` `P0` SPI NOR dump matching the exact target firmware version. |
| AnyZCam `SAPPLED.BIN` does not boot | Confirm the card uses an MBR partition table (`<= 2 TB`, FAT32/exFAT), is in Slot 1, and (on Z9/Z8/Z6III/ZR) is CFexpress 2.0 (PCIe 3.0) rather than CFexpress 4.0 or 4 TB. |
| LLVM tool not found | Put `clang`, `ld.lld`, `llvm-objcopy`, and `llvm-nm` from the same LLVM installation on `PATH`. |
| Output directory already exists | Choose a new subdirectory beneath `build/`. |
| SDK module shown as `Incompatible` | Rebuild with the camera's `--target` (or `--portable` if the module uses only portable EL0 SDK services). |
| `Enable` shows `Card error` (corrupt journal) | If all present `S_<TAG6>.0` / `S_<TAG6>.1` slots are corrupt (`FX_INTEGRITY`, whether one slot or both are present), select `Reset settings` in the Fenestra menu to recreate defaults (`Enable: Off`). If a card contains a colliding valid foreign record or you prefer offline recovery, back up and remove only `A:\FENESTRA\S_<TAG6>.0` and `S_<TAG6>.1` on a host computer (if the cause is a card I/O fault, `Reset settings` stays disabled to avoid erasing valid settings). |
| Unexpected native menu or camera behavior | Boot without `FENESTRA/` on the card (card-boot mode) or run AnyZCam **Revert** (`ZFlashKit` / `ZFlashCli revert`) to restore stock NOR flash, then report the model, digest, and reproduction steps. |

Local build directories can contain displaced original firmware instructions and workstation paths. Share only the error message, source revision, and SHA-256 digests rather than uploading `build/`.
