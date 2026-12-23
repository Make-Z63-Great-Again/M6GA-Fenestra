# C2.01 resource assets service

## Scope

This branch adds `z63.c201.assets` v1 to the isolated C2.01 Port and an EL0 menu module `ASSETS.WLM`. It covers three stock-consumer groups:

- Log preload: stock N-Log tag/template and curve-index validation, guarded RWGLOG3G10 alias/curve cave, apply/restore.
- HIF font: fid-2 table pointer/size publication, HIF loading, cache-aware restore.
- IPU models: live pool/descriptor/load-count checks, Z8M1 validation, MTX_IPUSVC serialization, per-slot apply/restore, all-stock unload, including the stock 754 airplane span.

GET returns a 56-byte `z63_assets_state_t`; SET takes a 16-byte `z63_assets_change_t`. The optional `A:\FENESTRA\ASSETS.SELFTEST` file triggers a diagnostic result in `FxZ63PortState.assets_result`; the heartbeat lives in `FxZ63PortState.assets_heartbeat`. The product menu does not create that file. Diagnostic writes must use Port-owned state: the former fixed W2 diagnostic pages `0x416F7E00`/`0x416F8000` are not writable under the stock C2.01 EL1 translation used by the Port.

## Build

From the private worktree:

```powershell
python -B fenestra.py module adapters/fenestra/assets_module.c `
  --id z63assets --portable --required 0x310000 --include-dir include `
  --output-dir build/pkg-assets-z --optimize z

python -c "import sys; from pathlib import Path; sys.path.insert(0,'host'); `
  import build_z63_card_port as b; `
  print(b.build(Path('.../<stock-image.bin>'), Path('build/core-assets'), Path('build/port-assets')))"
```

The branch is rebased onto the C2.01 Open Gate/RAW base `0c15162`, so the Port now also carries the Record-session sources (35 routes). The shared Fenestra Core remains `e49099dd…` and the firmware/application tag is `236BBD`. The final aligned transaction Port is 66,904 B, SHA-256 `2eb6fccad552b6266d07e6e15a8d54e923fa75e6ff0cf0cddfac50d13664fe64` (pre-transaction aligned `3cab5c05…`); the `-Oz` WLM is 5,064 B, SHA-256 `854b03cb4e4435bcc3b883c34aaff248ab29e052c9d06f9f57255639657e016d`. `A:\FENESTRA\PORTS\P_236BBD.BIN` and `A:\FENESTRA\guard.wlm` are the card names expected by the existing loader. The card/journals and QEMU images are private, unreferenced test inputs and are not part of this commit. The pre-align 62,280 B Port / 5,080 B WLM evidence is retained under the older run receipts.

## File provenance and rights

J·X·C·Z's own files in this table are published under PolyForm Noncommercial
1.0.0 with the photography permission in `EXCEPTIONS.md`. Basis: J·X·C·Z's
consent as passed on by the project owner on 2026-12-23. The consent covers
J·X·C·Z's own work only. It does not cover the YCX81 AI models, Nikon firmware
bytes or RED material.

Files that have since moved to the plugin repository are marked "moved".

