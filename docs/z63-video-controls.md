# Z6III C2.01 video controls

`z63.video.controls` v2 exposes one writable setting, Nikon headphone monitor volume. The Port accepts levels 0–30 through the original settings service and confirms both the setting and the audio monitor state. The other controls in the Z63-Ultra video menu remain unavailable. The previous Z63-Ultra module at `09c215c` uses binding v1. Its successor uses v2 and preserves all existing control indices.

| Evidence | C2.01 firmware location |
| --- | --- |
| eDSID 229 and its key `0x03000F33` | Name slot `0x4539C270`, name `0x4426AB76`, key table `0x4539D734` |
| Original volume menu and `0–30` range | Read and limit at `0x4059CF70`, confirmation at `0x4059D1B4`, adjustment limit at `0x4059D0BC` |
| Setting apply and readback | Nikon setter `0x403FFCD4` returns `1` on success. Scalar getter `0x41006700` returns its validity bit and writes the value. |
| Monitor output | `0x403FF684(1)` reads the same key and enters `0x40E45A00`. It sends the monitor update over the audio event pair `0xA03AB97C8` / `0xA03AB97E8` and writes the monitor state and requested output level at `0xA03AB983C` / `0xA03AB9840`. |

`src/platform/z63_c201/sdk.c` declares the copied `FX_BIND_DEVICE` and routes the exact binding descriptor to `video_controls.c`. `port.h` stores the state and serialization lock in per-boot Port RAM. `host/build_z63_card_port.py` registers the separate C source and pins the original getter, setter, monitor entry and associated preimages against the stock application's SHA-256. The video route has no raw writes or module-supplied native addresses and adds no firmware hook. The host catalog fixture links through the same SDK dispatcher.

The service requires the existing C2.01 worker and NVM guard admission. In addition, a write requires an already active monitor, initialized audio events and movie state zero. Known or unknown nonzero movie states make the row read-only. `SET` checks the caller's snapshot revision and returns busy for lock contention, active recording or unavailable monitor state. It verifies the stock getter before sending the monitor update, then rechecks both the getter and the output shadow. An interrupted attempt that saved the setting but missed the output update can be retried. Module shutdown and lifecycle revocation are checked before native operations. Changes use the existing NVM guard and are session-local on guarded boots.

## Recording and remaining controls

The Port lock serializes Fenestra callers. Nikon's record trigger, native menu and pipeline workers do not take that lock. `0xA03D857E0` observes recording state and cannot reserve the start path or prove EVR and encoder DMA have drained. The headphone path only updates playback gain and does not rebuild recording buffers. A Nikon setting changed concurrently can still race with the read/apply checks. Pipeline-changing controls require owner-side serialization with Nikon's start and stop paths.

| Control | Required evidence before writes are enabled |
| --- | --- |
| H.265 Open Gate | G2/G10 payload readiness and ownership, exact current FX size/rate twin, setter and publication readback, then recording-start exclusion and stop/drain covering local, remote and HDMI start. |
| ProRes 422 grades | Type/Tone and G2 saved grade/G4 published grade must agree. Verify encoder request and writer FourCC per grade. |
| N-RAW crop and bitrate | Preserve 12-10 geometry and the 6K buffer cap and validate the active source descriptors. Require the encoder and DMA to be stopped before installing or restoring hooks. |
| RAW pre-capture | C15/C30 need G11 live and verified image-quality routing. The native RAW-quality setting alone does not activate G11. Half-press buffering and deferred NEF writes require still-release and writer coordination. |
| R3D NE | Preserve the N-RAW encoder and validate independent format selection, R3D writer hooks and clean `.NEV` restoration. |
| C40 | Stock target table contains C15/C30/C60/C120. No C40 release state or sensor timing has been verified. |

Keep the Fenestra Port and SDK component under the existing Fenestra license with its photography exception. RdWing z63patch and its AGPL/GPL dependencies remain external. No codec payload or Nikon firmware content is linked into this service. [License](../LICENSE) · [Additional permission](../EXCEPTIONS.md)

## Verification

- The host fixture exercises `BIND_OPEN → STATUS → SET → STATUS` through `sdk.c`. It checks the 0–30 domain, revision mismatch, unavailable advanced controls, recording and inactive audio, interrupted apply, retry and lease close.
- A separate C2.01 QEMU run used the previous known boot fixture with private virtual media. From Nikon's `0x41006700`, volume was `15`. Calling Nikon's original `0x403FFCD4(0x03000F33,14)` returned `1` and the original getter returned `14`. The original monitor path published `14` to the output shadow. The original setter restored `15` and the getter confirmed it. The debugger initially observed monitor state zero and invoked the monitor handler for this isolated test. Production Port policy requires the monitor to already be active.
- The C2.01 Port and matching FNB3 Core built from the pinned stock application. The Port was 44,688 bytes, SHA-256 `35247d55cfe712c62fd7500091e7544ffa1eb5acc88bb363476312d224325abb`. QEMU reached boot stage 8 with result 0, worker `entered=1` and a UI publication receipt. The portable WLM built with the pinned release SDK was 8,360 bytes, SHA-256 `8c835766ca6cdb3f389c3417b41d468edb330e20613dde66df4a0b9d481ac21e`.
- A second exact-artifact QEMU run enabled the original monitor handler in the virtual fixture, then injected the already published headphone row and its revision through `fx_ui_route_observed`. The actual EL0 module issued both `SET` commands, the Port returned `FX_OK`, and `STATUS` and the stock output shadow agreed at `15 → 14 → 15`. Local evidence is in `out/video-input-qemu/control.json` in the Z63-Ultra worktree, with reproducer `out/probe-video-input.py`. This C2.01 base still lacks the module menu renderer (`fx_native_ui_flush_owner` returns `FX_CAPABILITY`). Physical button input, physical audio, recording and pre-capture remain hardware checks.
- The Port's multi-camera, worker and NVM suites passed 12 tests. The Z63-Ultra v2 module host fixture passed separately.