| File | Origin / version | Rights boundary |
| --- | --- | --- |
| `include/z63_fw_addrs.h`, `include/z63_platform.h`, `include/z63_a64_emit.h` | Local J-X-C-Z Z63-Ultra `73f9c74` / `113b2cb`; C2.01 addresses also researched in Z-Firmware-Analysis `fe33a1f`. | PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md` (consent of J·X·C·Z, see above). Nikon firmware bytes are not included. |
| `include/h265_log3g10.h`, `src/platform/z63_c201/assets/log_preload.c` | Local Ultra `core/h265_log3g10` at `73f9c74`; the 229-point Q15 curve and cave emitter are local code. | PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md` (consent of J·X·C·Z, see above). No third-party code copied. RED Log3G10 is a public transfer-function reference; no RED binary is included. |
| `include/zh_font_loader.h`, `src/platform/z63_c201/assets/font_loader.c` (moved) | Local Ultra `core/zh_font` at `73f9c74`, with the C2.01 fid-2 fallback/bridge research. | PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md` (consent of J·X·C·Z, see above). No external font or Nikon HIF is committed; the test HIF is synthetic. FontTools (MIT) is only a test-time tool. |
| `include/ipu_models.h`, `src/platform/z63_c201/assets/ipu_models.c` (moved) | Local Ultra `core/ipu_models` at `73f9c74`; C2.01 pool/mutex addresses. | PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md` (consent of J·X·C·Z, see above). Loader code only; the YCX81 model checksums it held belong to the next row. |
| **YCX81 AI models (not covered by the consent above)**: C6 V3_CAL/V4 model metadata and the native AF adaptation; `YCX81_MODELS` in `host/z63_c6_preimages.py` (`ai_models.c`, `ai_menu.c` moved; see `docs/z63-c6-ai-models.md`) | YCX81 `expeed7-models` `ba7270a658793eb3cb0d1136e5aa2241d54ccb0c`. | **Unresolved.** That repository declares AGPL-3.0-only for `measurement/`; the rights to the optimized weights and the Nikon models are unconfirmed. No weight or model binary is committed; QEMU uses a synthetic Z8M1 fixture. |
| `include/z63_assets.h`, `src/platform/z63_c201/resources.c`, `resources.h`, `adapters/fenestra/assets_module.c`, `tests/test_z63_assets.c` | New local J-X-C-Z code on this branch. | PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md` (consent of J·X·C·Z, see above). The copied-header structs are ABI descriptions only. |
| `src/platform/z63_c201/port.h`, `sdk.c`; `host/build_card_fenestra.py`, `host/build_z63_card_port.py` | Fenestra v1.0 `c88c51d0710f84f50798f618972809796ac30c93`, attributed to WonderLantern, R3tr0ooo and contributors; local edits add the assets binding/sources and the `assets/` relaxed warning policy. | Fenestra `EXCEPTIONS.md`/`NOTICE`: PolyForm Noncommercial 1.0.0 plus a separate commercial photography permission (CC BY-NC-SA 4.0 at the revision named here). No Fenestra demo binary is replaced or redistributed. |
| `docs/z63-c201-assets.md` | New local documentation. | PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md` (consent of J·X·C·Z, see above). No third-party text copied. |

The shared Fenestra `master`/fixture images, the private C2.01 EG/NOR/card, the synthetic HIF/model payloads and all QEMU run evidence remain outside this commit. No flash, physical card, camera, push, or publication is included. The host fixture uses a synthetic zero-weight model and a synthetic HIF; those are local test material, not distributable assets.

## Verification boundary

Host `test_z63_assets` plus existing `test_ipu_models`, `test_zh_font_loader` and `test_tier2_modules` pass. QEMU reproduces the positive C2.01 baseline (`stage=8/result=0`, journal 2, worker entered 1).

The aligned base changed the evidence set, but the earlier A/B conclusions still hold:

- Original Port `4dacf709…` stalled at `FX_RESOURCE_ATTACH` on the fixed `0x416F8000` diagnostic heartbeat (`EC=0x25`, `ISS=0x4e`, `PC=0x401e2cfc`); exact repeats `ab-a2`/`ab-a3` show `card_open=10`, `stage=7`, `ui_puts=0`.
- Moving diagnostics into `FxZ63PortState` restored `stage=8/ui_puts=13` (`ab-a1`, `ab-b1..b3`).
- The earlier single pre-`card_open` rejection of the 70,094 B pair did not reproduce; the aligned 66,904 B Port + 5,064 B WLM (71,968 B) also mounts and reaches `stage=8/ui_puts=13` (`align1`, `align6`). The pair size is not a threshold; it is card-initialization variability.

Log page mapping and preimages (aligned Port symbols: dispatch `0x401d43a4`, worker call `0x401e8bd0`, session invoke `0x401e9830`; exact addresses are per build):

- The fixed cave `0x416f1000` read probe is valid (`PAR` low byte `0x80`, physical `0xa170f1000`), the write probe faults (`0x81d`, bit0=1). The 10 slot words and cave are inspected before any write; the state `detail` reports the N-Log tag plus a mapping bit (`0x18001` when read-only).
- `fx_card_boot_code_writable`/`fx_card_boot_code_write` first try the direct page, then reuse the loader's verified writable alias slot (`FX_BOOT_ALIAS_ADDRESS + page`, the same `FX_BOOT_MAP` primitive as `copy_at`) for the read-only DDR page. With aliases enabled, Log apply returns `result=0`, 56-byte state `state=1`; the cave head is populated and the stock slots switch. Log restore returns `result=0`, 56-byte state `state=0` and zeroes the cave (rollback verified).
- A test-only `FX_Z63_NO_CODE_ALIAS=1` Port returns a recoverable `FX_CAPABILITY` (3) for Log apply before the first write; the Log GET remains `state=0`, `detail=0x18001`, cave CRC `0xf1e8ba9e` unchanged, and Log restore returns `0/56B`; no serial data abort.

The Log write is now transactional. `z63_log3g10_apply_io` snapshots the 10 slot words and the full 0x800 cave before the first write, verifies cave readback, and rolls both sides back on a partial slot write, a cave write that reports failure after writing (alias unmap), or a post-write readback mismatch. Apply failure leaves stock slots and the original cave; restore failure restores the previous armed slots/cave so a retry is meaningful. Host fixtures `assets/host/log-partial-fixture.c` and `log-postwrite-fixture.c` cover: pre-write refusal (`-2`, zero writes), second-slot failure (`apply=-3`, `changed_slots=0`, restore retry `0`), and a block-write/unmap report failure (`apply=-3`, cave zero, retry apply `0`; restore failure `-3`, armed state preserved, retry restore `0`). The QEMU re-runs `tx1` (all six SETs `0/56B`, Log/Font/Model states `1/1/4→0`) and `txref` (Log apply `3`, cave CRC unchanged) confirm the Port path; instruction-cache synchronization remains on the Port `fx_card_boot_code_write` path.

Font round (same run, `align6`): Font apply `result=0`, 56-byte state `state=1`, active fid-2 pointer `0xa17555540`, size `0x548`; Font restore `result=0`, `state=0`, stock fid-2 pointer `0x42c681a8`, size `0x4d7ac`. The state comes from the stock cache/fid-2 query (`z63_font_query`), not only the service echo. Actual glyph pixels and cold-boot UI remain separate, unclaimed checks.

Model reasons and local round trip:

- Apply returns `FX_CAPABILITY` (3) and restore `FX_IO` (8) because the live pool slot header is zero. The exact sub-code is `Z63_IPU_ERR_SLOT_HDR` (`-17`, state `status=0x4d4f4411`). Pool=`0xa00200000`, desc=`0xa009e0000`, load=15, entry table=`0xa009e0a80`, entry count=10, 744 entry `rel=0x560000` → slot `0xa0124c000`; the stock ROM header at `0x42540000` matches, the RAM slot header does not.
- After a QEMU-fixture write of the 0xA0 ROM header to the live slot and a synthetic legal 744 file (stock guest command prefix `8040007080443c4c60000c2000000000`, valid Z8M1/header CRC/payload CRC `0x9ae7bd88`), apply returns `result=0`, 56-byte state `state=4` (CUSTOM), slot `0xa0124c000`, CRC `0x9ae7bd88`; restore returns `result=0`, `state=0` (STOCK), CRC `0xd6a044d5`. The IPU mutex is taken in apply pass 2 and restore; no lock error is observed. The model file and slot prep are private local fixture material, not redistributed.

The source inventory now covers 534 tracked files; `verify_source.py` passes. All QEMU claims are guest-state evidence; physical pixels, cold boot and hardware timing remain open.

The battery candidate `1ae52e9` is a sibling C2.01 branch: its `battery_owned.*` fields/files and monitor/battery inventory rows are not part of this assets tree and were not copied. Only rows whose files actually changed in this tree were refreshed, preserving each row's original origin/license/additional-permission metadata. Other group inventories such as 544 do not apply here.
